#pragma once
// A stand-in for Minecraft, large enough to run the whole bot: walking,
// swimming, mining, items, screens, hunger and a few mobs. The survival rules
// are approximations. It proves nothing about hooks or memory layouts.
#include <array>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <random>
#include <string>
#include <unordered_map>
#include <set>
#include <vector>
#include "levibatone/sdk/Types.hpp"
#include "levibatone/sdk/world/Actor.hpp"

namespace sim {
using levibatone::sdk::BlockPos;
using levibatone::sdk::Vec2;
using levibatone::sdk::Vec3;

struct V { double x = 0, y = 0, z = 0; };
struct Box { double x0, y0, z0, x1, y1, z1; };
struct Stack { std::string item; int count = 0; int worn = 0; };

struct Body {
    V at, speed;            // at: middle of the feet
    double width = .6, height = 1.8, fallen = 0;
    bool grounded = false, bumped = false;
};

struct Entity : levibatone::sdk::Actor {
    int type = 0, age = 0, cooldown = 0, panic = 0, immune = 0, fuse = 0;
    bool angry = false; // a neutral mob that was hit
    bool thrown = false; // by the player, with Q
    double health = 10, heading = 0, rise = .5; // how far a blaze stays below the player's eyes
    Stack stack;
    Body body;
};

enum class Screen { None, Inventory, Table, Furnace, Other };

enum Type { ItemType = 64, PlayerType = 319, Chicken = 4874, Cow = 4875, Pig = 4876, Sheep = 4877,
            Zombie = 199456, Skeleton = 1116962, Spider = 264995, Creeper = 2849, Enderman = 2854, ZombiePigman = 68388,
            Blaze = 2859, WitherSkeleton = 1116976, SmallFireball = 4194398, Silverfish = 264999, EyeOfEnder = 70,
            EnderDragon = 2869, EnderCrystal = 71, PlayerArrow = 4194384, BreathCloud = 95, DragonFireball = 4194383 };

struct Spawner { BlockPos at; int delay = 40; int type = Blaze; };

struct Dragon {
    enum Phase { Circling, Strafe, Charge, Approach, Scanning, Flaming, Dying, Dead } phase = Circling;
    int clock = 0, breaths = 0, alone = 0;
    double angle = 0, height = 80, facing = 0, taken = 0;
    V target;
    Entity* healer = nullptr;
    bool sitting() const { return phase == Scanning || phase == Flaming; }
};

struct Furnace { Stack input, fuel, output; int burning = 0, cooking = 0; };

struct Line { int tick; std::string text; };

class Game {
public:
    static constexpr int Bottom = -64, Top = 320;
    struct Chunk { std::array<std::uint16_t, 16 * 16 * (Top - Bottom)> cells{}; };
    using Generator = std::function<void(Chunk&, int chunkX, int chunkZ)>;

    explicit Game(unsigned seed = 1);
    ~Game();

    // World. Chunks appear on first use within the loaded radius.
    std::string at(BlockPos p);
    void put(BlockPos p, const std::string& name);
    void fill(BlockPos a, BlockPos b, const std::string& name);
    void update(BlockPos p, int delay = 1);      // re-evaluates falling and flowing blocks
    static std::uint16_t id(const std::string& name);
    static std::uint16_t& cell(Chunk& c, int x, int y, int z) { return c.cells[((y - Bottom) * 16 + z) * 16 + x]; }
    Generator generate;
    std::function<void(Game&, int chunkX, int chunkZ)> populate; // after a chunk was generated
    int loadedChunks = 5;
    int dimension = 0;                            // 1 is the Nether: a plain of netherrack unless set
    Generator elsewhere;                          // the dimension the player is not in

    // Player.
    void place(double x, double y, double z, float yaw = 0);
    void give(const std::string& item, int count = 1, int slot = -1);
    int count(const std::string& item) const;
    int add(Stack stack);                         // returns what did not fit
    BlockPos feet() const;
    bool holdsInput() const { return left || use || key; }
    levibatone::sdk::Player player;
    Body body;
    std::array<Stack, 36> slots;
    std::array<Stack, 4> armor;
    int selected = 0, hunger = 20;
    bool spawnersSeeEyes=true;   // the 16 blocks of a spawner: to the player's eyes, or to their feet
    double blazeWalk=.0518,blazeDrift=.0045; // what a blaze gains per tick on the floor and in the air
    bool thumb = false;                          // the player holds the jump button
    int hitch = 0;                               // every so many ticks the mod misses one
    bool healthKnown = true;                      // whether the mod can read it
    double health = 20, exhaustion = 0, saturation = 5;
    Screen screen = Screen::None;
    std::optional<BlockPos> screenBlock;
    std::map<std::array<int, 3>, Furnace> furnaces;
    int coalTicks = 1600;                         // one coal burns: exactly eight items

