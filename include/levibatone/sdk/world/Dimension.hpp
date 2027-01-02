#pragma once

#include <array>

#include <levibatone/sdk/Memory.hpp>
#include <levibatone/sdk/Offsets.hpp>

namespace levibatone::sdk {

class BlockSource;

class Dimension {
public:
    int id() const {const int value=field<int>(this, offsets::Dimension::mId);return value>=0&&value<=2?value:-1;}
    // What follows the number: see core/SkyDarken.hpp.
    std::array<unsigned char, 8> afterId() const { return field<std::array<unsigned char, 8>>(this, offsets::Dimension::mId + 4); }
    BlockSource *blockSource() const {
        return field<BlockSource *>(this, offsets::Dimension::mBlockSource);
    }
};

}
