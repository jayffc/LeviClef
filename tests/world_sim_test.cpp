// Ordinary survival tasks in generated natural worlds, one process per run.
//   natural_worlds                 every task in two worlds; all must succeed
//   natural_worlds TASK SEEDS      one task ("all" for every one) in more worlds, as a table
//   SIM_LAG=3 natural_worlds       buttons reach the game three ticks late
//   natural_worlds TASK SEED watch one run with the bot's messages and the terrain at the end
#include "sim/Game.hpp"
#include "sim/Nature.hpp"
#include "sim/Nether.hpp"
#include "sim/Stronghold.hpp"
#include "sim/Plan.hpp"
#include "bot/Bot.hpp"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <sys/wait.h>
#include <unistd.h>

using namespace sim;
using levibatone::bot::Bot;

namespace {

struct Task { const char* name; std::vector<Stack> kit; const char* command; const char* item; int want; double limit; const char* done = nullptr; };
const std::vector<Task> tasks{
    {"coal", {{"stone_pickaxe",1}}, "mine coal_ore 8", "coal", 8, 400},
    {"iron", {{"stone_pickaxe",1},{"cobblestone",32}}, "mine iron_ore 6", "raw_iron", 6, 600},
    {"diamond", {{"iron_pickaxe",1},{"iron_pickaxe",1},{"iron_sword",1},{"cobblestone",64},{"cooked_beef",16}}, "mine diamond_ore 3", "diamond", 3, 1200},
    {"logs", {}, "mine wood_log 10", "", 10, 300},
    {"stone", {{"wooden_pickaxe",1}}, "mine stone 20", "cobblestone", 20, 300},
    {"goto", {{"stone_pickaxe",1}}, "goto 140 -110", "", 0, 300},
    {"hands", {}, "goto -120 90", "", 0, 300},
    {"stone_pickaxe", {}, "supply stone_pickaxe 1", "stone_pickaxe", 1, 600},
    {"iron_pickaxe", {}, "supply iron_pickaxe 1", "iron_pickaxe", 1, 1800},
    // The same at night, with monsters; only when asked for by name.
    // Killed far from home after dark: the way back for the things.
    {"night_grave", {{"iron_sword",1},{"iron_pickaxe",1},{"shield",1},{"cobblestone",64},{"cooked_beef",12},{"iron_chestplate",1},{"iron_helmet",1},{"oak_log",16}}, "goto 240 -200", "", 0, 3000, "Your things are back"},
    // Endermen walk about after dark, and so does everything else.
    {"night_pearls", {{"iron_sword",1},{"shield",1},{"iron_helmet",1},{"iron_chestplate",1},{"iron_leggings",1},{"iron_boots",1},{"iron_pickaxe",1},{"cobblestone",64},{"cooked_beef",16}},
                     "hunt ender_pearl 6", "ender_pearl", 6, 1500},
    {"night_food", {{"iron_sword",1},{"shield",1},{"iron_helmet",1},{"iron_chestplate",1},{"iron_leggings",1},{"iron_boots",1},{"iron_pickaxe",1},{"cobblestone",64},{"cooked_beef",2},{"coal",8},{"furnace",1}},
                   "supply food 12", "", 0, 1500, "food reserve ready"},
    {"night_goto", {{"stone_sword",1},{"stone_pickaxe",1},{"cobblestone",32},{"cooked_beef",8}}, "goto 140 -110", "", 0, 400},
    {"night_logs", {{"stone_sword",1},{"stone_axe",1},{"cooked_beef",8}}, "mine wood_log 16", "", 16, 500},
    {"night_iron", {{"stone_sword",1},{"stone_pickaxe",1},{"cobblestone",32},{"cooked_beef",8},{"torch",16}}, "mine iron_ore 8", "raw_iron", 8, 700},
    // Long ones, with animals and monsters; only when asked for by name.
    {"nether_prep", {}, "netherprep", "", 0, 10800, "Nether supplies ready"},
    {"arrows", {{"diamond_pickaxe",1},{"iron_sword",1},{"iron_shovel",1},{"shield",1},{"iron_helmet",1},{"iron_chestplate",1},{"iron_leggings",1},{"iron_boots",1},{"cobblestone",64},{"stick",16},{"feather",16},{"cooked_beef",16},{"crafting_table",1}}, "supply arrow 64", "arrow", 64, 2400},
    {"portal", {{"diamond_pickaxe",1},{"iron_sword",1},{"flint_and_steel",1},{"shield",1},{"iron_helmet",1},{"iron_chestplate",1},{"iron_leggings",1},
                {"iron_boots",1},{"golden_boots",1},{"bucket",1},{"obsidian",10},{"cobblestone",64},{"cobblestone",32},{"cooked_beef",24},{"oak_log",24},{"torch",16}},
               "endprep", "", 0, 900, "Nether portal transition verified"},
    // The same without the obsidian: it has to make its own.
    {"obsidian", {{"diamond_pickaxe",1},{"iron_pickaxe",1},{"iron_sword",1},{"iron_shovel",1},{"flint_and_steel",1},{"shield",1},{"iron_helmet",1},{"iron_chestplate",1},
                  {"iron_leggings",1},{"iron_boots",1},{"golden_boots",1},{"bucket",1},{"cobblestone",64},{"cobblestone",64},{"cooked_beef",32},{"oak_log",24},{"torch",32}},
                 "endprep", "", 0, 3600, "Nether portal transition verified"},
    // From ready to go to the first sight of a fortress, and to all rods.
    {"fortress", {{"diamond_pickaxe",1},{"iron_sword",1},{"flint_and_steel",1},{"shield",1},{"bow",1},{"arrow",64},{"iron_helmet",1},{"iron_chestplate",1},{"iron_leggings",1},
                  {"iron_boots",1},{"golden_boots",1},{"bucket",1},{"obsidian",10},{"cobblestone",64},{"cobblestone",64},{"cooked_beef",40},{"oak_log",24},{"torch",32},{"iron_pickaxe",1}},
                 "endprep", "", 0, 9000, "Hunt: fortress in sight"},
    // Provisions from an empty inventory, also where there is hardly an animal.
    {"food", {}, "supply food 12", "", 0, 3600, "food reserve ready"},
    {"food_scarce", {}, "supply food 12", "", 0, 3600, "food reserve ready"},
    {"prep_scarce", {}, "netherprep", "", 0, 14400, "Nether supplies ready"},
    {"from_nothing", {}, "endprep", "", 0, 14400, "Nether portal transition verified"},
    // The whole game with one command, from an empty inventory to the credits.
    {"zero", {}, "beatgame", "", 0, 28800, "End exit: Overworld transition verified"},
    // The End portal, some hundred blocks away and below ground.
    {"stronghold", {{"diamond_pickaxe",1},{"iron_sword",1},{"iron_shovel",1},{"shield",1},{"bow",1},{"arrow",64},{"iron_helmet",1},{"iron_chestplate",1},{"iron_leggings",1},
                    {"iron_boots",1},{"ender_eye",16},{"ender_eye",4},{"cobblestone",64},{"cobblestone",64},{"cooked_beef",32},{"torch",32},{"iron_pickaxe",1}},
                   "stronghold", "", 0, 3600, "The End portal is open"},
    // The End, from the platform until the credits.
    {"dragon", {{"diamond_pickaxe",1},{"iron_sword",1},{"iron_shovel",1},{"shield",1},{"bow",1},{"arrow",64},{"iron_helmet",1},{"iron_chestplate",1},{"iron_leggings",1},
                {"iron_boots",1},{"cobblestone",64},{"cobblestone",64},{"cooked_beef",16},{"torch",32},{"iron_pickaxe",1}},
               "dragon exit", "", 0, 3600, "End exit: Overworld transition verified"},
    // The same where the game differs from what the bot expects: see below.
    {"dragon_rough", {{"diamond_pickaxe",1},{"iron_sword",1},{"iron_shovel",1},{"shield",1},{"bow",1},{"arrow",64},{"iron_helmet",1},{"iron_chestplate",1},{"iron_leggings",1},
                {"iron_boots",1},{"cobblestone",64},{"cobblestone",64},{"cooked_beef",16},{"torch",32},{"iron_pickaxe",1}},
               "dragon exit", "", 0, 3600, "End exit: Overworld transition verified"},
    {"hut", {{"cobblestone",64},{"oak_planks",40},{"glass",2},{"dirt",16},{"stone_pickaxe",1},{"stone_axe",1},{"stone_shovel",1}}, "build", "", 0, 900},
};

// What the seconds went into. Idle: on the spot with nothing in hand to do, which is what makes a player look lost.
struct Spent { double run = 0, walk = 0, dig = 0, place = 0, screen = 0, idle = 0, hurt = 0; };
struct Result { double seconds = 0, walked = 0, slowest = 0, health = 20; int mined = 0, got = 0; bool ok = false; char last[150]{}; Spent spent; };

void surroundings(Game& g) {
    const auto feet = g.feet();
    std::printf("at %.2f %.2f %.2f\n", g.body.at.x, g.body.at.y, g.body.at.z);
    for (const auto& s : g.slots) if (s.count) std::printf("  %d %s", s.count, s.item.c_str());
    for (const auto& s : g.armor) if (s.count) std::printf("  wears %s", s.item.c_str());
    std::puts("");
    for (auto* e : g.near(16, ItemType))
        std::printf("  item %s x%d at %.2f %.2f %.2f age %d\n", e->stack.item.c_str(), e->stack.count, e->body.at.x, e->body.at.y, e->body.at.z, e->age);
    for (int y = feet.y + 3; y >= feet.y - 4; --y) {
        std::printf("y%d\n", y);
        for (int z = feet.z - 4; z <= feet.z + 4; ++z) {
            for (int x = feet.x - 5; x <= feet.x + 5; ++x) {
                const std::string name(g.at({x, y, z}));
                const bool body = x == feet.x && z == feet.z && (y == feet.y || y == feet.y + 1);
                std::putchar(body ? '@' : name == "air" ? '.' : name == "water" ? '~' : name == "lava" ? '!' : name == "sand" ? ':' :
                             name == "gravel" ? ';' : name.find("ore") != name.npos ? 'O' : name.find("log") != name.npos ? 'L' : name[0]);
            }
            std::putchar('\n');
        }
    }
}

struct Clock {
    double health = 20;
    Spent spent; V at{}; std::size_t lines = 0; std::string doing = "start"; std::map<std::string, int> idle; int still = 0;
    std::map<std::string, double> struck; int quiet = 0, swings = 0; // hit while doing nothing about it
    void tick(Game& g) {
        const double moved = std::hypot(g.body.at.x - at.x, g.body.at.z - at.z), up = std::abs(g.body.at.y - at.y);
        at = g.body.at;
        quiet = moved > .06 || int(g.strikes) != swings ? 0 : quiet + 1; swings = int(g.strikes);
        if (g.health < health && quiet > 15) struck[(g.damage.empty() ? "?" : g.damage.back()) + (g.screen != Screen::None ? " at a screen, after: " : " after: ") + doing.substr(0, 60)] += health - g.health;
        spent.hurt += std::max(0., health - g.health); health = g.health;
        for (; lines < g.log.size(); ++lines) {
            doing = g.log[lines].text;
            for (auto& c : doing) if (std::isdigit(static_cast<unsigned char>(c))) c = '#';
        }
        double& into = g.screen != Screen::None ? spent.screen : g.use ? spent.place : g.left ? spent.dig : moved > .23 ? spent.run : moved > .04 || up > .04 ? spent.walk : spent.idle;
        into += .05;
        if (&into == &spent.idle) ++idle[doing.substr(0, 60)];
    }
};

Result run(const Task& task, unsigned seed, bool watch) {
    Game g(seed); g.verbose = watch;
    if (const char* lag = std::getenv("SIM_LAG")) g.inputLag = std::atoi(lag);
    if (std::getenv("SIM_ABSENT_AIR")) g.absentAir = true;
    if (const char* speed = std::getenv("SIM_THROW")) g.throwSpeed = std::atof(speed); // How far a phone throws is not known for sure.
    if (const char* set = std::getenv("SIM_SET")) g.command(std::string("set ") + set); // "huntAside false"
    const bool night = !std::strncmp(task.name, "night", 5);
    nature::enter(g, seed, task.done || night, std::strstr(task.name, "_scarce") != nullptr);
    if (night) g.tick = 13200;
    bool grave = !std::strcmp(task.name, "night_grave");
    if (grave) { g.respawns = true; if (const char* hour = std::getenv("SIM_HOUR")) g.tick = std::atoi(hour); }
    int slot = 0; for (const auto& stack : task.kit) g.give(stack.item, stack.count, slot++);
    const bool dragon = !std::strncmp(task.name, "dragon", 6);
    if (!std::strcmp(task.name, "dragon_rough")) {
        const auto roll = [&](int salt, int n) { return int(nature::mix(seed + 500, salt, 0, 0) >> 8) % n; };
        g.dragonWidth = roll(1, 2) ? 13 : 4; g.wings = roll(2, 3) * .5; g.inputLag = roll(3, 4); g.healthKnown = roll(4, 3) > 0;
        g.breath = 3 + roll(5, 4); g.arrowFall = .045 + roll(6, 3) * .005; g.endermen = 10 + roll(7, 25);
    }
    const bool whole = !std::strcmp(task.name, "zero"), hall = whole || !std::strcmp(task.name, "stronghold");
    if (whole) { nether::beyond(g, seed); g.endSeed = seed; g.respawns = true; }
    if (!std::strcmp(task.name, "fortress")) nether::beyond(g, seed);
    if (dragon) {g.endSeed=seed;g.monsters=false;g.buildEnd();g.place(100.5,49,.5);}
    if (hall || dragon || !std::strcmp(task.name, "night_pearls") || !std::strcmp(task.name, "night_food")) {
        for (auto& slot : g.slots) for (const auto& [end, n] : {std::pair{"_helmet", 0}, {"_chestplate", 1}, {"_leggings", 2}, {"_boots", 3}})
            if (slot.item.ends_with(end)) g.armor[std::size_t(n)] = std::exchange(slot, {});
        if (hall) {
        const auto roll = [&](int salt) { return int(nature::mix(seed + 3000, salt, 0, 0) >> 8); };
        const double angle = roll(1) % 6283 / 1000., far = 300 + roll(2) % 400;
        const BlockPos c{int(std::cos(angle) * far), roll(3) % 40 - 5, int(std::sin(angle) * far)};
        buildStronghold(g, c, {c.x + roll(4) % 80 - 40, c.y, c.z - 15 - roll(5) % 30}, nature::mix(seed, 9, 9, 9) & nature::mix(seed, 8, 8, 8) & nature::mix(seed, 7, 7, 7) & 0xFFF);
        }
    }
    std::string why;
    Clock clock; clock.at = g.body.at;
    const bool supply = std::strstr(task.command, "supply") || std::strstr(task.command, "hunt "), walk = !std::strncmp(task.command, "goto", 4), build = !std::strcmp(task.command, "build");
    Plan plan = hut();
    try {
        const bool whole = std::string(task.command) == "beatgame"; // It takes itself up again after a pause.
        if (build) plan.command(g); else g.command(task.command);
        g.run(task.limit, [&] { clock.tick(g);
                                     if (grave && std::hypot(g.body.at.x, g.body.at.z) > 280) { g.health = 0; grave = false; }
                                     return whole ? g.said(task.done) || g.said("Cannot get on without help") || (!g.log.empty() && g.tick - g.log.back().tick > 9000) : task.done ? g.said(task.done) || g.said("upply paused") || g.said("Stronghold paused") || g.said("Dragon paused") || g.said("End portal paused") || (!g.log.empty() && g.tick - g.log.back().tick > 9000) : supply ? g.count(task.item) >= task.want || g.said("Supply paused")
                                              : Bot::get().mode() == Bot::Mode::Idle; });
    } catch (const std::exception& e) { why = e.what(); }
    if (watch) {
        std::printf("  %d things thrown away, %d of them picked up again\n", g.thrown, g.returned);
        surroundings(g);
        std::printf("  carries, hunger %d, dimension %d:", g.hunger, g.dimension);
        for (const auto& slot : g.slots) if (slot.count > 0) std::printf(" %s x%d,", slot.item.c_str(), slot.count);
        for (const auto& slot : g.armor) if (slot.count > 0) std::printf(" worn %s,", slot.item.c_str());
        std::printf("\n");
        std::vector<std::pair<int, std::string>> worst;
        for (const auto& [what, ticks] : clock.idle) worst.emplace_back(ticks, what);
        std::sort(worst.rbegin(), worst.rend());
        for (const auto& [what, lost] : clock.struck) std::printf("  STILL %5.1f by %s\n", lost, what.c_str());
        for (std::size_t i = 0; i < worst.size() && i < 14; ++i) std::printf("  idle %6.1f s after: %s\n", worst[i].first / 20., worst[i].second.c_str());
    }
    Result r{g.seconds(), g.travelled, g.slowest, g.health, g.mined};
    r.spent = clock.spent;
    if (walk && !task.done) {
        int x = 0, z = 0; std::sscanf(task.command, "goto %d %d", &x, &z);
        r.got = std::abs(g.feet().x - x) + std::abs(g.feet().z - z);
        r.ok = why.empty() && r.got <= 1;
    } else if (build) {
        r.got = plan.wrong(g);
        r.ok = why.empty() && !r.got && Bot::get().mode() == Bot::Mode::Idle;
    } else {
        if (task.done) { r.ok = why.empty() && g.said(task.done); r.got = g.respawns ? g.deaths : r.ok; }
        else r.got = *task.item ? g.count(task.item) : g.count("oak_log") + g.count("birch_log");
        if (!task.done) r.ok = why.empty() && r.got >= task.want;
    }
    if (why.empty() && !g.log.empty()) why = g.log.back().text;
    if (!r.ok) std::snprintf(r.last, sizeof r.last, "%s", why.c_str());
    else if (!g.damage.empty()) std::snprintf(r.last, sizeof r.last, "%s", g.damage.back().c_str());
    return r;
}

void print(const Task& task, unsigned seed, const Result& r) {
    std::printf("%-14s world %-3u %-6s %6.1f s %5.0f m %4d mined, has %3d, health %2.0f, slowest tick %4.1f ms  %s\n", task.name, seed,
                r.ok ? "ok" : "FAILED", r.seconds, r.walked, r.mined, r.got, r.health, r.slowest, r.last);
    std::printf("%14s runs %.1f, walks %.1f, digs %.1f, places %.1f, screens %.1f, idle %.1f s, hurt %.0f\n", "", r.spent.run, r.spent.walk, r.spent.dig, r.spent.place, r.spent.screen, r.spent.idle, r.spent.hurt);
}

}

