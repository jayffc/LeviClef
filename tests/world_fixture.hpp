#pragma once
#include "bot/World.hpp"
#include <string>
namespace testworld {
void reset();
void put(levibatone::sdk::BlockPos p,const std::string& name);
}
