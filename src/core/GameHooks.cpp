#include "GameHooks.hpp"

#include <array>
#include <atomic>
#include <cstddef>
#include <mutex>
#include <link.h>
#include "MiningSlots.hpp"
#include <string_view>
#include <chrono>
#include <thread>
#include <limits>
#include "NativeSlots23.hpp"

#include <pl/memory/Hook.hpp>

#include "../bot/Bot.hpp"
#include "GameActions.hpp"
#include "levibatone/sdk/Signatures.hpp"
#include "levibatone/sdk/client/ClientInstance.hpp"
#include "levibatone/sdk/world/Actor.hpp"
#include "../bot/Hud.hpp"

namespace levibatone::core {

GameActions actions;

namespace {

using NormalTickFn = void (*)(void *);
using ClientInstanceUpdateFn = void *(*)(void *, bool);
using DestroyFn = bool (*)(void *, const void *, std::uint8_t, bool *);
using StopDestroyFn = void (*)(void *, const void *);
using BuildFn = void (*)(void *, const void *, std::uint8_t, std::uint32_t);
using UseItemFn = bool (*)(void *, void *, std::uint32_t);
using UseItemOnFn = std::uint8_t (*)(void *, void *, const void *, std::uint8_t, const void *,
                                     std::uint32_t, const void *, bool);
using AttackFn = bool (*)(void *, void *, bool, const void *);
using InteractFn = bool (*)(void *, void *, const void *, std::uint32_t);
using TurnDeltaFn = void (*)(sdk::Actor *, const sdk::Vec2 &);

// Function pointer type erased for GameActions storage.
NormalTickFn tickOriginal = nullptr;
ClientInstanceUpdateFn clientUpdateOriginal = nullptr;
DestroyFn gameModeStartDestroyOriginal = nullptr;
DestroyFn survivalModeStartDestroyOriginal = nullptr;
StopDestroyFn gameModeStopDestroyOriginal = nullptr;
BuildFn gameModeStartBuildOriginal = nullptr;
BuildFn survivalModeStartBuildOriginal = nullptr;
UseItemFn gameModeUseItemOriginal = nullptr;
UseItemFn survivalModeUseItemOriginal = nullptr;
UseItemOnFn gameModeUseItemOnOriginal = nullptr;
UseItemOnFn survivalModeUseItemOnOriginal = nullptr;
AttackFn gameModeAttackOriginal = nullptr;
InteractFn gameModeInteractOriginal = nullptr;
InteractFn survivalModeInteractOriginal = nullptr;

// Signature ids paired with each hook, in the same order as kHookTargets.
constexpr memory::SignatureId kHookTargets[] = {
    memory::SignatureId::LocalPlayerApplyTurnDelta,
    memory::SignatureId::NormalTick,
    memory::SignatureId::ClientInstanceUpdate,
    memory::SignatureId::GameModeStartDestroyBlock,
    memory::SignatureId::SurvivalModeStartDestroyBlock,
    memory::SignatureId::GameModeStopDestroyBlock,
    memory::SignatureId::GameModeStartBuildBlock,
    memory::SignatureId::SurvivalModeStartBuildBlock,
    memory::SignatureId::GameModeUseItem,
    memory::SignatureId::SurvivalModeUseItem,
    memory::SignatureId::GameModeUseItemOn,
    memory::SignatureId::SurvivalModeUseItemOn,
    memory::SignatureId::GameModeAttackInternal,
    memory::SignatureId::GameModeInteract,
    memory::SignatureId::SurvivalModeInteract,
};

std::atomic<void *> sClientInstance{nullptr};

void tickDetour(void *actor) {
    levibatone::bot::Bot::get().onTick(reinterpret_cast<sdk::Player *>(actor));
    if (tickOriginal) tickOriginal(actor);
    levibatone::bot::Hud::tick(reinterpret_cast<sdk::Player *>(actor));
}

void *clientUpdateDetour(void *clientInstance, bool value) {
    const void *result = clientUpdateOriginal ? clientUpdateOriginal(clientInstance, value) : nullptr;
    // Fallback tick: when NormalTick could not be hooked, drive the bot from
    // the client update using the local player fetched through the client.
    if (tickOriginal && clientInstance) {
        bot::Bot::get().onClientUiTick(reinterpret_cast<sdk::ClientInstance*>(clientInstance));
    }
    if (!tickOriginal && clientInstance) {
        auto *client = reinterpret_cast<sdk::ClientInstance *>(clientInstance);
        if (sdk::Player *player = client->localPlayer()) {
            levibatone::bot::Bot::get().onTick(player);
        }
    }
    bot::Hud::renderUiStatus();
    return const_cast<void *>(result);
}

// V8: locate continuation only between two independently resolved anchors.
// Inspect a live GameMode during a genuine manual start; never guess a slot.
struct V8Segment { std::uintptr_t address; std::size_t bytes; unsigned flags; const char *image = nullptr; };
int v8SegmentCallback(dl_phdr_info *info, std::size_t, void *arg) {
    auto &query = *static_cast<V8Segment *>(arg);
    for (int i = 0; i < info->dlpi_phnum; ++i) {
        const auto &p = info->dlpi_phdr[i];
        if (p.p_type != PT_LOAD || (p.p_flags & query.flags) != query.flags) continue;
        const auto base = static_cast<std::uintptr_t>(info->dlpi_addr) + p.p_vaddr;
        if (query.address >= base && query.address-base < p.p_memsz &&
            query.bytes <= p.p_memsz-(query.address-base)) {
            query.image = info->dlpi_name;
            return 1;
        }
    }
    return 0;
}
bool v8GameSegment(std::uintptr_t addr, std::size_t size, unsigned flags) {
    if (!addr) return false;
    V8Segment q{addr,size,flags};
    dl_iterate_phdr(v8SegmentCallback,&q);
    return q.image && std::string_view(q.image).find("libminecraftpe.so") != std::string_view::npos;
}
void v8CaptureMining(void *mode) {
    if (mode == actions.miningMode.load(std::memory_order_acquire) &&
        actions.continueDestroy.load(std::memory_order_acquire)) return;
    actions.miningMode.store(nullptr,std::memory_order_release);
    actions.continueDestroy.store(nullptr,std::memory_order_release);
    if (!mode) return;
    const auto *vt = *reinterpret_cast<const std::uintptr_t *const *>(mode);
    constexpr std::size_t slots = 8;
    if (!v8GameSegment(reinterpret_cast<std::uintptr_t>(vt),slots*sizeof(*vt),PF_R)) return;
    const auto baseStart = memory::resolve(memory::SignatureId::GameModeStartDestroyBlock);
    const auto survivalStart = memory::resolve(memory::SignatureId::SurvivalModeStartDestroyBlock);
    const auto stop = memory::resolve(memory::SignatureId::GameModeStopDestroyBlock);
    const auto candidate = v8MiningSlot(vt,slots,baseStart,survivalStart,stop);
    if (!v8GameSegment(candidate,4,PF_R|PF_X)) return;
    if (!gameModeStopDestroyOriginal) return;
    actions.stopDestroy.store(gameModeStopDestroyOriginal,std::memory_order_release);
    actions.continueDestroy.store(reinterpret_cast<GameActions::ContinueDestroyFn>(candidate),std::memory_order_release);
    actions.miningMode.store(mode,std::memory_order_release);
    bot::Bot::get().log("V8: continue candidate found");
}

// Interaction detours only capture the GameMode instance and the matching
// original function; behaviour is otherwise pass-through.
bool gameModeStartDestroyDetour(void *gameMode, const void *pos, std::uint8_t face, bool *destroyed) {
    actions.gameMode.store(gameMode, std::memory_order_release);
    actions.startDestroy.store(gameModeStartDestroyOriginal, std::memory_order_release);
    const bool result = gameModeStartDestroyOriginal(gameMode, pos, face, destroyed);
    actions.gameMode.store(gameMode, std::memory_order_release);
    actions.startDestroy.store(gameModeStartDestroyOriginal, std::memory_order_release);
    actions.v11NativeStarts.fetch_add(1,std::memory_order_relaxed);
    return result;
}

bool survivalModeStartDestroyDetour(void *gameMode, const void *pos, std::uint8_t face, bool *destroyed) {
    actions.gameMode.store(gameMode, std::memory_order_release);
    actions.startDestroy.store(survivalModeStartDestroyOriginal, std::memory_order_release);
    const bool result = survivalModeStartDestroyOriginal(gameMode, pos, face, destroyed);
    actions.gameMode.store(gameMode, std::memory_order_release);
    actions.startDestroy.store(survivalModeStartDestroyOriginal, std::memory_order_release);
    actions.v11NativeStarts.fetch_add(1,std::memory_order_relaxed);
    return result;
}

void gameModeStopDestroyDetour(void *gameMode, const void *pos) {
    actions.gameMode.store(gameMode, std::memory_order_release);
    actions.stopDestroy.store(gameModeStopDestroyOriginal, std::memory_order_release);
    if (gameMode == actions.miningMode.load(std::memory_order_acquire))
        actions.v9NativeStops.fetch_add(1, std::memory_order_relaxed);
    gameModeStopDestroyOriginal(gameMode, pos);
}

void gameModeStartBuildDetour(void *gameMode, const void *pos, std::uint8_t face, std::uint32_t mode) {
    actions.gameMode.store(gameMode, std::memory_order_release);
    actions.startBuild.store(gameModeStartBuildOriginal, std::memory_order_release);
    gameModeStartBuildOriginal(gameMode, pos, face, mode);
}

void survivalModeStartBuildDetour(void *gameMode, const void *pos, std::uint8_t face, std::uint32_t mode) {
    actions.gameMode.store(gameMode, std::memory_order_release);
    actions.startBuild.store(survivalModeStartBuildOriginal, std::memory_order_release);
    survivalModeStartBuildOriginal(gameMode, pos, face, mode);
}

bool gameModeUseItemDetour(void *gameMode, void *item, std::uint32_t mode) {
    actions.gameMode.store(gameMode, std::memory_order_release);
    return gameModeUseItemOriginal(gameMode, item, mode);
}

bool survivalModeUseItemDetour(void *gameMode, void *item, std::uint32_t mode) {
    actions.gameMode.store(gameMode, std::memory_order_release);
    return survivalModeUseItemOriginal(gameMode, item, mode);
}

std::uint8_t gameModeUseItemOnDetour(void *gameMode, void *item, const void *pos, std::uint8_t face,
                                     const void *hit, std::uint32_t mode, const void *block,
                                     bool firstEvent) {
    actions.gameMode.store(gameMode, std::memory_order_release);
    return gameModeUseItemOnOriginal(gameMode, item, pos, face, hit, mode, block, firstEvent);
}

std::uint8_t survivalModeUseItemOnDetour(void *gameMode, void *item, const void *pos, std::uint8_t face,
                                         const void *hit, std::uint32_t mode, const void *block,
                                         bool firstEvent) {
    actions.gameMode.store(gameMode, std::memory_order_release);
    return survivalModeUseItemOnOriginal(gameMode, item, pos, face, hit, mode, block, firstEvent);
}

bool gameModeAttackDetour(void *gameMode, void *target, bool predictive, const void *hitPosition) {
    actions.gameMode.store(gameMode, std::memory_order_release);
    return gameModeAttackOriginal(gameMode, target, predictive, hitPosition);
}

bool gameModeInteractDetour(void *gameMode, void *target, const void *pos, std::uint32_t mode) {
    actions.gameMode.store(gameMode, std::memory_order_release);
    return gameModeInteractOriginal(gameMode, target, pos, mode);
}

bool survivalModeInteractDetour(void *gameMode, void *target, const void *pos, std::uint32_t mode) {
    actions.gameMode.store(gameMode, std::memory_order_release);
    return survivalModeInteractOriginal(gameMode, target, pos, mode);
}

TurnDeltaFn turnDeltaOriginal = nullptr;
std::mutex gTurnMutex;
TurnObservation gTurnObservation;

void turnDeltaDetour(sdk::Actor *actor, const sdk::Vec2 &arg) {
    if (actor) {
        const sdk::Vec2 before = actor->rotation();
        if (turnDeltaOriginal) turnDeltaOriginal(actor, arg);
        const sdk::Vec2 after = actor->rotation();
        std::lock_guard lock(gTurnMutex);
        gTurnObservation.valid = true;
        gTurnObservation.arg = arg;
        gTurnObservation.diff = {after.x - before.x, after.y - before.y};
        return;
    }
    if (turnDeltaOriginal) turnDeltaOriginal(actor, arg);
}

void *detourFor(const std::size_t index) {
    switch (index) {
    case 0: return reinterpret_cast<void *>(&turnDeltaDetour);
    case 1: return reinterpret_cast<void *>(&tickDetour);
    case 2: return reinterpret_cast<void *>(&clientUpdateDetour);
    case 3: return reinterpret_cast<void *>(&gameModeStartDestroyDetour);
    case 4: return reinterpret_cast<void *>(&survivalModeStartDestroyDetour);
    case 5: return reinterpret_cast<void *>(&gameModeStopDestroyDetour);
    case 6: return reinterpret_cast<void *>(&gameModeStartBuildDetour);
    case 7: return reinterpret_cast<void *>(&survivalModeStartBuildDetour);
    case 8: return reinterpret_cast<void *>(&gameModeUseItemDetour);
    case 9: return reinterpret_cast<void *>(&survivalModeUseItemDetour);
    case 10: return reinterpret_cast<void *>(&gameModeUseItemOnDetour);
    case 11: return reinterpret_cast<void *>(&survivalModeUseItemOnDetour);
    case 12: return reinterpret_cast<void *>(&gameModeAttackDetour);
    case 13: return reinterpret_cast<void *>(&gameModeInteractDetour);
    case 14: return reinterpret_cast<void *>(&survivalModeInteractDetour);
    }
    return nullptr;
}

void **originalFor(const std::size_t index) {
    switch (index) {
    case 0: return reinterpret_cast<void **>(&turnDeltaOriginal);
    case 1: return reinterpret_cast<void **>(&tickOriginal);
    case 2: return reinterpret_cast<void **>(&clientUpdateOriginal);
    case 3: return reinterpret_cast<void **>(&gameModeStartDestroyOriginal);
    case 4: return reinterpret_cast<void **>(&survivalModeStartDestroyOriginal);
    case 5: return reinterpret_cast<void **>(&gameModeStopDestroyOriginal);
    case 6: return reinterpret_cast<void **>(&gameModeStartBuildOriginal);
    case 7: return reinterpret_cast<void **>(&survivalModeStartBuildOriginal);
    case 8: return reinterpret_cast<void **>(&gameModeUseItemOriginal);
    case 9: return reinterpret_cast<void **>(&survivalModeUseItemOriginal);
    case 10: return reinterpret_cast<void **>(&gameModeUseItemOnOriginal);
    case 11: return reinterpret_cast<void **>(&survivalModeUseItemOnOriginal);
    case 12: return reinterpret_cast<void **>(&gameModeAttackOriginal);
    case 13: return reinterpret_cast<void **>(&gameModeInteractOriginal);
    case 14: return reinterpret_cast<void **>(&survivalModeInteractOriginal);
    }
    return nullptr;
}

constexpr std::size_t kHookCount = std::size(kHookTargets);
std::array<void *, kHookCount> kHookHandles{};
std::mutex gInstallMutex;
bool gInstalled = false;

} // namespace

namespace v23 {
namespace {
using ScreenFn = void*(*)(void*,void*,void*,void*,void*,void*,void*,void*);
using StackFn = void*(*)(void*,const std::string&,int);
using AutoFn = void(*)(void*,int,const std::string&,int);
struct NativeSlotData {std::string collection;int index=0;};
#ifdef __ANDROID__
static_assert(sizeof(std::string)==24);
static_assert(offsetof(NativeSlotData,index)==24);
static_assert(sizeof(NativeSlotData)==32);
#endif
using RecipeSlotFn = NativeSlotData(*)(const void*,const NativeSlotData&);
RecipeSlotFn recipeSlot=nullptr;
using CraftFn = std::uint32_t(*)(void*,const std::string&,int,int);
struct NativeSlotInfo { const std::string collection; int index; };
struct SelectedInfo { const NativeSlotInfo* slot; int amount; };
using SelectedFn = SelectedInfo(*)(const void*);
ScreenFn openOrig=nullptr,closeOrig=nullptr;
StackFn stackOrig=nullptr,visualStack=nullptr;
AutoFn autoPlace=nullptr;
CraftFn craftOne=nullptr;
SelectedFn selectedOrig=nullptr;
std::recursive_mutex mu;
std::array<std::uintptr_t,4> hooked{};
bool enabled=false,watching=false;
void* controller=nullptr;
std::thread::id owner;
std::vector<Slot> observed;
thread_local bool inside=false;
std::uint64_t opens=0,polls=0,reads=0,actions=0,furnacePolls=0,furnaceObserved=0;
void* furnaceController=nullptr;
std::string last="idle",lastScan="no scan yet",lastAction="no action yet";
struct Request {
 std::string collection,item;
 int amount=0;
 std::uint64_t created=0;
 bool active=false,complete=false;
 Move result=Move::Unavailable;
 int cursor=0,empty=0,validReads=0;
 std::string samples,readReason;
 bool query=false;int foundCount=0;
};
Request request;
std::uint64_t ms(){return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();}
void clear(){furnaceController=nullptr;furnaceObserved=0;controller=nullptr;owner={};observed.clear();request={};}
struct Scope {
 Scope(){inside=true;}
 ~Scope(){inside=false;}
};
bool readSlot(const std::string& collection,int index,bot::v13::Slot& value){
 ++reads;
 // ItemStack getter supplies owned stock. The visual getter dispatches to
 // CraftingScreenController's recipe implementation for recipe_book entries.
 auto getter=(collection=="recipe_book"||collection=="crafting_output_items")?visualStack:stackOrig;
 auto* stack=getter(controller,collection,index);
 bool ok;
 if(collection=="recipe_book")ok=bot::v13::readRecipeStack(stack,value,request.readReason);
 else {
  ok=bot::v13::readStack(stack,value);
  request.readReason=ok?"stock stack":"empty/invalid stock stack";
 }
 if(ok){
  ++request.validReads;
  if(request.samples.size()<72&&request.samples.find(value.item)==std::string::npos){
   if(!request.samples.empty())request.samples+=",";
   request.samples+=value.item.substr(0,24);
  }
 }
 lastScan="scan "+collection+" checked="+std::to_string(request.cursor)+
  " valid="+std::to_string(request.validReads)+" items="+(request.samples.empty()?"none":request.samples)+
  " last="+request.readReason;
 return ok;
}

void service(){
 if(!request.active||request.complete)return;
 if(ms()-request.created>4000){request.result=request.query?Move::Rejected:Move::NoMatch;request.complete=true;last="request expired";return;}
 const bool recipe=request.collection=="recipe_book";
 // Recipe entries use the native recipe_book collection from inventory_screen.json.
 // Stop at the end of the collection; item identity is rechecked before selection.
 int limit=recipe?128:(request.collection=="inventory_items"?27:request.collection=="hotbar_items"?9:1);
 int examined=0;
 for(int index=request.cursor;index<limit&&examined<8;++index,++examined){
  request.cursor=index+1;
  bot::v13::Slot value;
  if(!readSlot(request.collection,index,value)||value.count<=0){
   if(recipe&&++request.empty>=8){request.cursor=limit;break;}
   continue;
  }
  request.empty=0;
  if(observed.size()<256)observed.push_back({request.collection,value.item,index,value.count,ms()});
  bool anyFurnaceItem=request.item=="*"&&(request.collection=="furnace_ingredient_items"||request.collection=="furnace_fuel_items"||request.collection=="furnace_output_items");
  if(!anyFurnaceItem&&!matches(request.item,value.item))continue;
  bot::v13::Slot fresh;
  if(!readSlot(request.collection,index,fresh)||fresh.count<=0||(anyFurnaceItem?fresh.item!=value.item:!matches(request.item,fresh.item))){
   request.result=Move::Rejected;request.complete=true;last="slot changed";return;
  }
  if(request.query){request.foundCount=fresh.count;request.result=Move::Sent;request.complete=true;
   last="observed "+request.collection+": "+fresh.item+" x"+std::to_string(fresh.count);return;}
  // The game's recipe-secondary handler calls autoCraft directly with One=1.
  // It performs ingredient consumption and output placement through the engine.
  if(recipe){
   // UI events normalize the recipe_book alias before calling autoCraft.
   // Return-by-value uses the compiler's native sret convention for SlotData.
   auto resolved=recipeSlot(controller,NativeSlotData{request.collection,index});
   if(resolved.collection.empty()||resolved.collection.size()>80||resolved.index<0||resolved.index>=4096){
    request.result=Move::Rejected;request.complete=true;lastAction="recipe slot mapping rejected";return;
   }
   bot::v13::Slot mapped;std::string reason;
   if(!bot::v13::readRecipeStack(visualStack(controller,resolved.collection,resolved.index),mapped,reason)||!matches(request.item,mapped.item)){
    request.result=Move::Rejected;request.complete=true;lastAction="mapped recipe identity changed";return;
   }
   auto result=craftOne(controller,resolved.collection,resolved.index,1);
   lastAction="craft "+resolved.collection+"["+std::to_string(resolved.index)+"] item="+mapped.item+" result="+std::to_string(result);
  }else{
   autoPlace(controller,std::clamp(request.amount,1,64),request.collection,index);
   lastAction="transfer "+request.collection+" item="+fresh.item;
  }
  ++actions;
  request.result=Move::Sent;request.complete=true;
  last=std::string(recipe?"craft-one sent: ":"transfer sent: ")+request.item;
  return;
 }
 if(request.cursor<limit)return;
 request.result=Move::NoMatch;request.complete=true;
 last="item absent in "+request.collection+": "+request.item;
}
SelectedInfo selected(const void* self){
 const auto result=selectedOrig(self);
 if(inside)return result;
 std::unique_lock lock(mu,std::try_to_lock);
 if(!lock||!enabled||!watching)return result;
 Scope scope;
 if(controller!=self){observed.clear();controller=const_cast<void*>(self);}
 owner=std::this_thread::get_id();++polls;
 if(request.active&&!request.complete&&request.collection=="recipe_book"&&self==furnaceController){
  request.result=Move::Rejected;request.complete=true;last="recipe request rejected on furnace screen";
 }else try{service();}catch(...){request.result=Move::Rejected;request.complete=true;last="native request exception";}
 // A selection may replace the selected-slot object. Return a fresh engine result.
 return selectedOrig(self);
}
void* opened(void* a,void* b,void* c,void* d,void* e,void* f,void* g,void* h){
 {std::lock_guard lock(mu);if(enabled){controller=a;owner=std::this_thread::get_id();observed.clear();++opens;}}
 return openOrig(a,b,c,d,e,f,g,h);
}
void* closed(void* a,void* b,void* c,void* d,void* e,void* f,void* g,void* h){
 {std::lock_guard lock(mu);if(controller==a){clear();last="screen closed";}}
 return closeOrig(a,b,c,d,e,f,g,h);
}
bool furnaceCollection(std::string_view c){return c=="furnace_ingredient_items"||c=="furnace_fuel_items"||c=="furnace_output_items";}
void* stack(void* a,const std::string& collection,int index){
 auto* result=stackOrig(a,collection,index);
 if(inside||!allowed(collection)||index<0||index>=4096)return result;
 std::unique_lock lock(mu,std::try_to_lock);
 if(!lock||!enabled||!watching)return result;
 Scope scope;
 // Observe genuine stock reads only. Never perform transfers or crafting from
 // a getter: the game's caller may still hold references to its current stack.
 if(furnaceCollection(collection)&&index==0){
  if(controller!=a)observed.clear();
  controller=a;furnaceController=a;furnaceObserved=ms();
  owner=std::this_thread::get_id();++furnacePolls;
 }
 if(controller!=a)return result;
 bot::v13::Slot value;
 if(bot::v13::readStack(result,value)&&observed.size()<256)
  observed.push_back({collection,value.item,index,value.count,ms()});
 return result;
}
void removeHooks(){
 const std::array<void*,4> det{reinterpret_cast<void*>(opened),reinterpret_cast<void*>(closed),reinterpret_cast<void*>(stack),reinterpret_cast<void*>(selected)};
 for(std::size_t i=0;i<hooked.size();++i)if(hooked[i]){
  pl::memory::unhook(reinterpret_cast<void*>(hooked[i]),det[i]);hooked[i]=0;
 }
 openOrig=closeOrig=nullptr;stackOrig=visualStack=nullptr;autoPlace=nullptr;craftOne=nullptr;recipeSlot=nullptr;selectedOrig=nullptr;
}
}
bool enable(){
 std::lock_guard lock(mu);
 if(enabled)return true;
 if(hooked[0]&&hooked[1]&&hooked[2]&&hooked[3]&&autoPlace&&craftOne&&visualStack&&recipeSlot){enabled=true;return true;}
 const std::array<std::uintptr_t,8> addresses{
  memory::resolve(memory::SignatureId::V23ContainerOpen),memory::resolve(memory::SignatureId::V23ContainerDtor),
  memory::resolve(memory::SignatureId::V23GetStack),memory::resolve(memory::SignatureId::V29SelectedInfo),
  memory::resolve(memory::SignatureId::V23AutoPlace),memory::resolve(memory::SignatureId::V34AutoCraft),
  memory::resolve(memory::SignatureId::V33VisualStack),
  memory::resolve(memory::SignatureId::V35RecipeSlot)};
 for(auto address:addresses)if(!v8GameSegment(address,4,PF_R|PF_X)){last="native signature unavailable";return false;}
 for(std::size_t i=0;i<addresses.size();++i)for(std::size_t j=i+1;j<addresses.size();++j)
  if(addresses[i]==addresses[j]){last="native signatures overlap";return false;}
 const std::array<void*,4> det{reinterpret_cast<void*>(opened),reinterpret_cast<void*>(closed),reinterpret_cast<void*>(stack),reinterpret_cast<void*>(selected)};
 const std::array<void**,4> originals{reinterpret_cast<void**>(&openOrig),reinterpret_cast<void**>(&closeOrig),reinterpret_cast<void**>(&stackOrig),reinterpret_cast<void**>(&selectedOrig)};
 const std::array<std::uintptr_t,4> hookAddresses{addresses[0],addresses[1],addresses[2],addresses[3]};
 for(std::size_t i=0;i<det.size();++i){
  int result=pl::memory::hook(reinterpret_cast<void*>(hookAddresses[i]),det[i],originals[i]);
  if(result==0)hooked[i]=hookAddresses[i];
  if(result!=0||!*originals[i]){
   removeHooks();last="native hook installation failed";return false;
  }
 }
 autoPlace=reinterpret_cast<AutoFn>(addresses[4]);craftOne=reinterpret_cast<CraftFn>(addresses[5]);
 // Read-only direct call, as in V35/V37. Do not install a hook on this getter.
 visualStack=reinterpret_cast<StackFn>(addresses[6]);
 recipeSlot=reinterpret_cast<RecipeSlotFn>(addresses[7]);
 enabled=true;last="native selection bridge ready";return true;
}
void disable(){std::lock_guard lock(mu);enabled=watching=false;clear();}
void uninstall(){std::lock_guard lock(mu);enabled=watching=false;clear();removeHooks();}
void watch(bool on){std::lock_guard lock(mu);watching=on;request={};observed.clear();}
std::string status(){
 std::lock_guard lock(mu);
 return std::string("V40 native=")+(enabled?"on":"off")+" controller="+(controller?"seen":"none")+
  " furnace="+std::to_string(furnacePolls)+" opens="+std::to_string(opens)+" polls="+std::to_string(polls)+" reads="+std::to_string(reads)+" actions="+std::to_string(actions);
}
std::string outputStatus(){std::lock_guard lock(mu);return "V40 "+last+"; "+lastScan+"; "+lastAction+(request.active&&!request.complete?"; request pending":"");}
bool furnaceReady(){
 std::lock_guard lock(mu);const auto now=ms();
 return enabled&&watching&&furnaceController&&controller==furnaceController&&now>=furnaceObserved&&now-furnaceObserved<1500;
}
Move inspect(std::string_view collection,std::string_view item,int& count){
 count=0;std::unique_lock lock(mu,std::try_to_lock);
 if(!lock||!enabled||!watching||!allowed(collection)||collection=="recipe_book")return Move::Unavailable;
 if(request.active){
  if(!request.query||request.collection!=collection||request.item!=item||!request.complete)return Move::Unavailable;
  auto result=request.result;count=request.foundCount;request={};return result;
 }
 request={std::string(collection),std::string(item),1,ms(),true,false,Move::Unavailable};request.query=true;
 last="query "+request.collection+": "+request.item;return Move::Unavailable;
}
Move quickMove(std::string_view collection,std::string_view item,int amount){
 std::unique_lock lock(mu,std::try_to_lock);
 if(!lock||!enabled||!watching||!allowed(collection))return Move::Unavailable;
 if(request.active){
  if(request.query||request.collection!=collection||request.item!=item)return Move::Unavailable;
  if(!request.complete)return Move::Unavailable;
  auto result=request.result;request={};return result;
 }
 request={std::string(collection),std::string(item),std::clamp(amount,1,64),ms(),true,false,Move::Unavailable};
 last="queued "+request.collection+": "+request.item;
 return Move::Unavailable;
}
}

bool installHooks() {
    std::lock_guard lock(gInstallMutex);
    if (gInstalled) return true;

    bool tickHooked = false;
    bool clientHooked = false;
    for (std::size_t i = 0; i < kHookCount; ++i) {
        // LeviClef V2: isolate build/use/interact hooks.
        if (i >= 6) continue;
        const auto address = memory::resolve(kHookTargets[i]);
        if (!address) continue;
        void *detour = detourFor(i);
        void **original = originalFor(i);
        if (!detour || !original) continue;
        if (pl::memory::hook(reinterpret_cast<void *>(address), detour, original) != 0) continue;
        kHookHandles[i] = detour;
        if (i == 1) tickHooked = true;
        if (i == 2) clientHooked = true;
    }

    // The tick hook is mandatory; interaction hooks are best-effort (they only
    // supply the GameMode instance for block breaking/placing).
    gInstalled = tickHooked;
    return gInstalled;
}

TurnObservation lastTurnObservation() {
    std::lock_guard lock(gTurnMutex);
    return gTurnObservation;
}

void uninstallHooks() {
    std::lock_guard lock(gInstallMutex);
    v23::uninstall();
    if (!gInstalled) return;
    for (std::size_t i = 0; i < kHookCount; ++i) {
        if (!kHookHandles[i]) continue;
        const auto address = memory::resolve(kHookTargets[i]);
        if (address) {
            pl::memory::unhook(reinterpret_cast<void *>(address), kHookHandles[i]);
        }
        kHookHandles[i] = nullptr;
    }
    gInstalled = false;
}

}
