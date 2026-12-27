#pragma once
// The game's own classes around the attributes of an actor, as LeviLamina declares
// them for 1.26.60 (mc/world/attribute). Android and the host lay them out alike.
#include <cstdint>
#include <cstring>
#include <deque>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace native {
struct HashedString {
    std::uint64_t hash; unsigned char text[24]{}; const HashedString* last = nullptr;
    explicit HashedString(std::string_view s) : hash(0xcbf29ce484222325ull) {
        for (const char c : s) hash = (hash * 0x100000001b3ull) ^ static_cast<unsigned char>(c);
        text[0] = static_cast<unsigned char>(std::min<std::size_t>(s.size(), 22) << 1);
        std::memcpy(text + 1, s.data(), std::min<std::size_t>(s.size(), 22));
    }
};
struct Attribute { std::int8_t redefinition; bool syncable; std::uint32_t number; HashedString name; };
struct AttributeInstance {
    AttributeInstance(const Attribute* a, float min, float max, float value) : attribute(a), defaults{min, max, value}, current{min, max, value} {}
    AttributeInstance(const AttributeInstance&) = default;
    AttributeInstance& operator=(const AttributeInstance&) = default;
    virtual ~AttributeInstance() = default;
    virtual void tick() {}
    const Attribute* attribute;
    std::vector<int> modifiers, buffs, listeners;
    std::shared_ptr<int> delegate;
    float defaults[3], current[3];
    bool changed = false;
};
struct BaseAttributeMap {
    std::vector<std::uint32_t> numbers; std::vector<AttributeInstance> instances;
    std::vector<int*> dirty; void (BaseAttributeMap::*modified)(const AttributeInstance&) = nullptr;
};
static_assert(sizeof(HashedString) == 0x28 && sizeof(Attribute) == 0x30);
static_assert(sizeof(AttributeInstance) == 0x88);
static_assert(sizeof(BaseAttributeMap) == 0x58);

// The fixed attributes of the game, in the order in which they are registered.
inline const Attribute& attribute(std::string_view name) {
    static std::deque<std::pair<std::string, Attribute>> all;
    for (const auto& [known, a] : all) if (known == name) return a;
    all.push_back({std::string(name), Attribute{0, true, std::uint32_t(all.size() + 3), HashedString(name)}});
    return all.back().second;
}
inline void add(BaseAttributeMap& map, std::string_view name, float max, float value, float defaultValue) {
    const auto& a = attribute(name);
    std::size_t at = 0; while (at < map.numbers.size() && map.numbers[at] < a.number) ++at;
    map.numbers.insert(map.numbers.begin() + std::ptrdiff_t(at), a.number);
    AttributeInstance made(&a, 0, max, defaultValue); made.current[2] = value;
    map.instances.insert(map.instances.begin() + std::ptrdiff_t(at), made);
}
inline BaseAttributeMap actor(float health, int hunger = -1) {
    BaseAttributeMap map;
    if (hunger >= 0) { // Out of order, as a map sorted by number has to put up with.
        add(map, "minecraft:player.hunger", 20, float(hunger), 20); add(map, "minecraft:player.saturation", 20, 5, 5);
        add(map, "minecraft:player.exhaustion", 20, 1.5f, 0); add(map, "minecraft:player.experience", 1, .25f, 0);
    }
    add(map, "minecraft:follow_range", 2048, 16, 16); add(map, "minecraft:movement", 3.4e38f, .1f, .1f);
    add(map, "minecraft:health", 20, health, 20); add(map, "minecraft:absorption", 16, 0, 0);
    add(map, "minecraft:knockback_resistance", 1, 0, 0); add(map, "minecraft:luck", 1024, 0, 0);
    return map;
}
inline float& current(BaseAttributeMap& map, std::string_view name) {
    for (auto& i : map.instances) if (i.attribute == &attribute(name)) return i.current[2];
    throw std::runtime_error("no such attribute");
}
}
