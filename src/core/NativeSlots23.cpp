// Native UI bridge. This translation unit is also compiled by the host tests.
// Only the preloader, game entry points and clock are replaced by test adapters.
#include "NativeSlots23.hpp"
#include "GameMemory.hpp"
#include "NativeUiClock.hpp"
#include "NativeUiAbi.hpp"
#include "Diagnostics.hpp"
#include "../bot/InventoryProbe.hpp"
#include "levibatone/sdk/Signatures.hpp"
#include <pl/memory/Hook.hpp>
#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <link.h>
#include <mutex>
#include <thread>

namespace levibatone::core {
namespace v23 {
namespace {
using namespace abi;
RecipeSlotFn recipeSlot=nullptr;
ScreenFn openOrig=nullptr,closeOrig=nullptr;
StackFn stackOrig=nullptr,visualStack=nullptr;
AutoFn autoPlace=nullptr;
CraftFn craftOne=nullptr;
SelectedFn selectedOrig=nullptr;
FurnaceTickFn furnaceTickOrig=nullptr;
std::recursive_mutex mu;
std::array<std::uintptr_t,5> hooked{};
bool enabled=false,watching=false;
void* controller=nullptr;
std::thread::id owner;
std::vector<Slot> observed;
std::vector<std::string> armorSeen;
thread_local bool inside=false;
std::uint64_t opens=0,polls=0,reads=0,actions=0,furnacePolls=0,furnaceObserved=0;
void* furnaceController=nullptr;
std::uint64_t screenGeneration=0,nextRequest=0;
std::string last="idle",lastScan="no scan yet",lastAction="no action yet";
struct Request {
 std::string collection,item;
 int amount=0;
 std::uint64_t created=0;
 bool active=false,complete=false;
 Move result=Move::Unavailable;
 int cursor=0,validReads=0;
 std::string samples,readReason;
 bool query=false;int foundCount=0;
 std::uint64_t id=0;
 void* screen=nullptr;std::uint64_t generation=0;bool bound=false;
};
Request request;
void trace(std::string_view category,const std::string& message){diagnosticEvent(category,message,request.id,screenGeneration);}
std::uint64_t ms(){return detail::nowMs();}
void clear(){furnaceController=nullptr;furnaceObserved=0;controller=nullptr;owner={};observed.clear();request={};++screenGeneration;}
void cancelPending(const char* why){
 if(request.active&&!request.complete){request.result=Move::Rejected;request.complete=true;last=why;trace("ui.cancel",why);}
}
void bindRequest(){
 if(request.active&&!request.complete&&!request.bound&&controller){
  request.screen=controller;request.generation=screenGeneration;request.bound=true;
 }
}
void attach(void* self,bool newLifetime=false){
 if(controller!=self||newLifetime){
  if(request.active&&request.bound)cancelPending("screen changed; pending action cancelled");
  ++screenGeneration;controller=self;furnaceController=nullptr;furnaceObserved=0;observed.clear();
 }
 bindRequest();
}
void expireRequest(){
 const auto now=ms();
 if(request.active&&!request.complete&&now>=request.created&&now-request.created>=4000){
  request.result=Move::Rejected;request.complete=true;last="request timeout: no completed native UI callback";trace("ui.timeout",last);
 }
}
void queue(std::string_view collection,std::string_view item,int amount,bool query){
 request={};request.collection=collection;request.item=item;request.amount=std::clamp(amount,1,64);
 if(query&&collection=="armor_items")armorSeen.clear();
 request.created=ms();request.active=true;request.query=query;request.id=++nextRequest;bindRequest();
 trace("ui.queue",std::string(query?"inspect ":"action ")+request.collection+" item="+request.item);
}
struct Scope {
 Scope(){inside=true;}
 ~Scope(){inside=false;}
};
bool readSlot(const std::string& collection,int index,bot::v13::Slot& value,bool confirmEmpty=false){
 if(request.cursor<=1)trace("ui.read","collection="+collection+" index="+std::to_string(index));
 ++reads;
 // ItemStack getter supplies owned stock. The visual getter dispatches to
 // CraftingScreenController's recipe implementation for recipe_book entries.
 auto getter=(controller==furnaceController||collection=="recipe_book"||collection=="crafting_output_items")?visualStack:stackOrig;
 auto* stack=getter(controller,collection,index);
 bool ok;
 if(collection=="recipe_book")ok=bot::v13::readRecipeStack(stack,value,request.readReason);
 else if(confirmEmpty){
  const auto state=bot::v13::readStackState(stack,value);
  if(state==bot::v13::StackState::Unknown){
   request.result=Move::Rejected;request.complete=true;last="furnace slot could not be read safely";return false;
  }
  ok=state==bot::v13::StackState::Present;
  request.readReason=ok?"stock stack":"confirmed empty furnace slot";
 }else {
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
 expireRequest();if(request.complete)return;
 if(request.bound&&(request.screen!=controller||request.generation!=screenGeneration)){
  cancelPending("screen generation changed");return;
 }
 const bool recipe=request.collection=="recipe_book";
 // Recipe entries use the native recipe_book collection from inventory_screen.json.
 // Stop at the end of the collection; item identity is rechecked before selection.
 int limit=recipe?128:request.collection=="armor_items"?4:(request.collection=="inventory_items"?27:request.collection=="hotbar_items"?9:1);
 int examined=0;
 for(int index=request.cursor;index<limit&&examined<8;++index,++examined){
  request.cursor=index+1;
  bot::v13::Slot value;
  const bool confirmEmpty=request.query&&request.item=="*"&&request.collection.starts_with("furnace_");
  if(!readSlot(request.collection,index,value,confirmEmpty)||value.count<=0){
   if(request.complete)return;
   // Empty entries can precede populated recipe groups. Resume at the
   // next index on the next callback when this frame's budget is used.
   continue;
  }
  if(observed.size()<256)observed.push_back({request.collection,value.item,index,value.count,ms()});
  if(request.query&&request.collection=="armor_items")armorSeen.push_back(value.item);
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
   trace("ui.normalize",request.collection+" index="+std::to_string(index));
   auto resolved=recipeSlot(controller,NativeSlotData{request.collection,index});
   if(resolved.collection.empty()||resolved.collection.size()>80||resolved.index<0||resolved.index>=4096){
    request.result=Move::Rejected;request.complete=true;lastAction="recipe slot mapping rejected";return;
   }
   bot::v13::Slot mapped;std::string reason;
   if(!bot::v13::readRecipeStack(visualStack(controller,resolved.collection,resolved.index),mapped,reason)||!matches(request.item,mapped.item)){
    request.result=Move::Rejected;request.complete=true;lastAction="mapped recipe identity changed";return;
   }
   trace("ui.craft",resolved.collection+" index="+std::to_string(resolved.index));
   auto result=craftOne(controller,resolved.collection,resolved.index,1);
   lastAction="craft "+resolved.collection+"["+std::to_string(resolved.index)+"] item="+mapped.item+" result="+std::to_string(result);
  }else{
   trace("ui.transfer",request.collection+" index="+std::to_string(index));
   autoPlace(controller,std::clamp(request.amount,1,64),request.collection,index);
   lastAction="transfer "+request.collection+" item="+fresh.item;
  }
  ++actions;
  request.result=Move::Sent;request.complete=true;
  last=std::string(recipe?"craft-one sent: ":"transfer sent: ")+request.item;trace("ui.sent",lastAction);
  return;
 }
 if(request.cursor<limit)return;
 request.result=Move::NoMatch;request.complete=true;
 last="item absent in "+request.collection+": "+request.item;trace("ui.no_match",last);
}
SelectedInfo selected(const void* self){
 const auto result=selectedOrig(self);
 if(inside)return result;
 std::unique_lock lock(mu,std::try_to_lock);
 if(!lock||!enabled||!watching)return result;
 Scope scope;
 attach(const_cast<void*>(self));
 owner=std::this_thread::get_id();++polls;
 if(request.active&&!request.complete&&request.collection=="recipe_book"&&self==furnaceController){
  request.result=Move::Rejected;request.complete=true;last="recipe request rejected on furnace screen";
 }else try{service();}catch(...){request.result=Move::Rejected;request.complete=true;last="native request exception";}
 // A selection may replace the selected-slot object. Return a fresh engine result.
 return selectedOrig(self);
}
void* opened(void* a,void* b,void* c,void* d,void* e,void* f,void* g,void* h){
 {std::lock_guard lock(mu);if(enabled){attach(a,true);owner=std::this_thread::get_id();++opens;}}
 return openOrig(a,b,c,d,e,f,g,h);
}
void* closed(void* a,void* b,void* c,void* d,void* e,void* f,void* g,void* h){
 {std::lock_guard lock(mu);if(controller==a){cancelPending("screen closed; pending action cancelled");controller=nullptr;furnaceController=nullptr;furnaceObserved=0;owner={};observed.clear();++screenGeneration;}}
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
  attach(a);furnaceController=a;furnaceObserved=ms();
  owner=std::this_thread::get_id();++furnacePolls;
 }
 if(controller!=a)return result;
 bot::v13::Slot value;
 if(bot::v13::readStack(result,value)&&observed.size()<256)
  observed.push_back({collection,value.item,index,value.count,ms()});
 return result;
}
// Verified FurnaceScreenController::tick (DirtyFlag return, self only).
// Run queued work after the real update, never from a stack/visual getter.
std::uint32_t furnaceTick(void* self){
 const auto result=furnaceTickOrig(self);
 if(inside)return result;
 std::unique_lock lock(mu,std::try_to_lock);
 if(!lock||!enabled||!watching)return result;
 Scope scope;attach(self);furnaceController=self;furnaceObserved=ms();
 owner=std::this_thread::get_id();++furnacePolls;
 if(request.active&&!request.complete&&request.collection=="recipe_book")cancelPending("craft request rejected on furnace screen");
 else try{service();}catch(...){cancelPending("native furnace callback exception");}
 return result;
}
void removeHooks(){
 const std::array<void*,5> det{reinterpret_cast<void*>(opened),reinterpret_cast<void*>(closed),reinterpret_cast<void*>(stack),reinterpret_cast<void*>(selected),reinterpret_cast<void*>(furnaceTick)};
 for(std::size_t i=0;i<hooked.size();++i)if(hooked[i]){
  pl::memory::unhook(reinterpret_cast<void*>(hooked[i]),det[i]);hooked[i]=0;
 }
 openOrig=closeOrig=nullptr;stackOrig=visualStack=nullptr;autoPlace=nullptr;craftOne=nullptr;recipeSlot=nullptr;selectedOrig=nullptr;furnaceTickOrig=nullptr;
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
 const auto furnaceAddress=memory::resolve(memory::SignatureId::FurnaceScreenTick);
 if(v8GameSegment(furnaceAddress,4,PF_R|PF_X)&&std::find(addresses.begin(),addresses.end(),furnaceAddress)==addresses.end()){
  auto result=pl::memory::hook(reinterpret_cast<void*>(furnaceAddress),reinterpret_cast<void*>(furnaceTick),reinterpret_cast<void**>(&furnaceTickOrig));
  if(result==0&&furnaceTickOrig)hooked[4]=furnaceAddress;
  else{if(result==0)pl::memory::unhook(reinterpret_cast<void*>(furnaceAddress),reinterpret_cast<void*>(furnaceTick));furnaceTickOrig=nullptr;}
 }
 enabled=true;last=furnaceTickOrig?"native crafting + furnace callbacks ready":"native crafting ready; furnace callback unavailable";return true;
}
void disable(){std::lock_guard lock(mu);enabled=watching=false;clear();}
void uninstall(){std::lock_guard lock(mu);enabled=watching=false;clear();removeHooks();}
void watch(bool on){std::lock_guard lock(mu);cancelPending(on?"watch restarted":"watch disabled");watching=on;request={};observed.clear();}
std::string status(){
 std::lock_guard lock(mu);
 return std::string("native=")+(enabled?"on":"off")+" controller="+(controller?"seen":"none")+
  " furnace_hook="+std::to_string(furnaceTickOrig!=nullptr)+" furnace="+std::to_string(furnacePolls)+" opens="+std::to_string(opens)+" polls="+std::to_string(polls)+" reads="+std::to_string(reads)+" actions="+std::to_string(actions);
}
std::string outputStatus(){std::lock_guard lock(mu);return "UI "+last+"; "+lastScan+"; "+lastAction+(request.active&&!request.complete?"; request pending":"");}
std::vector<std::string> worn(){std::lock_guard lock(mu);return armorSeen;}
bool furnaceReady(){
 std::lock_guard lock(mu);const auto now=ms();
 return enabled&&watching&&furnaceController&&controller==furnaceController&&now>=furnaceObserved&&now-furnaceObserved<1500;
}
Move inspect(std::string_view collection,std::string_view item,int& count){
 count=0;std::unique_lock lock(mu,std::try_to_lock);
 if(!lock||!enabled||!watching||!allowed(collection)||collection=="recipe_book")return Move::Unavailable;
 expireRequest();
 if(request.active){
  if(!request.query||request.collection!=collection||request.item!=item||!request.complete)return Move::Unavailable;
  auto result=request.result;count=request.foundCount;request={};return result;
 }
 queue(collection,item,1,true);
 last="query "+request.collection+": "+request.item;return Move::Unavailable;
}
Move quickMove(std::string_view collection,std::string_view item,int amount){
 std::unique_lock lock(mu,std::try_to_lock);
 if(!lock||!enabled||!watching||!allowed(collection))return Move::Unavailable;
 expireRequest();
 if(request.active){
  if(request.query||request.collection!=collection||request.item!=item)return Move::Unavailable;
  if(!request.complete)return Move::Unavailable;
  auto result=request.result;request={};return result;
 }
 queue(collection,item,amount,false);
 last="queued "+request.collection+": "+request.item;
 return Move::Unavailable;
}
}

} // namespace levibatone::core