int main(int argc, char** argv) {
    const std::string only = argc > 1 ? argv[1] : "all";
    const unsigned seeds = argc > 2 ? unsigned(std::max(1, std::atoi(argv[2]))) : 2;
    if (argc > 3) {
        for (const auto& task : tasks) if (only == task.name) { print(task, seeds, run(task, seeds, true)); return 0; }
        return 2;
    }
    std::vector<std::pair<const Task*, unsigned>> jobs;
    for (const auto& task : tasks) if (only == "all" ? !task.done && std::strncmp(task.name, "night", 5) : only == task.name)
        for (unsigned seed = 1; seed <= seeds; ++seed) jobs.push_back({&task, seed});
    std::vector<Result> results(jobs.size());
    std::map<pid_t, std::pair<std::size_t, int>> running;
    std::fflush(stdout);
    for (std::size_t next = 0; next < jobs.size() || !running.empty();) {
        while (next < jobs.size() && running.size() < 4) {
            int ends[2]; if (pipe(ends)) return 2;
            const pid_t child = fork();
            if (child < 0) { std::perror("fork"); return 2; }
            if (!child) {
                const Result r = run(*jobs[next].first, jobs[next].second, false);
                _exit(write(ends[1], &r, sizeof r) == sizeof r ? 0 : 2);
            }
            close(ends[1]); running[child] = {next++, ends[0]};
        }
        const pid_t done = wait(nullptr);
        if (done < 0) return 2;
        const auto [job, end] = running[done];
        if (read(end, &results[job], sizeof(Result)) != sizeof(Result)) std::strcpy(results[job].last, "CRASHED");
        close(end); running.erase(done);
    }
    int failed = 0;
    for (std::size_t i = 0; i < jobs.size();) {
        const Task* task = jobs[i].first; int ok = 0, all = 0; double seconds = 0, slowest = 0, walked = 0; Spent sum;
        for (; i < jobs.size() && jobs[i].first == task; ++i, ++all) {
            slowest = std::max(slowest, results[i].slowest);
            if (results[i].ok) {
                ++ok; seconds += results[i].seconds; walked += results[i].walked;
                const Spent& s = results[i].spent;
                sum.run += s.run; sum.walk += s.walk; sum.dig += s.dig; sum.place += s.place; sum.screen += s.screen; sum.idle += s.idle; sum.hurt += s.hurt;
            } else print(*task, jobs[i].second, results[i]);
        }
        std::printf("%-14s %d of %d worlds, %.0f s on average, slowest tick %.0f ms", task->name, ok, all, ok ? seconds / ok : 0, slowest);
        if (ok) std::printf(" | %.0f m, runs %.0f, walks %.0f, digs %.0f, places %.0f, screens %.0f, idle %.0f s, hurt %.0f", walked / ok, sum.run / ok, sum.walk / ok, sum.dig / ok, sum.place / ok, sum.screen / ok, sum.idle / ok, sum.hurt / ok);
        std::puts("");
        failed += all - ok;
    }
    return failed ? 1 : 0;
}
