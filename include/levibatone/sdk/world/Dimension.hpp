#pragma once

#include <levibatone/sdk/Memory.hpp>
#include <levibatone/sdk/Offsets.hpp>

namespace levibatone::sdk {

class BlockSource;

class Dimension {
public:
    int id() const {const int value=field<int>(this, offsets::Dimension::mId);return value>=0&&value<=2?value:-1;}
    BlockSource *blockSource() const {
        return field<BlockSource *>(this, offsets::Dimension::mBlockSource);
    }
};

}
