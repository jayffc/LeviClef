#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "AttributeSearch.hpp"

namespace levibatone::core {

// The attributes of an actor as Minecraft 1.26.60 keeps them, after the headers
// that LeviLamina generates for that version (mc/world/attribute). They are the
// component AttributesComponent of the actor, two arrays in the same order:
//   std::vector<uint> numbers; std::vector<AttributeInstance> instances;
// An instance has a pointer to its attribute, and at its end the default
// minimum, maximum and value and the current ones, six floats. An attribute has
// its number, and then its name with the hash of that name in front.
//
// Everything is read through `peek(address, out, bytes)`, which returns false
// where there is no memory. A list counts as a player's only if the names of both
// the health and the hunger are in it.
class PlayerAttributes {
public:
    struct Values { float defaultMin = 0, defaultMax = 0, defaultValue = 0, min = 0, max = 0, value = 0; };
    static constexpr std::size_t kSize = 0x58; // of the component
    static constexpr std::string_view kHealth = "minecraft:health", kHunger = "minecraft:player.hunger";

    // The component itself, `index` places after the first of its page. How much room each of
    // them takes is only needed for that; the list has to hold the instance `own`, if that is known.
    template <class Peek>
    bool attach(const Peek& peek, std::uintptr_t page, std::size_t index, std::uintptr_t own = 0) {
        if (mAt && page == mPage && index == mIndex && open(peek, mAt)) return true;
        mAt = 0; mPage = page; mIndex = index; mSeen = "no list";
        std::uintptr_t reserve = 0;
        for (const std::size_t size : {kSize, std::size_t(0x60), std::size_t(0x50), std::size_t(0x68), std::size_t(0x70), std::size_t(0x48), std::size_t(0x78), std::size_t(0x80)}) {
            const auto at = page + index * size;
            if (open(peek, at) && learn(peek)) {
                mAt = at;
                if (!own || holds(own)) return true;
                if (!reserve) reserve = at;
                mAt = 0;
            }
            if (!index) break;
        }
        return reserve && open(peek, reserve) && learn(peek) && (mAt = reserve);
    }

    // Around one instance that is known already: the others lie right beside it.
    template <class Peek>
    std::optional<Values> beside(const Peek& peek, std::uintptr_t instance, std::string_view name, std::size_t stride = 0x88) const {
        std::uint64_t table = 0;
        if (!instance || !peek(instance, &table, 8) || !table) return {};
        for (const int way : {1, -1}) for (int steps = 1; steps <= 64; ++steps) {
            const auto at = instance + std::uintptr_t(std::intptr_t(stride) * way * steps);
            std::uint64_t own = 0;
            if (!peek(at, &own, 8) || own != table) break; // Not one of them any more.
            if (nameOf(peek, at, 0x8, 0x8) == nameHash(name)) return values(peek, at, stride - 0x20);
        }
        return {};
    }

    template <class Peek>
    std::optional<Values> read(const Peek& peek, std::string_view name) const {
        if (!mAt) return {};
        const auto wanted = nameHash(name);
        auto& place = mPlace[wanted == nameHash(kHealth)]; // Where it was the last time.
        for (std::size_t tried = 0; tried <= mCount; ++tried) {
            const std::size_t i = tried ? tried - 1 : place;
            if (i >= mCount || nameOf(peek, mFirst + i * mStride, mPointerAt, mNameAt) != wanted) continue;
            place = i;
            return values(peek, mFirst + i * mStride, mStride - 0x20);
        }
        return {};
    }

    // Whether that instance is one of these.
    bool holds(std::uintptr_t instance) const {
        return mAt && instance >= mFirst && instance < mFirst + mCount * mStride && (instance - mFirst) % mStride == 0;
    }
    std::size_t count() const { return mAt ? mCount : 0; }
    // For the player to pass on when it does not work.
    const std::string& state() const { return mSeen; }

private:
    template <class Peek>
    bool open(const Peek& peek, std::uintptr_t at) {
        std::array<std::uint64_t, 6> list{};
        if (!at || at % 8 || !peek(at, list.data(), sizeof list)) return false;
        const auto [numbers, numbersEnd, numbersRoom, first, last, room] = list;
        if (!numbers || numbers % 4 || numbersEnd <= numbers || numbersRoom < numbersEnd || !first || first % 8 || last <= first || room < last) return false;
        const auto count = (numbersEnd - numbers) / 4;
        if ((numbersEnd - numbers) % 4 || count > 128 || (last - first) % count) return false;
        const auto stride = (last - first) / count;
        if (stride % 8 || stride < 0x48 || stride > 0x200) return false;
        mFirst = first; mCount = count; mStride = stride;
        return true;
    }
    template <class Peek>
    bool learn(const Peek& peek) {
        mSeen = std::to_string(mCount) + " of " + std::to_string(mStride) + " bytes";
        for (const std::uintptr_t pointer : {0x8, 0x0, 0x10, 0x18}) for (const std::uintptr_t name : {0x8, 0x10, 0x18, 0x0}) {
            bool health = false, hunger = false;
            for (std::size_t i = 0; i < mCount; ++i) {
                const auto hash = nameOf(peek, mFirst + i * mStride, pointer, name);
                health |= hash == nameHash(kHealth); hunger |= hash == nameHash(kHunger);
            }
            if (health && hunger) { mPointerAt = pointer; mNameAt = name; return true; }
            if (health || hunger) mSeen += health ? ", no hunger" : ", no health";
        }
        return false;
    }
    template <class Peek>
    static std::uint64_t nameOf(const Peek& peek, std::uintptr_t instance, std::uintptr_t pointer, std::uintptr_t name) {
        std::uint64_t attribute = 0, hash = 0;
        return peek(instance + pointer, &attribute, 8) && attribute && attribute % 8 == 0 && peek(attribute + name, &hash, 8) ? hash : 0;
    }
    // Six floats, then a flag and the room up to the next instance; `at` is where they are in 1.26.60.
    template <class Peek>
    static std::optional<Values> values(const Peek& peek, std::uintptr_t instance, std::size_t at) {
        for (const std::size_t offset : {at, at + 4, at - 4, at + 8, at - 8}) {
            std::array<float, 6> f{};
            if (!peek(instance + offset, f.data(), sizeof f)) continue;
            bool sound = true;
            for (const float v : f) sound = sound && std::isfinite(v) && (v == 0.f || std::abs(v) > 1e-6f) && std::abs(v) <= 4096.f;
            if (!sound || f[0] != 0.f || f[3] != 0.f || f[1] < 1.f || f[4] < 1.f || f[2] < 0.f || f[2] > f[1] || f[5] < 0.f || f[5] > std::max(f[1], f[4])) continue;
            return Values{f[0], f[1], f[2], f[3], f[4], f[5]};
        }
        return {};
    }

    std::uintptr_t mAt = 0, mPage = 0, mFirst = 0, mPointerAt = 0x8, mNameAt = 0x8;
    std::size_t mIndex = 0, mCount = 0, mStride = 0;
    mutable std::array<std::size_t, 2> mPlace{};
    std::string mSeen = "not looked at";
};

}
