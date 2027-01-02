#pragma once

#include <atomic>
#include <chrono>
#include <filesystem>
#include <memory>
#include <mutex>
#include <optional>
#include <random>
#include <string>
#include <thread>
#include <vector>

#include "Smelt22.hpp"
#include "levibatone/sdk/Types.hpp"
#include "levibatone/sdk/world/Actor.hpp"
#include "Executor.hpp"
#include "AimController.hpp"
#include "SurvivalTasks.hpp"
#include "SupplySession.hpp"
#include "Pickup.hpp"
#include "FoodSearch.hpp"
#include "Foundry.hpp"
#include "FortressScan.hpp"
#include "EndPortal.hpp"
#include "StrongholdSurvey.hpp"
#include "PortalRoom.hpp"
#include "DragonFight.hpp"
#include "NetherPortal.hpp"
#include "InventoryPressure.hpp"
#include "Disposal.hpp"
#include "InventoryProbe.hpp"
#include "Pathfinder.hpp"
#include "RoutePlanner.hpp"
#include "BuildApproach.hpp"
#include "Tower.hpp"
#include "BlockScan.hpp"
#include "OreMap.hpp"
#include "Bunker.hpp"
#include "Trail.hpp"
#include "Combat.hpp"
#include "Night.hpp"
#include "PlacementProgress.hpp"

namespace levibatone::sdk { class ClientInstance; }
namespace levibatone::bot {

using sdk::BlockPos;

// Top-level bot orchestration: owns the active task (goto / mine), schedules
// A* calculations and mine scans on a worker thread, drives the executor on
// the game thread, and implements the command surface (#goto, #mine, ...).
class Bot {
public:
    enum class Mode { Idle, Goto, GotoBlock, Mine, Farm, Follow, Build, Explore };

    struct Message {
        std::string text;
        int ttlTicks = 200;
    };

    static Bot &get();

    // Game-thread entry points (called from the pre-tick hook).
    void onTick(sdk::Player *player);
    void onClientUiTick(sdk::ClientInstance* client);
    void onWorldLeft();

    // Command surface. Returns feedback lines for the HUD.
    std::vector<std::string> executeCommand(const std::string &line);

    void stop();
    void queueCommand(std::string command);
    void log(std::string text, int ticks = 200);

    Mode mode() const { return mMode; }
    std::string modeLabel() const;
    const Goal *goal() const { return mGoal ? &*mGoal : nullptr; }
    Executor::Snapshot executorSnapshot() const { return mExecutor.snapshot(); }
    bool executorHasPath() const { return mExecutor.hasPath(); }
    int minedCount() const { return mMinedCount; }
    int mineRemaining() const { return mMineRemaining; }
    std::vector<Message> messages();
    std::vector<std::string> uiDiagnostics();
    std::string miningTarget() const;
    void setBuildDir(const std::filesystem::path &dir) { mBuildDir = dir; }

private:
    Bot() = default;
    std::mutex mV23TickMutex;
    std::chrono::steady_clock::time_point mV23LastTick{},mV23LastUi{};
    std::thread::id mV23TickThread;
    bool mV23NativeTried=false,mV23UiPulseLogged=false;
    int mV23CraftNativeWait=0;
    std::string mV24LastUi="not started";
    std::string mV30LastUiFailure="none";
    bool mV24SkipNativeRecipe=false;


    void tickImpl(sdk::Player *player);
    int oreRadius() const;
    std::optional<std::vector<BlockPos>> knownOres(const BlockPos &feet);
    bool mineInReach(sdk::Player *player);
    std::vector<Pathfinder::Shun> wideBerth(sdk::Player *player) const;
    void keepAway(sdk::Player *player);
    std::vector<Pathfinder::Shun> mBerth; int mBerthTicks=0; // monsters the present route goes around
    std::optional<BlockPos> mBerthAt;int mBerthHere=0,mBerthPause=0; // in vain at this place
    void carryOn(sdk::Player *player);
    bool digAhead(sdk::Player *player, const Path &path);
    void tickDirectBreak(sdk::Player *player);
    static std::shared_ptr<const Path> unobstructed(std::shared_ptr<const Path> path);
    void requestPath(sdk::Player *player);
    bool nextExploreDirection();
    RoutePlanner mRoutePlanner;
    int mExploreFailures = 0;
    void adoptPendingPath();
    void requestScan(const BlockPos &feet);
    void adoptPendingScan(const BlockPos &feet, sdk::Player *player);
    void pickScanGoal(const std::vector<BlockPos> &matches, const BlockPos &feet);
    void updateFollowGoal(sdk::Player *player);
    void onPathFinished(sdk::Player *player);
    bool blacklisted(const BlockPos &pos) const;
    bool barred(const BlockPos& pos) const;          // failed under the pick, or in a dangerous place
    bool secondLook(const BlockPos& feet);           // at what was skipped from elsewhere
    sdk::Vec3 restingEye(sdk::Player* player) const; // where the eye is once the sliding is over
    float mSlideX=0,mSlideZ=0,mWasX=0,mWasZ=0;       // moved since the last tick, whatever that one did
    void beginDirectBreak(const BlockPos &pos);
    v12::Requirement breakRequirement(const BlockPos&) const;
    bool beginTerrain14(sdk::Player*,const BlockPos&);
    bool clearV36Cover(sdk::Player*,const BlockPos&);
    bool goToSeen(sdk::Player*);
    bool beginV16Explore(sdk::Player* player);
    void trackV36RouteProgress(const BlockPos& feet);
    void rememberV36Station(const BlockPos& position,const std::string& item);
    std::optional<Goal> mV36RouteGoal;
    double mV36BestRouteDistance=0;
    std::vector<std::pair<BlockPos,BlockPos>> mV36BlockedEdges;
    std::vector<std::pair<BlockPos,std::string>> mV36Stations;
    bool mRecoveringPortableStation=false;
    void retryV16Route(sdk::Player* player, const std::string& reason, std::optional<Executor::BlockedEdge> blocked = {});
    bool mV16Explore=false;
    int mV16PathDelay=0;
    std::vector<BlockPos> mV16Visited;
    int mExploreHeading=-1; // which way it goes to look for ore
    std::optional<BlockPos> mV16AvoidStart,mV16AvoidDest;
    bool mV16InventoryAuto=true;
    OreMap mOres;
    bool mDugAhead=false; int mDigAheadPause=0; float mTickMoved=0,mTickStepX=0,mTickStepZ=0;
    int mOutOfSight=0; std::optional<BlockPos> mOutOfSightOf; // looked for again from another place
    bool mV14RouteDig=false,mLooseAbove=false;
    int mV14RouteBlocks=0;BlockPos mV14RouteFrom{};
    struct RouteEdit { BlockPos at; int times; };
    std::vector<RouteEdit> mRouteEdits; // blocks placed or dug on the way to the goal
    bool goingInCircles(sdk::Player*,const BlockPos& edited);
    std::optional<BlockPos> mV14EdgeDest;

