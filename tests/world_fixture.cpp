#include "world_fixture.hpp"
#include <array>
#include <cstring>
#include <map>
#include <memory>
#include <tuple>
using namespace levibatone;
namespace {
std::map<std::tuple<int,int,int>,std::string> cells;
unsigned long sourceReads=0;
struct NativeBlock {
 alignas(std::string) std::array<std::byte,512> type{};
 alignas(void*) std::array<std::byte,128> block{};
 std::string* name;
 NativeBlock(const std::string& text){
  // Only the game's BlockSource boundary is replaced. World.cpp's actual
  // classification/cache and the actual SDK name accessor remain under test.
  auto slot=type.data()+sdk::offsets::BlockType::mNameInfo+sdk::offsets::NameInfo::mFullName+sdk::offsets::HashedString::mString;
  name=std::construct_at(reinterpret_cast<std::string*>(slot),text);
  void* pointer=type.data();std::memcpy(block.data()+sdk::offsets::Block::mBlockType,&pointer,sizeof(pointer));
 }
 ~NativeBlock(){std::destroy_at(name);}
};
std::map<std::string,std::unique_ptr<NativeBlock>> blocks;
sdk::BlockSource source;
const void* lookup(const sdk::BlockSource*,const sdk::BlockPos& p){
 ++sourceReads;
 if(std::abs(p.x)>32||std::abs(p.z)>32||p.y<-16||p.y>=320)return nullptr;
 auto found=cells.find({p.x,p.y,p.z});auto name=found==cells.end()?(p.y<0?std::string("stone"):std::string("air")):found->second;
 auto& block=blocks[name];if(!block)block=std::make_unique<NativeBlock>(name);return block->block.data();
}
}
namespace levibatone::sdk {BlockSourceGetBlockFn blockSourceGetBlock=lookup;}
namespace testworld {
unsigned long readCount(){return sourceReads;}
void reset(){sourceReads=0;cells.clear();bot::World::get().refresh(nullptr);bot::World::get().refresh(&source);}
void put(sdk::BlockPos p,const std::string& name){cells[{p.x,p.y,p.z}]=name;}
}
