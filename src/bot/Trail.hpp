#pragma once
#include <algorithm>
#include <cstdlib>
#include <optional>
#include <vector>
#include "World.hpp"

namespace levibatone::bot {

// The way walked since the portal, without its loops: the surest way back there.
class Trail {
public:
    static constexpr int kStep = 12;           // blocks between two marks
    static constexpr std::size_t kMost = 2048; // about 24 kilometres

    void start(const BlockPos& at) { marks.assign(1, at); }
    void clear() { marks.clear(); }
    bool empty() const { return marks.empty(); }
    std::size_t size() const { return marks.size(); }
    const BlockPos& origin() const { return marks.front(); }

    // Now and then, with where the player stands.
    void mark(const BlockPos& at) {
        if (marks.empty()) return start(at);
        const auto apart = [&](const BlockPos& p) { return std::max(std::abs(p.x - at.x), std::abs(p.z - at.z)); };
        // Here before: what came in between was a detour.
        for (std::size_t i = 0; i < marks.size(); ++i)
            if (apart(marks[i]) <= kStep / 2 && std::abs(marks[i].y - at.y) <= 3) { marks.resize(i + 1); return; }
        const auto& last = marks.back();
        if (apart(last) >= 64) return start(at); // Not on foot.
        if ((apart(last) >= kStep || std::abs(last.y - at.y) >= kStep) && marks.size() < kMost) marks.push_back(at);
    }
    // Where to go for the next stretch of the way back, `far` marks on; nothing at its end.
    std::optional<BlockPos> back(std::size_t far) const {
        if (marks.size() <= far + 1) return std::nullopt;
        return marks[marks.size() - 1 - far];
    }

private:
    std::vector<BlockPos> marks;
};

}