    // Builder (.mcstructure) state machine.
    struct BuildCell {
        BlockPos pos;
        std::string name; // full name incl. namespace, or "minecraft:air"
        bool clearing = false; // not part of the plan, only in the way
    };
    bool loadBuild(const std::string &file, const BlockPos &origin, std::vector<BuildCell>& cellsOut);
    void beginMovementTask();
    void beginBuild(std::string name, std::vector<BuildCell> cells);
    void tickBuild(sdk::Player *player);
    bool directBreakInReach(sdk::Player *player, const BlockPos &target);

    bool mCrystalAimActive=false,mCrystalAimBow=false;
    int mCrystalAimTicks=0;
    AimController mCrystalAim;
    std::optional<sdk::Vec3> mCrystalAimAnchor,mCrystalAimTarget;
    bool tickCrystalAim(sdk::Player*,int dimension);
    EyeSurvey mEyeSurvey;
    endportal::RingSurvey mRingSurvey;
    std::optional<BlockPos> mSurveyEndCenter;
    void tickEndRingSurvey(sdk::Player*,int dimension);
    bool mEyeThrowQueued=false,mEyeThrowRelease=false,mStrongholdTravelling=false,mStrongholdLateral=false;
    std::chrono::steady_clock::time_point mEyeThrowDeadline{};
    int mSurveySide=1;
    AimController mEyeThrowAim;
    std::optional<sdk::Vec2> mEyeThrowLook;
    std::optional<BlockPos> mEyeThrowStand;
    void tickEyeSurvey(sdk::Player*,int dimension);

