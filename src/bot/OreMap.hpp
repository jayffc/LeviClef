#pragma once
#include <algorithm>
#include <chrono>
#include <cmath>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>
#include "SurvivalPlan.hpp"
#include "SurvivalTasks.hpp"
#include "Terrain14.hpp"
#include "World.hpp"

namespace levibatone::bot {

// Remembers where ores and logs are. Looks through the ground around the player
// a little in every tick, also on the way somewhere, and at nothing twice.
class OreMap {
public:
    static constexpr int kSide = 8;                 // of the cubes looked at in one piece
    static constexpr double kHidden = 3.0;          // digging is far slower than walking
    static constexpr std::size_t kMost = 12;        // places worth comparing
    static constexpr std::size_t kCubes = 24000;    // remembered at most
    static constexpr int kAfar = 56, kSurface = 56; // how far to look along the ground, and from which height on

    static bool keeps(std::string_view name) {
        if (name.starts_with("minecraft:")) name.remove_prefix(10);
        return name.ends_with("_ore") || name == "ancient_debris" || name == "obsidian" || name == "wood_log" || v12::woodLog(name) || name == "food_block" || v12::foodBlock(name);
    }

    void clear() { cubes.clear(); names.clear(); gone.clear(); order.clear(); afar.clear(); next = nextAfar = 0; ready = false; }

    // Ground that has not been sent yet looks like air all over, so a piece of nothing but air
    // only counts as known if there is something at the bottom of the world below it.
    static bool sent(const World& world, const BlockPos& p) {
        for (const int bottom : {-64, 0}) if (const auto c = world.classify(BlockPos{p.x, bottom, p.z}); c != World::Class::Air && c != World::Class::Unknown) return true;
        return false;
    }

    // Looks at more of the ground, nearest first. True once all of it within `radius` is known.
    // Then at what stands on the ground farther away: melons and trees are worth a walk.
    bool look(const World& world, const BlockPos& from, int radius, int milliseconds) {
        const BlockPos home{from.x >> 3, from.y >> 3, from.z >> 3};
        if (radius != reach || order.empty()) arrange(radius);
        if (!ready || home != center) { center = home; next = nextAfar = 0; ready = true; gone.clear(); }
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(milliseconds);
        std::unordered_map<const void*, int> known;
        const auto through = [&](const std::vector<Offset>& places, std::size_t& i) {
            for (; i < places.size(); ++i) {
                const BlockPos c = at(places[i].cube);
                if (c.y < -8 || c.y > 39 || cubes.contains(key(c)) || gone.contains(key(c))) continue;
                if (std::chrono::steady_clock::now() >= deadline) return false;
                std::vector<Find> found;
                if (read(world, c, known, found)) cubes.emplace(key(c), std::move(found));
                else gone.insert(key(c)); // Not loaded yet: another look from the next place.
            }
            return true;
        };
        if (!through(order, next)) return false;
        if (from.y >= kSurface) through(afar, nextAfar);
        if (cubes.size() > kCubes) std::erase_if(cubes, [&](const auto& e) {
            const BlockPos c = unkey(e.first);
            return std::max(std::abs(c.x - home.x), std::abs(c.z - home.z)) > 16;
        });
        return true;
    }

