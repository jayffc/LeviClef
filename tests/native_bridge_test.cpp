#include "core/NativeSlots23.hpp"
#include "core/NativeUiAbi.hpp"
#include "core/NativeUiClock.hpp"
#include "core/GameMemory.hpp"
#include "core/Diagnostics.hpp"
#include "bot/InventoryProbe.hpp"
#include "levibatone/sdk/Signatures.hpp"
#include <pl/memory/Hook.hpp>
#include <array>
#include <atomic>
#include <iostream>
#include <map>
#include <stdexcept>
#include <thread>

using namespace levibatone;
using namespace core::v23;
using namespace core::v23::abi;
using memory::SignatureId;
#define CHECK(c) do { if(!(c)) throw std::runtime_error(std::string(#c)+" at line "+std::to_string(__LINE__)); } while(false)
namespace {
struct Stack { std::string item; int count=0; };
struct View {
 std::map<std::pair<std::string,int>,Stack> slots;
 int crafts=0,transfers=0,reads=0,frames=0,lastCraftIndex=-1;
 bool stale=false,reenter=false,unknownFurnace=false;
};
std::array<std::uintptr_t,memory::SignatureCount> symbols{};
std::map<std::uintptr_t,void*> detours;
std::thread::id uiThread;
std::uint64_t clockMs=10000;
Stack empty;
int hookCalls=0,failAt=-1;
std::uintptr_t address(auto fn){return reinterpret_cast<std::uintptr_t>(fn);}
auto& detour(SignatureId id){return detours.at(symbols[static_cast<std::size_t>(id)]);}
SelectedInfo select(View& v){return reinterpret_cast<SelectedFn>(detour(SignatureId::V29SelectedInfo))(&v);}
void* openOriginal(void* a,void*,void*,void*,void*,void*,void*,void*){return a;}
void* closeOriginal(void* a,void*,void*,void*,void*,void*,void*,void*){return a;}
void open(View& v){reinterpret_cast<ScreenFn>(detour(SignatureId::V23ContainerOpen))(&v,nullptr,nullptr,nullptr,nullptr,nullptr,nullptr,nullptr);}
void close(View& v){reinterpret_cast<ScreenFn>(detour(SignatureId::V23ContainerDtor))(&v,nullptr,nullptr,nullptr,nullptr,nullptr,nullptr,nullptr);}
SelectedInfo infoOriginal(const void*){return {nullptr,-1};}
std::uint32_t furnaceOriginal(void* self){++static_cast<View*>(self)->frames;return 0x21;}
std::uint32_t frame(View& v){return reinterpret_cast<FurnaceTickFn>(detour(SignatureId::FurnaceScreenTick))(&v);}
void* stockOriginal(void* self,const std::string& c,int i){
 CHECK(std::this_thread::get_id()==uiThread);auto& v=*static_cast<View*>(self);++v.reads;
 if(c=="recipe_book"||c.starts_with("furnace_"))return &empty;
 auto it=v.slots.find({c,i});return it==v.slots.end()?&empty:&it->second;
}
void* visualOriginal(void* self,const std::string& c,int i){
 CHECK(std::this_thread::get_id()==uiThread);auto& v=*static_cast<View*>(self);++v.reads;
 auto it=v.slots.find({c,i});
 if(v.stale&&v.reads==2)return &empty;
 if(v.unknownFurnace&&c.starts_with("furnace_"))return nullptr;
 return it==v.slots.end()?&empty:&it->second;
}
NativeSlotData resolveOriginal(const void*,const NativeSlotData& input){
 CHECK(std::this_thread::get_id()==uiThread);
 CHECK(input.collection=="recipe_book");
 return {"crafting_construction",input.index+100};
}
std::uint32_t craftOriginal(void* self,const std::string& c,int index,int type){
 CHECK(std::this_thread::get_id()==uiThread);CHECK(c=="crafting_construction");CHECK(index>=100);CHECK(type==1);
 auto& v=*static_cast<View*>(self);++v.crafts;v.lastCraftIndex=index;if(v.reenter)select(v);return 1;
}
void transferOriginal(void* self,int amount,const std::string& c,int index){
 CHECK(std::this_thread::get_id()==uiThread);CHECK(amount>0&&amount<=64);
 auto& v=*static_cast<View*>(self);CHECK(v.slots.at({c,index}).count>0);++v.transfers;
 v.slots[{c,index}]={};
}
void setup(bool furnace=false){
 uninstall();CHECK(detours.empty());clockMs=10000;hookCalls=0;failAt=-1;uiThread=std::this_thread::get_id();
 symbols[static_cast<int>(SignatureId::V23ContainerOpen)]=address(openOriginal);
 symbols[static_cast<int>(SignatureId::V23ContainerDtor)]=address(closeOriginal);
 symbols[static_cast<int>(SignatureId::V23GetStack)]=address(stockOriginal);
 symbols[static_cast<int>(SignatureId::V29SelectedInfo)]=address(infoOriginal);
 symbols[static_cast<int>(SignatureId::V23AutoPlace)]=address(transferOriginal);
 symbols[static_cast<int>(SignatureId::V34AutoCraft)]=address(craftOriginal);
 symbols[static_cast<int>(SignatureId::V33VisualStack)]=address(visualOriginal);
 symbols[static_cast<int>(SignatureId::V35RecipeSlot)]=address(resolveOriginal);
 symbols[static_cast<int>(SignatureId::FurnaceScreenTick)]=furnace?address(furnaceOriginal):0;
 CHECK(enable());CHECK(detours.size()==(furnace?5u:4u));
 CHECK(!detours.contains(address(visualOriginal)));watch(true);
}
void pump(View& v){for(int i=0;i<20;++i)select(v);}
void testCraftAndThread(){
 setup();View v;v.slots[{"recipe_book",2}]={"spruce_planks",4};v.slots[{"crafting_construction",102}]={"spruce_planks",4};v.reenter=true;
 std::thread worker([&]{CHECK(quickMove("recipe_book","wood_planks",1)==Move::Unavailable);});worker.join();
 CHECK(v.crafts==0);select(v);CHECK(v.crafts==1);
 CHECK(quickMove("recipe_book","wood_planks",1)==Move::Sent);pump(v);CHECK(v.crafts==1);
}
void testOwnedWoodVariant(){
 setup();View v;
 v.slots[{"recipe_book",0}]={"oak_planks",4};v.slots[{"crafting_construction",100}]={"oak_planks",4};
 v.slots[{"recipe_book",3}]={"birch_planks",4};v.slots[{"crafting_construction",103}]={"birch_planks",4};
 const bot::v12::Stock owned{{"oak_planks",3},{"birch_log",13}};
 const auto exact=bot::v12::craftRecipeItem("wood_planks",owned);
 CHECK(exact=="birch_planks");
 CHECK(quickMove("recipe_book",exact,1)==Move::Unavailable);select(v);
 CHECK(quickMove("recipe_book",exact,1)==Move::Sent);
 CHECK(v.crafts==1&&v.lastCraftIndex==103);
 pump(v);CHECK(v.crafts==1);
}
void testQueriesAndPassiveGetters(){
 setup();View v;v.slots[{"inventory_items",3}]={"raw_iron",4};v.slots[{"furnace_fuel_items",0}]={"coal",1};
 open(v);CHECK(quickMove("inventory_items","raw_iron",4)==Move::Unavailable);
 auto getter=reinterpret_cast<StackFn>(detour(SignatureId::V23GetStack));
 for(int i=0;i<20;++i)getter(&v,"furnace_fuel_items",0);
 CHECK(v.transfers==0);CHECK(furnaceReady());select(v);CHECK(v.transfers==1);
 CHECK(quickMove("inventory_items","raw_iron",4)==Move::Sent);
 int count=0;CHECK(inspect("furnace_fuel_items","*",count)==Move::Unavailable);select(v);
 CHECK(inspect("furnace_fuel_items","*",count)==Move::Sent&&count==1&&v.transfers==1);
 CHECK(quickMove("furnace_fuel_items","*",64)==Move::Unavailable);select(v);
 CHECK(quickMove("furnace_fuel_items","*",64)==Move::Sent&&v.transfers==2);
 CHECK(inspect("furnace_fuel_items","*",count)==Move::Unavailable);select(v);
 CHECK(inspect("furnace_fuel_items","*",count)==Move::NoMatch);
 v.unknownFurnace=true;
 CHECK(inspect("furnace_fuel_items","*",count)==Move::Unavailable);select(v);
 CHECK(inspect("furnace_fuel_items","*",count)==Move::Rejected);CHECK(v.transfers==2);
 v.unknownFurnace=false;
 CHECK(quickMove("inventory_items","*",64)==Move::Unavailable);pump(v);
 CHECK(quickMove("inventory_items","*",64)==Move::NoMatch&&v.transfers==2);
}
void testStaleRecipe(){
 setup();View v;v.slots[{"recipe_book",0}]={"oak_planks",4};v.stale=true;
 CHECK(quickMove("recipe_book","wood_planks",1)==Move::Unavailable);select(v);
 CHECK(quickMove("recipe_book","wood_planks",1)==Move::Rejected&&v.crafts==0);
}
void testArmorCollection(){
 setup();View v;v.slots[{"armor_items",3}]={"iron_boots",1};
 int count=0;CHECK(inspect("armor_items","iron_boots",count)==Move::Unavailable);select(v);
 CHECK(inspect("armor_items","iron_boots",count)==Move::Sent&&count==1);
 CHECK(inspect("armor_items","worn",count)==Move::Unavailable);select(v);
 CHECK(inspect("armor_items","worn",count)==Move::NoMatch&&worn()==std::vector<std::string>{"iron_boots"});
 CHECK(quickMove("armor_items","iron_boots",1)==Move::Unavailable);select(v);
 CHECK(quickMove("armor_items","iron_boots",1)==Move::Sent&&v.transfers==1);
}
void testNoCallbackDeadline(){
 setup();CHECK(quickMove("inventory_items","raw_iron",1)==Move::Unavailable);
 clockMs+=4001;CHECK(quickMove("inventory_items","raw_iron",1)==Move::Rejected);
}
void testCloseCancelsPending(){
 setup();View v;open(v);CHECK(quickMove("inventory_items","raw_iron",1)==Move::Unavailable);close(v);
 CHECK(quickMove("inventory_items","raw_iron",1)==Move::Rejected);
}
void testDifferentViewNeverReceivesOldTransfer(){
 setup();View a,b;open(a);b.slots[{"inventory_items",0}]={"raw_iron",4};
 CHECK(quickMove("inventory_items","raw_iron",1)==Move::Unavailable);select(b);
 CHECK(b.transfers==0);CHECK(quickMove("inventory_items","raw_iron",1)==Move::Rejected);
}
void testOpeningRecipeReadiness(){
 setup();View v;
 CHECK(quickMove("recipe_book","wood_planks",1)==Move::Unavailable);
 pump(v);
 CHECK(quickMove("recipe_book","wood_planks",1)==Move::NoMatch);
 CHECK(v.crafts==0);
 v.slots[{"recipe_book",19}]={"oak_planks",4};
 v.slots[{"crafting_construction",119}]={"oak_planks",4};
 CHECK(quickMove("recipe_book","wood_planks",1)==Move::Unavailable);
 select(v);select(v);
 CHECK(v.crafts==0);
 pump(v);
 CHECK(quickMove("recipe_book","wood_planks",1)==Move::Sent);
 CHECK(v.crafts==1 && v.lastCraftIndex==119);
}
void testFurnaceCallbackWithoutSelectedInfo(){
 setup(true);View v;v.slots[{"inventory_items",0}]={"raw_iron",4};v.slots[{"furnace_output_items",0}]={"iron_ingot",4};
 CHECK(!furnaceReady());CHECK(quickMove("inventory_items","raw_iron",4)==Move::Unavailable);
 CHECK(frame(v)==0x21&&v.frames==1&&v.transfers==1&&furnaceReady());
 CHECK(quickMove("inventory_items","raw_iron",4)==Move::Sent);
 int count=0;CHECK(inspect("furnace_output_items","iron_ingot",count)==Move::Unavailable);
 CHECK(frame(v)==0x21);CHECK(inspect("furnace_output_items","iron_ingot",count)==Move::Sent&&count==4);
 CHECK(quickMove("recipe_book","wood_planks",1)==Move::Unavailable);frame(v);
 CHECK(quickMove("recipe_book","wood_planks",1)==Move::Rejected&&v.crafts==0);
 watch(false);CHECK(frame(v)==0x21&&v.frames==4&&v.transfers==1);
}
void testOptionalFurnaceHookFailureKeepsCrafting(){
 setup();uninstall();symbols[static_cast<int>(SignatureId::FurnaceScreenTick)]=address(furnaceOriginal);
 hookCalls=0;failAt=4;CHECK(enable());CHECK(detours.size()==4);CHECK(!detours.contains(address(furnaceOriginal)));
 uninstall();failAt=-1;
}
void testDisableAndHooks(){
 setup();View v;CHECK(quickMove("recipe_book","wood_planks",1)==Move::Unavailable);watch(false);select(v);CHECK(v.crafts==0);
 uninstall();CHECK(detours.empty());
 for(int index=0;index<4;++index){hookCalls=0;failAt=index;CHECK(!enable());CHECK(detours.empty());}
 failAt=-1;CHECK(enable());uninstall();CHECK(detours.empty());
}
}
namespace pl::memory {
int hook(FuncPtr target,FuncPtr callback,FuncPtr* original,HookPriority priority){
 CHECK(priority==HookPriority::Normal);if(hookCalls++==failAt)return 1;
 detours[address(target)]=callback;*original=target;return 0;
}
bool unhook(FuncPtr target,FuncPtr callback){CHECK(detours.at(address(target))==callback);detours.erase(address(target));return true;}
}
namespace levibatone::memory {std::uintptr_t resolve(SignatureId id){return symbols[static_cast<std::size_t>(id)];}}
namespace levibatone::core {
bool v8GameSegment(std::uintptr_t p,std::size_t,unsigned){return p!=0;}
}
namespace levibatone::core::v23::detail {std::uint64_t nowMs(){return clockMs;}}
namespace levibatone::bot::v13 {
bool readStack(const void* p,Slot& out){if(!p)return false;auto& s=*static_cast<const Stack*>(p);if(s.count<=0)return false;out={s.item,s.count};return true;}
StackState readStackState(const void* p,Slot& out){
 if(!p)return StackState::Unknown;
 return readStack(p,out)?StackState::Present:StackState::Empty;
}
bool readRecipeStack(const void* p,Slot& out,std::string& reason){reason="test engine preview";return readStack(p,out);}
}
int main(int argc,char** argv){
 if(argc>1&&!core::setDiagnosticFile(argv[1]))return 2;
 int failures=0;
 const std::pair<const char*,void(*)()> tests[]={
  {"craft/thread/reentrancy",testCraftAndThread},{"queries/passive getters",testQueriesAndPassiveGetters},
  {"owned wood variant skips unrelated preview",testOwnedWoodVariant},{"stale recipe",testStaleRecipe},{"hook lifecycle",testDisableAndHooks},
  {"armor slots and transfer",testArmorCollection},{"deadline without UI callbacks",testNoCallbackDeadline},{"close cancels pending",testCloseCancelsPending},
  {"screen change cancels transfer",testDifferentViewNeverReceivesOldTransfer},{"recipe opening readiness",testOpeningRecipeReadiness},
  {"furnace frame without selection callback",testFurnaceCallbackWithoutSelectedInfo},
  {"optional furnace failure keeps crafting",testOptionalFurnaceHookFailureKeepsCrafting}};
 for(auto [name,test]:tests){try{test();std::cout<<"PASS "<<name<<'\n';}catch(const std::exception& e){++failures;std::cerr<<"FAIL "<<name<<": "<<e.what()<<'\n';}}
 uninstall();return failures?1:0;
}