    std::mutex mCommandMutex;
    std::vector<std::string> mCommands;
    bool mDebugRequested = false;
    int mRouteFailures = 0;
    Mode mMode = Mode::Idle;
    std::optional<Goal> mGoal;
    std::string mMineTarget,mFarmCrop;
    // The cell just harvested, until its seed is placed or given up on.
    std::optional<BlockPos> mReplant;
    int mReplantWait = 0;
    std::string mReplantNote;
    void finishCrop(const BlockPos&);
    bool tickReplant(sdk::Player*);
    int mMineRemaining = 0;
    int mMinedCount = 0;
    int mSecondLook = -1;                            // blocks mined at the last second look
    int mMineScanCooldown = 0;
    int mFollowRefreshCooldown = 0;
    void *mFollowTarget = nullptr;
    std::string mFollowName;
    std::optional<sdk::Vec3> mLastTickPosition;
    int mExploreTries = 0;
    std::vector<BlockPos> mBlacklist;
    std::optional<BlockPos> mDirectBreakTarget;
    int mDirectBreakTicks = 0;
    int mV6AimWaitTicks = 0;
    AimController mV7Aim;
    bool mV10Finish = false;
    bool mV10PressLogged = false;
    sdk::Player* mV13CommandPlayer=nullptr;
    bool mV13Live=false, mV13ProbeOk=false;
    v13::Snapshot mV13Inventory;
    std::string mV13Drop;
    int mV13DropBaseline=-1;
    bool refreshV13(sdk::Player* player,std::string& error);
    v12::Hotbar mV12Hotbar{};
    v12::Stock mV12Stock;
    bool mV12AutoTool=false, mV12Selected=false;
    int mV12ToolDelay=0, mV12Slot=0, mV12UiWait=0;
    int mV12Fight=0, mV12FightDelay=0;
    bool mV12FightHeld=false;
    void tickV12Input();
    bool mV11Primed = false, mV11StartSeen = false;
    int mV11Warmup = 0, mV11HeldTicks = 0, mV11Retries = 0;
    int mSilentHolds = 0; // Full holds in a row in which the game never began to break.
    void stopWithoutInput(const char* what);
    std::uint32_t mV11StartBaseline = 0;
    int mV17AimFailures = 0;
    int mV17AimStableTicks = 0;
    int mV18Elapsed=0, mV18Failures=0;
    int mV19AimTicks=0, mV19Settle=0;
    std::optional<PlaceTask> mV19TorchSupport;
    bool mPlaceReselected=false;
    bool tickInventoryPressure(sdk::Player*,const std::string&,bool hotbarOnly);
    inventorypressure::Discard mDiscard;
    int mDiscardSurprises=0;
    AimController mDiscardAim;
    std::optional<v12::Stock> mOwnedBefore; // when the command was given: not the bot's to drop
    std::optional<float> mDiscardHeading; // of the last throw
    int mPressurePoll=0;
    // Throwing junk away in good time, before the bag is full.
    bool mTidying=false;
    int mTidyPoll=0;
    std::string mLastBrought; // to the hotbar
    std::string mTidyItem; // on its way to the hotbar
    bool tickTidy(sdk::Player*);
    // Where things are thrown so that they do not come back: into lava or water nearby, or else
    // into a hole that is closed afterwards.
    struct Dump {
        disposal::Place place;
        enum class Stage { Go, Ready } stage=Stage::Go;
        int ticks=0,idle=0,slips=0;
        int shifts=0;bool proven=false;                   // seen to land where it should
        int seen=-1;                                      // the last tick it was looked after
        int room=-1,stale=0;                              // most free slots so far, and since when
        float pitch=0;                                    // corrected by what was seen
        std::string wanted;bool pressing=false,hotbarOnly=false; // the bag is full: a slot for this one first
    };
    std::optional<Dump> mDump;int mNoDump=0;
    // Whether throwing on the ground helps at all: what was thrown, and what the bag held before.
    struct Thrift { int thrown=0,held=0;BlockPos at{}; } mThrift;
    int mNoThrow=0,mVain=0;                               // nothing is thrown away for so long; throws in a row that freed nothing
    int mStackDrops=0,mStackMisses=0; // Ctrl+Q: 0 not tried yet, 1 throws the whole stack, -1 does not
    bool thrownForNothing(sdk::Player*,int count);
    std::vector<BlockPos> mBadDumps;
    std::vector<BlockPos> mHeaps;                         // where things thrown away lie about: routes go around
    // Never while mining or on the way: into lava in the Nether and where obsidian is made, on
    // the surface while hunting or when the full bag brought the bot up there. `pressed`: something needs a slot.
    enum class Waste { No, Lava, Open };
    Waste wasteHere(sdk::Player*,bool pressed)const;
    int mNextClimb=0;                                     // the tick from which it may come up again
    int mClearOut=0,mClimbs=0;                            // came up to empty the bag, for that many ticks; how often without success
    bool climbOut(sdk::Player*);
    bool atTheOre(sdk::Player*);                          // within reach, being broken or lying there: now it needs a slot
    bool beginDump(sdk::Player*,Waste,double within=400);
    bool tickDump(sdk::Player*);
    bool dumpMissed(sdk::Player*);
    void leaveDump(sdk::Player*,int pause,const char* why=nullptr);
    std::optional<v12::Stock> keptStock(bool meat=false)const;
    bool mPortalRested=false; // before going through
    std::optional<inventorypressure::Candidate> pickDiscard(const std::string& wanted,inventorypressure::Last& last)const;
    std::optional<BlockPos> mDiscardPlace;
    // Thrown away, and not to be collected again. The actor is only compared, never used.
    struct Debris { void* actor; sdk::Vec3 at; int ticks; };
    std::vector<Debris> mDebris;
    std::vector<void*> mLyingBefore; // on the ground when Q was pressed
    int mDebrisWatch=0;
    void beginDebrisWatch(sdk::Player*);
    void tickDebrisWatch(sdk::Player*);
    bool thrownAway(void* actor,const sdk::Vec3& at)const;
    bool tickEating(sdk::Player*);
    bool mEatHeld=false;
    AimController mEatAim;
    int mEatCooldown=20,mEatTicks=0,mEatBefore=0;
    std::string mEatItem,mEatTransfer;
    bool recoverHuntRoute(sdk::Player*,const std::string&);
    // Looking for, chasing and collecting from animals or monsters.
    struct Hunt {
        bool side=false;                    // the one it is after is not what the hunt is for
        enum class Leg { Search, Prey, Loot };
        Leg leg=Leg::Search;                 // what the current walk is for
        int idle=0;                          // ticks since the last gain
        int ticks=0,owned=-1,failures=0;     // failures in a row
        int legTicks=0,stall=0;double nearest=0;
        void* actor=nullptr;                 // the prey; identity comparison only, never dereferenced
        bool alive=false,pressed=false,detour=false;
        int hits=0,chase=0,wait=0,settle=0,stuck=0;
        int heading=-1;
        std::optional<BlockPos> center,aim;int view=0,look=0,aimLegs=0,aimNear=0;double aimWorth=0; // a search for a fortress: where it began, where it goes, legs that led no nearer to that
        std::vector<BlockPos> refused,track; // no use going there (again); where it has been on the way to `aim`
        std::optional<BlockPos> drop;int dropTicks=0;
        std::vector<BlockPos> visited;
        struct Shunned { void* actor; BlockPos at; int until; }; // cannot be got at
        std::vector<Shunned> shunned;int clock=0;
        std::optional<FortressScan> scan;    // blazes live in a fortress
        std::vector<FortressScan::Spot> fortress;
        bool combed=false;                   // all of it that is known has been seen, and no spawner
        bool climbing=false;                 // out of the ground, to where the animals are
        int camp=0;                          // ticks spent waiting at a spawner
        int apart=0;                         // until then no chase after what nobody can walk to
    } mHunt;
    struct Prey { void* actor; sdk::Vec3 at; float flat; bool side=false,hostile=false; }; // side: not what the hunt is for
    std::vector<HuntTarget> sideline(sdk::Player*)const;
    HuntTarget huntProfile(sdk::Player*)const;
    std::optional<Prey> findPrey(sdk::Player*,const HuntTarget&);
    std::optional<sdk::Vec3> huntDrop(sdk::Player*);
    bool preyInReach(sdk::Player*,const Prey&)const;
    void shunPrey(void* actor,const BlockPos&);
    bool chasePrey(sdk::Player*,const Prey&,const HuntTarget&);
    void lookForFortress(sdk::Player*);
    const FortressScan::Spot* nextFortressSpot(const BlockPos& here);
    NetherMap mNether;                       // what has been seen of it, as long as the world is open
    void beginHuntLeg(sdk::Player*,const Goal&,Hunt::Leg);
    void endHuntLeg(sdk::Player*);
    bool tickHuntLeg(sdk::Player*);
    bool pauseHunt(sdk::Player*,const std::string& why,bool searched=false);
    bool mHuntTravelling=false;
    // To the stronghold and into the room of its portal, see PortalRoom.hpp.
    struct Seek {
        enum class Leg { Open, Side, Go, Fetch, Room };
        Leg leg=Leg::Go;
        int clock=0,failures=0,cancelled=0,settle=0,wait=0,eyes=0,side=1,turn=0;
        bool thrown=false,refined=false,leaveSpawner=false,direct=false;
        std::uint64_t seen=0;
        std::optional<BlockPos> place,detour;        // where to look next, and a way around
        std::optional<endportal::RingScan> scan;
    } mSeek;
    std::vector<BlockPos> mLookedAt;                 // no portal in the ground around these
    std::optional<EyeSurvey::Result> mEyeFlight;     // of the last eye thrown
    std::optional<sdk::Vec3> mEyeEnd;
    bool mOnward=false;                              // after the supplies, on to the stronghold
    // A task that came to a halt is taken up again without the player.
    struct Rescue {
        int still=0,tries=0,heading=0;  // ticks at a standstill; attempts since the last gain
        bool walking=false,off=false;   // on the way to another place; the player does something else
        std::string next;               // instead of `resume`
        std::optional<BlockPos> to;     // there first
        int clearing=0;                 // ticks spent there emptying the bag
        std::optional<BlockPos> mouth;  // where it came out into the open, and goes back in
    } mRescue;
    bool tickRescue(sdk::Player*);
    // The player died: what they carried lies there. The bot goes back for it, then on with the task.
    struct Fall {
        bool dead=false,fetching=false;
        std::optional<BlockPos> place;int dimension=-1;
        int zero=0,tries=0,walks=0,still=0; // ticks without health; deaths on the way back; attempts to get there; ticks idle
        std::string next;                   // the task, when it was no preparation
        std::vector<BlockPos> left;         // out of reach
        std::optional<BlockPos> last;       // walked to last
        bool arming=false;int armed=0,armTicks=0; // a pickaxe and a sword of stone first
        SupplySession session;              // waits meanwhile
        bool cheap=false;                   // nothing was lost that is hard to come by
        bool open=false;int rises=0;            // it lies under the open sky; climbs up there on the way
        int nights=0,hiding=0;                  // waited for the day; ticks spent on looking for a place to
        std::optional<sdk::Vec3> afloat;int swum=0; // something drifting on the water, and ticks spent on getting there
        bool errand=false;                  // nobody died: only on the way to `place`, then `next`
    } mFall;
    std::optional<sdk::Vec3> afloat(sdk::Player*,const BlockPos& around)const;
    bool mPrecious=true;                    // what it carried when it was last seen alive is worth a walk
    std::optional<BlockPos> mEndOpenAt;     // beside the End portal that was opened
    std::vector<BlockPos> mEndTried;        // the frame, and where it could not be seen from after all
    bool mEndDig=false;                     // no way to a frame but through what the bot placed itself
    std::vector<BlockPos> mEyesSet;         // frames that got an eye from the bot: those need no other
    bool tickStandstill(sdk::Player*);
    std::optional<BlockPos> mStillAt;unsigned mStillLogged=0;int mStillTicks=0;
    std::atomic<unsigned> mLogged{0};       // messages so far
    bool tickDeath(sdk::Player*,int dimension); // true while the player is dead
    bool tickFall(sdk::Player*);
    bool canHeal(sdk::Player*);        // it has a meal, or needs none
    int mRestMore=0,mRestPause=0;      // rests prolonged in a row; ticks until the next one of its own accord
    std::optional<BlockPos> mThrownAt;int mThrownHere=0,mCrowded=0;bool mThrowCramped=false; // things thrown away without room to show for it
    bool mBeat=false;                                // and through the portal, to the dragon, and home
    // The dragon, see DragonFight.hpp.
    struct DragonHunt {
        enum class Leg { Island, Spot, Home, Under, Exit };
        enum class Bow { Rest, Raise, Draw };
        struct Pillar { sdk::Vec3 at; int misses=0,spots=0; bool caged=false,given=false; };
        Leg leg=Leg::Home;
        Bow bow=Bow::Rest;
        int clock=0,failures=0,wait=0,draw=0,swing=0,stroke=0;
        int unseen=0,still=0,settled=0;              // ticks without the dragon; that it has sat; since it left
        int landings=0;
        std::uint64_t watched=0;
        int crowded=0;                               // ticks that an enderman has been beside the player
        bool met=false,exit=false,resting=false,pressed=false,told=false;int starving=0;
        std::uint64_t seen=0;
        std::optional<sdk::Vec3> body;               // of the dragon
        sdk::Vec3 speed{};
        std::optional<int> top;                      // of the pillar in the middle
        std::vector<sdk::Vec3> clouds,balls;         // its breath: on the ground, and in the air
        std::vector<Pillar> pillars;
        std::optional<sdk::Vec3> target;
        std::optional<BlockPos> spot,hole,escape;    // to shoot from; to heal in; out of the breath
        std::vector<BlockPos> columns,bad;           // still to look at; not from there again
        bool searched=false,hiding=false;
        int calm=0;                                  // ticks that it has been flying about again
        int zero=0;                                  // the correction that hit last
    } mDragon;
    bool tickDragon(sdk::Player*);
    bool tickDragonLeg(sdk::Player*);
    bool recoverDragonRoute(sdk::Player*,const std::string&);
    void beginDragonLeg(sdk::Player*,const Goal&,DragonHunt::Leg);
    bool pauseDragon(const std::string&);
    bool awayFromDragon(sdk::Player*)const;          // so whatever has just struck was something else
    void watchDragon(sdk::Player*);
    bool guardDragon(sdk::Player*);                  // each tick, before eating, resting or fighting anything else
    bool leaveBreath(sdk::Player*);
    bool inBreath(const sdk::Vec3&,float reach)const;
    std::vector<sdk::Vec3> mBreath;                  // where it is about to come down
    bool strikeDragon(sdk::Player*);
    bool healInHole(sdk::Player*);
    bool mayCharge(sdk::Player*)const;               // and throw the player off the island
    bool shootCrystals(sdk::Player*);
    bool leaveEnd(sdk::Player*);
    enum class Volley { Busy, Shot, Unable };
    Volley shootAt(sdk::Player*,sdk::Vec2 look,float within);
    void lowerBow();
    int inHand(const std::string& item);             // its hotbar slot; asks for it if it is in the bag
    std::vector<Pathfinder::Shun> mRoomDangers;      // lava in the portal room
    int mEndRaise=0,mEndRounds=0;                    // blocks to stand on for looking over the frames
    BlockPos mEndTower{};
    void raiseAtPortal(sdk::Player*);
    bool roaming()const;                             // a waiting step that walks about by itself
    bool tickSeek(sdk::Player*);
    bool tickSeekLeg(sdk::Player*);
    void beginSeekLeg(sdk::Player*,const Goal&,Seek::Leg);
    bool recoverSeekRoute(sdk::Player*,const std::string&);
    bool pauseSeek(const std::string&);
    void throwEye(sdk::Player*,int eyes);
    void enterPortalRoom(sdk::Player*);
    // Making obsidian, see Foundry.hpp.
    struct Cast {
        enum class Leg { Search, Water, Lava, Stand, Shop };
        Leg leg=Leg::Search;
        int clock=0,ticks=0,wait=0,gather=0,had=0;   // ticks: at the job in hand; gather: left to wait for what was mined
        int searches=0,failures=0,look=0;
        std::uint64_t seen=0;                        // the last tick it had the hands for itself
        bool sent=false,digging=false,breaking=false; // the bucket was used; the button is held; on obsidian
        bool lava=false;int count=0;std::string used; // what the search is for; the bucket used last, and how many there were
        std::optional<BlockPos> job,dug;             // the cell to dip into, and the one being dug
        std::vector<BlockPos> badCells,badStands,badSites,badPools,visited;
        std::optional<BlockPos> filling;const void* block=nullptr;int refused=0; // the bucket was just dipped in there; what that was; springs in vain
    } mCast;
    bool mNoObsidian=false;                          // none ready-made in sight
    struct Sift { std::optional<BlockPos> cell; int wait=0,failed=0; } mSift; // gravel put down and dug again for its flint
    int mSiftWanted=0,mSiftVain=0;std::uint64_t mSiftAgain=0; // pieces that will do; how often it came to nothing; not before then
    bool tickSift(sdk::Player*);
    std::optional<BlockPos> siftCell(sdk::Player*)const;
    std::optional<foundry::Site> mForge;             // stays in the world when the task is interrupted
    std::vector<BlockPos> mLavaSeen,mWaterSeen;      // pools in the Overworld
    foundry::Springs mSprings;
    std::minstd_rand mLookout;
    std::uint64_t mTicks=0;
    void sampleLiquids(sdk::Player*);
    bool tickCast(sdk::Player*);
    bool tickCastLeg(sdk::Player*);
    void beginCastLeg(sdk::Player*,const Goal&,Cast::Leg);
    bool recoverCastRoute(sdk::Player*,const std::string&);
    bool pauseCast(const std::string&);
    void searchLiquid(sdk::Player*,bool lava);
    int useBucket(sdk::Player*,const std::string& item,const BlockPos& cell,bool fill); // 0 at it, 1 done, -1 failed
    bool digCell(sdk::Player*,const BlockPos&,bool bring=true); // bring: a better tool out of the bag // false when that does not work from here
    void digForge(sdk::Player*,const BlockPos&);
    bool mHuntWeaponReady=false;
    int mHuntEquipWait=0,mHuntEquipRetries=0;
    void beginPortal(const netherportal::Works&);
    void finishPortal();
    bool mPortalBuilding=false; // the building under way is the frame of a portal
    int mPortalTries=0,mPortalBuildDimension=-1;
    int mPortalShy=0;                        // times it went elsewhere because of lava beside the site
    std::optional<netherportal::Frame> mPortalBuildFrame;
    bool tickNetherPortal(sdk::Player*);
    std::array<std::optional<netherportal::Frame>,2> mPortalBookmarks;
    bool mPortalReturning=false;
    int mPortalWantedDimension=-1,mLastDimensionId=-1;
    std::optional<netherportal::Frame> mNetherFrame;
    bool tickEndPortal(sdk::Player*);
    bool tickEndExit(sdk::Player*);
    bool approachEndFrame(sdk::Player*,const BlockPos&);
    std::optional<BlockPos> mEndCenter;
    std::array<BlockPos,12> mEndFrames{};
    int mEndIndex=0,mEndPhase=0,mEndTicks=0,mEndTotal=0,mEndBefore=0,mEndMoves=0;
    Trail mTrail;int mTrailDimension=-1,mTrailPoll=0; // the way back to where this dimension was entered
    int mPortalLook=0;                                // looks left for the portal the player has just come through
    void trackTrail(sdk::Player*);
    void beginWayBack(sdk::Player*,const Goal&);
    void workTowardsPortal(sdk::Player*,const netherportal::Frame&);
    bool nextWayBack(sdk::Player*);              // the next stretch towards the recorded portal
    int mTrailFar=3,mTrailTrouble=0;             // marks to go at once; stretches that failed
    double mPortalNearest=1e9;                   // how close the way back has come to it
    bool mEndEnter=false,mEndEntering=false,mEndTravelling=false;
    int mPortalDeparture=-1;const void* mEndOldBlock=nullptr;
    int mPortalArrivalTicks=0,mPortalApproachAttempts=0,mPortalReentries=0;
    bool mPortalStepOut=false;
    AimController mEndAim;
    int mToolWatchTicks=0,mActiveToolSlot=0,mToolSelectRetries=0;
    std::string mArmorToStore;
    std::string mInventoryRequired;
    v12::Stock mVerifiedArmor;
    static constexpr const char* kWorn="worn armor";
    bool mWornSeen=false,mArmorReadable=false; // the armor slots were looked at for this task; they can be read here
    int tickWornLook();
    bool mEquippingArmor=false;
    bool mPreparingPickupRoom=false;
    std::string mMiningLogDrop;
    int mFurnaceContextRetries=0;
    SupplySession mSupplySession;
    std::string mV19Supply; int mV19SupplyCount=0,mV19SupplyBatches=0;
    std::vector<std::string> advanceV19Supply(const std::string&,int,int);
    std::optional<v12::Need> mV20Wait;
    int mV20Expected=0,mV20Poll=0,mV20ClickPhase=0,mV20ClickTicks=0,mV20ClickX=0,mV20ClickY=0;
    std::optional<BlockPos> mV20LastTorch;
    void resetV20Wait();
    void tickV20Wait(sdk::Player*);
    v12::Stock mCraftStockBefore;
    bool mCraftReopened=false;
    int mCraftNoGainRetries=0;
    std::optional<sdk::Vec3> observedDrop(sdk::Player*,const BlockPos&);
    void completeSupplyCheckpoint(sdk::Player*);
    void replanSupply(sdk::Player*);
    int mV21CraftPhase=0,mV21CraftTicks=0,mV21CraftAttempts=0,mV21CraftIndex=0,mV21CraftBefore=0;
    std::string mV21Query,mCraftRecipeItem;
    std::optional<BlockPos> mV21Station,mRecoveryStationSeen;
    struct Lean { BlockPos from; PlaceTask place; std::string item; int ticks=0,still=0; bool back=false; };
    std::optional<Lean> mLean;                   // out over the edge, to put a block against the one underfoot
    int mRimTicks=0;                             // spent on stepping back from an edge
    std::optional<PlaceTask> mV21Place;
    // What may be clicked, and which safety rules apply, differs by purpose.
    enum class PlaceKind { Terrain, Blueprint, Crop };
    std::string mV21PlaceItem, mV21PlaceBlock;
    PlaceKind mV21PlaceKind=PlaceKind::Terrain;
    bool placementSupport(PlaceKind,const BlockPos&)const;
    PlacementProgress mPlaceProgress;
    std::string mLastPlaceFailure;
    std::vector<BlockPos> mRejectedStationSites,mStationApproachChoices,mStationStands,mStationTried;
    std::optional<BlockPos> mStationApproachGoal;
    std::unique_ptr<Pathfinder::Search> mStationSearch;
    BlockPos mStationFrom{};
    bool mStationSeeking=false,mStationFar=false,mStationTravelling=false,mStationTerrainTravelling=false;
    int mStationTravelTicks=0,mStationMoves=0,mStationFailures=0;
    int approachStation(sdk::Player*);
    bool digStationNiche(sdk::Player*);
    int turnToStation(sdk::Player*,const BlockPos& station,AimController&);
    bool digForStation(sdk::Player*,const BlockPos&);
    int mStationLost=0,mStationPause=0,mStationMissed=0; // for one step; missed: touches that opened nothing
    int mStationRetries=0;              // of failed steps in a row
    std::vector<BlockPos> mUselessStations; // hold someone's items, or cannot be got at
    bool returnToStation(sdk::Player*,const BlockPos&);
    void resetStationRecovery();
    void failStationRecovery(sdk::Player*,const std::string&);
    AimController mV21PlaceAim;
    int tickV37Hotbar(sdk::Player*,const std::string&);
    int mV37HotbarPhase=0,mV37HotbarTicks=0,mTransferTries=0;
    const char* mTransferFault=nullptr;             // why it failed, while the screen closes
    std::string mV37HotbarItem,mV39EvictItem;
    bool mV39Evicting=false;
    v12::Stock mV39HotbarBefore;
    bool beginV21Place(sdk::Player*,const PlaceTask&,const std::string& item,PlaceKind=PlaceKind::Terrain,const std::string& block={});
    int tickV21Place(sdk::Player*);
    void resetV21Place();
    bool tickLean(sdk::Player*);
    bool faceVisible(sdk::Player*,const PlaceTask&)const;
    bool tickV21Craft(sdk::Player*);
    bool tickV22Smelt(sdk::Player*);
    bool tickV28Hunt(sdk::Player*);
    bool fallBackEndPearls(sdk::Player*);
    AimController mV28HuntAim;
    void resetV22Smelt();
    int mV36DrainTicks=0;
    int mV22Phase=0,mV22Ticks=0,mV22WaitTicks=0;
    int mV22Input=0,mV22Fuel=0,mV22Wanted=0,mV22Baseline=0;
    std::string mV22Raw,mV22Transfer;
    v22::TransferSource mV22Source;
    std::optional<BlockPos> mV22Furnace;
    bool mV22FurnacePlaced=false,mBatchCut=false;
    // Filled and left alone while the next one is seen to.
    struct Kiln { BlockPos at; std::string raw,result; int wanted; bool placed; };
    std::vector<Kiln> mKilns;
    bool mV22Leave=false;std::string mV22Result;   // this one is left once it burns; what comes out of it
    int freeFurnaces(sdk::Player*);                 // in the bag and standing around, not in use
    AimController mV22Aim;
    bool tickV21Combat(sdk::Player*);
    void resetV21Combat();
    bool mV21Combat=false;
    int mV21CombatPoll=0;
    struct Fight {
        int ticks=0,wait=0,swings=0,quiet=0,apart=0,lost=0,cover=0; bool pressed=false;
        bool passing=false;                                   // began on the way somewhere
        std::optional<sdk::Vec3> last; int chase=0;            // where it was seen last
        std::optional<combat::Way> way; int wayAge=0; BlockPos wayFrom{};  // the way there
        bool covering=false;                                  // placing a block against an archer
        std::optional<BlockPos> shelter;                      // out of its sight
        std::optional<BlockPos> danger; void* archer=nullptr; // in mDangers because of this one
        bool covered=false;                                   // shot at in the same place again
        int sword=1,shield=0,held=0,swap=0;                   // hotbar slots: both, the one in the hand
        int barren=0;                                         // ticks since the last blow
        int spear=0,thrust=0;                                 // its slot, and ticks until it can be used again
        void* jabbed=nullptr;sdk::Vec3 jabbedAt{};float jabbedFlat=0;int jabTicks=0;bool thrusted=false; // whether a blow threw anything back
        int vain=0,hold=0;                                    // blows in a row that did not; ticks to keep the button down
    } mFight;
    bool holdInFight(int slot);
    int weaponSlot()const;               // the best there is on the hotbar, or none
    bool underAttack(sdk::Player*);      // just hit, and whoever did it is about
    int healing(sdk::Player*)const;      // v12::Healing: what a meal may cost now
    bool leavesFire(sdk::Player*);       // hit again and again on one spot with nothing to show for it
    int mPinned=0,mPinnedAge=0;          // how often, and how long that still counts
    sdk::Vec3 mPinnedAt{};
    int mHuntSlot=0;                     // the slot of the weapon in a hunt
    int mSpearVain=0;                    // thrusts in a row that moved nothing
    std::uint64_t mHidAt=0;              // when it last hid from an archer
    bool mNoSpear=false;                 // the game has no such recipe
    std::optional<BlockPos> mNook;int mNookAge=0; // where to rest without a shelter
    // The health lost, as far as that can be told from the fireballs that came close.
    int mHurt=0,mHurtTicks=0;            // estimate of the health lost, for when it cannot be read
    int mHealthTold=0,mHealthWait=0;     // 1: said that it can be read, -1: that it cannot
    int mSinceJump=0,mSinceWalk=0,mSinceWound=0;float mWoundRise=0,mWoundPeak=0;
    sdk::Vec3 mWoundAt{};float mWoundStepX=0,mWoundStepZ=0; // where the body was, and its last step
    void trackWounds(sdk::Player*);
    float mHealthSeen=20;int mStruck=0;  // ticks left since something hit the player hard
    std::vector<std::pair<void*,sdk::Vec3>> mFireballs;
    std::optional<sdk::Vec3> incomingFire(sdk::Player*);
    int healthLost(sdk::Player*)const; // read from the game, or that estimate
    struct Blazes {
        bool active=false,pressed=false,resting=false,safe=true,done=false; // safe: time to eat; done: enough of them
        int poll=0,plan=0,guard=0,crouched=0,quiet=0,wait=0,stuck=0; // guard: ticks left behind the shield
        bool shielded=false; // crouched behind the shield in this tick
        int sword=0,shield=0,held=0,swap=0;                   // hotbar slots
        void* quarry=nullptr;std::optional<sdk::Vec3> from;
        std::optional<BlockPos> hide;int hideTicks=0,exposed=0; // exposed: ticks of resting with some in sight
        int cover=0,hungry=0;                                 // ticks to stay out of a crowd's sight, and of resting without food
        int stood=0,dash=0;                                   // ticks behind the shield without a blow, and left to run for cover without it
        std::vector<std::pair<void*,int>> shunned;            // out of reach, with the ticks to leave them alone
        std::optional<combat::Way> way;int wayAge=0;BlockPos wayFrom{};
    } mBlazes;
    bool tickBlazes(sdk::Player*);
    bool holdBlaze(int slot);                                 // true once it is in the hand
    sdk::Vec2 faceAngles(sdk::Player*,const sdk::Vec2& desired);
    sdk::Vec2 faceBlaze(sdk::Player*,const sdk::Vec3& at);    // turns there, returns what is left
    std::vector<sdk::Vec3> blazesAround(sdk::Player*)const;   // in sight or not
    // The shelter near a spawner that they are fought from.
    struct Fort {
        bunker::Plan plan;
        bool ready=false,digging=false;             // stood once; the button is held on one of its blocks
        bool refuge=false,healed=false;             // only to recover in, wherever the player is
        bool refill=false;                          // more blocks are on their way to the hotbar
        int failures=0,ticks=0;                     // ticks at one job
        int tools=0;                                // pickaxes asked for after the last one broke
        int call=0,still=0,empty=0,away=0;          // ticks left to be seen, without a blow, without any blaze, outside
        bool last=false;int leaving=0;              // enough of them: ticks since then
        int starved=0;                              // checks in a row: hurt, hungry and nothing to eat
        int vain=0;                                 // ticks without a blow, though there are some
        int fetch=0,rest=0;                         // ticks left to pick up what fell outside, and until the next try
    };
    std::optional<Fort> mFort;bool mCloserFort=false;
    int mNoFort=0;                               // ticks before the next try at one
    std::vector<BlockPos> mBadForts;             // where that went wrong
    bool insideFort(sdk::Player*)const;
    std::vector<sdk::Vec3> dropsInYard(sdk::Player*)const;    // in front of the window
    int tickBunker(sdk::Player*,bunker::Front,float back);
    bool moreBlocks();
    bool intoFort(const std::string& item);      // from the inventory to the hotbar, in the shelter
    bool planFort(const BlockPos& here,const BlockPos& spawner);
    bool prepareFort(sdk::Player*,const BlockPos& spawner);
    bool holdFort(sdk::Player*,std::vector<combat::Threat> seen,const std::optional<sdk::Vec3>& fire,int lost);
    void dropFort(sdk::Player*,const std::string& why);
    bool mBurning=false;
    bool tickFire(sdk::Player*);
    std::optional<combat::Way> fightWay(sdk::Player*,const sdk::Vec3&);
    bool takeCover(sdk::Player*,const combat::Threat&);
    bool disturbed(sdk::Player*);
    bool beset(sdk::Player*,float reach);
    bool tickCreeper(sdk::Player*,const std::vector<combat::Threat>&);
    bool creeperBeside(sdk::Player*)const;
    int mFightTrouble=0; // fights in a row without a result
    int mFuse=0;         // how long a creeper has been about to blow up
    bool mFleeing=false;
    int mCoverTicks=0;   // grows with every block placed as cover
    struct Danger { BlockPos at; int ticks; };
    bool mFurnaceLeft=false;int mFalseAlarms=0; // left the furnace for a monster that did not come
    std::vector<Danger> mDangers; // shot at there by what the bot cannot get at
    std::vector<Danger> mNests;   // spawners of blazes seen so far
    // Running away: from a spawner once there is nothing left to do there, from
    // blazes met in the open, and from any fight that is being lost.
    struct Flight { BlockPos from; int radius=32,ticks=0,failures=0,blows=0,cornered=0,stands=0; bool hurt=false; };
    std::optional<Flight> mFlight;int mFlightPoll=0,mFlightPause=0;
    int mRest=0;         // ticks left to wait for the health to come back
    void beginFlight(sdk::Player*,const BlockPos& from,bool hurt);
    void leaveNest(const BlockPos& at);
    bool holdOut(sdk::Player*);
    bool tickFlight(sdk::Player*);
    bool tickRest(sdk::Player*);
    // Three blocks down with a lid on top, to recover in.
    struct Burrow {
        BlockPos top{};                          // where the player stood on the ground
        enum class Stage { Go, Dig, Close, Rest, Open } stage=Stage::Go;
        int ticks=0,rested=0,starved=0,failures=0,slips=0,again=0; // ticks in this stage, inside, and hungry with nothing to eat
        bool digging=false;
    };
    std::optional<Burrow> mBurrow;int mNoBurrow=0; // ticks before the next try at one
    enum class Until { No, Day, Night } mHide=Until::No; // in there until then, hurt or not
    Night mNight;void watchSky(sdk::Player*);
    bool tickBurrow(sdk::Player*);
    bool armored(sdk::Player*)const;               // at least the chestplate, worn or in the bag
    bool sheltered(sdk::Player*)const;             // nobody gets at the player in there
    // Provisions.
    std::optional<BlockPos> knownFood(sdk::Player*,double within,const char* what="food_block")const;
    int mealsToCarry(const std::string& goal)const; // as long as they only have to be picked up on the way
    bool onOwnWay()const;                          // walking where the player sent it
    std::optional<Goal> mOwnWay;
    void watchLarder(sdk::Player*);                // running only with something to eat in the bag
    bool betterMeal(sdk::Player*);                 // than the animals the bot is looking for
    bool tickLarder(sdk::Player*);                 // food first, for a task that brought none
    std::string currentTask()const;                // as a command
    bool fetchTool(sdk::Player*,int tier);std::string mErrandTask;
    std::string mAfterFood;                        // the task to go on with then
    std::optional<BlockPos> mWorkedAt;bool mBackToWork=false,mMelons=false; // where that was, and on the way there
    std::vector<std::string> backToWork(sdk::Player*);
    bool mNoBread=false,mWalking=false;            // the recipe did not work out; saving food
    bool starving(sdk::Player*);
    int huntPatience(const HuntTarget&)const;      // ticks without a gain
    int mFoodTrips=0;long long mWalkSaid=-100000;
    int mFoodPause=0,mFoodHad=-1,mLarderPause=0;   // ticks without picking food from the ground, or without looking for any
    bool gearUpForNether(sdk::Player*);
    int mBuried=0; // ticks of digging the head free
    bool tickBuried(sdk::Player*);
    bool tickRefuge(sdk::Player*);
    // Those to stay away from: all of them, unless blazes are wanted.
    std::vector<Pathfinder::Shun> nests(sdk::Player*)const;
    int mHealTicks=0;    // after a fight: eat enough for the health to come back
    std::vector<combat::Threat> threats(sdk::Player*);
    AimController mV21CombatAim;