    // Entities.
    Entity& spawn(int type, V at, double health = 10);
    Entity& drop(V at, Stack stack);
    std::vector<std::unique_ptr<Entity>> entities;
    std::vector<Entity*> near(double range, int filter);
    std::vector<Spawner> spawners;
    std::optional<BlockPos> stronghold;           // where Eyes of Ender fly to
    int eyesThrown = 0;
    // The End, see End.inl.
    unsigned endSeed = 1;
    int endermen = 14;
    double dragonWidth = 5, wings = .5;           // of the body a sword can hit; how hard the wings push
    double arrowFall = .05, breath = 4;           // per tick; damage per second in its breath
    BlockPos endPortal{};
    Dragon dragon;
    int arrowsShot = 0, arrowsLanded = 0, crystalsShot = 0, landings = 0, fireballs = 0, rammed = 0, stared = 0, dragonsKilled = 0;
    int thrown = 0, returned = 0;   // items thrown away with Q, and how many of them the player picked up again
    int stackDrop = 2;              // what Ctrl+Q throws: the whole stack, one thing (1) or nothing (0)
    bool control = false;
    double lowestThrow = 1e9, highestThrow = -1e9; // how deep down something was thrown away
    double throwSpeed = .3;         // not known for sure on a phone
    bool won = false;
    void buildEnd();
    // Death ends the run, or the player wakes up at the start again and everything lies where it happened.
    bool respawns = false;
    int deaths = 0;
    int toolsBroken = 0;
    std::optional<V> start;                       // where the player wakes up, by default the first place
    bool monsters = false;                        // appear in the dark, 24 blocks away or more
    bool darkKnown = true; // the byte of the dimension that tells how dark the sky is can be read
    int darken() const;    // 0 at noon to 11 at night, as the game works it out
    bool night() const { return tick % 24000 > 13000 && tick % 24000 < 23000; }

    // Time. One step is 50 ms of game time.
    void command(const std::string& text);
    void step();
    bool run(double seconds, const std::function<bool()>& until);
    int tick = 0, clockReads = 0;
    double seconds() const { return tick / 20.; }

    // What happened.
    std::vector<Line> log;
    bool said(const std::string& text, int since = 0) const;
    void wear(int uses);          // of the tool in the hand
    std::vector<std::string> damage;
    bool dullSpear = false;       // thrusts that hit nothing
    std::set<std::string> unknownRecipes;
    int strikes = 0, spearReady = 0, jabs = 0; // blows that landed; when the spear can be thrust again
    double slowest = 0;                           // processor milliseconds of the slowest bot tick
    double travelled = 0;
    int mined = 0, placed = 0, jumps = 0, trampled = 0;
    bool verbose = false;

    // Input as the launcher bridge sees it.
    bool left = false, leftEdge = false, use = false, useEdge = false;
    int key = 0, keyEdge = 0, slotKey = 0;
    bool absentAir = false;                       // ground that is not loaded looks like air instead of nothing
    int inputLag = 0;                             // ticks until a button reaches the game
    bool deadBucket = false;                      // the empty bucket takes nothing
    bool deadButtons = false;                     // a launcher that drops every press
    struct Transfer { std::string collection, item; int age = 0; } transfer;
    int openedAt = 0;

    struct Hit { BlockPos cell{}; int face = -1; double distance = 1e9; Entity* entity = nullptr; bool block = false; };
    Hit look(double reach);
    std::optional<BlockPos> lookAtLiquid(double reach);

private:
    Chunk* chunk(int cx, int cz, bool force);
    std::uint16_t raw(BlockPos p, bool force = false);
    void setRaw(BlockPos p, std::uint16_t id);
    void stepWorld();
    void stepPlayer();
    void stepScreen();
    void stepHands();
    void stepEntities();
    void stepSpawns();
    void stepNether();
    void stepSpawners();
    void stepEye(Entity& e);
    std::vector<V> fallen;                        // eyes that did not break
    void openEnd(BlockPos frame);
    void enterEnd();
    void stepEnd();
    void stepDragon(Entity& e);
    void stepArrow(Entity& e);
    void stepCloud(Entity& e);
    void shootBow(int ticks);
    void burst(const V& at, double power, const std::string& why);
    int drawn = 0;                                // ticks the bow has been held
    void stepBlaze(Entity& e);
    void stepFireball(Entity& ball);
    BlockPos landing(int x, int z);
    bool hurt(double amount, const std::string& why); // False while still immune from the last hit.
    int hurtAt = -100; double hurtBy = 0;
    bool guarded(V from);                         // by a shield held up towards it
    int crouched = 0;
    void breakBlock(BlockPos p);
    bool useOn(const Hit& hit);
    bool light(BlockPos p);
    void travel();
    void takeAlong(int to);                       // things lying about stay in their dimension
    void die();
    void respawn();
    V collide(const Box& box, V d);
    void slide(Body& body, double stepUp, bool careful);
    bool touches(const Body& body, const std::function<bool(const std::string&)>& test);
    bool free(const Box& box);
    V current(const Box& box);
    bool currents = true;        // liquids push whatever is in them
    bool clear(V from, V to);
    bool openSky(BlockPos p);
    std::vector<Box> solids(const Box& area);

    std::unordered_map<std::uint64_t, std::unique_ptr<Chunk>> chunks, chunksElsewhere;
    std::optional<V> portalElsewhere;             // where the portal used last leads back to
    std::optional<V> arrival;                     // in the dimension the player is in
    std::array<std::vector<std::unique_ptr<Entity>>, 2> lying;
    struct { decltype(chunks) ground; Generator generate; std::function<void(Game&, int, int)> populate; std::vector<Spawner> spawners; } home; // while in the End
    int inPortal = 0, loading = 0, down = 0;      // ticks
    std::multimap<int, BlockPos> updates, fires;
    std::map<std::array<int, 3>, int> levels;     // flowing liquids; sources have none
    std::mt19937 random;
    int jumpDelay = 0, useDelay = 0, eating = 0, breakDelay = 0, burning = 0, air = 300;
    double progress = 0, generating = 0;
    std::optional<BlockPos> digging;
    struct Buttons { bool left = false, leftEdge = false, use = false, useEdge = false; };
    std::deque<Buttons> sent;
    alignas(16) std::array<std::byte, 0x180> dimensionBytes{};
    friend const void* lookupBlock(const levibatone::sdk::BlockSource*, const BlockPos&);
};

extern Game* game;

}
