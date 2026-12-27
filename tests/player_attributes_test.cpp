// Reads the health out of the player's list of attributes, laid out as in the game,
// and gives up quietly on anything else.
#include "core/Peek.hpp"
#include "core/PlayerAttributes.hpp"
#include "native_attributes.hpp"
#include <iostream>
#include <stdexcept>
#include <sys/mman.h>
using namespace levibatone::core;
namespace {
void check(bool ok,int line){if(!ok)throw std::runtime_error("player attributes line "+std::to_string(line));}
#define CHECK(x) check((x),__LINE__)
template<class T>std::uintptr_t at(const T& t){return reinterpret_cast<std::uintptr_t>(&t);}
}
int main(){try{
 constexpr Peek peek;
 {
  auto map=native::actor(20,17);PlayerAttributes a;CHECK(a.state()=="not looked at"&&!a.read(peek,PlayerAttributes::kHealth));
  CHECK(a.attach(peek,at(map),0));CHECK(a.count()==10);
  auto health=a.read(peek,PlayerAttributes::kHealth),hunger=a.read(peek,PlayerAttributes::kHunger);
  CHECK(health&&health->value==20&&health->max==20&&hunger&&hunger->value==17);
  // Struck, healing, dead, and with room for more.
  for(const float v:{13.5f,14.5f,1.f,0.f}){native::current(map,"minecraft:health")=v;CHECK(a.attach(peek,at(map),0)&&a.read(peek,PlayerAttributes::kHealth)->value==v);}
  for(auto& i:map.instances)if(i.attribute==&native::attribute("minecraft:health")){i.current[1]=28;i.current[2]=27;}
  health=a.read(peek,PlayerAttributes::kHealth);CHECK(health->value==27&&health->max==28&&health->defaultMax==20);
  // One more attribute: everything moves elsewhere.
  native::add(map,"minecraft:horse.jump_strength",2,.7f,.7f);native::add(map,"minecraft:attack_damage",100,1,1);
  CHECK(a.attach(peek,at(map),0)&&a.count()==12&&a.read(peek,PlayerAttributes::kHealth)->value==27&&a.read(peek,PlayerAttributes::kHunger)->value==17);
  const auto known=at(map.instances[2]);CHECK(a.holds(known)&&!a.holds(known+8)&&!a.holds(at(map)));
  CHECK(!a.read(peek,"minecraft:nothing"));
 }
 { // Among other actors on one page: mobs have no hunger, another player has its own.
  std::vector<native::BaseAttributeMap> page;for(int i=0;i<40;++i)page.push_back(native::actor(float(i%20+1),i==7?3:i==23?16:-1));
  PlayerAttributes a;CHECK(a.attach(peek,at(page[0]),23)&&a.read(peek,PlayerAttributes::kHealth)->value==4&&a.read(peek,PlayerAttributes::kHunger)->value==16);
  CHECK(!a.attach(peek,at(page[0]),12)&&!a.read(peek,PlayerAttributes::kHealth));CHECK(a.state().find("no hunger")!=std::string::npos);
  CHECK(a.attach(peek,at(page[0]),7,at(page[7].instances[0]))&&a.read(peek,PlayerAttributes::kHunger)->value==3);
 }
 { // Components that take more room than expected: the instance that the game finds tells.
  struct Wide{native::BaseAttributeMap map;std::uint64_t more[2]{};};static_assert(sizeof(Wide)==0x68);
  std::vector<Wide> page(30);for(int i=0;i<30;++i)page[std::size_t(i)].map=native::actor(float(i%20+1),i%20);
  PlayerAttributes a;const auto own=at(page[13].map.instances[3]);
  CHECK(a.attach(peek,at(page[0]),13,own)&&a.holds(own)&&a.read(peek,PlayerAttributes::kHealth)->value==14);
 }
 { // Only an instance is known.
  auto map=native::actor(9.5f,12);PlayerAttributes a;
  for(const auto& i:map.instances){const auto read=a.beside(peek,at(i),PlayerAttributes::kHealth);
   if(i.attribute==&native::attribute("minecraft:health"))CHECK(!read);else CHECK(read&&read->value==9.5f);}
  const std::vector<native::AttributeInstance> lone{map.instances[0]};CHECK(!a.beside(peek,at(lone[0]),PlayerAttributes::kHealth));
  CHECK(!a.beside(peek,0,PlayerAttributes::kHealth));
 }
 { // Anything else.
  PlayerAttributes a;std::vector<std::uint64_t> junk(400,0xdeadbeefcafe1234ull);CHECK(!a.attach(peek,at(junk[0]),0)&&!a.attach(peek,at(junk[0]),3)&&a.state()=="no list");
  for(std::size_t i=0;i<junk.size();++i)junk[i]=at(junk[(i*7)%junk.size()]);
  CHECK(!a.attach(peek,at(junk[0]),0)&&!a.attach(peek,at(junk[0]),5));
  CHECK(!a.attach(peek,0,0)&&!a.attach(peek,8,1)&&!a.attach(peek,0x7f0000000000ull,0));
  auto map=native::actor(20,20);CHECK(a.attach(peek,at(map),0));for(auto& i:map.instances)i.current[2]=1e30f;
  CHECK(!a.read(peek,PlayerAttributes::kHealth));
  for(auto& i:map.instances)i.attribute=nullptr;
  CHECK(!a.read(peek,PlayerAttributes::kHealth));
  auto empty=native::BaseAttributeMap{};CHECK(!a.attach(peek,at(empty),0));
 }
 { // The reading itself, both ways, up to the last byte that is there.
  const auto size=std::size_t(sysconf(_SC_PAGESIZE));auto* two=static_cast<unsigned char*>(mmap(nullptr,2*size,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0));
  CHECK(two!=MAP_FAILED&&!munmap(two+size,size));for(std::size_t i=0;i<size;++i)two[i]=static_cast<unsigned char>(i*31);
  std::vector<unsigned char> out(3*size);const auto first=reinterpret_cast<std::uintptr_t>(two);
  for(const bool direct:{true,false}){
   const auto read=[&](std::uintptr_t from,std::size_t n){return direct?Peek::direct(from,out.data(),n):Peek::piped(from,out.data(),n);};
   CHECK(read(first,size)&&!std::memcmp(out.data(),two,size));CHECK(read(first+size-8,8)&&!std::memcmp(out.data(),two+size-8,8));
   CHECK(!read(first+size-4,8));CHECK(!read(first+size,8));CHECK(!read(0,8));
   CHECK(read(first+16,8)&&!std::memcmp(out.data(),two+16,8)); // Nothing is left over from a failure.
   std::vector<unsigned char> large(100000,7);out.assign(large.size(),0);CHECK(read(reinterpret_cast<std::uintptr_t>(large.data()),large.size())&&out==large);
  }
  CHECK(Peek::works());std::uint64_t value=0;CHECK(peek((0xb4ull<<56)|first,&value,8)&&!std::memcmp(&value,two,8));CHECK(!peek(0,&value,8)&&!peek(0xb4ull<<56,&value,8));
  munmap(two,size);
 }
 std::cout<<"player attributes list/neighbours/other layouts/reading: passed\n";
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
