#pragma once
#include <array>
#include <cstring>
#include <memory>
#include <string>
#include "levibatone/sdk/world/Block.hpp"

struct NativeBlock {
 alignas(std::string) std::array<std::byte,512> type{};
 alignas(void*) std::array<std::byte,128> block{};
 std::string* name;
 NativeBlock(const std::string& text){
  // Only the game's BlockSource boundary is replaced. World.cpp's actual
  // classification/cache and the actual SDK name accessor remain under test.
  auto slot=type.data()+levibatone::sdk::offsets::BlockType::mNameInfo+levibatone::sdk::offsets::NameInfo::mFullName+levibatone::sdk::offsets::HashedString::mString;
  name=std::construct_at(reinterpret_cast<std::string*>(slot),text);
  void* pointer=type.data();std::memcpy(block.data()+levibatone::sdk::offsets::Block::mBlockType,&pointer,sizeof(pointer));
 }
 ~NativeBlock(){std::destroy_at(name);}
};
