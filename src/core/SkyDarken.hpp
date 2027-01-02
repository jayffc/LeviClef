#pragma once
#include <array>
#include <cstddef>
#include <optional>

namespace levibatone::core::sky {

// How much of the daylight is missing, 0 at noon to 11 at night, is a byte of the
// dimension. In the game's own declarations these follow the number of the dimension:
//   DimensionIdType const mRegistryId (two bytes), bool mUltraWarm, bool mHasCeiling,
//   bool mHasSkylight, Brightness mSkyDarken
// Only one place can hold the flags of the Overworld (no, no, yes); were the two bytes
// in front missing in some build, it would be the other one.
constexpr std::size_t kAfterId = 4, kBytes = 8;
inline std::optional<int> darken(const std::array<unsigned char, kBytes> &after) {
    std::optional<int> found;
    for (const std::size_t at : {std::size_t(0), std::size_t(2)})
        if (after[at] == 0 && after[at + 1] == 0 && after[at + 2] == 1 && after[at + 3] <= 11) {
            if (found) return {};
            found = after[at + 3];
        }
    return found;
}

}