    std::vector<BlockPos> mV18FailedOres;
    void failV18Break(sdk::Player*, const BlockPos&, const std::string&);
    // Collecting what a mined block or vein dropped.
    std::optional<Pickup> mPickup;
    std::vector<BlockPos> mLostDrops;      // out of reach; not tried again
    int mPickupBaseline=-1;                // owned before the first of these drops
    int mMadeUpFor=0,mStockThen=0,mLostPoll=0; // blocks mined again for lost drops, and what was owned then
    bool tickLostDrops(sdk::Player*);
    void resetPickup(){mPickup.reset();mLostDrops.clear();mVeinMined=0;mVeinOrigin.reset();}
    void aimAtDrop(const sdk::Vec3&);
    void loseDrop(sdk::Player*,const std::string& why);
    bool mV26FloorBreak=false;
    int mV26LandingWait=0;
    std::optional<BlockPos> mV26PendingPickup;
    bool safeV26Mine(sdk::Player*,const BlockPos&);
    void resetV26Landing(){mV26FloorBreak=false;mV26LandingWait=0;mV26PendingPickup.reset();}
    bool mV18TorchRequested=false, mTorchEquipping=false;
    std::optional<BlockPos> mV18TorchPos, mV18LastFeet;
    int mV18TorchSteps=0, mV18TorchPhase=0, mV18TorchTicks=0, mV18TorchSlot=0, mV18TorchCooldown=0;
    AimController mV18TorchAim;
    void resetV18Torch();
    bool tickV18Torch(sdk::Player*,const BlockPos&);
    void beginPickup(sdk::Player*, const BlockPos&);
    void tickPickup(sdk::Player*);
    void finishPickup(sdk::Player* player,bool reached);
    std::atomic<std::uint32_t> mGeneration{0};

