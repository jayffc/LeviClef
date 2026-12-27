#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <map>
#include <optional>
#include <unordered_set>
#include <utility>
#include <vector>
#include "World.hpp"

namespace levibatone::bot {

// What is known about the Nether: the chunks looked at, and what was in them. Bedrock Edition builds
// one thing in every square of 30 by 30 chunks, starting in one of its first 26 by 26: a fortress in
// one square of three, a bastion in the others. So a bastion rules out a whole square, and the chance
// that a chunk not yet seen holds a fortress grows with every other one of its square that did not.
class NetherMap {
public:
    static constexpr int kSquare = 30, kUsed = 26;

    void clear() { looked.clear(); squares.clear(); places.clear(); }
    bool seen(int cx, int cz) const { return looked.contains(key(cx, cz)); }
    std::size_t known() const { return looked.size(); }
    const std::vector<BlockPos>& fortresses() const { return places; }

    // Looked at, and no brickwork there.
    void mark(int cx, int cz) {
        if (!looked.insert(key(cx, cz)).second) return;
        if (local(cx) < kUsed && local(cz) < kUsed) ++squares[square(cx, cz)].seen;
    }
    // Its outermost walls may stand in the seam between two squares; that says nothing. True when it is news.
    bool bastion(int cx, int cz) {
        if (local(cx) >= kUsed || local(cz) >= kUsed) return false;
        return !std::exchange(squares[square(cx, cz)].bastion, true);
    }
    void fortress(const BlockPos& at) {
        for (auto& p : places) if (std::abs(p.x - at.x) < 160 && std::abs(p.z - at.z) < 160) return;
        places.push_back(at);
    }

    // Where the most chance is to be had for the way, for someone who sees `view` blocks around.
    std::optional<BlockPos> next(const BlockPos& here, const BlockPos& home, int view, const std::vector<BlockPos>& refused) const {
        const int sight = std::max(2, view / 16 - 1), cx = here.x >> 4, cz = here.z >> 4;
        for (const int reach : {sight + 14, 3 * sight + 40}) {
            const int half = reach + sight, wide = 2 * half + 1;
            std::vector<double> sum(std::size_t(wide + 1) * (wide + 1), 0.);
            const auto at = [&](int x, int z) -> double& { return sum[std::size_t(z) * (wide + 1) + x]; };
            for (int z = 0; z < wide; ++z) for (int x = 0; x < wide; ++x)
                at(x + 1, z + 1) = chance(cx - half + x, cz - half + z) + at(x, z + 1) + at(x + 1, z) - at(x, z);
            std::optional<BlockPos> best; double most = 0;
            for (int dz = -reach; dz <= reach; dz += 2) for (int dx = -reach; dx <= reach; dx += 2) {
                const BlockPos p{(cx + dx) * 16 + 8, here.y, (cz + dz) * 16 + 8};
                if (std::any_of(refused.begin(), refused.end(), [&](const BlockPos& q) { return std::hypot(double(q.x - p.x), double(q.z - p.z)) < 48; })) continue;
                const int x = half + dx - sight, z = half + dz - sight, X = x + 2 * sight + 1, Z = z + 2 * sight + 1;
                const double gain = at(X, Z) - at(x, Z) - at(X, z) + at(x, z), way = std::hypot(double(p.x - here.x), double(p.z - here.z));
                // Somewhat dearer away from the portal: the rods have to be carried back there.
                const double farther = std::hypot(double(p.x - home.x), double(p.z - home.z)) - std::hypot(double(here.x - home.x), double(here.z - home.z));
                const double value = gain / (way + 100 + std::max(-way * .5, .5 * farther));
                if (value > most * 1.0001) { most = value; best = p; }
            }
            if (most > 1e-7) return best;
        }
        return {};
    }
    // The chance to see a fortress from there that has not been seen before.
    double worth(const BlockPos& at, int view) const {
        const int sight = std::max(2, view / 16 - 1); double sum = 0;
        for (int z = -sight; z <= sight; ++z) for (int x = -sight; x <= sight; ++x) sum += chance((at.x >> 4) + x, (at.z >> 4) + z);
        return sum;
    }

private:
    struct Square { int seen = 0; bool bastion = false; };
    static int local(int c) { return ((c % kSquare) + kSquare) % kSquare; }
    static std::pair<int, int> square(int cx, int cz) { return {(cx - local(cx)) / kSquare, (cz - local(cz)) / kSquare}; }
    static std::uint64_t key(int cx, int cz) { return std::uint64_t(std::uint32_t(cx)) << 32 | std::uint32_t(cz); }
    double chance(int cx, int cz) const {
        if (seen(cx, cz)) return 0;
        // The rest of a fortress that has been found in part.
        for (const auto& p : places) if (std::max(std::abs((p.x >> 4) - cx), std::abs((p.z >> 4) - cz)) <= 7) return .02;
        if (local(cx) >= kUsed || local(cz) >= kUsed) return 0;
        const auto it = squares.find(square(cx, cz));
        if (it == squares.end()) return 1. / 3 / (kUsed * kUsed + 60);
        return it->second.bastion ? 0 : 1. / 3 / (kUsed * kUsed - it->second.seen + 60); // Some squares are empty.
    }

    std::unordered_set<std::uint64_t> looked;
    std::map<std::pair<int, int>, Square> squares;
    std::vector<BlockPos> places;
};

}
