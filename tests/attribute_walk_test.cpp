// Finds the health next to the hunger in a copy of the memory layout, and
// gives up quietly on anything that looks different.
#include "core/AttributeWalk.hpp"
#include <deque>
#include <iostream>
#include <stdexcept>
#include <vector>
using namespace levibatone::core;
namespace {
void check(bool ok,int line){if(!ok)throw std::runtime_error("attribute walk line "+std::to_string(line));}
#define CHECK(x) check((x),__LINE__)
using Word=std::uint64_t;
struct Memory {
 std::deque<std::vector<Word>> blocks; int reads=0;
 std::vector<Word>& block(std::size_t words){blocks.emplace_back(words,0);return blocks.back();}
 static std::uintptr_t at(const std::vector<Word>& b,std::size_t word=0){return reinterpret_cast<std::uintptr_t>(b.data()+word);}
 bool operator()(std::uintptr_t from,void* out,std::size_t bytes){
  ++reads;
  for(const auto& b:blocks)if(from>=at(b)&&from+bytes<=at(b,b.size())){std::memcpy(out,reinterpret_cast<const void*>(from),bytes);return true;}
  return false;
 }
};
// The library's string: up to 22 characters in place, longer ones elsewhere.
void text(Memory& m,std::vector<Word>& b,std::size_t word,const std::string& s){
 if(s.size()<=22){unsigned char raw[24]{};raw[0]=static_cast<unsigned char>(s.size()<<1);std::memcpy(raw+1,s.data(),s.size());std::memcpy(&b[word],raw,24);return;}
 auto& chars=m.block(8);std::memcpy(chars.data(),s.data(),s.size());
 b[word]=48|1;b[word+1]=s.size();b[word+2]=Memory::at(chars);
}
struct World {
 Memory memory;std::vector<std::uintptr_t> attributes,instances;
 // `backwards`: the instance knows its map, as only that leads to earlier nodes.
 World(const std::vector<std::string>& names,std::size_t header,bool backwards){
  auto& map=memory.block(6);std::vector<std::vector<Word>*> nodes;
  for(const auto& name:names){
   auto& attribute=memory.block(12);attribute[1]=attributes.size();attribute[2]=0x1234567;text(memory,attribute,3,name);
   attributes.push_back(Memory::at(attribute));
   auto& node=memory.block(header/8+16);node[1]=99;node[2]=attributes.size();
   if(backwards)node[header/8]=Memory::at(map);
   node[header/8+1]=attributes.back();nodes.push_back(&node);instances.push_back(Memory::at(node,header/8));
  }
  for(std::size_t i=0;i+1<nodes.size();++i)(*nodes[i])[0]=Memory::at(*nodes[i+1]);
  map[1]=11;map[2]=Memory::at(*nodes[0]);map[3]=nodes.size();
 }
 std::optional<std::uintptr_t> health(std::size_t hunger){
  return findAttribute([&](std::uintptr_t a,void* o,std::size_t n){return memory(a,o,n);},instances[hunger],attributes[hunger],"minecraft:player.hunger","minecraft:health");
 }
};
}
int main(){try{
 const std::vector<std::string> later{"minecraft:player.experience","minecraft:player.hunger","minecraft:luck","minecraft:movement","minecraft:health"};
 const std::vector<std::string> earlier{"minecraft:luck","minecraft:health","minecraft:movement","minecraft:player.hunger","minecraft:player.level"};
 for(const std::size_t header:{0x18,0x20}){
  World after(later,header,false);CHECK(after.health(1)==after.instances[4]);
  World before(earlier,header,true);CHECK(before.health(3)==before.instances[1]);
  World lost(earlier,header,false);CHECK(!lost.health(3)); // No way back to earlier nodes.
 }
 World without({"minecraft:player.hunger","minecraft:luck"},0x18,true);CHECK(!without.health(0));
 World strange({"minecraft:player.hunger","something else","minecraft:health"},0x18,false);CHECK(!strange.health(0));
 // A list that never ends is given up on.
 {World loop({"minecraft:player.hunger","minecraft:luck"},0x18,false);
  *reinterpret_cast<Word*>(loop.instances[1]-0x18)=loop.instances[0]-0x18;CHECK(!loop.health(0));CHECK(loop.memory.reads<5000);}
 {World broken(later,0x18,false);*reinterpret_cast<Word*>(broken.instances[2]-0x18)=0xdead0000beef0000ull;CHECK(!broken.health(1));}
 {World wrong(later,0x18,false);CHECK(!findAttribute([&](std::uintptr_t a,void* o,std::size_t n){return wrong.memory(a,o,n);},wrong.instances[1],wrong.attributes[2],"minecraft:player.hunger","minecraft:health"));}
 CHECK(!findAttribute([](std::uintptr_t,void*,std::size_t){return false;},0x1000,0x2000,"minecraft:player.hunger","minecraft:health"));
 std::cout<<"attribute walk forwards/backwards/unknown layouts: passed\n";
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