    // Builder state.
    std::filesystem::path mBuildDir;
    std::vector<BuildCell> mBuildCells;
    std::size_t mBuildCursor = 0;
    std::string mBuildFile;
    int mBuildPlaced = 0;
    int mBuildBroken = 0;
    int mBuildSkipped = 0;
    int mBuildCooldown = 0;
    blueprint::Passes<BuildCell> mBuildPasses;
    blueprint::Plan mBuildPlan;
    std::vector<BlockPos> mBuildCleared;  // cut to reach a cell; each one only once
    int mBuildChecks = 0;                 // times the finished building was compared with the plan
    bool mBuildSurveyed = false;
    bool mBuildCleaning = false;      // the plan is done, scaffolds are not
    struct Site {                     // where to work on the current cell from
        bool walking = false, chosen = false;
        int stage = 0, tries = 0;     // from the ground, then on scaffolds; places tried at this stage
        std::vector<BlockPos> tried;
    } mSite;
    struct Tower {                    // blocks the bot puts under itself
        TowerStep step;
        AimController aim;
        BlockPos cell{};
        std::string item;
        int left = 0;
    } mTower;
    std::vector<BlockPos> mScaffold;  // those that are still there
    int mTowerTrouble = 0;
    std::optional<BlockPos> mTowerFailedAt; // no second attempt there
    struct SideJob {                  // a later cell done now because it is in reach
        bool active = false;
        std::vector<BlockPos> failed;
    } mSideJob;
    int scaffoldHeight(const BlockPos& feet) const;
    bool workNearby(sdk::Player*, int raise);
    bool nearestCellFirst(sdk::Player*);
    void abandonSite(const std::string& why);
    bool cellFinished(const BlockPos& pos) const;
    bool clearAroundCell();
    void clearSiteFirst(sdk::Player*);
    bool ownScaffold(const BlockPos&) const;
    bool beginTower(sdk::Player*, int blocks);
    bool tickTower(sdk::Player*);
    bool climbDown(sdk::Player*);
    void nextBuildCell();
    void skipBuildCell();
    void deferBuildCell(const std::string& why);
    bool approachBuildCell(sdk::Player*, bool breaking);
    void finishBuildPass(sdk::Player*);