    // The best places known for a target, cheapest first, or nothing as long as ground
    // that is not known yet is closer than they are. Empty if there are none.
    template <class Skip>
    std::optional<std::vector<BlockPos>> choose(const World& world, const BlockPos& from, std::string_view target, bool allowHidden, const Skip& skip) {
        const double sure = next < order.size() ? order[next].distance : 1e9; // Everything closer has been seen.
        std::vector<char> wanted;
        for (const auto& name : names) wanted.push_back(World::nameMatches(name, target));
        std::vector<std::pair<double, BlockPos>> all, best;
        for (const auto& [offset, distance] : order) {
            const auto cube = cubes.find(key(at(offset)));
            if (cube == cubes.end()) continue;
            for (const auto& f : cube->second) if (wanted[f.name]) all.emplace_back(apart(f.pos, from), f.pos);
        }
        std::sort(all.begin(), all.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
        double limit = 1e9;
        hiddenFound = 0;
        for (const auto& [distance, pos] : all) {
            if (distance > limit) break;
            const auto* block = static_cast<const sdk::Block*>(world.getBlock(pos));
            const auto* name = block ? block->fullName() : nullptr;
            if (!name || !World::nameMatches(*name, target) || skip(pos) || terrain14::fluidAdjacent(world, pos)) continue;
            const bool open = exposed(world, pos);
            if (!open) { ++hiddenFound; if (!allowHidden) continue; }
            const double cost = distance * (open ? 1.0 : kHidden);
            best.emplace_back(cost, pos);
            limit = std::min(limit, std::max(8., cost * 1.5 + 4));
        }
        std::stable_sort(best.begin(), best.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
        if (sure < (best.empty() ? 1e8 : std::max(4., best.front().first))) return std::nullopt;
        std::vector<BlockPos> result;
        for (const auto& [cost, pos] : best) if (result.size() < kMost && cost <= limit) result.push_back(pos);
        return result;
    }

    // The closest one ever seen within that distance. Ground that is not loaded is taken as it was.
    template <class Skip>
    std::optional<BlockPos> recall(const World& world, const BlockPos& from, std::string_view target, double within, const Skip& skip) const {
        std::vector<char> wanted; bool any = false;
        for (const auto& name : names) { wanted.push_back(World::nameMatches(name, target)); any |= wanted.back() != 0; }
        if (!any) return std::nullopt;
        std::optional<BlockPos> best;
        for (const auto& [cube, finds] : cubes) for (const auto& f : finds) {
            if (!wanted[f.name]) continue;
            const double d = apart(f.pos, from);
            if (d >= within || skip(f.pos)) continue;
            const auto* block = static_cast<const sdk::Block*>(world.getBlock(f.pos));
            const auto* name = block ? block->fullName() : nullptr;
            if (!(name && World::nameMatches(*name, target)) && block && sent(world, f.pos)) continue; // Gone since.
            within = d; best = f.pos;
        }
        return best;
    }

    std::size_t known() const { return cubes.size() * kSide * kSide * kSide; }
    int hidden() const { return hiddenFound; }

private:
    struct Find { BlockPos pos; std::uint8_t name; };
    struct Offset { BlockPos cube; double distance; };

    static std::uint64_t key(const BlockPos& c) {
        return (std::uint64_t(std::uint32_t(c.x) & 0x3FFFFFF) << 38) | (std::uint64_t(std::uint32_t(c.z) & 0x3FFFFFF) << 12) | std::uint64_t((c.y + 512) & 0xFFF);
    }
    static BlockPos unkey(std::uint64_t k) {
        const auto wide = [](std::uint64_t v) { const int n = int(v & 0x3FFFFFF); return n >= (1 << 25) ? n - (1 << 26) : n; };
        return {wide(k >> 38), int(k & 0xFFF) - 512, wide(k >> 12)};
    }
    static double apart(const BlockPos& a, const BlockPos& b) {
        const double dx = a.x - b.x, dy = a.y - b.y, dz = a.z - b.z;
        return std::sqrt(dx * dx + dy * dy + dz * dz);
    }
    BlockPos at(const BlockPos& offset) const { return {center.x + offset.x, center.y + offset.y, center.z + offset.z}; }

    void arrange(int radius) {
        reach = radius; order.clear(); afar.clear(); next = nextAfar = 0;
        const int n = std::max(radius, kAfar) / kSide + 1;
        const auto gap = [](int d) { return d ? (std::abs(d) - 1) * kSide + 1 : 0; }; // Whatever corner of its cube the player is in.
        for (int x = -n; x <= n; ++x) for (int y = -n; y <= n; ++y) for (int z = -n; z <= n; ++z) {
            const double dx = gap(x), dy = gap(y), dz = gap(z), d = std::sqrt(dx * dx + dy * dy + dz * dz);
            if (d <= radius) order.push_back({{x, y, z}, d});
            else if (d <= kAfar && std::abs(y) <= 1) afar.push_back({{x, y, z}, d});
        }
        for (auto* places : {&order, &afar}) std::stable_sort(places->begin(), places->end(), [](const auto& a, const auto& b) { return a.distance < b.distance; });
    }
    bool read(const World& world, const BlockPos& c, std::unordered_map<const void*, int>& known, std::vector<Find>& found) {
        const void* last = nullptr; int lastName = -1; bool uniform = true;
        for (int x = 0; x < kSide; ++x) for (int z = 0; z < kSide; ++z) for (int y = 0; y < kSide; ++y) {
            const BlockPos p{c.x * kSide + x, c.y * kSide + y, c.z * kSide + z};
            const void* block = world.getBlock(p);
            if (!block) return false;
            if (block != last) {
                uniform = uniform && !last;
                last = block;
                const auto [entry, added] = known.try_emplace(block, -1);
                if (added) if (const auto* name = static_cast<const sdk::Block*>(block)->fullName(); name && keeps(*name)) entry->second = number(*name);
                lastName = entry->second;
            }
            if (lastName >= 0) found.push_back({p, std::uint8_t(lastName)});
        }
        const BlockPos corner{c.x * kSide, c.y * kSide, c.z * kSide};
        return !uniform || world.classify(corner) != World::Class::Air || sent(world, corner);
    }
    int number(const std::string& name) {
        const auto it = std::find(names.begin(), names.end(), name);
        if (it != names.end()) return int(it - names.begin());
        if (names.size() >= 250) return -1;
        names.push_back(name);
        return int(names.size()) - 1;
    }
    static bool exposed(const World& world, const BlockPos& p) {
        for (const auto& d : {BlockPos{1,0,0}, {-1,0,0}, {0,1,0}, {0,-1,0}, {0,0,1}, {0,0,-1}}) {
            const auto c = world.classify(BlockPos{p.x + d.x, p.y + d.y, p.z + d.z});
            if (c == World::Class::Air || c == World::Class::Passable) return true;
        }
        return false;
    }

    std::unordered_map<std::uint64_t, std::vector<Find>> cubes;
    std::unordered_set<std::uint64_t> gone; // not loaded when looked at from here
    std::vector<std::string> names;
    std::vector<Offset> order, afar;
    BlockPos center{};
    std::size_t next = 0, nextAfar = 0;
    int reach = 0, hiddenFound = 0;
    bool ready = false;
};

}
