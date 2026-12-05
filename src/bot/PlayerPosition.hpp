#pragma once
#include <algorithm>
#include <cmath>
#include <optional>
#include "Settings.hpp"
#include "levibatone/sdk/Types.hpp"
namespace levibatone::bot {
inline bool usablePlayerPosition(sdk::Vec3 p) {
    return std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z) &&
           std::abs(p.x) <= 30000002.f && std::abs(p.z) <= 30000002.f && std::abs(p.y) <= 4096.f;
}
// Bedrock state vector may report eye-height coordinates. Configurable for ABI variants.
inline sdk::Vec3 feetPosition(sdk::Vec3 raw) {
    double offset = Settings::get().getDouble("positionEyeOffset", 1.62);
    if (!std::isfinite(offset)) offset = 1.62;
    raw.y -= static_cast<float>(std::clamp(offset, 0.0, 2.0));
    // Floating point error near integral floor coordinates.
    if (std::abs(raw.y - std::round(raw.y)) < 0.001f) raw.y = std::round(raw.y);
    return raw;
}
inline std::optional<sdk::BlockPos> playerFeetBlock(sdk::Vec3 raw) {
    if (!usablePlayerPosition(raw)) return {};
    const auto p=feetPosition(raw);
    return sdk::BlockPos{int(std::floor(p.x)),int(std::floor(p.y)),int(std::floor(p.z))};
}
inline sdk::Vec3 eyePosition(sdk::Vec3 raw) {
    auto p = feetPosition(raw); p.y += 1.62f; return p;
}
}
