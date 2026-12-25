#pragma once
#include <algorithm>
#include <chrono>
#include <cmath>
#include <unordered_map>
#include <utility>
#include <vector>
#include "World.hpp"

namespace levibatone::bot {

// Searches outwards in cubic shells, spread over game ticks. The world holds
// few distinct blocks, so each one is judged once per call instead of comparing
// names cell by cell. Block pointers are never kept between calls.
class BlockScan {
public:
    static constexpr double kHiddenFactor = 3.0; // digging is far slower than walking

    BlockScan(const BlockPos& from, int maxRadius) : start(from), limit(maxRadius) {}

    // matches(name, class) judges a block, skip(pos) rejects one position.
    // preferExposed ranks enclosed blocks behind reachable ones.
    template <class Match, class Skip>
    bool run(const World& world, int cells, int milliseconds, bool preferExposed, bool allowHidden,
             const Match& matches, const Skip& skip) {
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(milliseconds);
        std::unordered_map<const void*, bool> known;
        const void* last = nullptr;
        bool lastMatch = false;
        for (int n = 0; !done(); ) {
            if (n >= cells || (n >= 128 && n % 64 == 0 && std::chrono::steady_clock::now() >= deadline)) return false;
            // Skip the interior of shells instead of repeatedly enumerating it.
            if (std::abs(x) < r && std::abs(z) < r && y > -r && y < r) y = r;
            const BlockPos pos{start.x + x, start.y + y, start.z + z};
            if (++y > r) { y = -r; if (++z > r) { z = -r; if (++x > r) { ++r; x = y = z = -r; } } }
            ++n;
            ++count;
            if (pos.y < -64 || pos.y > 319) continue;
            const void* block = world.getBlock(pos);
            if (!block) continue;
            if (block != last) {
                last = block;
                const auto [entry, added] = known.try_emplace(block, false);
                if (added) {
                    const auto* name = static_cast<const sdk::Block*>(block)->fullName();
                    entry->second = name && matches(*name, world.classify(block));
                }
                lastMatch = entry->second;
            }
            if (!lastMatch || skip(pos)) continue;
            const bool open = !preferExposed || exposed(world, pos);
            if (!open) { ++hidden; if (!allowHidden) continue; }
            const int shell = std::max({std::abs(pos.x - start.x), std::abs(pos.y - start.y), std::abs(pos.z - start.z)});
            // Look further around an enclosed match: an open one may be quicker.
            last_shell = std::min(last_shell, std::max(4, open ? shell : 2 * shell));
            const double dx = pos.x - start.x, dy = pos.y - start.y, dz = pos.z - start.z;
            found.emplace_back(std::sqrt(dx * dx + dy * dy + dz * dz) * (open ? 1.0 : kHiddenFactor), pos);
        }
        return true;
    }

    bool done() const { return r > std::min(limit, last_shell); }
    const BlockPos& origin() const { return start; }
    int radius() const { return limit; }
    int checked() const { return count; }
    int hiddenMatches() const { return hidden; }
    bool exhausted() const { return r > limit; }
    std::vector<BlockPos> take() {
        std::stable_sort(found.begin(), found.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
        std::vector<BlockPos> result;
        result.reserve(found.size());
        for (const auto& match : found) result.push_back(match.second);
        found.clear();
        return result;
    }

private:
    static bool exposed(const World& world, const BlockPos& p) {
        for (const auto& d : {BlockPos{1,0,0}, {-1,0,0}, {0,1,0}, {0,-1,0}, {0,0,1}, {0,0,-1}}) {
            const auto c = world.classify(BlockPos{p.x + d.x, p.y + d.y, p.z + d.z});
            if (c == World::Class::Air || c == World::Class::Passable) return true;
        }
        return false;
    }
    BlockPos start;
    int limit, last_shell = 1 << 20;
    int r = 1, x = -1, y = -1, z = -1, count = 0, hidden = 0;
    std::vector<std::pair<double, BlockPos>> found;
};

}
