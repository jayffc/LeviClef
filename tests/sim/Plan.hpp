#pragma once
#include "Game.hpp"
#include "bot/Bot.hpp"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <unistd.h>

namespace sim {

// A structure file, written the way the game exports one.
struct Plan {
    int sx, sy, sz;
    std::vector<std::string> cells;
    Plan(int x, int y, int z) : sx(x), sy(y), sz(z), cells(std::size_t(x) * y * z, "air") {}
    std::string& at(int x, int y, int z) { return cells[std::size_t(x) * sy * sz + y * sz + z]; }
    void fill(BlockPos a, BlockPos b, const std::string& name) {
        for (int x = a.x; x <= b.x; ++x) for (int y = a.y; y <= b.y; ++y) for (int z = a.z; z <= b.z; ++z) at(x, y, z) = name;
    }
    std::vector<std::uint8_t> file() const {
        std::vector<std::uint8_t> out;
        const auto number = [&](std::uint32_t v, int bytes) { for (int i = 0; i < bytes; ++i) out.push_back(v >> 8 * i & 255); };
        const auto text = [&](const std::string& t) { number(t.size(), 2); out.insert(out.end(), t.begin(), t.end()); };
        const auto tag = [&](int type, const std::string& name) { out.push_back(type); text(name); };
        std::vector<std::string> palette;
        std::vector<int> indices;
        for (const auto& name : cells) {
            auto found = std::find(palette.begin(), palette.end(), name);
            if (found == palette.end()) found = palette.insert(palette.end(), name);
            indices.push_back(int(found - palette.begin()));
        }
        tag(10, ""); tag(3, "format_version"); number(1, 4);
        tag(9, "size"); out.push_back(3); number(3, 4); for (int v : {sx, sy, sz}) number(v, 4);
        tag(10, "structure"); tag(9, "block_indices"); out.push_back(9); number(2, 4);
        for (bool first : {true, false}) { out.push_back(3); number(indices.size(), 4); for (int v : indices) number(first ? v : -1, 4); }
        tag(10, "palette"); tag(10, "default"); tag(9, "block_palette"); out.push_back(10); number(palette.size(), 4);
        for (const auto& name : palette) { tag(8, "name"); text("minecraft:" + name); out.push_back(0); }
        out.insert(out.end(), 4, 0);
        return out;
    }
    // Hands the plan to the bot, which will build it where the player stands.
    void command(Game& g) {
        const auto folder = std::filesystem::temp_directory_path() / ("bot-sim-" + std::to_string(getpid()));
        std::filesystem::create_directories(folder);
        const auto data = file();
        std::ofstream(folder / "plan.mcstructure", std::ios::binary).write(reinterpret_cast<const char*>(data.data()), std::streamsize(data.size()));
        levibatone::bot::Bot::get().setBuildDir(folder);
        corner = g.feet();
        g.command("build plan.mcstructure");
        g.run(.2, [] { return false; });
        std::filesystem::remove_all(folder);
    }
    // How many cells of the world differ from the plan.
    int wrong(Game& g) {
        int count = 0;
        for (int y = 0; y < sy; ++y) for (int x = 0; x < sx; ++x) for (int z = 0; z < sz; ++z)
            if (const auto there = g.at({corner.x + x, corner.y + y, corner.z + z}); there != at(x, y, z)) {
                ++count;
                if (g.verbose) std::printf("  %d %d %d: %s instead of %s\n", x, y, z, there.c_str(), at(x, y, z).c_str());
            }
        return count;
    }
    BlockPos corner{};
};

// Walls with a doorway and a window under a flat roof: 71 blocks.
inline Plan hut() {
    Plan plan(5, 4, 5);
    plan.fill({0, 0, 0}, {4, 2, 4}, "cobblestone"); plan.fill({1, 0, 1}, {3, 2, 3}, "air");
    plan.fill({0, 0, 2}, {0, 1, 2}, "air"); plan.at(4, 1, 2) = "glass";
    plan.fill({0, 3, 0}, {4, 3, 4}, "oak_planks");
    return plan;
}

}

