#pragma once
#include <cstdint>
#include <cstring>
#include <optional>
#include <string>
#include <string_view>

namespace levibatone::core {

// An actor's attributes sit in one unordered_map of the C++ library that
// Android uses. Its nodes are linked one after the other: next node, hash, key,
// then the attribute's instance, which points to the attribute and its name.
// Starting from the instance of a known attribute, this finds that of another.
// `peek(address, out, bytes)` reads memory, or returns false where there is none,
// so a different layout ends in "not found" and never in a crash.
template <class Peek>
std::optional<std::uintptr_t> findAttribute(const Peek& peek, std::uintptr_t instance, std::uintptr_t attribute,
                                            std::string_view name, std::string_view wanted) {
    const auto word = [&](std::uintptr_t at) {
        std::uintptr_t value = 0;
        return at && peek(at, &value, sizeof value) ? value : 0;
    };
    const auto text = [&](std::uintptr_t at) -> std::string {
        unsigned char raw[24];
        if (!at || !peek(at, raw, sizeof raw)) return {};
        if (!(raw[0] & 1)) return raw[0] >> 1 <= 22 ? std::string(reinterpret_cast<const char*>(raw + 1), raw[0] >> 1) : std::string();
        std::uint64_t size = 0, data = 0;
        std::memcpy(&size, raw + 8, 8); std::memcpy(&data, raw + 16, 8);
        std::string result(size < 64 ? size : 0, '\0');
        return !result.empty() && peek(std::uintptr_t(data), result.data(), result.size()) ? result : std::string();
    };
    constexpr std::uintptr_t kNone = ~std::uintptr_t(0);
    std::uintptr_t nameAt = kNone, pointerAt = kNone;
    for (std::uintptr_t at = 0; at < 0x60 && nameAt == kNone; at += 8) if (text(attribute + at) == name) nameAt = at;
    for (std::uintptr_t at = 0; at < 0x100 && pointerAt == kNone; at += 8) if (word(instance + at) == attribute) pointerAt = at;
    if (nameAt == kNone || pointerAt == kNone) return {};

    for (const std::uintptr_t header : {0x18, 0x20}) {
        const auto walk = [&](std::uintptr_t node) -> std::optional<std::uintptr_t> {
            for (int steps = 0; node && node % 8 == 0 && steps < 64; ++steps, node = word(node)) {
                const auto found = text(word(node + header + pointerAt) + nameAt);
                if (found == wanted) return node + header;
                if (!found.starts_with("minecraft:")) break; // not a node after all
            }
            return {};
        };
        if (const auto after = walk(word(instance - header))) return after;
        // The other nodes come before it; the instance points back to the map, which knows the first one.
        for (std::uintptr_t at = 0; at < 0x40; at += 8) if (const auto map = word(instance + at); map && map != attribute)
            for (const std::uintptr_t first : {0x10, 0x18, 0x20}) if (const auto any = walk(word(map + first))) return any;
    }
    return {};
}

}
