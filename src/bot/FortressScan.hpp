#pragma once
#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <optional>
#include <string_view>
#include <utility>
#include <vector>
#include "NetherMap.hpp"
#include "Terrain14.hpp"
#include "World.hpp"

namespace levibatone::bot {

// Looks for a Nether fortress in what is loaded around the player, nearest
// first and spread over game ticks: at every fourth block, and closely wherever
// there is brickwork. Gives one place to walk to for each chunk that has any, and
// notes in the map which chunks have none and where a bastion stands.
class FortressScan {
public:
    struct Spot { BlockPos feet; std::optional<BlockPos> spawner; };

    explicit FortressScan(const BlockPos& from, int chunks = 10, NetherMap* notes = nullptr) : start(from), limit(chunks), map(notes) {}
    const BlockPos& origin() const { return start; }
    bool done() const { return ring > limit; }

    static bool brick(std::string_view name) { return name.starts_with("nether_brick"); }
    // Only bastions are built of that much of it; a ruined portal has a few.
    static bool bastion(std::string_view name) { return name.find("polished_blackstone") != std::string_view::npos || name == "gilded_blackstone"; }

    // True once everything around has been looked at; `found(spot)` for each place.
    template <class Found>
    bool run(const World& world, int cells, int milliseconds, const Found& found) {
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(milliseconds);
        for (int n = 0; ring <= limit; ++n) {
            if (n >= cells || (n && n % 64 == 0 && std::chrono::steady_clock::now() >= deadline)) return false;
            const int chunkX = (start.x >> 4) + cx, chunkZ = (start.z >> 4) + cz, bx = chunkX * 16, bz = chunkZ * 16;
            if (!close) {
                if (!index && map) {
                    if (n == 0 && !cx && !cz) real = name(world, {start.x, 0, start.z}) == "bedrock" && name(world, {start.x, 127, start.z}) == "bedrock";
                    if (map->seen(chunkX, chunkZ)) { nextChunk(); continue; }
                    // Its lowest and its highest layer are bedrock everywhere: with both there it is loaded.
                    loaded = !real || (name(world, {bx + 8, 0, bz + 8}) == "bedrock" && name(world, {bx + 8, 127, bz + 8}) == "bedrock");
                    if (!loaded) { nextChunk(); continue; }
                    solid = walls = 0;
                }
                const BlockPos p{bx + 1 + index % 4 * 4, kLow + index / 16 * 4, bz + 1 + index / 4 % 4 * 4};
                const auto here = name(world, p);
                if (brick(here)) { close = true; index = 0; spawner.reset(); floors.clear(); continue; }
                solid += !here.empty() && here != "air"; walls += bastion(here);
                if (++index >= 16 * ((kHigh - kLow) / 4)) {
                    // Nothing but air far away may be ground that has not arrived yet.
                    if (map && (solid >= 8 || (real && ring <= 4))) { map->mark(chunkX, chunkZ); if (walls >= 4 && map->bastion(chunkX, chunkZ)) wall = BlockPos{bx + 8, 64, bz + 8}; }
                    nextChunk();
                }
                continue;
            }
            const BlockPos p{bx + index % 16, kLow - 6 + index / 256, bz + index / 16 % 16};
            const auto here = name(world, p);
            if (here == "mob_spawner") spawner = p;
            else if (here == "nether_brick" && floor(world, p)) floors.push_back({p.x, p.y + 1, p.z});
            if (++index < 256 * (kHigh - kLow + 12)) continue;
            if (const auto spot = choose(world, {bx + 8, 0, bz + 8})) found(*spot);
            nextChunk();
        }
        return true;
    }
    std::optional<BlockPos> newBastion() { return std::exchange(wall, std::nullopt); }

private:
    static constexpr int kLow = 46, kHigh = 90; // where fortresses are built

    static std::string_view name(const World& world, const BlockPos& p) {
        const auto* block = static_cast<const sdk::Block*>(world.getBlock(p));
        const auto* full = block ? block->fullName() : nullptr;
        if (!full) return {};
        const std::string_view text = *full;
        return text.starts_with("minecraft:") ? text.substr(10) : text;
    }
    static bool floor(const World& world, const BlockPos& p) {
        return world.canWalkThrough({p.x, p.y + 1, p.z}) && world.canWalkThrough({p.x, p.y + 2, p.z}) && !terrain14::hazard(world, {p.x, p.y + 1, p.z});
    }
    // Away from edges, and near the spawner if there is one.
    std::optional<Spot> choose(const World& world, const BlockPos& middle) const {
        std::optional<Spot> best; int bestScore = -100000;
        for (const auto& f : floors) {
            int score = 0;
            for (int i = 0; i < 9; ++i) if (const BlockPos b{f.x + i % 3 - 1, f.y - 1, f.z + i / 3 - 1}; world.canWalkOn(b) && floor(world, b)) score += 8;
            const auto& to = spawner ? *spawner : middle;
            const int away = std::max(std::abs(f.x - to.x), std::abs(f.z - to.z));
            score -= spawner ? std::abs(away - 3) + 2 * std::abs(f.y - to.y) : away;
            if (score > bestScore) { bestScore = score; best = Spot{f, spawner}; }
        }
        return best;
    }
    void nextChunk() {
        close = false; index = 0;
        do {
            if (++cz > ring) { cz = -ring; if (++cx > ring) { ++ring; cx = cz = -ring; } }
        } while (ring <= limit && std::max(std::abs(cx), std::abs(cz)) != ring);
    }

    BlockPos start;
    int limit, ring = 0, cx = 0, cz = 0, index = 0;
    bool close = false, real = false, loaded = false;
    int solid = 0, walls = 0;
    NetherMap* map;
    std::optional<BlockPos> spawner, wall;
    std::vector<BlockPos> floors;
};

}
