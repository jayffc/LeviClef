#include "world_fixture.hpp"
#include "native_block.hpp"
#include <map>
#include <memory>
#include <tuple>
using namespace levibatone;
namespace {
std::map<std::tuple<int,int,int>,std::string> cells;
unsigned long sourceReads=0;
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