    // Asynchronous block scan (worker thread) for mine / getto goals.
    struct ScanResult {
        bool valid = false;
        std::vector<BlockPos> matches;
        bool exhausted = false;
        int radius = 0, checked = 0, hiddenMatches = 0;
    };
    struct IncrementalScan {
        std::uint32_t generation;
        std::string target;
        Mode mode;
        BlockScan scan;
    };
    std::chrono::steady_clock::time_point mMineClock{};
    // Swimming out of deep liquid; the task itself is kept.
    int mLiquidTicks = 0, mLiquidEscapes = 0;
    bool mUserStopped = false;
    int mSubmerged = 0, mSwimTrouble = 0, mShoreDelay = 0;
    Pathfinder::Swim swimPolicy() const;
    bool tickSwim(sdk::Player*, const BlockPos& feet);
    bool beginLiquidEscape(sdk::Player*);
    void tickLiquidEscape(sdk::Player*, const BlockPos& feet);
    // Connected blocks mined before their drops are collected together.
    int mVeinMined = 0, mEmptyPickups = 0;
    std::optional<BlockPos> mVeinOrigin;
    std::optional<BlockPos> nextInVein(sdk::Player*, const BlockPos& from);
    bool mDropsVisible = false; // the item query has returned a drop before
    std::optional<IncrementalScan> mScanState;
    std::mutex mScanMutex;
    std::optional<ScanResult> mPendingScan;
    std::atomic<bool> mScanComputing{false};

    Executor mExecutor;

    std::shared_ptr<const Path> mPendingPath;
    std::mutex mPendingMutex;
    std::atomic<bool> mComputing{false};

    std::mutex mMessageMutex;
    std::vector<Message> mMessages;

    // Identity guard: drop all work when the world or dimension changes.
    const void *mLevel = nullptr;
};

}
