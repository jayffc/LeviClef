#include "../core/Hunger.hpp"
#include "../core/SkyDarken.hpp"
#include "Bot.hpp"
#include "LiquidEscape.hpp"
#include "OreDepth.hpp"
#include "SurvivalPlan.hpp"
#include "Progress21.hpp"
#include "Smelt22.hpp"
#include "PlayerPosition.hpp"
#include "FollowTarget.hpp"
#include "MiningHit.hpp"
#include "Ray18.hpp"
#include "SafeInteger.hpp"
#include "Mcstructure.hpp"
#include "StructureFile.hpp"
#include "BuildPlacement.hpp"
#include "FarmReplant.hpp"
#include "EndRecon.hpp"
#include "UseSafety.hpp"
#include <exception>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <sstream>
#include <filesystem>
#include <fstream>
#include <limits>

#include "../core/GameActions.hpp"
#include "../core/Diagnostics.hpp"
#include "../core/AttackInput.hpp"
#include "../core/NativeSlots23.hpp"
#include "Settings.hpp"
#include "World.hpp"
#include "Terrain14.hpp"
#include "StationPlacement.hpp"
#include "levibatone/sdk/client/ClientInstance.hpp"
#include "levibatone/sdk/world/Actors.hpp"
#include "levibatone/sdk/world/NearbyActors.hpp"
#include "Nbt.hpp"
#include "Litematic.hpp"

namespace levibatone::bot {

namespace {

constexpr float kEyeHeight = 1.62f;
constexpr double kBlockReach = 4.5;
constexpr double kLedge = 6; // what a step beside a long drop costs on top in the Nether, in ticks

std::vector<std::string> splitArgs(const std::string &line) {
    std::vector<std::string> parts;
    std::istringstream stream(line);
    std::string part;
    while (stream >> part) {
        part.erase(std::remove_if(part.begin(), part.end(),
                                  [](unsigned char c) { return c == '\r' || c == '\n'; }),
                   part.end());
        if (!part.empty()) parts.push_back(part);
    }
    return parts;
}

std::string toLower(std::string text) {
    std::transform(text.begin(), text.end(), text.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return text;
}

// Strip Minecraft section-sign color codes (0xC2 0xA7 prefix in UTF-8).
std::string stripColorCodes(const std::string &input) {
    std::string out;
    out.reserve(input.size());
    for (std::size_t i = 0; i < input.size(); ++i) {
        if (static_cast<unsigned char>(input[i]) == 0xC2 &&
            i + 1 < input.size() &&
            static_cast<unsigned char>(input[i + 1]) == 0xA7) {
            i += 2;
            continue;
        }
        out.push_back(input[i]);
    }
    return out;
}

BlockPos feetBlock(const sdk::Vec3 &pos) {
    return {static_cast<int>(std::floor(pos.x)), static_cast<int>(std::floor(pos.y)),
            static_cast<int>(std::floor(pos.z))};
}

BlockPos standingBlock(sdk::Player* player) {
    return feetBlock(standingPosition(World::get(), feetPosition(player->position())));
}

// The cell routes count the player in: a swimmer bobs around the surface.
BlockPos routeBlock(sdk::Player* player) {
    const auto here = standingBlock(player);
    return swim::surface(World::get(), here).value_or(here);
}

// The block that carries a player whose middle is already past its edge, above nothing.
std::optional<BlockPos> rimSupport(sdk::Player* player) {
    const World& world = World::get();
    const auto feet = feetPosition(player->position());
    const auto here = standingBlock(player);
    if (std::abs(feet.y - std::round(feet.y)) > .02f || !bodyCellOpen(world, here, false) || world.classify(here) == World::Class::Climbable ||
        !world.canWalkThrough({here.x, here.y - 1, here.z})) return {};
    std::optional<BlockPos> best;
    float most = 0;
    for (int dx = -1; dx <= 1; ++dx) for (int dz = -1; dz <= 1; ++dz) {
        const BlockPos cell{here.x + dx, here.y, here.z + dz};
        const auto under = [](float at, int block) { return std::min(at + .3f, block + 1.f) - std::max(at - .3f, float(block)); };
        const float x = under(feet.x, cell.x), z = under(feet.z, cell.z);
        if ((!dx && !dz) || x < -.01f || z < -.01f || !combat::standable(world, cell)) continue;
        if (const float share = (x + .02f) * (z + .02f); share > most) { most = share; best = cell; }
    }
    return best;
}

bool inDeepWater(sdk::Player* player) {
    const World& world = World::get();
    const auto feet = standingBlock(player);
    const auto wet = [&](const BlockPos& p) { return world.classify(p) == World::Class::Liquid; };
    return wet({feet.x, feet.y + 1, feet.z}) || (wet(feet) && !shallowWater(world, feet));
}

double distSq(const BlockPos &a, const BlockPos &b) {
    const double dx = a.x - b.x, dy = a.y - b.y, dz = a.z - b.z;
    return dx * dx + dy * dy + dz * dz;
}

bool reusableOverworldFrame(sdk::Player* player,const v12::Stock& stock,const std::optional<netherportal::Frame>& bookmark){
    if(!player||!player->dimension()||player->dimension()->id()!=0||
       v12::quantity(stock,"blaze_rod")>=v21::endIngredients(stock).rodsNeeded)return false;
    auto& world=World::get();
    if(!world.refresh(player->dimension()->blockSource()))return false;
    const auto feet=standingBlock(player);
    if(bookmark&&distSq(feet,bookmark->origin)<=64&&netherportal::ring(world,*bookmark))return true;
    return netherportal::find(world,feet).has_value();
}


} // namespace

Bot &Bot::get() {
    static Bot instance;
    return instance;
}

void Bot::log(std::string text, int ticks) {
    core::diagnosticEvent("bot",text);++mLogged;
    std::lock_guard lock(mMessageMutex);
    mMessages.push_back({std::move(text), ticks});
    if (mMessages.size() > 6) mMessages.erase(mMessages.begin());
}

std::vector<Bot::Message> Bot::messages() {
    std::lock_guard lock(mMessageMutex);
    return mMessages;
}

std::string Bot::modeLabel() const {
    if(mDiscard.phase==inventorypressure::Discard::Phase::Manual)return "inventory full: clear a slot";
    if(mDiscard.phase!=inventorypressure::Discard::Phase::Idle)return "clearing space with excess stone";
    switch (mMode) {
    case Mode::Idle:
        if(mLiquidTicks>0)return "swimming ashore";
        if(mV20Wait&&(mV21CraftPhase<0||mV22Phase<0||mV37HotbarPhase<0))
            return "supply paused "+(mSupplySession.goal.empty()?mV20Wait->item:mSupplySession.goal);
        return mV20Wait?mV20Wait->action+"/checkpoint "+mV20Wait->item:!mSupplySession.goal.empty()?(mSupplySession.paused?"supply paused ":"supply resuming ")+mSupplySession.goal:"idle";
    case Mode::Goto:
        return mHuntTravelling&&mV20Wait&&mV20Wait->action=="seek"?"to the stronghold":mHuntTravelling&&mV20Wait&&mV20Wait->action=="dragon"?"fighting the dragon":mHuntTravelling&&mV20Wait&&mV20Wait->action=="cast"?"making obsidian":mHuntTravelling?"hunt/route "+(mV20Wait?mV20Wait->item:std::string{}):"goto";
    case Mode::GotoBlock:
        return "getto " + mMineTarget;
    case Mode::Mine:
        return "mine " + mMineTarget;
    case Mode::Farm:
        return "farm";
    case Mode::Follow:
        return "follow";
    case Mode::Explore:
        return "explore";
    case Mode::Build:
        return "build " + mBuildFile + " (" + std::to_string(mBuildCursor) + "/" +
               std::to_string(mBuildCells.size()) + ")";
    }
    return "?";
}

std::string Bot::miningTarget() const { return mMineTarget; }

void Bot::queueCommand(std::string command) {
    std::lock_guard lock(mCommandMutex);
    if (mCommands.size() >= 16) mCommands.erase(mCommands.begin());
    mCommands.push_back(std::move(command));
}

void Bot::stop() {
    mCrystalAimActive=false;mCrystalAimAnchor.reset();mCrystalAimTarget.reset();
    mRingSurvey.cancel();mEyeSurvey.cancel();mEyeThrowQueued=mEyeThrowRelease=mStrongholdTravelling=mStrongholdLateral=false;
    // Always clear stale goals and mining anchors, even when already idle.
    core::attack::release();mSilentHolds=0;mStationRetries=0;mUselessStations.clear();
    mEatItem.clear();mEatTransfer.clear();mTidyItem.clear();mTidying=false;mTidyPoll=60;mEatTicks=0;mEatHeld=false;mEatCooldown=20;
    mRecoveringPortableStation=false;mDiscard.reset();mDump.reset();mPressurePoll=0;
    core::attack::releaseUse();
    mHuntTravelling=false;
    mHide=Until::No;if(mBurrow){mBurrow.reset();mNoBurrow=200;mRest=mRestMore=0;mTower.left=0;} // The player takes over, or it woke up elsewhere.
    mInventoryRequired.clear();mEquippingArmor=false;mReplant.reset();mReplantNote.clear();
    if(!mSupplySession.goal.empty()){
        mSupplySession.paused=true;
        if(mV20Wait&&(mV20Wait->action=="craft"||mV20Wait->action=="smelt")&&mV20Expected>0){
            mSupplySession.waitingItem=mV20Wait->item;mSupplySession.waitingBaseline=mV20Expected-1;
        }
    }
    mRoutePlanner.clear();mExploreFailures=0;
    mLiquidTicks=mLiquidEscapes=mSubmerged=mSwimTrouble=0;resetPickup();
    mV36RouteGoal.reset();mV36BlockedEdges.clear();
    resetV26Landing();
    resetV21Combat();resetV21Place();
    resetV20Wait();mNoObsidian=false;mV19Supply.clear();mV19SupplyCount=mV19SupplyBatches=0;
    resetV18Torch();mV18TorchRequested=false;
    core::attack::releaseSlot();
    mV14RouteDig=false;mV14RouteBlocks=0;mV14EdgeDest.reset();
    mV16Explore=false;mV16PathDelay=0;mV16Visited.clear();mV16AvoidStart.reset();mV16AvoidDest.reset();
    core::attack::release();
    mV12Slot=mV12Fight=mV12FightDelay=mV12UiWait=0;mV12FightHeld=false;
    mV12Selected=false;mV12ToolDelay=0;
    mV10Finish=false; mV10PressLogged=false;
    mRouteFailures = 0;
    mScanState.reset();
    mMode = Mode::Idle;
    mGoal.reset();
    mMineTarget.clear();
    mMineRemaining = 0;
    // Keep last confirmed block count until the next mining command.
    mBlacklist.clear();
    mDirectBreakTarget.reset();
    mFollowTarget = nullptr;
    mBuildCells.clear();mBuildPlan.clear();mScaffold.clear();mPortalBuilding=false;
    mBuildCursor = 0;mTower.left=0;mSite={};mSideJob={};
    mPendingPath.reset();
    mPendingScan.reset();
    mComputing = false;
    mScanComputing = false;
    ++mGeneration;
    mExecutor.reset();
}

void Bot::onWorldLeft() {
    mOres.clear();
    mCrystalAimActive=false;mCrystalAimAnchor.reset();mCrystalAimTarget.reset();
    mRingSurvey.cancel();mSurveyEndCenter.reset();mEyeSurvey={};mSurveySide=1;mEyeThrowQueued=mEyeThrowRelease=mStrongholdTravelling=mStrongholdLateral=false;
    mEatItem.clear();mEatTransfer.clear();mTidyItem.clear();mTidying=false;mTidyPoll=60;mEatTicks=0;mEatHeld=false;mEatCooldown=20;
    resetPickup();mRecoveringPortableStation=false;mDiscard.reset();mDump.reset();mBadDumps.clear();mNoDump=mClearOut=mClimbs=mNextClimb=0;mPressurePoll=mMadeUpFor=0;mDiscardPlace.reset();
    mPortalBuildFrame.reset();mPortalBuildDimension=-1;mPortalBuilding=false;mPortalTries=0;
    mForge.reset();mLavaSeen.clear();mWaterSeen.clear();mSprings.clear();mNether.clear();mLookedAt.clear();mOnward=mBeat=false;mFall={};mRescue={};mEndOpenAt.reset();mEyesSet.clear();
    mPortalBookmarks={};mLastDimensionId=-1;mTrail.clear();mTrailDimension=-1;mPortalLook=0;
    core::attack::releaseUse();
    mHuntTravelling=false;
    mInventoryRequired.clear();mVerifiedArmor.clear();mEquippingArmor=mWornSeen=false;
    mSupplySession.clear();
    mV36RouteGoal.reset();mV36BlockedEdges.clear();mV36Stations.clear();mRoutePlanner.clear();
    resetV26Landing();
    resetV21Combat();resetV21Place();
    resetV20Wait();mNoObsidian=false;mV19Supply.clear();mV19SupplyCount=mV19SupplyBatches=0;
    resetV18Torch();mV18TorchRequested=false;mV18LastFeet.reset();mV18TorchSteps=0;mV18TorchCooldown=0;mV20LastTorch.reset();
    mV18Failures=0;mV18FailedOres.clear();
    core::attack::releaseSlot();mV7Aim=AimController{};
    mV14RouteDig=false;mV14RouteBlocks=0;mV14EdgeDest.reset();
    mV16Explore=false;mV16PathDelay=0;mV16Visited.clear();mV16AvoidStart.reset();mV16AvoidDest.reset();
    mV13Live=false;mV13ProbeOk=false;mV13CommandPlayer=nullptr;mV13Inventory={};mV16InventoryAuto=true;
    mV12Hotbar={};mV12Stock.clear();mV12AutoTool=false;
    mV12Slot=mV12Fight=mV12FightDelay=mV12UiWait=0;mV12FightHeld=false;
    mV12Selected=false;mV12ToolDelay=0;
    mV10Finish=false; mV10PressLogged=false;
    core::attack::release();
    core::actions.miningMode.store(nullptr,std::memory_order_release);
    core::actions.continueDestroy.store(nullptr,std::memory_order_release);
    core::actions.gameMode.store(nullptr,std::memory_order_release);
    core::actions.startDestroy.store(nullptr,std::memory_order_release);
    { std::lock_guard lock(mCommandMutex); mCommands.clear(); }
    mDebugRequested = false;
    mRouteFailures = 0;
    mScanState.reset();
    mMode = Mode::Idle;
    mGoal.reset();
    mBlacklist.clear();
    mDirectBreakTarget.reset();
    mFollowTarget = nullptr;
    mBuildCells.clear();mBuildPlan.clear();mScaffold.clear();
    mBuildCursor = 0;mTower.left=0;mSite={};mSideJob={};
    mPendingPath.reset();
    mPendingScan.reset();
    mComputing = false;
    mScanComputing = false;
    ++mGeneration;
    mExecutor.reset();
    mLevel = nullptr;
    mLastTickPosition.reset();
    World::get().refresh(nullptr);
    std::lock_guard lock(mMessageMutex);
    mMessages.clear();
}

bool Bot::refreshV13(sdk::Player* player,std::string& error){
    v13::Snapshot fresh;
    if(!v13::snapshot(player,fresh,error)){mV13ProbeOk=false;return false;}
    mV13Inventory=std::move(fresh);mV13ProbeOk=true;
    if(mV13Live){mV12Hotbar=mV13Inventory.hotbar;mV12Stock=mV13Inventory.stock;}
    return true;
}

// A new task replaces whatever was going on, also in the middle of something.
void Bot::beginMovementTask() {
    mCrystalAimActive=false;mStrongholdTravelling=false;mEyeSurvey.cancel();mRingSurvey.cancel();mEyeThrowQueued=false;
    core::attack::keyUp();mDiscard.reset();mDump.reset();mPressurePoll=0;
    mRouteFailures=0;mRecoveringPortableStation=mPortalBuilding=false;
    mV36RouteGoal.reset();mV36BlockedEdges.clear();
    resetV26Landing();resetV21Combat();mFightTrouble=0;resetV21Place();resetV20Wait();mNoObsidian=false;mV19Supply.clear();mV19SupplyCount=mV19SupplyBatches=0;
    resetV18Torch();mV18TorchRequested=false;
    mV18Failures=0;mV18FailedOres.clear();
    mV14RouteDig=false;mV14RouteBlocks=0;mV14EdgeDest.reset();
    mV16Explore=false;mV16PathDelay=0;mV16Visited.clear();mV16AvoidStart.reset();mV16AvoidDest.reset();
    core::attack::releaseSlot();core::attack::release(); mV10Finish=false; mV10PressLogged=false;
    mV12Slot=mV12Fight=mV12FightDelay=mV12UiWait=0;mV12FightHeld=false;
    mV12Selected=false;mV12ToolDelay=0;
    // A command given mid-hunt, mid-meal or mid-transfer replaces that work.
    mHuntTravelling=false;mInventoryRequired.clear();mEquippingArmor=false;
    mEatItem.clear();mEatTransfer.clear();mTidyItem.clear();mTidying=false;mTidyPoll=60;mEatTicks=0;mEatHeld=false;
    mRoutePlanner.clear();mExploreFailures=0;mGoal.reset();
    mLiquidTicks=mLiquidEscapes=mSubmerged=mSwimTrouble=0;resetPickup();
    mScanState.reset();mPendingScan.reset();mScanComputing=false;
}

void Bot::beginBuild(std::string name,std::vector<BuildCell> cells) {
    beginMovementTask();
    ++mGeneration;
    mPendingPath.reset();
    mPendingScan.reset();
    mComputing = false;
    mScanComputing = false;
    mDirectBreakTarget.reset();
    mBlacklist.clear();
    mExecutor.reset();
    mBuildFile=std::move(name);
    mBuildCells=std::move(cells);
    std::stable_sort(mBuildCells.begin(),mBuildCells.end(),
                     [](const BuildCell& a,const BuildCell& b){return blueprint::lower(a.pos,b.pos);});
    mBuildCursor=mBuildPlaced=mBuildBroken=mBuildSkipped=mBuildCooldown=0;
    mBuildPasses.clear();mSite={};mTower.left=0;mScaffold.clear();mTowerTrouble=0;mTowerFailedAt.reset();mBuildCleaning=false;mSideJob={};
    mBuildPlan.clear();mBuildCleared.clear();mBuildChecks=0;mBuildSurveyed=false;mV14RouteBlocks=0;
    for(const auto& cell:mBuildCells)mBuildPlan.add(cell.pos,buildBlockId(cell.name));
    mBuildPlan.sort();
    mGoal.reset();
    mMode = Mode::Build;
}

std::vector<std::string> Bot::executeCommand(const std::string &line) {
    const std::vector<std::string> args = splitArgs(line);
    if (args.empty()) return {};

    const std::string command = toLower(args[0]);
    std::vector<std::string> feedback;
    if(mV13CommandPlayer&&mMode==Mode::Idle&&!mV20Wait&&mSupplySession.goal.empty()&&!mBeat){ // The whole game is one task.
        mOwnedBefore.reset();
        if(std::string error;refreshV13(mV13CommandPlayer,error))mOwnedBefore=mV13Inventory.stock;
    }

    if (command == "stop" || command == "cancel") {
        const bool wasActive = mCrystalAimActive || mRingSurvey.active() || mEyeSurvey.active() || mEyeThrowQueued || mMode != Mode::Idle || mLiquidTicks>0 || mV20Wait.has_value() || mV12Fight>0 || !mSupplySession.goal.empty();
        mSupplySession.clear();stop();mUserStopped=true;mAfterFood.clear();mBackToWork=false;mOnward=mBeat=false;mRescue={};mFall={};mClearOut=mClimbs=0;
        return {wasActive ? "cancelled" : "nothing to cancel"};
    }

    if(command=="endexit"){
        if(args.size()>2||(args.size()==2&&args[1]!="enter"))return {"usage: endexit [enter]"};
        auto* player=mV13CommandPlayer;
        if(!player||!player->dimension()||player->dimension()->id()!=2)return {"Exit survey requires the End"};
        auto& world=World::get();
        const auto feet=playerFeetBlock(player->position());
        if(!feet||!world.refresh(player->dimension()->blockSource()))return {"Exit survey world unavailable"};
        if(args.size()==2){
            if(mMode!=Mode::Idle||mV20Wait||!mSupplySession.goal.empty()||mCrystalAimActive||
               !mInventoryRequired.empty()||mV12Fight||mV12Slot)return {"Stop active tasks before entering the exit"};
            if(!endExitStep(world,*feet))return {"Move to a clear, supported square next to the active exit first"};
            resetV20Wait();mV20Wait=v12::Need{"portal","end_exit",1,"end_portal"};mPortalDeparture=2;
            return {"Exit step queued. Close the mod panel; interact with the credits yourself if shown"};
        }
        const auto portal=nearbyEndExit(world,*feet);
        if(!portal)return {"No active exit portal observed nearby; this is not a dragon or victory check"};
        return {"Active exit portal observed at "+std::to_string(portal->x)+" "+std::to_string(portal->y)+" "+
            std::to_string(portal->z)+"; this command does not enter it or infer a new kill"};
    }
    if(command=="endaim"){
        if(args.size()>2||(args.size()==2&&args[1]!="bow"))return {"usage: endaim [bow]"};
        auto* player=mV13CommandPlayer;
        if(!player||!player->dimension()||player->dimension()->id()!=2)return {"End crystal aim requires the End"};
        if(mMode!=Mode::Idle||mV20Wait||!mSupplySession.goal.empty()||!mInventoryRequired.empty()||
           mV12Fight||mV12Slot||mCrystalAimActive)return {"Stop active tasks before aiming"};
        if(!sdk::nearbyAvailable()||!core::actions.applyTurnDelta)return {"Native crystal tracking or turning unavailable"};
        mCrystalAimActive=true;mCrystalAimBow=args.size()==2;mCrystalAimTicks=0;mCrystalAim=AimController{};
        mCrystalAimAnchor.reset();mCrystalAimTarget.reset();
        return {"Crystal aim queued. Close the panel and stay still. The bot will not shoot"};
    }
    if(command=="endscout"){
        if(args.size()!=1)return {"usage: endscout"};
        auto* player=mV13CommandPlayer;
        if(!player||!player->dimension()||player->dimension()->id()!=2)return {"End scout requires the End"};
        if(!sdk::nearbyAvailable())return {"Native actor observations are unavailable"};
        const auto origin=player->position();
        auto scan=[&](int type,const std::string& label){
            const sdk::NearbyActors actors(player,{96.f,96.f,96.f},type);
            if(!actors.begin)return label+": query unavailable";
            EndRecon observations(origin);
            int seen=0;
            for(auto it=actors.begin;it!=actors.end&&seen++<64;++it)
                if(it->mActor&&it->mActor!=player)
                    observations.observe(static_cast<sdk::Actor*>(it->mActor)->position());
            const auto nearest=observations.nearest();
            if(!nearest)return label+": none observed in the loaded area";
            const auto block=feetBlock(*nearest);
            return label+": "+std::to_string(observations.count())+
                " observed; nearest "+std::to_string(block.x)+" "+std::to_string(block.y)+" "+
                std::to_string(block.z)+" ("+std::to_string(int(std::lround(observations.nearestDistance())))+" blocks)";
        };
        // Bedrock native ActorType::Dragon and ActorType::EnderCrystal.
        return {scan(2869,"Ender Dragon"),scan(71,"End crystals"),"Read-only scan; absence does not confirm victory"};
    }
    if(command=="endring"){
        if(args.size()!=1)return {"usage: endring"};
        if(!mV13CommandPlayer||!mV13CommandPlayer->dimension()||mV13CommandPlayer->dimension()->id()!=0)
            return {"End ring survey requires the Overworld"};
        if(mMode!=Mode::Idle||mV20Wait||!mSupplySession.goal.empty()||mEyeSurvey.active()||mEyeThrowQueued||
           !mInventoryRequired.empty()||mV12Fight||mV12Slot)return {"Stop active tasks before surveying"};
        const auto feet=playerFeetBlock(mV13CommandPlayer->position());
        if(!feet)return {"End ring survey requires a valid local player position"};
        mRingSurvey.start(*feet);
        return {"Scanning loaded blocks for twelve End portal frames. Close the panel and stay near this spot"};
    }
    if(command=="strongeye"){
        if(args.size()==2&&args[1]=="reset"){
            mEyeSurvey={};mEyeThrowQueued=false;mSurveySide=1;
            if(mEyeThrowRelease)core::attack::releaseUse();
            mEyeThrowRelease=false;
            if(mStrongholdTravelling)stop();
            return {"Stronghold survey cleared"};
        }
        if(args.size()>2||(args.size()==2&&args[1]!="auto"&&args[1]!="go"&&args[1]!="next"))return {"usage: strongeye [auto|go|next|reset]"};
        if(!mV13CommandPlayer||!mV13CommandPlayer->dimension()||mV13CommandPlayer->dimension()->id()!=0)
            return {"Stronghold survey requires the Overworld"};
        if(mMode!=Mode::Idle||mV20Wait||!mSupplySession.goal.empty()||!mInventoryRequired.empty()||mV12Fight||mV12Slot)
            return {"Stop active tasks before surveying"};
        if(mRingSurvey.active()||mEyeSurvey.active()||mEyeThrowQueued||mEyeThrowRelease)return {"An eye observation is already active"};
        if(args.size()==2&&(args[1]=="go"||args[1]=="next")){
            if(!Settings::get().getBool("v5MoveEnabled",true))return {"Movement is disabled"};
            const bool lateral=args[1]=="next";
            std::optional<StrongholdEstimate> target;
            if(lateral){
                const auto bearing=mEyeSurvey.bearing();
                if(!bearing)return {"Observe a first eye before requesting a second survey spot"};
                target=sidewaysSurveyPoint(*bearing,mSurveySide);
                if(!target)target=sidewaysSurveyPoint(*bearing,-mSurveySide);
                mSurveySide=-mSurveySide;
            }else target=mEyeSurvey.estimate();
            if(!target)return {lateral?"No survey spot within the world bounds":"No stronghold estimate yet; survey two throws first"};
            mV36RouteGoal.reset();mV36BlockedEdges.clear();mRouteFailures=mV16PathDelay=0;
            mExecutor.reset(mV13CommandPlayer);
            mGoal=Goal{Goal::Type::NearXZ,target->x,0,target->z,lateral?4:12};
            mMode=Mode::Goto;mStrongholdTravelling=true;mStrongholdLateral=lateral;
            return {lateral?"Walking to a spot for the second eye; no digging or building":
                           "Walking toward the estimated stronghold area; no digging or building"};
        }
        if(!sdk::nearbyAvailable())return {"Native eye observation is unavailable"};
        if(args.size()==2){
            mEyeThrowQueued=true;mEyeThrowAim=AimController{};
            mEyeThrowLook.reset();mEyeThrowStand.reset();
            mEyeThrowDeadline=std::chrono::steady_clock::now()+std::chrono::seconds(20);
            return {"One eye throw queued for 20 seconds: hold an Eye of Ender, close the panel and stay still"};
        }
        mEyeSurvey.arm();
        return {"Eye survey armed: close the panel, stand still, and throw one Eye of Ender manually"};
    }
    if(command=="resume"){
        if(args.size()!=1)return {"usage: resume"};
        if(mSupplySession.goal.empty())return {"no retained supply goal; start a preparation command"};
        if(!mV13Live||!mV12AutoTool)return {"enable live inventory and autotool before resuming"};
        const auto goal=mSupplySession.goal;const int count=mSupplySession.count;
        const bool pearlsOverworld=mSupplySession.endPearlsOverworld,frugal=mSupplySession.frugal,endOpen=mSupplySession.endOpen;auto stations=mV36Stations;
        stop();mV36Stations=std::move(stations);mWornSeen=false;mSupplySession.start(goal,count,256);
        mSupplySession.endPearlsOverworld=pearlsOverworld;mSupplySession.frugal=frugal;mSupplySession.endOpen=endOpen;mRescue.off=false;
        return {"Resuming retained supply goal after panel closes: "+goal};
    }
    if(command=="uistatus")return {"V25 "+mV24LastUi,core::attack::uiStatus(),core::v23::status(),core::v23::outputStatus()};
    if(command=="nativeui"){
        if(args.size()==1)return {core::v23::status()};
        if(args.size()!=2||(args[1]!="on"&&args[1]!="off"))return {"usage: nativeui on|off"};
        if(mMode!=Mode::Idle||mV20Wait)return {"stop active task first"};
        if(args[1]=="off"){core::v23::disable();Settings::get().set("v23NativeSlots","false");mV23NativeTried=true;return {core::v23::status()};}
        mV23NativeTried=true;bool ok=core::v23::enable();Settings::get().set("v23NativeSlots",ok?"true":"false");
        return {ok?"V23 experimental native slot controller enabled":"V23 signatures/hooks unavailable; using UI fallback",core::v23::status()};
    }
    if (command == "debug") {
        mDebugRequested = true;
        return {"V3: checking player and blocks"};
    }
    if(command=="torches"){
        if(args.size()!=2||(args[1]!="on"&&args[1]!="off"))return {"usage: torches on|off"};
        resetV18Torch();mV18TorchRequested=false;
        return {"Automatic torch placement is disabled; survival goals do not request torches"};
    }
    if(command=="diamonds"){
        int n=3;if(args.size()>2||(args.size()==2&&(!parseInteger(args[1],n)||n<1||n>64)))return {"usage: diamonds [1-64]"};
        return executeCommand("supply diamond_route "+std::to_string(n));
    }
    if(command=="hunt"){
        int n=1;if(args.size()<2||args.size()>3||(args.size()==3&&(!parseInteger(args[2],n)||n<1||n>64)))return {"usage: hunt <drop> [1-64]"};
        auto item=v12::normalize(toLower(args[1]));if(huntTarget(item).types.empty())return {"unsupported hunt drop"};
        return executeCommand("supply hunt_"+item+" "+std::to_string(n));
    }
    if(command=="food"){
        int n=16;
        if(args.size()>2||(args.size()==2&&(!parseInteger(args[1],n)||n<1||n>64)))return {"usage: food [1-64]"};
        return executeCommand("supply food "+std::to_string(n));
    }
    if(command=="endprep"){
        if(args.size()==1){
            return executeCommand("supply end_prep 1");
        }
        if(args.size()!=2||toLower(args[1])!="status")return {"usage: endprep [status]"};
        auto* player=mV13CommandPlayer;
        std::string error;
        if(!player||!refreshV13(player,error))return {"End prep status: live inventory unavailable"};
        auto stock=mV13Inventory.stock;
        for(const auto& [id,count]:mVerifiedArmor)stock[id]=std::max(stock[id],count);
        const int dimension=player->dimension()?player->dimension()->id():-1;
        const auto remaining=v21::endIngredients(stock);
        const auto& active=mSupplySession;
        std::vector<std::string> result{
            "End prep: eyes "+std::to_string(v12::quantity(stock,"ender_eye"))+"/"+std::to_string(v21::endEyeTarget)+"; pearls missing "+
                std::to_string(remaining.pearlsMissing)+"; rods missing "+
                std::to_string(std::max(0,remaining.rodsNeeded-v12::quantity(stock,"blaze_rod"))),
            "Kit: arrows "+std::to_string(v12::quantity(stock,"arrow"))+"/64; meals "+
                std::to_string(v12::quantity(stock,"cooked_food"))+"/16; building blocks "+std::to_string(v21::buildingStock(stock))+"/128"
        };
        if(active.goal=="end_prep"){
            if(mDiscard.phase==inventorypressure::Discard::Phase::Manual)
                result.push_back("Inventory full: free a slot, or put excess stone on the hotbar and use resume");
            else if(mDiscard.phase!=inventorypressure::Discard::Phase::Idle)
                result.push_back("Making space: only excess stone may be dropped");
            else if(!active.waitingItem.empty())
                result.push_back("Waiting for inventory gain: "+active.waitingItem);
            else if(active.paused)
                result.push_back("End prep paused; check the last HUD message before using resume");
            else if(!mInventoryRequired.empty())
                result.push_back("Equipping: "+mInventoryRequired);
            else if(mMode==Mode::Mine)
                result.push_back("Gathering: "+mMineTarget);
            else if(!mV20Wait)
                result.push_back("End prep queued: planning resumes in gameplay");
        }
        const auto next=v21::next(stock,mV13Inventory.hotbar,"end_prep",1,dimension,active.endPearlsOverworld,
                                  reusableOverworldFrame(player,stock,mPortalBookmarks[0]),active.frugal);
        result.push_back(next.action=="have"?"End kit ready":"Inventory forecast: "+next.action+" "+std::to_string(next.count)+" "+next.item);
        if(active.goal=="end_prep"&&mV20Wait){
            auto label="Active step: "+mV20Wait->action+" "+mV20Wait->item;
            if((mV20Wait->action=="craft"&&mV21CraftPhase<0)||(mV20Wait->action=="smelt"&&mV22Phase<0))
                label+=" (paused; acquire the item or use resume)";
            result.push_back(label);
        }
        return result;
    }
    if(command=="netheriteprep")return executeCommand("supply netherite_prep 1");
    if(command=="progress"){
        if(args.size()!=1)return {"usage: progress"};
        std::string error;
        if(!mV13CommandPlayer||!refreshV13(mV13CommandPlayer,error))return {"live inventory unavailable"};
        auto stock=mV13Inventory.stock;for(const auto& [id,count]:mVerifiedArmor)stock[id]=std::max(stock[id],count);
        std::vector<std::string> lines={"Progression: Nether supplies -> portal -> blaze rods/pearls -> End supplies -> stronghold -> End portal -> dragon -> home (beatgame does all of it)"};
        for(const auto& goal:std::vector<std::string>{"food","nether_prep","end_prep","netherite_prep"}){
            auto need=v21::next(stock,mV12Hotbar,goal,goal=="food"?16:1,mV13CommandPlayer->dimension()?mV13CommandPlayer->dimension()->id():-1);
            lines.push_back(goal+": "+need.action+" "+std::to_string(need.count)+" "+need.item);
        }
        return lines;
    }
    if(command=="netherprep"||command=="nether"){return executeCommand("supply nether_prep 1");}
    if(command=="nethermineprep"){return executeCommand("supply nether_mine_prep 1");}
    if(command=="smelt"){
        int n=1;if(args.size()<2||args.size()>3||(args.size()==3&&(!parseInteger(args[2],n)||n<1||n>64)))return {"usage: smelt <iron_ingot|gold_ingot|copper_ingot> [1-64]"};
        auto item=v12::normalize(toLower(args[1]));if(v22::ingredient(item).empty())return {"V22 unsupported smelting recipe"};
        return executeCommand("supply "+item+" "+std::to_string(n));
    }
    if(command=="craft"){
        int n=1;if(args.size()<2||args.size()>3||(args.size()==3&&(!parseInteger(args[2],n)||n<1||n>64)))return {"usage: craft <item> [1-64]"};
        if(!v12::recipes().contains(v12::normalize(toLower(args[1]))))return {"V20 unsupported recipe"};
        return executeCommand("supply "+args[1]+" "+std::to_string(n));
    }
    if(command=="craftclick"){
        int x=0,y=0;if(args.size()!=3||!parseInteger(args[1],x)||!parseInteger(args[2],y)||x<0||y<0||x>8192||y>8192)return {"usage: craftclick <screen x> <screen y>"};
        if(mMode!=Mode::Idle||!mV20Wait||mV20Wait->action!="craft"||mV20ClickPhase)return {"V20 only while waiting for a craft step"};
        mV20ClickX=x;mV20ClickY=y;mV20ClickPhase=1;mV20ClickTicks=0;
        return {"V20 single click armed; open correct recipe screen, close mod panel; stop cancels"};
    }
    if(command=="torch"){
        if(mMode!=Mode::Idle||mV20Wait)return {"stop active task first"};
        mV18TorchRequested=true;mV18TorchCooldown=0;return {"V18 torch test queued; close panel"};
    }
    if(command=="inventory"||command=="inv"){
        if(mMode!=Mode::Idle||mV12Fight||mV12Slot)return {"stop the active task first"};
        int page=1;if(args.size()>2||(args.size()==2&&(!parseInteger(args[1],page)||page<1||page>8)))return {"usage: inventory [1-8]"};
        std::string error;if(!refreshV13(mV13CommandPlayer,error))return {"V13 inventory unavailable: "+error};
        std::vector<std::string> result{"V13 inventory OK; page "+std::to_string(page)+"/8"};
        for(int i=(page-1)*5;i<std::min(page*5,mV13Inventory.size);++i){const auto& s=mV13Inventory.slots[i];result.push_back(std::to_string(i+1)+": "+(s.item.empty()?"empty":s.item+" x"+std::to_string(s.count)));}
        return result;
    }
    if(command=="invauto"){
        if(args.size()!=2||(args[1]!="on"&&args[1]!="off"))return {"usage: invauto on|off"};
        if(mMode!=Mode::Idle||mV12Fight||mV12Slot)return {"stop the active task first"};
        if(args[1]=="off"){mDiscard.reset();core::attack::keyUp();mV16InventoryAuto=false;mV13Live=false;mV12AutoTool=false;mV12Hotbar={};mV12Stock.clear();return {"V13 live inventory off"};}
        mV16InventoryAuto=true;
        std::string error;mV13Live=true;if(!refreshV13(mV13CommandPlayer,error)){mV13Live=false;return {"V13 inventory unavailable: "+error};}
        mV12AutoTool=true;return {"V15 live inventory + autotool enabled (hotbar 1-9)"};
    }
    if(command=="count"){
        if(args.size()!=2)return {"usage: count <item>"};
        std::string error;if(!refreshV13(mV13CommandPlayer,error))return {"V13 inventory unavailable: "+error};
        auto item=v12::normalize(toLower(args[1]));return {"V13 "+item+" = "+std::to_string(v12::quantity(mV13Inventory.stock,item))};
    }
    if(command=="discardstone"){
        if(args.size()!=2||(args[1]!="on"&&args[1]!="off"))return {"usage: discardstone on|off"};
        const bool enabled=args[1]=="on";
        Settings::get().set("discardExcessStone",enabled?"true":"false");
        if(!enabled&&mDiscard.phase!=inventorypressure::Discard::Phase::Idle){
            core::attack::keyUp();mDiscard.waitManually();
        }
        mDiscard.retryWhenStoneMoves=enabled;
        return {enabled?"Excess stone disposal enabled (default Q binding)":"Excess stone disposal disabled; free inventory space manually"};
    }
    const bool portals=command=="lightnether"||command=="enternether"||command=="returnoverworld"||command=="activateend"||command=="enterend"||command=="stronghold"||command=="dragon";
    const bool needsInventory=portals||command=="supply"||command=="mine"||command=="goto"||command=="get"||command=="craftplan"||command=="fight";
    // These also work without it, but then cannot eat, fight or replant.
    const bool usesInventory=needsInventory||command=="farm"||command=="follow"||command=="explore"||command=="getto"||command=="build";
    bool inventoryFresh=false;
    if(usesInventory && mV16InventoryAuto && Settings::get().getBool("v16AutoInventory",true) && !mV13Live){
        std::string error;
        mV13Live=true;
        if(!refreshV13(mV13CommandPlayer,error)){
            mDiscard.reset();core::attack::keyUp();mV13Live=false;mV12AutoTool=false;mV12Hotbar={};mV12Stock.clear();
            if(needsInventory)return {"V16 inventory unavailable: "+error,"Auto inventory not ready; no task started"};
        }else{
            mV12AutoTool=true;inventoryFresh=true;
            log("V16 automatic inventory + hotbar ready");
        }
    }
    if(mV13Live&&(command=="tool"||command=="stock"))return {"V13 live inventory active; manual declarations disabled"};
    if(mV13Live&&needsInventory&&!inventoryFresh){
        std::string error;if(!refreshV13(mV13CommandPlayer,error))return {"V13 inventory unavailable: "+error};
    }
    if(command=="lightnether"||command=="enternether"||command=="returnoverworld"){
        if(args.size()!=1)return {"usage: lightnether | enternether | returnoverworld"};
        if(mMode!=Mode::Idle||mV20Wait||!mInventoryRequired.empty()||
           (!mSupplySession.goal.empty()&&!mSupplySession.paused))return {"stop the active task first"};
        if(!mV13Live||!mV13CommandPlayer)return {"enable invauto on first"};
        auto* dimension=mV13CommandPlayer->dimension();
        const int from=dimension?dimension->id():-1;
        if(from<0||from>1||(command=="enternether"&&from!=0)||(command=="returnoverworld"&&from!=1))
            return {"Use enternether in the Overworld and returnoverworld in the Nether"};
        resetV20Wait();mEndEnter=command!="lightnether";mPortalWantedDimension=command=="returnoverworld"?0:command=="enternether"?1:-1;mPortalDeparture=from;
        mV20Wait=v12::Need{"portal","nether_portal",1,"obsidian"};
        if(mEndEnter&&mPortalBookmarks[from]){ // However far off, if the bot knows where it is.
            mTrailTrouble=0;mTrailFar=3;
            if(nextWayBack(mV13CommandPlayer))return {"Going back to the recorded portal first; close panel"};
        }
        return {"Nether portal operation queued; requires an existing obsidian frame; close panel"};
    }
    if(command=="stronghold"){
        if(args.size()!=1)return {"usage: stronghold"};
        if(mMode!=Mode::Idle||mV20Wait||!mInventoryRequired.empty()||mRingSurvey.active()||mEyeSurvey.active()||mEyeThrowQueued||
           (!mSupplySession.goal.empty()&&!mSupplySession.paused))return {"stop the active task first"};
        if(!mV13Live||!mV13CommandPlayer)return {"enable invauto on first"};
        auto* dimension=mV13CommandPlayer->dimension();
        if(!dimension||dimension->id()!=0)return {"The stronghold lies in the Overworld; go there first"};
        std::string error;
        if(!refreshV13(mV13CommandPlayer,error))return {"live inventory unavailable"};
        const int eyes=v12::quantity(mV13Inventory.stock,"ender_eye");
        const int set=int(mEyesSet.size());
        if(eyes+set<12)return {"The portal takes "+(set?std::to_string(12-set)+" more":std::string("12"))+" eyes of ender and you have "+std::to_string(eyes)+"; endprep makes them"};
        mSupplySession.clear();resetV20Wait();if(!mBeat||!mOwnedBefore)mOwnedBefore=mV13Inventory.stock;
        mV20Wait=v12::Need{"seek","end_portal",1,""};
        return {"Looking for the stronghold and its End portal; close panel"};
    }
    if(command=="dragon"){
        if(args.size()>2||(args.size()==2&&args[1]!="exit"))return {"usage: dragon [exit]"};
        if(mMode!=Mode::Idle||mV20Wait||!mInventoryRequired.empty()||(!mSupplySession.goal.empty()&&!mSupplySession.paused))return {"stop the active task first"};
        if(!mV13Live||!mV13CommandPlayer)return {"enable invauto on first"};
        auto* dimension=mV13CommandPlayer->dimension();
        if(!dimension||dimension->id()!=2)return {"The dragon lives in the End; enterend goes there"};
        std::string error;
        if(!refreshV13(mV13CommandPlayer,error))return {"live inventory unavailable"};
        const int arrows=v12::quantity(mV13Inventory.stock,"arrow"),bows=v12::quantity(mV13Inventory.stock,"bow");
        mSupplySession.clear();resetV20Wait();if(!mBeat||!mOwnedBefore)mOwnedBefore=mV13Inventory.stock;
        mV20Wait=v12::Need{"dragon","dragon",1,""};mDragon.exit=args.size()==2;
        std::vector<std::string> result{"Fighting the dragon; close panel and keep an eye on it"};
        if(!bows||arrows<16)result.push_back("Without a bow and 16 arrows the crystals keep healing it");
        return result;
    }
    if(command=="beatgame"||command=="zerar"){
        if(args.size()!=1)return {"usage: beatgame"};
        if(const auto* here=mV13CommandPlayer?mV13CommandPlayer->dimension():nullptr;here&&here->id()==2){ // No supplies in the End, and no way back but past the dragon.
            auto result=executeCommand("dragon exit");
            if(mV20Wait&&mV20Wait->action=="dragon")mOnward=mBeat=true;
            return result;
        }
        auto result=executeCommand("supply end_prep 1");
        if(mSupplySession.goal=="end_prep"){mOnward=mBeat=true;mSupplySession.endOpen=mEndOpenAt.has_value();result.push_back("Then the stronghold, the End portal and the dragon. stop ends it at any time");}
        return result;
    }
    if(command=="activateend"||command=="enterend"){
        if(args.size()!=1)return {"usage: activateend | enterend"};
        if(mMode!=Mode::Idle||mV20Wait||!mInventoryRequired.empty()||
           (!mSupplySession.goal.empty()&&!mSupplySession.paused))return {"stop the active task first"};
        if(!mV13Live||!mV13CommandPlayer)return {"enable invauto on first"};
        auto* dimension=mV13CommandPlayer->dimension();
        if(!dimension||dimension->id()!=0)return {"End portal activation and entry require the Overworld"};
        resetV20Wait();mEndEnter=command=="enterend";mPortalWantedDimension=2;mPortalDeparture=0;
        mV20Wait=v12::Need{"portal","end_portal",1,"end_portal_frame"};
        return {mEndEnter?"End portal activation and entry queued; close panel":"End portal activation queued; close panel"};
    }
    if(command=="tool"){
        if(args.size()!=3)return {"usage: tool <1-9> <item|empty>"};
        int n=0;if(!parseInteger(args[1],n)||n<1||n>9)return {"slot must be 1-9"};
        if(mMode!=Mode::Idle||mV12Fight||mV12Slot)return {"stop the active task first"};
        mV12Hotbar[n-1]=args[2]=="empty"?"":v12::normalize(toLower(args[2]));
        return {"V12 declared slot "+std::to_string(n)+": "+args[2]+" (not read from game)"};
    }
    if(command=="autotool"){
        if(args.size()!=2||(args[1]!="on"&&args[1]!="off"))return {"usage: autotool on|off"};
        if(mMode!=Mode::Idle||mV12Fight||mV12Slot)return {"stop the active task first"};
        mV12AutoTool=args[1]=="on";return {"V12 autotool "+args[1]};
    }
    if(command=="slot"){
        int n=0;if(args.size()!=2||!parseInteger(args[1],n)||n<1||n>9)return {"usage: slot <1-9>"};
        stop();mV12Slot=n;return {"V12 slot queued; close panel"};
    }
    if(command=="stock"){
        if(args.size()==2&&args[1]=="clear"){mV12Stock.clear();return {"V12 stock cleared"};}
        int n=0;if(args.size()!=3||!parseInteger(args[2],n)||n<0||n>100000)return {"usage: stock <item> <count>"};
        mV12Stock[v12::normalize(toLower(args[1]))]=n;return {"V12 stock declared (unverified): "+args[1]+" "+args[2]};
    }
    if(command=="supply"){
        int n=1;if(args.size()<2||args.size()>3||(args.size()==3&&(!parseInteger(args[2],n)||n<1||n>64)))return {"usage: supply <item> [1-64]"};
        if(mMode!=Mode::Idle||mV20Wait||!mInventoryRequired.empty()||mV12Fight||mV12Slot||
           (!mSupplySession.goal.empty()&&!mSupplySession.paused)||
           !mV13Live||!mV12AutoTool)return {"Supply requires idle bot, live inventory and autotool; stop existing goal first"};
        std::string error;
        if(!mV13CommandPlayer||!refreshV13(mV13CommandPlayer,error))return {"live inventory unavailable"};
        mAfterFood.clear();mBackToWork=false;mFoodHad=-1;mWornSeen=false;mSupplySession.start(v12::calledBy(v12::normalize(toLower(args[1])),false),n,256);mOnward=mBeat=false;mRescue={};mFall={};
        return {"Supply goal queued: "+mSupplySession.goal+"; close panel to plan from live terrain"};
    }
    if(command=="get"||command=="craftplan"){
        int n=1;if(args.size()<2||args.size()>3||(args.size()==3&&(!parseInteger(args[2],n)||n<1||n>64)))return {"usage: get <item> [1-64]"};
        auto stock=mV12Stock;for(auto& i:mV12Hotbar)if(!i.empty()&&v12::tier(i,"pickaxe")+v12::tier(i,"sword")>0)stock[i]=std::max(1,stock[i]);
        auto step=v12::next(stock,mV12Hotbar,v12::normalize(toLower(args[1])),n);
        auto msg="V12 next: "+step.action+" "+std::to_string(step.count)+" "+step.item+(step.station.empty()?"":" @ "+step.station);
        if(command=="get"&&step.action=="mine"&&mV12AutoTool){log(msg);return executeCommand("mine "+step.item+" "+std::to_string(step.count));}
        return {msg,mV13Live?"V13 live inventory; crafting still manual":"V12 stock manual; update stock after each step"};
    }
    if(command=="fight"){
        int n=1;if(args.size()>2||(args.size()==2&&(!parseInteger(args[1],n)||n<1||n>5)))return {"usage: fight [1-5]"};
        int slot=v12::choose(mV12Hotbar,{"sword",1});if(slot<0)return {"V12 declare a sword: tool <slot> <sword>"};
        stop();mV12Slot=slot;mV12Fight=n;mV12FightDelay=12;
        return {"V12 assisted attack: aim at mob, close panel; stop cancels"};
    }
    if (command == "plan") {
        if (args.size() != 2) return {"usage: plan <item>"};
        return survivalPlan(toLower(args[1]));
    }
    if ((command == "goto" || command == "mine" || command == "getto" || command == "gettoblock" ||
         command == "farm" || command == "follow" || command == "build" ||
         command == "explore") && !Settings::get().getBool("v5MoveEnabled", true)) {
        return {"V5: movement locked for diagnostic; check HUD first"};
    }

    if (command == "goto") {
        if (args.size() < 2) return {"usage: goto <x> [y] <z>"};
        Goal goal;
        goal.type = Goal::Type::Block;
        if (args.size() == 4) {
            if (!parseInteger(args[1],goal.x) || !parseInteger(args[2],goal.y) || !parseInteger(args[3],goal.z))
                return {"invalid coordinates"};
        } else if (args.size() == 3) {
            if (!parseInteger(args[1],goal.x) || !parseInteger(args[2],goal.z)) return {"invalid coordinates"};
            goal.type = Goal::Type::XZ;
        } else return {"usage: goto <x> [y] <z>"};
        if (goal.x < -30000000 || goal.x > 30000000 || goal.z < -30000000 || goal.z > 30000000 ||
            (goal.type == Goal::Type::Block && (goal.y < -64 || goal.y > 319))) return {"coordinates out of range"};
        beginMovementTask();
        ++mGeneration;
        mPendingPath.reset();
        mComputing = false;
        mMode = Mode::Goto;
        mGoal = goal;
        mMineTarget.clear();
        mMineRemaining = 0;
        mBlacklist.clear();
        mDirectBreakTarget.reset();
        mExecutor.reset();
        log("goto " + std::to_string(goal.x) + " " + std::to_string(goal.y) + " " + std::to_string(goal.z));
        return {"pathing to " + std::to_string(goal.x) + " " + std::to_string(goal.y) + " " +
                std::to_string(goal.z)};
    }

    if (command == "mine") {
        if (args.size() < 2 || args.size() > 3) return {"usage: mine <block> [count]"};
        int count = 0;
        if (args.size() == 3 && (!parseInteger(args[2],count) || count < 0 || count > 1000000))
            return {"invalid count (use an integer 0-1000000)"};
        const auto wanted=v12::miningTarget(v12::calledBy(v12::normalize(toLower(args[1])),true));
        if(mV12AutoTool){auto req=v12::requirement(wanted);
            if(req.minimum>0&&v12::choose(mV12Hotbar,req)<0&&
               (!mV13Live||v12::availableTier(mV12Hotbar,mV13Inventory.stock,req.kind)<req.minimum))return {"V12 missing suitable declared "+req.kind+"; try craftplan"};}
        beginMovementTask();
        ++mGeneration;
        mPendingPath.reset();
        mComputing = false;
        mMode = Mode::Mine;
        mMineTarget = wanted;
        mV13Drop.clear();mMiningLogDrop.clear();mV13DropBaseline=-1;
        if(mV13Live){
            mV13Drop=v12::miningDrop(mMineTarget);
            if(!mV13Drop.empty())mV13DropBaseline=v12::quantity(mV13Inventory.stock,mV13Drop);
        }
        mMineRemaining = count;
        mMinedCount = mEmptyPickups = 0;
        mMineScanCooldown = 0;
        mExploreTries = 0;
        mGoal.reset();
        mBlacklist.clear();
        mDirectBreakTarget.reset();
        mExecutor.reset();
        mMineClock=std::chrono::steady_clock::now();
        log("mining " + mMineTarget);
        return {"mining " + mMineTarget};
    }

    if (command == "getto" || command == "gettoblock") {
        if (args.size()!=2) return {"usage: getto <block>"};
        beginMovementTask();
        ++mGeneration;
        mPendingPath.reset();
        mPendingScan.reset();
        mComputing = false;
        mScanComputing = false;
        mMode = Mode::GotoBlock;
        mMineTarget = v12::calledBy(v12::normalize(toLower(args[1])),true);
        mMineScanCooldown = 0;
        mGoal.reset();
        mBlacklist.clear();
        mDirectBreakTarget.reset();
        mFollowTarget = nullptr;
        mExecutor.reset();
        log("getting to " + mMineTarget);
        return {"pathing to nearest " + mMineTarget};
    }

    if (command == "farm") {
        if(args.size()!=1)return {"usage: farm"};
        beginMovementTask();
        ++mGeneration;
        mPendingPath.reset();
        mPendingScan.reset();
        mComputing = false;
        mScanComputing = false;
        mMode = Mode::Farm;
        mMinedCount = 0;mSecondLook = -1;
        mMineTarget = "crops";
        mMineScanCooldown = 0;
        mGoal.reset();
        mBlacklist.clear();
        mDirectBreakTarget.reset();
        mExploreTries = 0;
        mExecutor.reset();
        log("farming (breaks crops at any growth stage)");
        return {"farming crops"};
    }

    if (command == "follow") {
        if(args.size()>2)return {"usage: follow [name]"};
        beginMovementTask();
        ++mGeneration;
        mPendingPath.reset();
        mPendingScan.reset();
        mComputing = false;
        mScanComputing = false;
        mMode = Mode::Follow;
        mFollowTarget = nullptr;
        mGoal.reset();
        mBlacklist.clear();
        mDirectBreakTarget.reset();
        mExecutor.reset();
        mFollowRefreshCooldown = 0;
        mFollowName = args.size() >= 2 ? toLower(args[1]) : "";
        log(mFollowName.empty() ? "following nearest player" : "following " + mFollowName);
        return {mFollowName.empty() ? "following nearest player" : "following " + mFollowName};
    }

    if (command == "build") {
        if (args.size()!=2) return {"usage: build <name.mcstructure|name.litematic>"};
        std::string file = args[1];
        const auto extension=toLower(std::filesystem::path(file).extension().string());
        if (extension!=".mcstructure"&&extension!=".litematic") {
            file += ".litematic";
        }
        const auto origin=mV13CommandPlayer?playerFeetBlock(mV13CommandPlayer->position()):std::nullopt;
        if (!origin) return {"build requires a valid local player position"};
        std::vector<BuildCell> staged;
        if (!loadBuild(file,*origin,staged))
            return {"failed to load " + file + " (put it in the mod data folder)"};
        beginBuild(file,std::move(staged));
        log("building " + file + ": " + std::to_string(mBuildCells.size()) + " cells");
        return {"building " + file};
    }

    if (command == "explore") {
        if(args.size()!=1)return {"usage: explore"};
        beginMovementTask();
        ++mGeneration;
        mPendingPath.reset();
        mPendingScan.reset();
        mComputing = false;
        mScanComputing = false;
        mMode = Mode::Explore;
        mGoal.reset();
        mBlacklist.clear();
        mDirectBreakTarget.reset();
        mExecutor.reset();
        mExploreTries = 0;
        log("exploring the world");
        return {"exploring — walks in widening directions"};
    }

    if (command == "status") {
        feedback.push_back("mode: " + modeLabel());
        if (mV13CommandPlayer) {
            const auto health = core::health(mV13CommandPlayer);
            const auto food = core::hunger(mV13CommandPlayer);
            feedback.push_back((health ? "health: " + std::to_string(int(std::ceil(*health))) :
                                         "health: not readable here ("+core::healthSource()+"), about " + std::to_string(20 - mHurt) + " by estimate") +
                               (food ? ", food: " + std::to_string(*food) : ", food: not readable here"));
        }
        if (mGoal) {
            feedback.push_back("goal: " + std::to_string(mGoal->x) + " " + std::to_string(mGoal->y) + " " +
                               std::to_string(mGoal->z));
        }
        if (mExecutor.hasPath()) {
            const auto snap = mExecutor.snapshot();
            feedback.push_back("path: " + std::to_string(snap.edgeIndex) + "/" +
                               std::to_string(snap.edgeCount));
        }
        if (mMode == Mode::Mine) {
            feedback.push_back("mined: " + std::to_string(mMinedCount) +
                               (mMineRemaining > 0 ? " / " + std::to_string(mMineRemaining) : ""));
        }
        return feedback;
    }

    if (command == "set") {
        if (args.size() != 3) return {"usage: set <key> <value>"};
        return Settings::get().set(args[1], args[2]);
    }

    if (command == "settings") {
        return Settings::get().list();
    }

    if (command == "help") {
        return {
            "goto <x> [y] <z>; getto <block>; follow [name]; explore",
            "mine <block> [count]; farm; build <file>",
            "get <item> [count]; craft <item> [count]; food [count]",
            "netherprep; endprep; stronghold; dragon; beatgame; torch",
            "stop; resume; status; inventory [page]",
            "set <key> <value>; settings; autotool on|off",
        };
    }

    return {"unknown command: " + command + " (try help)"};
}

bool Bot::blacklisted(const BlockPos &pos) const {
    return std::find(mBlacklist.begin(), mBlacklist.end(), pos) != mBlacklist.end() || barred(pos);
}
bool Bot::barred(const BlockPos& pos) const {
    return std::find(mV18FailedOres.begin(),mV18FailedOres.end(),pos)!=mV18FailedOres.end() ||
        std::any_of(mDangers.begin(),mDangers.end(),[&](const Danger& d){return distSq(d.at,pos)<=144;});
}

// An ore that could not be dug out from one place is often free from the next. Before leaving, those
// skipped around here get another try, once for everything mined in between.
bool Bot::secondLook(const BlockPos& feet) {
    if (mSecondLook == mMinedCount) return false;
    mSecondLook = mMinedCount;
    if (!std::erase_if(mBlacklist, [&](const BlockPos& p) { return distSq(p, feet) <= 64; })) return false;
    mScanState.reset(); mMineScanCooldown = 0;
    log("Looking again at what was skipped here");
    return true;
}

void Bot::adoptPendingPath() {
    std::shared_ptr<const Path> pending;
    {
        std::lock_guard lock(mPendingMutex);
        pending = mPendingPath;
        mPendingPath.reset();
    }
    if (!pending) return;

    if (!pending->edges.empty()) {
        mExecutor.setPath(pending);
        log(pending->complete
                ? "path found (" + std::to_string(pending->edges.size()) + " moves)"
                : "partial path (" + std::to_string(pending->edges.size()) + " moves)");
        return;
    }

    if ((mMode == Mode::Mine || mMode == Mode::GotoBlock || mMode == Mode::Farm) && mGoal) {
        // blacklistClosestOnFailure: mark this target impossible, try the next.
        mBlacklist.push_back({mGoal->x, mGoal->y, mGoal->z});
        mGoal.reset();
        mMineScanCooldown = 0;
        log("target unreachable, trying next");
    } else if (mMode == Mode::Follow || mMode == Mode::Explore) {
        mGoal.reset();
        if (mMode == Mode::Explore) ++mExploreTries;
        log(mMode == Mode::Explore ? "direction unreachable, trying another"
                                   : "path to player failed, retrying");
    } else {
        log("no path found");
        stop();
    }
}

// Nothing around here, but some was seen from farther away, or on the way here: straight to it.
// Every place is gone to once.
bool Bot::goToSeen(sdk::Player* player){
    if(!player||mMode!=Mode::Mine||mBackToWork||!OreMap::keeps(mMineTarget)||!Settings::get().getBool("exploreForBlocks",true))return false;
    const auto feet=standingBlock(player);const double near=oreRadius();
    const auto done=[&](const BlockPos& p){
        return distSq(p,feet)<near*near||std::any_of(mV16Visited.begin(),mV16Visited.end(),[&](const BlockPos& v){return distSq(v,p)<100;});};
    auto seen=mOres.recall(World::get(),feet,mMineTarget,64.,[&](const BlockPos& p){return done(p)||blacklisted(p);});
    if(!seen&&!mDangers.empty()&&healthLost(player)<7){ // Better back to where an archer was a while ago than on and on into the unknown.
        const auto near12=[](const Danger& d,const BlockPos& p){return distSq(d.at,p)<=144;};
        seen=mOres.recall(World::get(),feet,mMineTarget,128.,[&](const BlockPos& p){
            return distSq(p,feet)<near*near||std::find(mBlacklist.begin(),mBlacklist.end(),p)!=mBlacklist.end()||std::find(mV18FailedOres.begin(),mV18FailedOres.end(),p)!=mV18FailedOres.end()||
                std::any_of(mDangers.begin(),mDangers.end(),[&](const Danger& d){return d.ticks>3300&&near12(d,p);});});
        if(seen){std::erase_if(mDangers,[&](const Danger& d){return near12(d,*seen);});log("The archer there should be gone by now");}
    }
    if(!seen)return false;
    mV16Visited.push_back(*seen);
    mV16Explore=true;mGoal=Goal{Goal::Type::Near,seen->x,seen->y,seen->z,4,{}};mRouteFailures=0;mV14RouteBlocks=0;mV16PathDelay=0;mV16AvoidStart.reset();mV16AvoidDest.reset();
    mExecutor.reset(player);mScanState.reset();mPendingScan.reset();
    log("Seen before: "+std::string(terrain14::name(World::get(),*seen))+" at "+std::to_string(seen->x)+" "+std::to_string(seen->y)+" "+std::to_string(seen->z));
    return true;
}
bool Bot::beginV16Explore(sdk::Player* player){
    if(!player || mMode!=Mode::Mine || !Settings::get().getBool("exploreForBlocks",true) || !Settings::get().getBool("v16Explore",true))return false;
    if(mExploreTries>=std::clamp(Settings::get().getInt("v16ExploreLimit",12),1,32))return false;
    const auto feet=standingBlock(player);
    int attempt=mExploreTries++;
    // Legs of the same length whichever way, each through ground that is mostly unseen.
    const int reach=std::clamp(Settings::get().getInt("mineScanRadius",32),12,32);
    const auto distance=[&](int h){return h%2?reach*5/7:reach;};
    if(mV16Visited.empty() || !(mV16Visited.back()==feet))mV16Visited.push_back(feet);
    // Straight on as long as that leads into new ground: turning at every stop looks at the same rock again.
    if(mExploreHeading<0)mExploreHeading=int(std::lround(player->rotation().y/45.f))&7;
    int chosen=mExploreHeading;double best=-1e9;
    for(const int turn:{0,1,-1,2,-2,3,-3,4}){
        const int h=(mExploreHeading+turn)&7;const double x=feet.x+kHeadings[h][0]*distance(h),z=feet.z+kHeadings[h][1]*distance(h);
        double room=reach-2;for(const auto& old:mV16Visited)room=std::min(room,std::hypot(old.x-x,old.z-z));
        if(const double score=room*4-std::abs(turn)*4;score>best){best=score;chosen=h;}
    }
    mExploreHeading=chosen;const int* dir=kHeadings[chosen];
    Goal g;g.type=Goal::Type::XZ;g.x=feet.x+dir[0]*distance(chosen);g.z=feet.z+dir[1]*distance(chosen);
    const auto depth=player->dimension()&&player->dimension()->id()==0?oreDepth(v12::normalize(mMineTarget)):std::nullopt;
    // A staircase towards deeper terrain, not a vertical shaft. The V14 planner checks every edge.
    if(Settings::get().getBool("v14Dig",true) && depth && feet.y>*depth+2 && attempt%4!=3){
        g.type=Goal::Type::Near;g.radius=2;g.y=std::max(*depth,feet.y-24);
        g.x=feet.x+dir[0]*12;g.z=feet.z+dir[1]*12;
    }
    // Trees do not grow in caves: up first, by a staircase as well.
    if(const auto drop=v12::normalize(mMineTarget);!depth&&(drop=="wood_log"||v12::woodLog(drop))&&player->dimension()&&player->dimension()->id()==0)
        if(const auto roof=openGround(World::get(),feet.x,feet.z);roof&&roof->y>feet.y+8){
            const auto out=wayUp(World::get(),feet,mV16Visited);
            const int top=(out?out->y:roof->y+1),up=std::min(top,feet.y+24);
            g.type=Goal::Type::Near;g.radius=2;g.y=up;
            if(out&&up==top){g.x=out->x;g.z=out->z;}else{g.x=feet.x+dir[0]*12;g.z=feet.z+dir[1]*12;}
        }
    if(g.x < -30000000 || g.x > 30000000 || g.z < -30000000 || g.z > 30000000)return false;
    mV16Visited.push_back({g.x,g.type==Goal::Type::XZ?feet.y:g.y,g.z});
    mV16Explore=true;mGoal=g;mRouteFailures=0;mV14RouteBlocks=0;mV16PathDelay=0;mV16AvoidStart.reset();mV16AvoidDest.reset();
    mExecutor.reset(player);mScanState.reset();mPendingScan.reset();
    log("V16 exploring for "+mMineTarget+" region "+std::to_string(mExploreTries)+" -> "+std::to_string(g.x)+","+(g.type==Goal::Type::XZ?"*":std::to_string(g.y))+","+std::to_string(g.z));
    return true;
}
void Bot::trackV36RouteProgress(const BlockPos& feet){
    if(!mGoal)return;
    bool changed=!mV36RouteGoal||mV36RouteGoal->type!=mGoal->type||
        mV36RouteGoal->x!=mGoal->x||mV36RouteGoal->y!=mGoal->y||
        mV36RouteGoal->z!=mGoal->z||mV36RouteGoal->radius!=mGoal->radius;
    double distance=mGoal->heuristic(feet);
    if(changed){
        mV36RouteGoal=mGoal;mV36BestRouteDistance=distance;
        mV36BlockedEdges.clear();mRouteFailures=0;mRouteEdits.clear();return;
    }
    if(distance+0.25<mV36BestRouteDistance){
        mV36BestRouteDistance=distance;mRouteFailures=0;
    }
}
void Bot::rememberV36Station(const BlockPos& position,const std::string& item){
    auto found=std::find_if(mV36Stations.begin(),mV36Stations.end(),[&](const auto& station){return station.first==position;});
    if(found==mV36Stations.end())mV36Stations.emplace_back(position,item);
}
void Bot::retryV16Route(sdk::Player* player, const std::string& reason, std::optional<Executor::BlockedEdge> blocked){
    if(mV14RouteDig&&std::exchange(mDugAhead,false)){ // From closer by it may go better.
        core::attack::release();mV14RouteDig=false;mDirectBreakTarget.reset();mV12Selected=false;mV11Primed=false;mV11HeldTicks=0;
        mDigAheadPause=200;log("Not from here: "+reason);return;
    }
    core::attack::releaseSlot();core::attack::release();mExecutor.reset(player);mRoutePlanner.clear();
    mV14RouteDig=false;mDirectBreakTarget.reset();mV12Selected=false;mV12ToolDelay=0;
    mV11Primed=false;mV11HeldTicks=0;
    if (!blocked && mV14EdgeDest && player)
        blocked = Executor::BlockedEdge{routeBlock(player), *mV14EdgeDest};
    if (blocked) {
        mV16AvoidStart = blocked->first;
        mV16AvoidDest = blocked->second;
        if (std::find(mV36BlockedEdges.begin(), mV36BlockedEdges.end(), *blocked) == mV36BlockedEdges.end()) {
            if (mV36BlockedEdges.size() == 64) mV36BlockedEdges.erase(mV36BlockedEdges.begin());
            mV36BlockedEdges.push_back(*blocked);
        }
    }
    mV14EdgeDest.reset();
    if(++mRouteFailures<(mPickup?4:8)){mV16PathDelay=5;log("V16 replan: "+reason+" retry "+std::to_string(mRouteFailures));return;}
    if(mPickup){loseDrop(player,reason);return;}
    if(mMode==Mode::Build){mV36BlockedEdges.clear();abandonSite(reason);return;}
    if(mMode==Mode::Mine){
        if(!mV19Supply.empty()&&(mMineTarget=="crafting_table"||mMineTarget=="furnace")){
            stop();log("V36 portable station unreachable; task paused");return;
        }
        bool wasExploring=mV16Explore;
        if(!wasExploring&&mGoal)mBlacklist.push_back({mGoal->x,mGoal->y,mGoal->z});
        mGoal.reset();mV16Explore=false;mRouteFailures=0;
        mV36RouteGoal.reset();mV36BlockedEdges.clear();
        mScanState.reset();mPendingScan.reset();mMineScanCooldown=0;
        if(!wasExploring){log("V36 unreachable ore skipped; scanning another target");return;}
        if(beginV16Explore(player))return;
    }
    if(mMode==Mode::Explore&&mGoal&&nextExploreDirection())return;
    if((mMode==Mode::GotoBlock||mMode==Mode::Farm)&&mGoal){
        mBlacklist.push_back({mGoal->x,mGoal->y,mGoal->z});
        mGoal.reset();mRouteFailures=0;mScanState.reset();mPendingScan.reset();mMineScanCooldown=0;
        log("Unreachable target skipped; scanning another");return;
    }
    if(mMode==Mode::Follow){
        mGoal.reset();mRouteFailures=0;mFollowRefreshCooldown=std::max(mFollowRefreshCooldown,40);
        log("Follow route blocked; trying again shortly");return;
    }
    if(mPortalReturning&&++mTrailTrouble<=8){ // Another stretch of the trail, shorter or longer.
        static constexpr int kFar[]={1,5,2,8,0,3,12,1};
        mTrailFar=kFar[(mTrailTrouble-1)&7];log("Way back: trying another way, "+reason);nextWayBack(player);return;
    }
    if(recoverHuntRoute(player,reason)||fallBackEndPearls(player))return;
    if(mStationTerrainTravelling){failStationRecovery(player,reason);return;}
    stop();log("V16 route stopped: "+reason+" (retry limit)");
}
// The same block placed and dug out over and over: this way leads nowhere.
bool Bot::goingInCircles(sdk::Player* player,const BlockPos& edited){
    auto edit=std::find_if(mRouteEdits.begin(),mRouteEdits.end(),[&](const auto& e){return e.at==edited;});
    if(edit==mRouteEdits.end()){
        if(mRouteEdits.size()>=256)mRouteEdits.erase(mRouteEdits.begin());
        mRouteEdits.push_back({edited,1});return false;
    }
    if(++edit->times<5)return false;
    mRouteEdits.clear();mRouteFailures=100;
    retryV16Route(player,"going round in circles");return true;
}
bool Bot::nextExploreDirection(){
    mRoutePlanner.clear();mGoal.reset();mRouteFailures=0;
    if(++mExploreFailures>=8)return false;
    log("Explore: direction unreachable, trying another");return true;
}
// The whole stretch before something has to be dug or placed; the executor rechecks every edge.
std::shared_ptr<const Path> Bot::unobstructed(std::shared_ptr<const Path> path){
    std::size_t count=1;
    while(count<path->edges.size()&&(count<64||path->edges[count-1].water==PathEdge::Water::Swim)){const auto& next=path->edges[count];
        if(!next.toBreak.empty()||!next.toPlace.empty())break;
        ++count;
    }
    return count<path->size()?path->prefix(count):path;
}
void Bot::requestPath(sdk::Player *player) {
    if (!player || !mGoal || mComputing.load()) return;
    // No route begins with the feet over the edge: back to the middle of the block first, crouching.
    if(const auto firm=rimSupport(player);firm&&mRimTicks<30){
        ++mRimTicks;const auto feet=feetPosition(player->position());
        mExecutor.steer(player,{firm->x+.5f,feet.y,firm->z+.5f},false,false,true);return;
    }else if(mRimTicks>0&&!firm){mRimTicks=0;mExecutor.reset(player);}
    if(mV16PathDelay>0){--mV16PathDelay;return;}
    const BlockPos start = routeBlock(player);
    const auto swimming = swimPolicy();
    const auto settle = [&](const BlockPos& from) { // One out of several places.
        const auto ore = mGoal->closest(from);
        mGoal = Goal{Goal::Type::Near, ore.x, ore.y, ore.z, 1, {}};
        mRoutePlanner.narrow(*mGoal);
    };
    if (mGoal->type == Goal::Type::AnyNear && mGoal->isInGoal(start)) settle(start);
    if (mGoal->isInGoal(start) && (swimming == Pathfinder::Swim::Float || !swim::floats(World::get(), start))) {
        onPathFinished(player);
        return;
    }
    trackV36RouteProgress(start);
    // Bounded game-thread search: no live BlockSource reads from a worker.
    // RoutePlanner spreads a long detour over ticks instead of cutting it short.
    Pathfinder::Budget budget;
    budget.maxNodes = std::clamp(Settings::get().getInt("maxNodes", 15000), 16, 30000);
    // Modes that can switch to another target should not think as long about one.
    if(mMode==Mode::Follow)budget.maxNodes=std::min(budget.maxNodes,2048);
    else if(mMode!=Mode::Goto)budget.maxNodes=std::min(budget.maxNodes,mMode==Mode::Build&&mSite.walking?2048:5000);
    budget.digTerrain=(mMode==Mode::Mine||mMode==Mode::Goto||(mMode==Mode::Build&&mSite.walking))&&Settings::get().getBool("v14Dig",true);
    if(mMode==Mode::Build)budget.keep=[this](const BlockPos& p){ // Nor what someone else may have built.
        return ownScaffold(p)||terrain14::building(terrain14::name(World::get(),p))||cellFinished(p);
    };
    budget.allowShallowWater=!mEndTravelling;
    budget.swim=swimming;
    if((mEndTravelling&&!mEndDig)||mStrongholdTravelling)budget.digTerrain=false;
    if(mEndTravelling&&mEndDig)budget.keep=[](const BlockPos& p){return !endportal::placed(terrain14::name(World::get(),p));}; // Out of its own walls, not through those of the room.
    if(mV13Live){
        const auto best=[&](const char* kind){return v12::availableTier(mV12Hotbar,mV13Inventory.stock,kind);};
        budget.tools={best("pickaxe"),best("shovel"),best("axe"),best("hoe")};
    }
    // Digging costs far more than walking, so an exact search for a buried ore
    // examines a whole sphere of rock before the first step.
    if(mMode==Mode::Mine&&budget.digTerrain){
        budget.greed=4.0;budget.maxNodes=std::min(budget.maxNodes,4096);
    }
    if(mPickup){budget.greed=3;budget.maxNodes=std::min(budget.maxNodes,1024);}
    if(mHuntTravelling&&mHunt.leg!=Hunt::Leg::Search){budget.maxNodes=std::min(budget.maxNodes,6000);budget.greed=2;}
    const bool onFoot=mHuntTravelling&&mHunt.leg==Hunt::Leg::Prey&&mV20Wait&&mV20Wait->item=="blaze_rod"; // No digging or bridging under their fire.
    if(onFoot)budget.digTerrain=false;
    std::string bridgeMaterial;
    bool bridgeMaterialOnHotbar = false;
    if (!onFoot && !mStrongholdTravelling && !mPickup && mMode!=Mode::Build && (budget.digTerrain || mStationTerrainTravelling || mHuntTravelling) &&
        Settings::get().getBool("v21Bridge",true) && Settings::get().getBool("allowPlace",true) && mV13Live) {
        std::string error;
        if (refreshV13(player, error)) {
            auto held = std::find_if(mV12Hotbar.begin(), mV12Hotbar.end(), v21::buildingBlock);
            bridgeMaterialOnHotbar = held != mV12Hotbar.end();
            if (bridgeMaterialOnHotbar) bridgeMaterial = *held;
            else for (const auto& [id, count] : mV13Inventory.stock) {
                if (count > 0 && v21::buildingBlock(id)) { bridgeMaterial = id; break; }
            }
            budget.bridgeTerrain = !bridgeMaterial.empty();
            budget.blocks = v21::buildingStock(mV13Inventory.stock);
            budget.deepBridges = budget.bridgeTerrain && player->dimension() && player->dimension()->id()!=0 && !mV21Combat;
        }
    }
    if(mV16AvoidStart && *mV16AvoidStart==start)budget.avoidFirst=mV16AvoidDest;
    else {mV16AvoidStart.reset();mV16AvoidDest.reset();}
    budget.avoidEdges=mV36BlockedEdges;budget.shun=nests(player);for(const auto& d:mDangers)budget.shun.push_back({d.at,5});
    for(const auto& p:mHeaps)budget.shun.push_back({p,3});
    budget.shun.insert(budget.shun.end(),mBerth.begin(),mBerth.end());
    if(mV20Wait&&mV20Wait->item=="end_portal")budget.shun.insert(budget.shun.end(),mRoomDangers.begin(),mRoomDangers.end());
    if((player->dimension()&&player->dimension()->id()!=0)||(mV20Wait&&(mV20Wait->action=="cast"||(mV20Wait->action=="seek"&&mSeek.leg==Seek::Leg::Room)||mEndTravelling)))budget.ledges=kLedge;
    if(mHuntTravelling&&mV20Wait&&mV20Wait->action=="seek"&&mSeek.leg==Seek::Leg::Room){budget.greed=3;budget.maxNodes=std::min(budget.maxNodes,12000);}
    const bool wasSearching=mRoutePlanner.searching();
    auto route=mRoutePlanner.next(start,*mGoal,budget,12);
    if(route.status==RoutePlanner::Status::Searching){
        if(!wasSearching)log("Looking for a longer way around");
        return;
    }
    auto path=std::move(route.path);
    if(mGoal->type==Goal::Type::AnyNear&&path&&!path->edges.empty()){
        const auto several=mGoal->cells.size();
        settle(path->edges.back().dest);
        log("Best of "+std::to_string(several)+": "+std::to_string(mGoal->x)+" "+std::to_string(mGoal->y)+" "+std::to_string(mGoal->z));
    }
    if(mPickup&&(!path||!path->complete||path->cost>Pickup::kMaxRoute)){loseDrop(player,"no short way to it");return;}
    // The first stretch of a long way is good enough; a search that gave up is not.
    if(mHuntTravelling&&mHunt.leg!=Hunt::Leg::Search&&(!path||(!path->complete&&route.nodes>=budget.maxNodes)||path->cost>1200)&&
       recoverHuntRoute(player,"no short way there"))return;
    // Close by, the way to a cell of the plan is either complete or a dead end.
    if(mMode==Mode::Build&&mSite.walking&&path&&!path->complete&&distSq(start,{mGoal->x,mGoal->y,mGoal->z})<24*24){path.reset();mRoutePlanner.clear();}
    if (!path || path->edges.empty()) {
        log("V3 A*: " + std::to_string(route.nodes) + " nodes; no route");
        if(mMode==Mode::Explore){
            if(!nextExploreDirection()){log("Explore: no reachable direction");stop();}
            return;
        }
        if(mMode==Mode::Goto || mV16Explore||(!mV19Supply.empty()&&(mMineTarget=="crafting_table"||mMineTarget=="furnace"))){
            // That search went everywhere it could. Once more, in case terrain was still loading.
            mRouteFailures=std::max(mRouteFailures,6);
            retryV16Route(player,"no way through from here");return;
        }
        if (mMode == Mode::Mine || mMode == Mode::GotoBlock || mMode == Mode::Farm) {
            if(mGoal->type==Goal::Type::AnyNear)mBlacklist.insert(mBlacklist.end(),mGoal->cells.begin(),mGoal->cells.end());
            else mBlacklist.push_back({mGoal->x,mGoal->y,mGoal->z});
            mGoal.reset(); mMineScanCooldown = 10;
            if (++mRouteFailures >= 8) {
                if(!beginV16Explore(player)){log("V3: too many unreachable targets");stop();}
            }
        } else if(mMode==Mode::Follow) {
            mGoal.reset();mExecutor.reset(player);
            mFollowRefreshCooldown=std::max(mFollowRefreshCooldown,20);
        } else if(mMode==Mode::Build) {
            abandonSite("no route");
        } else { stop(); }
        return;
    }
    // Never hand speculative terrain changes to the legacy executor.
    // Commit only the first obstacle-free edge, or mine one verified obstacle and replan.
    if(budget.digTerrain||budget.bridgeTerrain){
        const auto& edge=path->edges.front();
        mV14EdgeDest=edge.dest;
        if(!edge.toBreak.empty()){
            for(const auto& p:edge.toBreak){
                if(beginTerrain14(player,p))return;
                if(clearV36Cover(player,p))return;
            }
            retryV16Route(player,"no reachable safe obstacle");return;
        }
        if(!edge.toPlace.empty()){
            if (!bridgeMaterialOnHotbar && !bridgeMaterial.empty()) {
                mInventoryRequired=bridgeMaterial;mEquippingArmor=false;mV37HotbarPhase=0;
                return;
            }
            const auto place=edge.toPlace.front();
            if (beginV21Place(player,place,bridgeMaterial)) return;
            if (place.click==BlockPos{start.x,start.y-1,start.z}&&World::get().classify(place.target)==World::Class::Air) {
                mExecutor.reset(player);mLean=Lean{start,place,bridgeMaterial};return;
            }
            retryV16Route(player,"V21 bridge support not reachable");return;
        }
        if (digAhead(player, *path)) return;
        path = unobstructed(path);
    }
    mV14EdgeDest = path->edges.back().dest;
    mExecutor.setPath(path);
    if(!route.reused)log("V3 path: " + std::to_string(path->size()) + " moves / " +
        std::to_string(route.nodes) + " nodes");
}

int Bot::oreRadius() const { return std::clamp(Settings::get().getInt("mineScanRadius",24),4,32); }
std::optional<std::vector<BlockPos>> Bot::knownOres(const BlockPos& feet) {
    return mOres.choose(World::get(), feet, mMineTarget, Settings::get().getBool("v14Dig",true), [&](const BlockPos& p) { return blacklisted(p); });
}
void Bot::requestScan(const BlockPos &feet) {
    // Called only by the game tick. Never retain game-owned block pointers.
    if (mMode == Mode::Mine && OreMap::keeps(mMineTarget)) {
        mOres.look(World::get(), feet, oreRadius(), 4);
        auto found = knownOres(feet);
        if (!found) return;
        ScanResult result;
        result.valid = result.exhausted = true; result.radius = oreRadius();
        result.checked = static_cast<int>(mOres.known()); result.hiddenMatches = mOres.hidden(); result.matches = std::move(*found);
        std::lock_guard lock(mScanMutex); mPendingScan = std::move(result);
        return;
    }
    const auto generation = mGeneration.load();
    if (!mScanState || mScanState->generation != generation ||
        mScanState->target != mMineTarget || mScanState->mode != mMode ||
        distSq(mScanState->scan.origin(), feet) > 4.0) {
        const int radius=std::clamp(Settings::get().getInt("mineScanRadius",24),4,32);
        mScanState.emplace(IncrementalScan{generation,mMineTarget,mMode,BlockScan(feet,radius)});
        log("V12 scanning radius="+std::to_string(radius));
    }
    auto &s = *mScanState;
    const bool crop = s.mode == Mode::Farm, mining = s.mode == Mode::Mine;
    const bool done = s.scan.run(World::get(),32768,4,mining,Settings::get().getBool("v14Dig",true),
        [&](const std::string& name,World::Class klass){
            if (klass!=World::Class::Solid && klass!=World::Class::Obstacle && !(crop && klass==World::Class::Passable)) return false;
            return crop ? World::isCropName(name) : World::nameMatches(name,s.target);
        },[&](const BlockPos& p){return blacklisted(p);});
    if (!done) return;
    ScanResult result;
    result.valid=true;result.exhausted=s.scan.exhausted();result.radius=s.scan.radius();
    result.checked=s.scan.checked();result.hiddenMatches=s.scan.hiddenMatches();result.matches=s.scan.take();
    { std::lock_guard lock(mScanMutex); mPendingScan = std::move(result); }
    mScanState.reset();
}
void Bot::adoptPendingScan(const BlockPos &feet, sdk::Player *player) {
    std::optional<ScanResult> pending;
    {
        std::lock_guard lock(mScanMutex);
        pending = std::move(mPendingScan);
        mPendingScan.reset();
    }
    if (!pending || !pending->valid) return;
    mMineScanCooldown = Settings::get().getInt("mineGoalUpdateInterval", 5);
    if (pending->matches.empty()) {
        if (mMode == Mode::Mine) {
            if(secondLook(feet))return;
            log("V16 no eligible match: checked "+std::to_string(pending->checked)+" r="+std::to_string(pending->radius));
            if(goToSeen(player))return;
            if(mMineTarget=="food_block"&&!mV19Supply.empty()&&player){log("That was all there is to eat here");replanSupply(player);return;}
            if(mBackToWork&&v12::foodBlock(mMineTarget)&&mV19Supply.empty()){log("That was all there is to eat here");stop();return;}
            if(mMineTarget=="obsidian"&&mV19Supply.empty()&&mV13Live&&player&&player->dimension()&&player->dimension()->id()==0){
                const int all=std::min(64,v12::quantity(mV13Inventory.stock,"obsidian")+std::max(1,mMineRemaining));
                stop();log("No obsidian around here; making it from lava and water");queueCommand("supply obsidian "+std::to_string(all));return;
            }
            if(mMineTarget=="obsidian"&&!mV19Supply.empty()&&player&&player->dimension()&&player->dimension()->id()==0){
                mNoObsidian=true;mMode=Mode::Idle;mGoal.reset();mMineTarget.clear();mExecutor.reset(player);
                log("No obsidian around here; making it from lava and water");replanSupply(player);return;
            }
            if(beginV16Explore(player))return;
            log("V16 search exhausted; target not found");
            stop();return;
        }
        if (mMode == Mode::Farm) {
            if (!mGoal) {log(mMinedCount?"farm finished: "+std::to_string(mMinedCount)+" harvested":"no crops in range");stop();}return;
        }
        if (!mGoal) {
            log("no " + mMineTarget + " found within " +
                std::to_string(std::clamp(Settings::get().getInt("mineScanRadius", 24), 4, 64)) + " blocks");
            stop();
        }
        return;
    }
    if (mMode == Mode::Mine && player) {
        for (const auto &candidate : pending->matches) {
            if (distSq(candidate, feet) > 49) continue;
            if (!safeV26Mine(player,candidate)||!directBreakInReach(player, candidate)) continue;
            Goal goal;
            goal.type = Goal::Type::Near;
            goal.x = candidate.x; goal.y = candidate.y; goal.z = candidate.z; goal.radius = 1;
            mGoal = goal;
            mExecutor.reset(player);
            beginDirectBreak(candidate);
            log("V6 near target " + std::to_string(candidate.x) + " " +
                std::to_string(candidate.y) + " " + std::to_string(candidate.z));
            return;
        }
    }
    const auto &p = pending->matches.front();
    log("V3 found " + std::to_string(pending->matches.size()) + " at " +
        std::to_string(p.x) + " " + std::to_string(p.y) + " " + std::to_string(p.z));
    if (mMode == Mode::Mine && pending->matches.size() > 1 && OreMap::keeps(mMineTarget)) {
        mGoal = Goal::anyNear(pending->matches); // The route decides which one is the quickest.
        mExecutor.reset();
        return;
    }
    pickScanGoal(pending->matches, feet);
}

static const std::string* cropAt(const BlockPos& p){
    const auto* block=static_cast<const sdk::Block*>(World::get().getBlock(p));
    const auto* name=block?block->fullName():nullptr;
    return name&&World::isCropName(*name)?name:nullptr;
}
void Bot::finishCrop(const BlockPos& cell){
    core::attack::release();mDirectBreakTarget.reset();mV18Failures=0;++mMinedCount;
    mBlacklist.push_back(cell); // Growth is not readable, so never harvest the same cell twice per run.
    mMineScanCooldown=0;
    if(World::get().classify(cell)==World::Class::Air&&Settings::get().getBool("farmReplant",true)&&Settings::get().getBool("allowPlace")){
        mReplant=cell;mReplantWait=0;
    }
}
// True while the harvested cell still needs its seed.
bool Bot::tickReplant(sdk::Player* player){
    if(!mReplant)return false;
    const BlockPos cell=*mReplant,below{cell.x,cell.y-1,cell.z};
    const auto rule=replantRule(mFarmCrop);const std::string seed(rule.item);
    const auto skip=[&](const std::string& why){
        mReplant.reset();
        if(!why.empty()&&why!=mReplantNote){mReplantNote=why;log("replant skipped: "+why);}
        return false;
    };
    std::string error;
    if(seed.empty()||terrain14::name(World::get(),below)!=rule.support)return skip("");
    if(!refreshV13(player,error))return skip("inventory unavailable");
    if(v12::quantity(mV13Inventory.stock,seed)<1){ // The harvest usually brings one within a second.
        if(++mReplantWait<25){mExecutor.pause(player);return true;}
        return skip("no "+seed);
    }
    if(std::find(mV12Hotbar.begin(),mV12Hotbar.end(),seed)==mV12Hotbar.end()){
        mInventoryRequired=seed;mEquippingArmor=false;mV37HotbarPhase=0;return true;
    }
    if(!beginV21Place(player,{cell,below,1},seed,PlaceKind::Crop,v12::normalize(mFarmCrop)))return skip("no clear view of the farmland");
    mReplant.reset();return true;
}

void Bot::pickScanGoal(const std::vector<BlockPos> &matches, const BlockPos &feet) {
    for (const BlockPos &pos : matches) {
        Goal goal;
        goal.type = Goal::Type::Near;
        goal.x = pos.x;
        goal.y = pos.y;
        goal.z = pos.z;
        goal.radius = 1;
        // Harvest from inside the crop: nothing is in the way and the drops land at the feet.
        if (mMode == Mode::Farm && World::get().canWalkThrough(pos) && World::get().canWalkOn({pos.x,pos.y-1,pos.z}))
            goal.type = Goal::Type::Block;
        if (mGoal && mGoal->type == goal.type && mGoal->x == goal.x && mGoal->y == goal.y &&
            mGoal->z == goal.z) {
            return; // already pathing to this target
        }
        (void)feet;
        mGoal = goal;
        mExecutor.reset();
        return;
    }
}

void Bot::updateFollowGoal(sdk::Player *player) {
    if(!player)return;
    const auto isPlayer=sdk::actorIsPlayer();
    if(!sdk::nearbyAvailable()||!isPlayer){
        stop();log("Follow unavailable: nearby player classification is not supported");
        return;
    }
    const int radius=std::clamp(Settings::get().getInt("followRadius",3),0,16);
    const auto range=static_cast<float>(std::clamp(Settings::get().getInt("followRange",30),1,64));
    const sdk::NearbyActors actors(player,{range,range,range},sdk::kMobActorTypeFilter);
    const auto chosen=selectFollowTarget(actors.begin,actors.end,player,isPlayer,[&](void* actor){
        if(mFollowName.empty())return true;
        const auto name=toLower(stripColorCodes(static_cast<sdk::Player*>(actor)->name()));
        return name.find(mFollowName)!=std::string::npos;
    },[](void* actor){return static_cast<sdk::Actor*>(actor)->position();});
    if(!chosen){
        if(mGoal||mFollowTarget){
            mGoal.reset();mFollowTarget=nullptr;mExecutor.reset(player);
            log("Follow target lost; waiting to reacquire");
        }
        mFollowRefreshCooldown=40;
        return;
    }
    const auto target=chosen->feet;
    if(chosen->actor!=mFollowTarget||!mGoal){
        mFollowTarget=chosen->actor;
        mGoal=Goal{Goal::Type::Near,target.x,target.y,target.z,radius};
        mExecutor.reset(player);
        log("following player at "+std::to_string(target.x)+" "+std::to_string(target.y)+" "+std::to_string(target.z));
    }else if(std::abs(target.x-mGoal->x)>radius||std::abs(target.y-mGoal->y)>radius||
             std::abs(target.z-mGoal->z)>radius){
        mGoal->x=target.x;mGoal->y=target.y;mGoal->z=target.z;
        mExecutor.reset(player);
    }
}

bool Bot::loadBuild(const std::string &file, const BlockPos &origin,std::vector<BuildCell>& cellsOut) {
    cellsOut.clear();
    std::vector<std::uint8_t> bytes;
    std::string error;
    if(!readStructureFile(mBuildDir,file,bytes,error)){
        log("Build rejected: "+error);
        return false;
    }

    if(toLower(std::filesystem::path(file).extension().string())==".litematic"){
        std::vector<litematic::BlockCell> cells;
        if (!litematic::parse(bytes.data(), bytes.size(), cells)) {
            log("invalid .litematic (gzip/NBT/regions)");
            return false;
        }
        cellsOut.reserve(cells.size());
        for (auto &cell : cells) {
            cellsOut.push_back({BlockPos{origin.x + cell.pos.x, origin.y + cell.pos.y,
                                            origin.z + cell.pos.z},
                                   cell.name});
        }
    } else {
        nbt::Value root;
        if (!nbt::parseMcstructure(bytes.data(), bytes.size(), root)) {
            log("invalid .mcstructure NBT");
            return false;
        }
        if (!nbt::decodeStructure(root,[&](int x,int y,int z,const std::string& name){
            cellsOut.push_back({{origin.x+x,origin.y+y,origin.z+z},name});
        })) {
            log("invalid structure dimensions, palette or block indices");
            return false;
        }
    }
    return !cellsOut.empty();
}

void Bot::nextBuildCell() {
    ++mBuildCursor;
    mSite={};mV14RouteBlocks=0;
    mGoal.reset();mRouteFailures=0;
}
void Bot::skipBuildCell() { ++mBuildSkipped;nextBuildCell(); }
void Bot::deferBuildCell(const std::string& why) {
    if (!mBuildCells[mBuildCursor].clearing) {
        mBuildPasses.defer(mBuildCells[mBuildCursor]);
        log("cell left for later: "+why);
    }
    nextBuildCell();
}
// No way to the places of this stage: tickBuild looks for a higher one.
void Bot::abandonSite(const std::string& why) {
    if (!mSite.walking) { deferBuildCell(why);return; }
    mGoal.reset();mRouteFailures=0;++mSite.stage;mSite.tries=0;
}
bool Bot::cellFinished(const BlockPos& p) const {
    const auto id=mBuildPlan.at(p);
    return !id.empty()&&(blueprint::isAir(id)?World::get().classify(p)==World::Class::Air:
                         sameBuildBlock(terrain14::name(World::get(),p),id));
}
// Digs out the site from the top before anything is placed. Later the new walls
// would hide what is left in their corners.
void Bot::clearSiteFirst(sdk::Player* player) {
    if (std::exchange(mBuildSurveyed,true)||!Settings::get().getBool("allowBreak")) return;
    std::string error;
    if (!refreshV13(player,error)) return;
    const World& world=World::get();
    std::vector<BuildCell> cells;
    mBuildPlan.each([&](const BlockPos& p,std::string_view id){
        if (world.isBreakable(p)&&!cellFinished(p)&&!World::isValuable(std::string(terrain14::name(world,p)))&&(blueprint::isAir(id)||v12::quantity(mV13Inventory.stock,std::string(id))>0))
            cells.push_back({p,"minecraft:air",true});
    });
    if (cells.empty()) return;
    std::stable_sort(cells.begin(),cells.end(),[](const auto& a,const auto& b){return a.pos.y>b.pos.y;});
    log("clearing the site: "+std::to_string(cells.size())+" blocks");
    mBuildCells.insert(mBuildCells.begin()+static_cast<std::ptrdiff_t>(mBuildCursor),cells.begin(),cells.end());
}
// Clears what grows around a cell that has no place to work from.
bool Bot::clearAroundCell() {
    const auto cell=mBuildCells[mBuildCursor];
    if (cell.clearing||!Settings::get().getBool("allowBreak")||mBuildCleared.size()>=512) return false;
    const auto cover=blueprint::coverAround(World::get(),cell.pos,[&](const BlockPos& p){
        return std::find(mBuildCleared.begin(),mBuildCleared.end(),p)!=mBuildCleared.end()||cellFinished(p);
    });
    if (cover.empty()) return false;
    std::vector<BuildCell> extra;
    for (const auto& p : cover) { mBuildCleared.push_back(p);extra.push_back({p,"minecraft:air",true}); }
    mBuildCells.insert(mBuildCells.begin()+static_cast<std::ptrdiff_t>(mBuildCursor),extra.begin(),extra.end());
    mSite={};
    log("clearing "+std::to_string(cover.size())+" blocks out of the way");
    return true;
}
bool Bot::ownScaffold(const BlockPos& p) const {
    return std::find(mScaffold.begin(),mScaffold.end(),p)!=mScaffold.end();
}

int Bot::scaffoldHeight(const BlockPos& feet) const {
    int height=0;
    while (ownScaffold({feet.x,feet.y-1-height,feet.z})) ++height;
    return height;
}

// Walks to a place from which the current cell can be done. When there is none
// on the ground, climbs on blocks of its own and takes them away again later.
bool Bot::approachBuildCell(sdk::Player* player,bool breaking) {
    const World& world=World::get();
    const auto& cfg=Settings::get();
    const BlockPos target=mBuildCells[mBuildCursor].pos,here=standingBlock(player);
    const int most=cfg.getBool("buildScaffold",true)&&cfg.getBool("allowPlace")&&cfg.getBool("allowBreak")&&mTowerTrouble<3?blueprint::kMaxRaise:0;
    const auto reserved=[&](const BlockPos& p){return mBuildPlan.solid(p);};
    const auto open=[&](const BlockPos& p){return std::find(mSite.tried.begin(),mSite.tried.end(),p)==mSite.tried.end();};
    if (const int height=scaffoldHeight(here);height>0) { // A little higher may do. Otherwise go down before walking.
        for (int raise=1;raise<=2&&height+raise<=most;++raise)
            if (blueprint::reaches(world,target,here,breaking,raise,reserved)&&beginTower(player,raise)) return true;
        if (height<most&&workNearby(player,1)) return true;
        if (climbDown(player)) return true;
    }
    if (open(here)&&mSite.stage==0) mSite.tried.push_back(here); // It was not enough to stand here.
    // From the ground, from scaffolds that overlook the layer, from any scaffold.
    for (;mSite.stage<=2*most;++mSite.stage,mSite.tries=0) {
        const bool overlooking=mSite.stage>0&&mSite.stage<=most;
        const int raise=mSite.stage>most?mSite.stage-most:mSite.stage;
        if (raise>0&&open(here)&&(!overlooking||blueprint::overlooks(target,here,raise))&&
            blueprint::reaches(world,target,here,breaking,raise,reserved)&&beginTower(player,raise)) return true;
        if (++mSite.tries>4) continue;
        auto cells=blueprint::spots(world,target,breaking,raise,overlooking,reserved);
        std::erase_if(cells,[&](const BlockPos& p){return !open(p);});
        if (cells.empty()) continue;
        mExecutor.reset(player);mGoal=Goal::any(target,std::move(cells));
        mSite.walking=true;mRouteFailures=0;
        return true;
    }
    return false;
}

bool Bot::beginTower(sdk::Player* player,int blocks) {
    std::string error;
    const auto here=standingBlock(player);
    if (mTowerFailedAt==here||!core::attack::gameplay()||!refreshV13(player,error)) return false;
    const auto item=blueprint::scaffoldItem(mV13Inventory.stock,blocks,mV20Wait&&mV20Wait->action=="portal"); // At a portal it does not matter if they stay.
    if (item.empty()) {
        if (mBuildCleaning) return false;
        mBuildPasses.deferScaffold(mBuildCells[mBuildCursor],blocks);nextBuildCell();return true;
    }
    const auto slot=std::find(mV12Hotbar.begin(),mV12Hotbar.end(),item);
    if (slot==mV12Hotbar.end()) { mInventoryRequired=item;mEquippingArmor=false;mV37HotbarPhase=0;return true; }
    mExecutor.reset(player);core::attack::release();
    if (!core::attack::selectSlot(static_cast<int>(slot-mV12Hotbar.begin())+1)) return false;
    mV12Selected=false;
    mSite.tried.push_back(here);
    mTower={};mTower.cell=here;mTower.item=item;mTower.left=blocks;
    return true;
}

bool Bot::tickTower(sdk::Player* player) {
    if (mTower.left<=0) return false;
    const World& world=World::get();
    const BlockPos cell=mTower.cell,support{cell.x,cell.y-1,cell.z};
    const auto feet=feetPosition(player->position());
    const auto center=sdk::blockCenter(cell);
    const auto rotation=player->rotation();
    TowerStep::Observation now;
    now.gameplay=core::attack::gameplay();
    now.height=feet.y-cell.y;
    now.placed=world.canWalkOn(cell);
    now.clear=std::abs(feet.x-center.x)<.7f&&std::abs(feet.z-center.z)<.7f&&now.height>-.6f&&world.canWalkOn(support)&&
        (now.placed||world.classify(cell)==World::Class::Air)&&world.canWalkThrough({cell.x,cell.y+1,cell.z})&&world.canWalkThrough({cell.x,cell.y+2,cell.z});
    const auto hit=blueprint::view(world,eyePosition(player->position()),rotation);
    now.aimed=hit.valid&&hit.pos==support&&hit.face==1;
    // Anything but straight down points beside the footing once in the air.
    if (now.aimed&&rotation.x>87.f&&std::hypot(feet.x-center.x,feet.z-center.z)<.25f&&std::abs(now.height)<.1f) {
        std::string error;
        now.ready=refreshV13(player,error)&&v13::holding(mV13Inventory,mTower.item);
    }
    const auto action=mTower.step.tick(now);
    if (action==TowerStep::Action::Raised) {
        mScaffold.push_back(cell);mTowerTrouble=0;mTowerFailedAt.reset();
        ++mTower.cell.y;mTower.step.reset();
        if (--mTower.left==0) mExecutor.pause(player);
        return true;
    }
    if (action==TowerStep::Action::Failed) {
        core::attack::releaseUse();mExecutor.reset(player);
        if (now.placed) mScaffold.push_back(cell);
        mTower.left=0;++mTowerTrouble;mTowerFailedAt=cell;
        log("scaffold given up: "+std::string(mTower.step.reason()));
        return true;
    }
    if (action==TowerStep::Action::Aim&&core::actions.applyTurnDelta) {
        const auto step=mTower.aim.tick(rotation,{89.5f,rotation.y},.5f);
        if (step.state==AimController::State::Failed) mTower.aim=AimController{};
        else if (step.delta.x||step.delta.y) core::actions.applyTurnDelta(player,step.delta);
    }
    if (action==TowerStep::Action::Press) core::attack::pressUse();
    if (action==TowerStep::Action::Release) core::attack::releaseUse();
    mExecutor.steer(player,center,action==TowerStep::Action::Jump);
    return true;
}

// Digs up the bot's own block underneath, if it stands on one.
bool Bot::climbDown(sdk::Player* player) {
    const auto here=standingBlock(player);
    const BlockPos top{here.x,here.y-1,here.z};
    if (!ownScaffold(top)) return false;
    if (!Settings::get().getBool("allowBreak")||!safeV26Mine(player,top)||!directBreakInReach(player,top)) return false;
    mExecutor.reset(player);mGoal.reset();mSite.walking=false;
    beginDirectBreak(top);
    return true;
}

void Bot::finishBuildPass(sdk::Player* player) {
    using Next=blueprint::Passes<BuildCell>::Next;
    if (climbDown(player)) return;
    const auto restart=[&]{
        mBuildCells=mBuildPasses.take();mBuildCursor=0;mBuildCooldown=0;mSideJob={};
        log("build: trying "+std::to_string(mBuildCells.size())+" remaining cells again");
    };
    const auto next=mBuildPasses.finished();
    if (next==Next::Again) { restart();return; }
    if (next==Next::WaitForMaterial&&mPortalBuilding) { finishPortal();return; } // The preparation gathers it.
    if (next==Next::WaitForMaterial) {
        mExecutor.pause(player);
        if (mBuildCooldown>0) { --mBuildCooldown;return; }
        mBuildCooldown=40;
        std::string error,list;
        if (!refreshV13(player,error)) { log("Build paused: inventory unavailable");return; }
        const int climb=mBuildPasses.scaffold();
        if (climb&&!blueprint::scaffoldItem(mV13Inventory.stock,climb).empty()) { restart();return; }
        for (const auto& [item,count] : mBuildPasses.lacking()) {
            if (v12::quantity(mV13Inventory.stock,item)>0) { restart();return; }
            if (list.size()<80) list+=(list.empty()?"":", ")+std::to_string(count)+" "+item;
        }
        if (climb) list+=(list.empty()?"":", ")+std::to_string(climb)+" dirt to climb on";
        log("Build waiting for: "+list);
        return;
    }
    if (!mBuildCleaning&&mBuildChecks<3) { // Something may be missing from a part that was finished before.
        ++mBuildChecks;
        auto open=mBuildPasses.take();
        const auto known=open.size();
        mBuildPlan.each([&](const BlockPos& p,std::string_view id){
            if (!cellFinished(p)&&World::get().getBlock(p)&&
                std::none_of(open.begin(),open.begin()+static_cast<std::ptrdiff_t>(known),[&](const auto& cell){return cell.pos==p;}))
                open.push_back({p,"minecraft:"+std::string(id)});
        });
        const bool more=open.size()>known;
        if (more) mBuildSkipped=0; // They are all on the list again.
        for (auto& cell : open) mBuildPasses.defer(std::move(cell));
        if (more) { restart();return; }
    }
    if (!mBuildCleaning) mBuildSkipped+=static_cast<int>(mBuildPasses.pending());
    if (!mBuildCleaning&&!mScaffold.empty()) { // Left where the bot fell off or could not dig.
        mBuildCleaning=true;mBuildPasses.clear();mBuildCells.clear();mBuildCursor=0;
        std::sort(mScaffold.begin(),mScaffold.end(),[](const auto& a,const auto& b){return blueprint::lower(b,a);});
        for (const auto& p : mScaffold) mBuildCells.push_back({p,"minecraft:air"});
        log("removing "+std::to_string(mScaffold.size())+" scaffold blocks");
        return;
    }
    log("build complete: " + std::to_string(mBuildPlaced) + " placed, " +
        std::to_string(mBuildBroken) + " broken, " + std::to_string(mBuildSkipped) + " skipped" +
        (mScaffold.empty()?"":"; "+std::to_string(mScaffold.size())+" scaffold blocks left"));
    if (mPortalBuilding) finishPortal();else stop();
}

// Does another cell of this layer that is in reach, which saves a walk. From
// its scaffold the bot also goes on with the layers above, so that one climb is
// good for many cells.
// With `raise` it only puts one more block underneath for such a cell.
bool Bot::workNearby(sdk::Player* player,int raise) {
    const World& world=World::get();
    const auto here=standingBlock(player);
    const auto eye=eyePosition(player->position());
    const int layer=mBuildCells[mBuildCursor].pos.y,above=scaffoldHeight(here)>0?4:0;
    const auto isPlanned=[&](const BlockPos& p){return mBuildPlan.solid(p);};
    // Nothing unfinished below may be buried: a cell inside a solid part can
    // only be reached from above, one of a wall also from its sides.
    const auto supported=[&](const BlockPos& p){
        for (int dx=-1;dx<=1;++dx) for (int dz=-1;dz<=1;++dz) {
            const BlockPos q{p.x+dx,p.y-1,p.z+dz};
            if (!isPlanned(q)||world.isSolid(q)) continue;
            if ((!dx&&!dz)||(isPlanned({q.x+1,q.y,q.z})&&isPlanned({q.x-1,q.y,q.z})&&isPlanned({q.x,q.y,q.z+1})&&isPlanned({q.x,q.y,q.z-1}))) return false;
        }
        return true;
    };
    const auto end=std::min(mBuildCells.size(),mBuildCursor+20000);
    for (auto i=mBuildCursor+(raise?0:1);i<end;++i) {
        const auto& cell=mBuildCells[i];
        if (mBuildCells[mBuildCursor].clearing&&!cell.clearing) break;
        const auto c=sdk::blockCenter(cell.pos);
        if (cell.pos.y<layer||cell.pos.y>layer+above||std::hypot(c.x-eye.x,c.y-eye.y-raise,c.z-eye.z)>4.6f) continue;
        if (cell.pos.x==here.x&&cell.pos.z==here.z&&cell.pos.y>=here.y-1&&cell.pos.y<=here.y+1+raise) continue;
        const auto* block=static_cast<const sdk::Block*>(world.getBlock(cell.pos));
        const auto* name=block?block->fullName():nullptr;
        const std::string wanted(buildBlockId(cell.name));
        if (!name||sameBuildBlock(*name,wanted)||(cell.pos.y>layer&&!supported(cell.pos))) continue;
        if (std::find(mSideJob.failed.begin(),mSideJob.failed.end(),cell.pos)!=mSideJob.failed.end()) continue;
        if (wanted=="air"||wanted=="cave_air"||wanted=="void_air") {
            if (raise||cell.pos.y>layer||!Settings::get().getBool("allowBreak")||!world.isBreakable(cell.pos)||World::isValuable(*name)||!directBreakInReach(player,cell.pos)) continue;
            beginDirectBreak(cell.pos);mSideJob.active=true;return true;
        }
        if (world.classify(block)!=World::Class::Air||!Settings::get().getBool("allowPlace")||
            std::find(mV12Hotbar.begin(),mV12Hotbar.end(),wanted)==mV12Hotbar.end()) continue;
        if (raise) {
            if (blueprint::reaches(world,cell.pos,here,false,raise,isPlanned)&&beginTower(player,raise)) return true;
            continue;
        }
        const PlaceTask task{cell.pos,{cell.pos.x,cell.pos.y-1,cell.pos.z},1};
        if (beginV21Place(player,task,wanted,PlaceKind::Blueprint)) {mSideJob.active=true;return true;}
    }
    return false;
}

// Goes on with the closest cell of the layer instead of crossing the site for
// the next one in the list.
bool Bot::nearestCellFirst(sdk::Player* player) {
    if (std::exchange(mSite.chosen,true)) return false;
    const World& world=World::get();
    const auto here=standingBlock(player);
    const int layer=mBuildCells[mBuildCursor].pos.y;
    auto best=mBuildCursor;
    double distance=distSq(here,mBuildCells[best].pos);
    const auto end=std::min(mBuildCells.size(),mBuildCursor+20000);
    for (auto i=mBuildCursor+1;i<end&&mBuildCells[i].pos.y==layer&&mBuildCells[i].clearing==mBuildCells[mBuildCursor].clearing;++i) {
        const auto& cell=mBuildCells[i];
        const double d=distSq(here,cell.pos);
        if (d>=distance) continue;
        const auto* block=static_cast<const sdk::Block*>(world.getBlock(cell.pos));
        const auto* name=block?block->fullName():nullptr;
        const auto id=buildBlockId(cell.name);
        if (!name||(id=="air"||id=="cave_air"||id=="void_air"?world.classify(block)==World::Class::Air:sameBuildBlock(*name,id))) continue;
        best=i;distance=d;
    }
    if (best==mBuildCursor) return false;
    std::swap(mBuildCells[mBuildCursor],mBuildCells[best]);
    return true;
}

void Bot::tickBuild(sdk::Player *player) {
    const World &world = World::get();
    const auto isAir=[](std::string_view id){return id=="air" || id=="cave_air" || id=="void_air";};
    clearSiteFirst(player);
    // Finished cells cost no walking and no tick of their own.
    for (int checked=0;mBuildCursor<mBuildCells.size();++checked) {
        if (checked>=512) return;
        const auto& cell=mBuildCells[mBuildCursor];
        const auto* block=static_cast<const sdk::Block*>(world.getBlock(cell.pos));
        const auto* name=block ? block->fullName() : nullptr;
        const bool done=isAir(buildBlockId(cell.name)) ? world.classify(block)==World::Class::Air
                                                      : name && sameBuildBlock(*name,cell.name);
        if (!done) break;
        if (mGoal||mExecutor.hasPath()) mExecutor.reset(player);
        nextBuildCell();
    }
    if (mBuildCursor >= mBuildCells.size()) { finishBuildPass(player);return; }

    if (mSite.walking) {
        if (mGoal||mExecutor.hasPath()) return; // requestPath runs in onTick
        mSite.walking=false;
    }
    const BuildCell cell = mBuildCells[mBuildCursor];
    const World::Class klass = world.classify(cell.pos);
    const auto wanted=buildBlockId(cell.name);
    const bool wantsAir = isAir(wanted);
    const auto& cfg=Settings::get();
    const bool cover=klass==World::Class::Passable&&terrain14::disposable(terrain14::name(world,cell.pos));
    const bool breaking=world.isBreakable(cell.pos)||cover;

    if (klass==World::Class::Unknown) { // Not loaded yet: walk towards it.
        if (!mGoal&&!mExecutor.hasPath()&&!climbDown(player)) {
            Goal goal;goal.type=Goal::Type::Near;
            goal.x=cell.pos.x;goal.y=cell.pos.y;goal.z=cell.pos.z;goal.radius=1;
            mGoal=goal;
        }
        return;
    }
    if (mGoal||mExecutor.hasPath()) { mGoal.reset();mExecutor.reset(player); }
    if (const std::string there(terrain14::name(world,cell.pos));breaking&&World::isValuable(there)) { // Somebody's things.
        log("left alone: "+there+" at "+std::to_string(cell.pos.x)+" "+std::to_string(cell.pos.y)+" "+std::to_string(cell.pos.z));
        skipBuildCell();return;
    }
    if ((!breaking&&(wantsAir||klass!=World::Class::Air)) || (breaking&&!cfg.getBool("allowBreak")) ||
        (!wantsAir&&!cfg.getBool("allowPlace"))) { skipBuildCell();return; }

    // Never clear or walk for a cell whose material is not owned.
    if (!wantsAir) {
        std::string error;
        const std::string material(wanted);
        if (!refreshV13(player,error)) {
            mExecutor.pause(player);
            if (mBuildCooldown>0) --mBuildCooldown;
            else { log("Build paused: inventory unavailable");mBuildCooldown=40; }
            return;
        }
        if (v12::quantity(mV13Inventory.stock,material)<1) {
            mBuildPasses.deferMissing(cell,material);nextBuildCell();return;
        }
        if (!breaking&&std::find(mV12Hotbar.begin(),mV12Hotbar.end(),material)==mV12Hotbar.end()) {
            mInventoryRequired=material;mEquippingArmor=false;mV37HotbarPhase=0;return;
        }
    }
    if (breaking) {
        // Step off a block before removing it.
        const auto feet=standingBlock(player);
        const bool footing=cell.pos==BlockPos{feet.x,feet.y-1,feet.z};
        if (!footing && (cover ? beginTerrain14(player,cell.pos) : directBreakInReach(player,cell.pos))) {
            if (cover) mV14RouteBlocks=0;
            else beginDirectBreak(cell.pos);
            return;
        }
    } else {
        const PlaceTask task{cell.pos,{cell.pos.x,cell.pos.y-1,cell.pos.z},1};
        if (beginV21Place(player,task,std::string(wanted),PlaceKind::Blueprint)) return;
    }
    if (workNearby(player,0)||nearestCellFirst(player)) return;
    if (!approachBuildCell(player,breaking)&&!clearAroundCell())
        deferBuildCell(breaking?"no place to break it from":"no place to reach a supporting face from");
}

namespace {
// The same conservative ray is used for path admission and actual attack.
auto v19Ray(const World& w,sdk::Vec3 eye,sdk::Vec2 rot){
    const auto start=feetBlock(eye);
    return v18::ray(eye,rot,[&](const BlockPos& p){
        auto c=w.classify(p);return c==World::Class::Air||(p==start&&c==World::Class::Passable);
    });
}
std::optional<sdk::Vec2> v19Aim(const World& w,sdk::Vec3 eye,const BlockPos& target){
    auto c=sdk::blockCenter(target);
    const auto part=terrain14::partial(terrain14::name(w,target));
    if(part)c.y=target.y+part->height;
    const auto hits=[&](sdk::Vec2 a){const auto h=v19Ray(w,eye,a);return h.valid&&h.pos==target;};
    const float off=part&&part->tolerance>.5f?.12f:.30f; // A flower is narrow, too.
    std::optional<sdk::Vec2> narrow;
    for(float x:{0.f,-off,off})for(float y:{0.f,-off,off})for(float z:{0.f,-off,off}){
        if(part&&y!=0)continue;
        const auto a=AimController::angles(eye,{c.x+x,c.y+y,c.z+z});
        if(!hits(a))continue;
        // The camera ends up a little beside it: past a corner that is the wrong block.
        if(hits({a.x,a.y-.3f})&&hits({a.x,a.y+.3f})&&hits({a.x-.3f,a.y})&&hits({a.x+.3f,a.y}))return a;
        if(!narrow)narrow=a;
    }
    return narrow;
}
// Would it still be seen with something put down there?
static bool seenPast(const World& w,sdk::Vec3 eye,const BlockPos& target,const BlockPos& put){
    const auto c=sdk::blockCenter(target);
    for(float x:{0.f,-.3f,.3f})for(float y:{0.f,-.3f,.3f})for(float z:{0.f,-.3f,.3f}){
        const auto hit=v18::ray(eye,AimController::angles(eye,{c.x+x,c.y+y,c.z+z}),[&](const BlockPos& p){
            const auto kind=w.classify(p);return !(p==put)&&(kind==World::Class::Air||kind==World::Class::Passable);});
        if(hit.valid&&hit.pos==target)return true;
    }
    return false;
}
// Another point of it, for when something alive stands in between: above its
// head first, then past either side.
std::optional<sdk::Vec2> v19AimPast(const World& w,sdk::Vec3 eye,const BlockPos& target,int attempt){
    const auto c=sdk::blockCenter(target);const float middle=AimController::angles(eye,c).y;
    std::optional<sdk::Vec2> best;float bestScore=-1e9f;
    for(float x:{-.42f,0.f,.42f})for(float y:{-.42f,0.f,.42f})for(float z:{-.42f,0.f,.42f}){
        const auto a=AimController::angles(eye,{c.x+x,c.y+y,c.z+z});
        if(const auto h=v19Ray(w,eye,a);!h.valid||h.pos!=target)continue;
        const float side=AimController::wrap(a.y-middle),score=attempt<=1?-a.x:attempt==2?side:-side;
        if(score>bestScore){bestScore=score;best=a;}
    }
    return best;
}
}
bool Bot::directBreakInReach(sdk::Player *player, const BlockPos &target) {
    return player&&v19Aim(World::get(),eyePosition(player->position()),target).has_value();
}

bool Bot::safeV26Mine(sdk::Player* player,const BlockPos& p){
    if(!player)return false;
    const auto feet=standingBlock(player);
    if(p.x!=feet.x||p.z!=feet.z||p.y>=feet.y)return true;
    if(ownScaffold(p))return World::get().canWalkOn({p.x,p.y-1,p.z});
    return Settings::get().getBool("allowDownward",true)&&Settings::get().getBool("v26VerticalDig",true)&&terrain14::safeVertical26(World::get(),feet,p);
}
bool Bot::clearV36Cover(sdk::Player* player,const BlockPos& target){
    if(!player)return false;
    auto eye=eyePosition(player->position());
    auto hit=v19Ray(World::get(),eye,AimController::angles(eye,sdk::blockCenter(target)));
    return hit.valid&&hit.pos!=target&&(terrain14::disposable(terrain14::name(World::get(),hit.pos))||terrain14::leaves(terrain14::name(World::get(),hit.pos)))&&beginTerrain14(player,hit.pos);
}
bool Bot::beginTerrain14(sdk::Player* player,const BlockPos& p){
    if(!player||!Settings::get().getBool("allowBreak")||!Settings::get().getBool("v14Dig",true))return false;
    if(!safeV26Mine(player,p))return false;
    if(!terrain14::diggable(World::get(),p)||!directBreakInReach(player,p))return false;
    const bool loose=terrain14::looseAbove(World::get(),p)>0;
    if(const auto feet=standingBlock(player);loose&&p.x==feet.x&&p.z==feet.z&&p.y>feet.y)return false; // On the own head.
    if(const auto here=standingBlock(player);!mV14RouteBlocks||distSq(here,mV14RouteFrom)>32*32){mV14RouteFrom=here;mV14RouteBlocks=0;} // Digging on is fine, digging around in one place is not.
    if(mV14RouteBlocks>=256){log("V14 dig budget reached");return false;}
    mExecutor.reset(player);beginDirectBreak(p);mV14RouteDig=true;mLooseAbove=loose;mDugAhead=false;
    log("V14 clearing "+std::string(terrain14::name(World::get(),p))+" at "+std::to_string(p.x)+" "+std::to_string(p.y)+" "+std::to_string(p.z));return true;
}
// The tool a break needs. Clearing a way does not need the drop, so without the
// right tool it is done by hand.
v12::Requirement Bot::breakRequirement(const BlockPos& target) const {
    auto need=v12::requirement(std::string(terrain14::name(World::get(),target)));
    if(mV14RouteDig&&v12::availableTier(mV12Hotbar,mV13Inventory.stock,need.kind)<need.minimum)need.minimum=0;
    return need;
}
void Bot::beginDirectBreak(const BlockPos &pos) {
    if(mMode==Mode::Mine && mV13Drop=="wood_log"){
        auto species=v12::normalize(std::string(terrain14::name(World::get(),pos)));
        if(v12::woodLog(species))mMiningLogDrop=std::move(species);
    }
    if(mMode==Mode::Mine && mV13Drop=="food_block")mMiningLogDrop=v12::miningDrop(std::string(terrain14::name(World::get(),pos)));
    mPressurePoll=0;
    mV26FloorBreak=false;
    mV14RouteDig=false;
    mV12Selected=false;mV12ToolDelay=0;
    mToolWatchTicks=mActiveToolSlot=mToolSelectRetries=0;
    core::attack::release();
    mV10PressLogged=false;
    mV11Primed=false; mV11StartSeen=false;
    mV11Warmup=mV11HeldTicks=mV11Retries=0;
    mV17AimFailures=0; mV17AimStableTicks=0; mV18Elapsed=0;mV19AimTicks=0;mV19Settle=1;
    if(!mPickup&&!mVeinMined)mPickupBaseline=mV13Live&&!mV13Drop.empty()?v12::quantity(mV13Inventory.stock,mV13Drop):-1;
    mDirectBreakTarget = pos;
    mDirectBreakTicks = 0;
    mV6AimWaitTicks = 0;
    mV7Aim.resetTarget();
}

// Where something falling through this cell comes to rest.
static BlockPos restingCell(BlockPos cell){
    for(int i=0;i<24&&World::get().canWalkThrough({cell.x,cell.y-1,cell.z});++i)--cell.y;
    return cell;
}
// The drop being collected while it exists, otherwise the nearest one left.
std::optional<sdk::Vec3> Bot::observedDrop(sdk::Player* player,const BlockPos& anchor){
    if(!player||!sdk::nearbyAvailable())return {};
    // ActorType::ItemEntity=64, as declared by LeviLamina. Position only: no
    // guessed ItemActor stack layout, and no entity pointer retained after query.
    sdk::NearbyActors actors(player,{12.f,12.f,12.f},64);
    if(!actors.begin)return {};
    const auto from=mPickup&&mPickup->seen?*mPickup->seen:feetPosition(player->position());
    std::optional<sdk::Vec3> best;float score=1e9f;
    for(auto it=actors.begin;it!=actors.end;++it){
        if(!it->mActor)continue;
        const auto at=reinterpret_cast<sdk::Actor*>(it->mActor)->position();
        if(!usablePlayerPosition(at)||thrownAway(it->mActor,at))continue;
        const auto cell=restingCell(feetBlock(at));
        if(distSq(feetBlock(at),anchor)>=37||terrain14::hazard(World::get(),cell)||
           std::find(mLostDrops.begin(),mLostDrops.end(),cell)!=mLostDrops.end())continue;
        const float dx=at.x-from.x,dy=at.y-from.y,dz=at.z-from.z,distance=dx*dx+dy*dy+dz*dz;
        if(distance<score){score=distance;best=at;}
    }
    if(best)mDropsVisible=true;
    return best;
}
void Bot::aimAtDrop(const sdk::Vec3& at){
    const auto cell=restingCell(feetBlock(at));
    if(mPickup->seen&&mPickup->cell==cell){mPickup->seen=at;return;}
    mPickup->cell=cell;mPickup->seen=at;mPickup->waited=0;mPickup->exact=false;
    // Feet level with it or up to two blocks lower, in any neighbouring column.
    mGoal=Goal{Goal::Type::Near,cell.x,cell.y-1,cell.z,1};
    mExecutor.reset();
    log("Collecting drop at "+std::to_string(cell.x)+" "+std::to_string(cell.y)+" "+std::to_string(cell.z));
}
void Bot::beginPickup(sdk::Player* player,const BlockPos& target){
    if(!mVeinOrigin)mVeinOrigin=target;
    mExecutor.reset(player);mRouteFailures=0;
    mPickup.emplace();
    if(const auto drop=observedDrop(player,*mVeinOrigin)){aimAtDrop(*drop);return;}
    // Not seen yet, or never visible: assume that it falls straight down.
    const auto cell=mPickup->cell=restingCell(target);
    mGoal=Goal{Goal::Type::Near,cell.x,cell.y-1,cell.z,1};
}
void Bot::loseDrop(sdk::Player* player,const std::string& why){
    log("Drop left behind: "+why);
    mLostDrops.push_back(mPickup->cell);mPickup->seen.reset();mExecutor.reset(player);mRouteFailures=0;
    if(const auto next=observedDrop(player,*mVeinOrigin))aimAtDrop(*next);
    else finishPickup(player,false);
}
void Bot::resetV20Wait(){
    if(mPreparingPickupRoom)mInventoryRequired.clear();
    mPreparingPickupRoom=false;
    mEndDig=false;mEndTried.clear();mNetherFrame.reset();mEndCenter.reset();mEndIndex=mEndPhase=mEndTicks=mEndTotal=mEndBefore=mEndMoves=0;
    mEndEntering=mEndTravelling=mEndEnter=mPortalReturning=false;mPortalWantedDimension=mPortalDeparture=-1;mEndOldBlock=nullptr;mPortalArrivalTicks=mPortalApproachAttempts=mPortalReentries=0;mPortalStepOut=mPortalRested=false;
    if(mCast.digging)core::attack::release();
    if(mCast.sent)core::attack::releaseUse();
    mCast={};mSift={};mSeek={};if(mDragon.bow!=DragonHunt::Bow::Rest)core::attack::releaseUse();mDragon={};mBreath.clear();mRoomDangers.clear();mEndRaise=mEndRounds=0;mHunt={};mHuntWeaponReady=false;mHuntEquipWait=mHuntEquipRetries=0;
    if(mBlazes.active){core::attack::release();core::attack::keyUp();}
    mBlazes={};mFort.reset();mCloserFort=false;mNoFort=0;mBadForts.clear();mFlight.reset();
    resetStationRecovery();
    mV37HotbarPhase=mV37HotbarTicks=0;mV37HotbarItem.clear();mV39EvictItem.clear();mV39Evicting=false;mV39HotbarBefore.clear();
    mV28HuntAim.resetTarget();
    core::v23::watch(false);mV23CraftNativeWait=0;mV23UiPulseLogged=false;mV24SkipNativeRecipe=false;
    resetV22Smelt();
    if(mV20ClickPhase||mV21CraftPhase>0)core::attack::release();
    mCraftStockBefore.clear();mCraftRecipeItem.clear();mCraftNoGainRetries=0;mCraftReopened=false;mRecoveryStationSeen.reset();
    core::attack::keyUp();mV21CraftPhase=mV21CraftTicks=mV21CraftAttempts=mV21CraftIndex=mV21CraftBefore=0;mV21Query.clear();mV21Station.reset();
    mV20Wait.reset();mV20Expected=mV20Poll=mV20ClickPhase=mV20ClickTicks=0;
}
std::vector<std::string> Bot::advanceV19Supply(const std::string& item,int n,int batches){
    auto stock=mV13Inventory.stock;
    for(const auto& [id,count]:mVerifiedArmor)stock[id]=std::max(stock[id],count);
    auto* player=mV13CommandPlayer;
    const bool terrainReady=player&&core::attack::gameplay()&&World::get().refresh(player->dimension()?player->dimension()->blockSource():nullptr);
    if(!terrainReady){
        return {"Supply waiting for gameplay and usable terrain"};
    }
    if(!mWornSeen&&batches>0&&(item=="nether_prep"||item=="end_prep"||item.starts_with("hunt_")||
       std::any_of(mV13Inventory.stock.begin(),mV13Inventory.stock.end(),[](const auto& s){return s.second>0&&!v13::armorKind(s.first).empty();}))){
        mInventoryRequired=kWorn;mEquippingArmor=true;mV37HotbarPhase=mV37HotbarTicks=0;
        mV19Supply=item;mV19SupplyCount=n;mV19SupplyBatches=batches;
        return {"Looking at what is worn"};
    }
    {
        const auto feet=standingBlock(player);
        for(int dx=-3;dx<=3;++dx)for(int dz=-3;dz<=3;++dz)for(int dy=-1;dy<=2;++dy){
            const BlockPos p{feet.x+dx,feet.y+dy,feet.z+dz};
            const auto name=terrain14::name(World::get(),p);
            if((name=="crafting_table"||name=="furnace"||name=="lit_furnace")&&
               std::find(mUselessStations.begin(),mUselessStations.end(),p)==mUselessStations.end()){
                std::string key=name=="lit_furnace"?"furnace":std::string(name);stock[key]=std::max(1,stock[key]);
            }
        }
    }
    // Nearby stations are reusable but do not count as an acquired final item.
    if(player)if(const int fires=freeFurnaces(player);fires>1)stock["furnace"]=fires;
    if(item=="crafting_table"||item=="furnace")stock[item]=v12::quantity(mV13Inventory.stock,item);
    const int dimension=player&&player->dimension()?player->dimension()->id():-1;
    const bool existingFrame=item=="end_prep"&&reusableOverworldFrame(player,stock,mPortalBookmarks[0]);
    if(mNoBread){stock.erase("wheat");stock.erase("hay_block");}
    if(item=="end_prep"&&!mEyesSet.empty())stock["ender_eye"]+=int(mEyesSet.size()); // Those in the frames count.
    auto step=v21::next(stock,mV12Hotbar,item,n,dimension,mSupplySession.endPearlsOverworld,existingFrame,mSupplySession.frugal,mSupplySession.endOpen,mNight.day(mTicks)&&Settings::get().getBool("waitForNight",true));
    // At the table anyway: a spear costs a stone and two sticks, and keeps monsters at arm's length.
    if(player&&!mNoSpear&&dimension>=0&&step.action=="craft"&&step.station=="crafting_table"&&item.ends_with("_prep")&&v12::availableTier(mV12Hotbar,stock,"sword")>=2&&
       v12::availableTier(mV12Hotbar,stock,"spear")<1&&v12::quantity(stock,"cobblestone")>=9&&v12::quantity(stock,"stick")>=4&&Settings::get().getBool("useSpear",true))
        step=v12::next(stock,mV12Hotbar,"stone_spear",1);
    // What stands around and only has to be broken comes before any hunt, and is taken along
    // before there is need of it, whenever the next step leads away from here anyway.
    if(const bool hunting=step.action=="hunt"&&step.item=="raw_food";player&&dimension==0&&!mFoodPause&&(hunting||step.action=="mine"||step.action=="hunt"||step.action=="portal")){
        const int meals=v12::quantity(stock,"cooked_food")+v12::quantity(stock,"hay_block")*3,missing=hunting?step.count:mealsToCarry(item)-meals;
        if(missing>0)if(const auto at=knownFood(player,hunting?48.:28.,hunting||mealsToCarry(item)>6?"food_block":"melon_block")){
            const int had=v12::quantity(stock,"food_block");
            if(had==mFoodHad)mFoodPause=2400; // The last one came to nothing.
            else{
                mFoodHad=had;step={"mine","food_block",terrain14::name(World::get(),*at)=="hay_block"?std::max(1,(missing+2)/3):std::clamp(missing*3,3,48),""};
                if(!hunting)log("Taking along what grows here: "+std::string(terrain14::name(World::get(),*at)));
            }
        }
    }
    // Nine in ten pieces of gravel hold no flint: by hand that takes for ever.
    if(step.action=="mine"&&step.item=="gravel"&&step.count>=3&&dimension==0&&v12::availableTier(mV12Hotbar,stock,"shovel")<1)step=v12::next(stock,mV12Hotbar,"stone_shovel",1);
    // What gives none comes back whole, and can be put down and dug again: no need to look for more.
    mSiftWanted=0;
    if(player&&step.action=="mine"&&step.item=="gravel"&&Settings::get().getBool("siftGravel",true)){
        mSiftWanted=std::min(step.count,24);
        if(v12::quantity(stock,"gravel")>=mSiftWanted&&mTicks>=mSiftAgain&&siftCell(player))step={"sift","flint",step.count,""};
    }
    if(player&&item=="end_prep"&&dimension==1&&step.action=="hunt"){
        auto& world=World::get();
        if(!world.refresh(player->dimension()->blockSource())){
            mSupplySession.paused=true;
            return {"End prep paused: Nether terrain unavailable; wait for chunks and use resume."};
        }
        auto& bookmark=mPortalBookmarks[1];
        const auto feet=standingBlock(player);
        if(bookmark&&distSq(bookmark->origin,feet)<=64&&!netherportal::active(world,*bookmark))bookmark.reset();
        if(!bookmark)bookmark=netherportal::findActive(world,feet);
        if(!bookmark){
            mSupplySession.paused=true;
            return {"End prep paused: move near an active Nether return portal and use resume."};
        }
    }
    if(step.action=="portal"&&player&&dimension>=0&&dimension<=1){
        auto& world=World::get();const auto feet=standingBlock(player);
        if(mPortalBookmarks[dimension]&&distSq(mPortalBookmarks[dimension]->origin,feet)<=64&&!netherportal::ring(world,*mPortalBookmarks[dimension]))mPortalBookmarks[dimension].reset();
        const bool known=mPortalBookmarks[dimension].has_value();
        if(known)mPortalShy=0;
        if(!known&&!netherportal::find(world,feet)){
            if(item=="end_prep"&&dimension==1&&step.item=="overworld"){
                mSupplySession.paused=true;
                return {"End prep paused: no known return portal. Move near the arrival portal and use resume."};
            }
            // One that was begun is worth walking back to.
            if(mPortalBuildFrame&&(mPortalBuildDimension!=dimension||!netherportal::works(world,*mPortalBuildFrame)||
               distSq(mPortalBuildFrame->origin,feet)>(netherportal::missingObsidian(world,*mPortalBuildFrame)<10?1600:64)))mPortalBuildFrame.reset();
            if(!mPortalBuildFrame){
                mPortalBuildFrame=netherportal::site(world,feet);mPortalBuildDimension=dimension;
                // Where the obsidian was made there is lava all around: not there, if it can be helped.
                if(mPortalBuildFrame&&mPortalShy<3&&Settings::get().getBool("carryOn",true)&&netherportal::lavaNear(world,*mPortalBuildFrame)){
                    ++mPortalShy;mPortalBuildFrame.reset();mSupplySession.paused=true;
                    mRescue.tries=std::max(mRescue.tries,1);mRescue.still=190; // Off to another place at once.
                    return {"Lava beside every place for the portal; looking further away"};
                }
            }
            if(!mPortalBuildFrame){mSupplySession.paused=true;return {"Portal construction paused: no room for it around here; go somewhere flat and use resume"};}
            const int missing=netherportal::missingObsidian(world,*mPortalBuildFrame);
            if(v12::quantity(stock,"obsidian")<missing)step=v12::next(stock,mV12Hotbar,"obsidian",missing);
            else if(v12::quantity(stock,"cobblestone")<24)step=v12::next(stock,mV12Hotbar,"cobblestone",24);
            else step={"construct","nether_portal",1,"obsidian"};
        }
    }
    if(player&&!mKilns.empty()){
        std::erase_if(mKilns,[&](const Kiln& k){
            const bool far=distSq(k.at,standingBlock(player))>48*48;
            if(far)log("Left behind in the furnace at "+std::to_string(k.at.x)+" "+std::to_string(k.at.y)+" "+std::to_string(k.at.z)+": "+std::to_string(k.wanted)+" "+k.result);
            return far;
        });
        int waiting=0;for(const auto& k:mKilns)if(k.result==mKilns.front().result)waiting+=k.wanted;
        if(waiting)step={"smelt",mKilns.front().result,waiting,"furnace"};
    }else if(int load=step.count;player&&step.action=="smelt"&&(load=std::max(load,step.item.starts_with("cooked_")?v12::rawMeat(stock):0))>=8){ // All kinds of meat at one stop.
        const int have=v12::quantity(stock,"furnace"),more=std::min(v22::furnacesFor(load)-have,v12::quantity(stock,"cobblestone")/8);
        if(have>0&&more>0)step=v12::next(stock,mV12Hotbar,"furnace",have+more);
    }
    // Ready-made obsidian is rare: after one look around it is made from lava and water.
    if(step.action=="mine"&&step.item=="obsidian"&&dimension==0&&(mNoObsidian||mForge)){
        const bool pouring=mForge&&mForge->wet&&v12::quantity(stock,"lava_bucket")>0;
        if(v12::quantity(stock,"bucket")+v12::quantity(stock,"water_bucket")<1&&!pouring)step=v12::next(stock,mV12Hotbar,"bucket",1);
        else step={"cast","obsidian",step.count,""};
    }
    // The armor to put on next; `handy`: only what lies on the hotbar and has its place free.
    const auto dress=[&](bool handy)->std::string{
        const bool preferGold=v21::preferGoldBoots(item,dimension,stock);
        for(auto kind:{"helmet","chestplate","leggings","boots"}){
            std::string current;
            for(const auto& [worn,q]:mVerifiedArmor)if(q>0&&v13::armorKind(worn)==kind){current=worn;break;}
            if(handy&&!current.empty())continue;
            auto best=current;
            for(const auto& [id,count]:mV13Inventory.stock)
                if(count>0&&v13::armorKind(id)==kind&&v13::preferArmorForRoute(id,best,preferGold)&&
                   (!handy||std::find(mV12Hotbar.begin(),mV12Hotbar.end(),id)!=mV12Hotbar.end()))best=id;
            if(best==current)continue;
            if(!current.empty()&&!v13::inventoryRoom(mV13Inventory)){mTidying=true;mTidyPoll=0;continue;} // No place for the old piece yet.
            return best;
        }
        return {};
    };
    const auto wear=[&](const std::string& piece)->std::vector<std::string>{
        mInventoryRequired=piece;mEquippingArmor=true;mV37HotbarPhase=0;
        mV19Supply=item;mV19SupplyCount=n;mV19SupplyBatches=batches;
        return {"Equipping armor before continuing: "+piece};
    };
    // Put on, it leaves its slot to the tools.
    if(!v13::hotbarRoom(mV13Inventory))if(const auto piece=dress(true);!piece.empty())return wear(piece);
    // Promote useful owned tools immediately, including a newly crafted upgrade.
    for(const auto& [id,count]:mV13Inventory.stock)if(count>0){
        for(auto kind:{"pickaxe","sword","axe","shovel","hoe"}){
            if(item=="end_prep"&&!v21::relevantEndPrepTool(step,kind))continue;
            const int tier=v12::tier(id,kind);if(tier<=0)continue;
            int held=0;for(const auto& current:mV12Hotbar)held=std::max(held,v12::tier(current,kind));
            if(tier>held){
                mInventoryRequired=id;mEquippingArmor=false;mV37HotbarPhase=0;
                mV19Supply=item;mV19SupplyCount=n;mV19SupplyBatches=batches;
                return {"Equipping owned tool upgrade before continuing: "+id};
            }
        }
    }
    // Equip the strongest appropriate candidate once per armor slot, not every
    // owned upgrade in map order. Do not delay a planned Nether exit to regear.
    const bool returningFromNether=item=="end_prep"&&dimension==1&&
                                    step.action=="portal"&&step.item=="overworld";
    if(!returningFromNether)if(const auto piece=dress(false);!piece.empty())return wear(piece);
    if(player&&batches>0&&(step.action=="mine"||step.action=="hunt"||step.action=="have"||step.action=="portal"||step.action=="construct")){
        // Portable recovery must not consume the parent goal's retry budget,
        // stop it on a missed drop, or route back across the map to an old base.
        // Only try an in-reach, idle workstation that we previously placed.
        while(!mV36Stations.empty()){
            const auto station=std::move(mV36Stations.back());mV36Stations.pop_back();
            auto& world=World::get();
            if(terrain14::name(world,station.first)!=station.second||terrain14::fluidAdjacent(world,station.first)||
               !inventorypressure::hasRoom(mV13Inventory,station.second,false)||
               !Settings::get().getBool("allowBreak")||!directBreakInReach(player,station.first))continue;
            const auto requirement=v12::requirement(station.second);
            if(requirement.minimum>0&&v12::choose(mV12Hotbar,requirement)<1)continue;
            auto result=executeCommand("mine "+station.second+" 1");
            if(mMode!=Mode::Mine)break;
            beginDirectBreak(station.first);mRecoveringPortableStation=true;
            mV19Supply=item;mV19SupplyCount=n;mV19SupplyBatches=batches;
            result.push_back("Recovering a nearby portable "+station.second+" before continuing supplies");
            return result;
        }
    }
    auto desc=step.action+" "+std::to_string(step.count)+" "+step.item+(step.station.empty()?"":" @ "+step.station);
    if(step.action=="have"){
        const bool endOpen=mSupplySession.endOpen;mSupplySession.clear();
        if(item=="end_prep"&&std::exchange(mOnward,false)){
            if(endOpen&&mEndOpenAt){
                mFall={};mFall.fetching=mFall.errand=true;mFall.place=mEndOpenAt;mFall.dimension=0;mFall.next="enterend";
                return {"Supplies ready; back to the End portal"};
            }
            queueCommand("stronghold");return {"End supplies ready; on to the stronghold"};
        }
        if(item=="end_prep")return {"End supplies ready: 16 eyes, iron-or-better gear, bow, 64 arrows, 16 cooked meals and 128 building blocks", "Use stronghold to find and open the End portal, then enterend and dragon exit; beatgame does all of it"};
        if(item=="netherite_prep")return {"V28 netherite upgrade materials ready, including upgrade template", "Apply diamond gear + template + ingot at smithing table manually"};
        if(!mAfterFood.empty())return backToWork(player);
        if(item=="food"){
            return {"V28 cooked food reserve ready: "+std::to_string(n)};
        }
        if(item=="nether_prep")return {"V28 Nether supplies ready, including a cooked meat reserve", "Build an obsidian frame; lightnether/enternether can ignite and enter an existing portal"};
        if(item=="nether_mine_prep")return {"Nether mining supplies ready, including a cooked meat reserve and obsidian; endprep can continue through portal construction"};
        return {"V20 supply complete: "+item+" x"+std::to_string(n)};
    }
    if(batches<=0){mSupplySession.paused=true;return {"Supply paused: step budget exhausted; goal retained"};}
    if(step.action=="mine"){
        auto result=executeCommand("mine "+step.item+" "+std::to_string(std::min(64,step.item=="gravel"?step.count*8:step.count)));
        if(mMode==Mode::Mine){mV19Supply=item;mV19SupplyCount=n;mV19SupplyBatches=batches-1;result.push_back("V20 supply gathering: "+desc);
        }
        else mSupplySession.paused=true;
        return result;
    }
    if(step.action=="construct"){
        const auto works=netherportal::works(World::get(),*mPortalBuildFrame);
        if(!works){mPortalBuildFrame.reset();return {"Portal site changed; planning again"};}
        beginPortal(*works);
        mV19Supply=item;mV19SupplyCount=n;mV19SupplyBatches=batches-1;
        return {"Constructing Nether portal from verified owned blocks; retained goal "+item};
    }
    if(step.action=="portal"){
        if(dimension<0||dimension>1){mSupplySession.paused=true;return {"Portal task paused: unsupported current dimension"};}
        mV20Wait=v12::Need{"portal","nether_portal",1,"obsidian"};
        mPortalWantedDimension=step.item=="nether"?1:0;mEndEnter=true;mPortalDeparture=dimension;
        mV19Supply=item;mV19SupplyCount=n;mV19SupplyBatches=batches-1;
        if(auto bookmark=mPortalBookmarks[dimension]){
            const auto feet=standingBlock(player);
            if(distSq(bookmark->origin,feet)>25){
                mTrailTrouble=0;mTrailFar=3;nextWayBack(player);
                return {"Returning to recorded portal before continuing "+item};
            }
        }
        return {"Travelling through an existing Nether portal before continuing "+item};
    }
    if(step.action!="obtain"&&step.action!="hunt"&&step.action!="cast"&&step.action!="sift"&&step.action!="craft"&&step.action!="smelt"&&step.action!="equip"&&step.action!="station"){
        mSupplySession.paused=true;
        if(mBeat&&step.item=="prepare_before_entering_end"){mSupplySession.clear();queueCommand("beatgame");return {"In the End already; the dragon has to be fought with what is here"};}
        return {"Supply paused: "+desc+"; original goal retained"};
    }
    if(!mV23NativeTried&&Settings::get().getBool("v23NativeSlots",false)){
        mV23NativeTried=true;log(core::v23::enable()?"V23 native slots ready":"V23 native slots unavailable; using UI fallback");
    }
    core::v23::watch(step.action=="craft"||step.action=="smelt");
    mV20Wait=step;mV20Expected=v12::quantity(mV13Inventory.stock,step.item)+step.count;
    mV20Poll=0;mV19Supply=item;mV19SupplyCount=n;mV19SupplyBatches=batches-1;
    if(step.action=="obtain")return {"V28 waiting for verified inventory: "+desc,
        "Acquire this item manually; the supply goal resumes when it is in inventory."};
    return {"V21 checkpoint: "+desc,"Auto craft where supported; inventory verification resumes goal."};
}
// Native quick-move on the inventory screen routes stock to available hotbar slots.
// Verify the actual hotbar after closing; a sent request alone is never success.
// What the player wears: without a look the bot would make another set and find the slots taken.
// It goes on without an answer too.
int Bot::tickWornLook(){
    ++mV37HotbarTicks;
    const auto done=[&]{mWornSeen=true;mV37HotbarPhase=mV37HotbarTicks=0;return 1;};
    if(mV37HotbarPhase==0){
        if(!core::attack::gameplay())return 0;
        core::attack::release();
        if(!core::v23::enable()||!core::attack::keyDown('E'))return done();
        core::v23::watch(true);mV37HotbarPhase=1;mV37HotbarTicks=0;return 0;
    }
    if(mV37HotbarPhase==1){core::attack::keyUp();mV37HotbarPhase=2;return 0;}
    if(mV37HotbarPhase==2){
        if(mV37HotbarTicks<=80){
            if(!core::attack::uiReady()||core::attack::gameplay()||mV37HotbarTicks<10)return 0;
            int count=0;const auto look=core::v23::inspect("armor_items","worn",count);
            if(look==core::v23::Move::Unavailable)return 0;
            const auto worn=core::v23::worn();
            if(look==core::v23::Move::NoMatch&&(!worn.empty()||mArmorReadable)){
                mVerifiedArmor.clear();mArmorReadable=true;
                for(const auto& piece:worn)if(!v13::armorKind(piece).empty())mVerifiedArmor[piece]=1;
            }
        }
        if(!core::attack::gameplay())core::attack::keyDown(27,true);
        mV37HotbarPhase=3;mV37HotbarTicks=0;return 0;
    }
    core::attack::keyUp();
    if(!core::attack::gameplay()){if(mV37HotbarTicks>40){mV37HotbarPhase=2;mV37HotbarTicks=100;}return 0;}
    return mV37HotbarTicks<8?0:done();
}
int Bot::tickV37Hotbar(sdk::Player* player,const std::string& required){
    const std::string item=required;
    mV24LastUi="V39 hotbar "+item+" phase "+std::to_string(mV37HotbarPhase);
    if(!player&&(mV37HotbarPhase==0||mV37HotbarPhase==4||mV37HotbarPhase==9))return 0;
    auto fail=[&](const char* why){
        if(player&&mV37HotbarPhase>0&&mV37HotbarPhase!=9&&!core::attack::gameplay()&&core::attack::keyDown(27,true)){ // Everything else would wait for the open screen.
            mTransferFault=why;mV37HotbarPhase=9;mV37HotbarTicks=0;return 0;
        }
        core::attack::keyUp();core::v23::watch(false);mTransferTries=0;mTransferFault=nullptr;mV37HotbarItem=item;mV37HotbarPhase=-1;
        mV30LastUiFailure=std::string("V39 hotbar ")+item+": "+why;log(mV30LastUiFailure);return -1;};
    if(mV37HotbarPhase<0)return -1;
    if(item==kWorn)return tickWornLook();
    // Something picked up in the meantime may have taken the free slot: look again and plan anew.
    const auto again=[&](const char* why){
        if(++mTransferTries>2)return fail(why);
        if(!core::attack::gameplay()&&!core::attack::keyDown(27,true))return fail("close key unavailable");
        mV37HotbarPhase=9;mV37HotbarTicks=0;return 0;
    };
    if(mV37HotbarPhase==9){
        core::attack::keyUp();
        if(++mV37HotbarTicks>180)return fail("inventory did not close");
        if(!core::attack::gameplay()||mV37HotbarTicks<8)return 0;
        if(mTransferFault)return fail(mTransferFault);
        mV39EvictItem.clear();mV39Evicting=false;mV37HotbarPhase=mV37HotbarTicks=0;return 0;
    }
    if(mV37HotbarPhase==0){
        mTransferFault=nullptr;
        if(mEquippingArmor&&mVerifiedArmor.contains(item))return 1;
        std::string error;if(!refreshV13(player,error))return fail("inventory unavailable");
        if(mPreparingPickupRoom){
            if(inventorypressure::hasRoom(mV13Inventory,item,false))return 1;
        }else{
            if(!mEquippingArmor&&std::find(mV12Hotbar.begin(),mV12Hotbar.end(),item)!=mV12Hotbar.end())return 1;
            if(v12::quantity(mV13Inventory.stock,item)<1)return fail("required item missing");
        }
        if(!core::attack::gameplay())return 0;
        mArmorToStore.clear();
        if(mEquippingArmor)for(const auto& [worn,q]:mVerifiedArmor)
            if(q>0&&v13::armorKind(worn)==v13::armorKind(item)){mArmorToStore=worn;break;}
        mV39EvictItem.clear();mV39Evicting=false;mV39HotbarBefore=mV13Inventory.stock;
        if(!mArmorToStore.empty()){
            if(!v13::inventoryRoom(mV13Inventory))return fail("no inventory space to store equipped armor");
            mV39HotbarBefore[mArmorToStore]+=1;
        }
        if(!mEquippingArmor&&!v13::hotbarRoom(mV13Inventory)){
            const bool meal=!mEatTransfer.empty()&&mEatTransfer==item;
            if(meal&&(!v13::inventoryRoom(mV13Inventory)||v13::mealSpare(mV13Inventory).empty()))return fail("no empty hotbar slot for an optional meal");
            mV39EvictItem=meal?v13::mealSpare(mV13Inventory):v13::inventoryRoom(mV13Inventory)
                ? v13::hotbarSpare(mV13Inventory,mLastBrought) : v13::mergeableHotbarStack(mV13Inventory);
            if(mV39EvictItem.empty()){
                if(mPreparingPickupRoom)return fail("inventory changed before the merge");
                mInventoryRequired=item;mPressurePoll=0;
                return 0;
            }
            mV39Evicting=true;
        }
        if(!core::v23::enable())return fail("native bridge unavailable");
        core::v23::watch(true);mV37HotbarItem=item;mV37HotbarTicks=0;
        core::attack::release();
        if(!core::attack::keyDown('E'))return fail("inventory key unavailable");
        mV37HotbarPhase=1;return 0;
    }
    if(item!=mV37HotbarItem)return fail("required item changed");
    if(++mV37HotbarTicks>180)return fail("transfer timeout; close inventory and retry");
    if(mV37HotbarPhase==1){core::attack::keyUp();mV37HotbarPhase=!mArmorToStore.empty()?7:mV39Evicting?5:2;return 0;}
    if(mV37HotbarPhase==5){
        if(!core::attack::uiReady()||core::attack::gameplay()||mV37HotbarTicks<10)return 0;
        auto action=core::v23::quickMove("hotbar_items",mV39EvictItem,64);
        if(action==core::v23::Move::Unavailable)return 0;
        if(action!=core::v23::Move::Sent)return again("native storage transfer rejected");
        if(!core::attack::keyDown(27,true))return fail("close key unavailable");
        mV37HotbarPhase=3;return 0;
    }
    if(mV37HotbarPhase==2){
        if(!core::attack::uiReady()||core::attack::gameplay()||mV37HotbarTicks<10)return 0;
        const bool inHotbar=std::find(mV12Hotbar.begin(),mV12Hotbar.end(),item)!=mV12Hotbar.end();
        auto action=core::v23::quickMove(mEquippingArmor&&inHotbar?"hotbar_items":"inventory_items",item,mEquippingArmor?1:64);
        if(action==core::v23::Move::Unavailable)return 0;
        if(action!=core::v23::Move::Sent)return again("native transfer not observed");
        if(mEquippingArmor){mV37HotbarPhase=6;return 0;}
        if(!core::attack::keyDown(27,true))return fail("close key unavailable");
        mV37HotbarPhase=3;return 0;
    }
    if(mV37HotbarPhase==7){
        if(!core::attack::uiReady()||mV37HotbarTicks<10)return 0;
        const auto action=core::v23::quickMove("armor_items",mArmorToStore,1);
        if(action==core::v23::Move::Unavailable)return 0;
        if(action!=core::v23::Move::Sent)return again("equipped armor storage not sent"); // Its place was taken meanwhile.
        mV37HotbarPhase=8;return 0;
    }
    if(mV37HotbarPhase==8){
        int count=0;const auto action=core::v23::inspect("armor_items",mArmorToStore,count);
        if(action==core::v23::Move::Unavailable)return 0;
        if(action!=core::v23::Move::NoMatch)return fail("old armor still equipped");
        mVerifiedArmor.erase(mArmorToStore);mArmorToStore.clear();mV37HotbarPhase=2;return 0;
    }
    if(mV37HotbarPhase==6){
        int count=0;const auto action=core::v23::inspect("armor_items",item,count);
        if(action==core::v23::Move::Unavailable)return 0;
        if(action!=core::v23::Move::Sent||count!=1)return fail("armor transfer not confirmed in equipment slots");
        mVerifiedArmor[item]=1;mArmorReadable=true;
        if(!core::attack::keyDown(27,true))return fail("close key unavailable");
        mV37HotbarPhase=3;return 0;
    }
    if(mV37HotbarPhase==3){core::attack::keyUp();mV37HotbarPhase=4;mV37HotbarTicks=0;return 0;}
    if(!core::attack::gameplay()||mV37HotbarTicks<8)return 0;
    std::string error;if(!refreshV13(player,error))return 0;
    if(mV39Evicting){
        if(!v13::hotbarRoom(mV13Inventory)){
            if(mV37HotbarTicks<40)return 0;
            return again("storage transfer did not create hotbar space");
        }
        if(!v13::conserved(mV39HotbarBefore,mV13Inventory.stock))return fail("item counts changed during rearrangement");
        log("V39 stored "+mV39EvictItem+" in inventory; hotbar space verified");
        mV39EvictItem.clear();mV39Evicting=false;mV37HotbarPhase=mV37HotbarTicks=0;
        return mPreparingPickupRoom ? 1 : 0;
    }
    if(!mEquippingArmor&&std::find(mV12Hotbar.begin(),mV12Hotbar.end(),item)==mV12Hotbar.end()){
        if(mV37HotbarTicks<40)return 0;
        return again("native transfer did not put required item in hotbar");
    }
    auto after=mV13Inventory.stock;
    if(mEquippingArmor)after[item]+=mVerifiedArmor[item];
    if(!v13::conserved(mV39HotbarBefore,after))return fail("item counts changed during transfer");
    mV37HotbarPhase=mV37HotbarTicks=0;mV37HotbarItem.clear();
    if(!mEquippingArmor)mLastBrought=item;
    mTransferTries=0;mV39HotbarBefore.clear();core::v23::watch(true);log("V39 hotbar verified: "+item);return 1;
}
void Bot::resetV21Place(){if(mV21Place)core::attack::release();mLean.reset();mV21Place.reset();mV21PlaceItem.clear();mV21PlaceBlock.clear();mV21PlaceKind=PlaceKind::Terrain;mPlaceProgress.reset();}
bool Bot::placementSupport(PlaceKind kind,const BlockPos& p)const{
    const auto& w=World::get();const auto name=terrain14::name(w,p);
    if(kind==PlaceKind::Blueprint)return blueprint::support(w,p);
    if(kind==PlaceKind::Crop)return name==replantRule(mFarmCrop).support;
    return station::support(w,p);
}
bool Bot::beginV21Place(sdk::Player* player,const PlaceTask& requested,const std::string& item,PlaceKind kind,const std::string& block){
    auto t=requested;
    auto& w=World::get();if(!player||!core::attack::gameplay()||w.classify(t.target)!=World::Class::Air||(kind==PlaceKind::Terrain&&terrain14::fluidAdjacent(w,t.target)))return false;
    // Never place in either occupied player cell; use a visible face of a safe support.
    // Crops have no body of their own.
    auto feet=standingBlock(player);
    if((kind!=PlaceKind::Crop&&t.target==feet)||t.target==BlockPos{feet.x,feet.y+1,feet.z})return false;
    auto eye=eyePosition(player->position());
    auto reachable=[&](const PlaceTask& q){if(!placementSupport(kind,q.click))return false;
        auto c=sdk::blockCenter(q.click);sdk::Vec3 point{c.x+.46f*(q.target.x-q.click.x),c.y+.46f*(q.target.y-q.click.y),c.z+.46f*(q.target.z-q.click.z)};
        auto hit=v19Ray(w,eye,AimController::angles(eye,point));return hit.valid&&hit.pos==q.click&&hit.face==q.face;};
    if(kind==PlaceKind::Blueprint){auto face=blueprint::visibleFace(w,eye,t.target);if(!face)return false;t=*face;}
    else if(!reachable(t)){if(kind==PlaceKind::Crop)return false;bool found=false;static constexpr int ds[5][4]={{0,-1,0,1},{1,0,0,4},{-1,0,0,5},{0,0,1,2},{0,0,-1,3}};
        for(auto& d:ds){PlaceTask q{t.target,{t.target.x+d[0],t.target.y+d[1],t.target.z+d[2]},static_cast<std::uint8_t>(d[3])};if(reachable(q)){t=q;found=true;break;}}if(!found)return false;}
    int slot=0;for(int i=0;i<9;++i)if(mV12Hotbar[i]==item){slot=i+1;break;}if(!slot)return false;
    const bool inHand=mV13Live&&v13::holding(mV13Inventory,item);
    mExecutor.reset(player);core::attack::release();if(!inHand&&!core::attack::selectSlot(slot))return false;
    mPlaceReselected=false;mV21Place=t;mV21PlaceItem=item;mV21PlaceBlock=block.empty()?item:block;mV21PlaceKind=kind;mPlaceProgress.reset(inHand);mLastPlaceFailure.clear();mV21PlaceAim.resetTarget();return true;
}
// To the edge of the block underfoot and a little over it, crouching: only from
// there can its side be seen, which is all a bridge has to hold on to.
bool Bot::tickLean(sdk::Player* player){
    if(!mLean)return false;
    auto& lean=*mLean;const auto feet=feetPosition(player->position());
    const float dx=float(lean.place.target.x-lean.from.x),dz=float(lean.place.target.z-lean.from.z);
    const float x=feet.x-lean.from.x-.5f,z=feet.z-lean.from.z-.5f,over=x*dx+z*dz,aside=std::abs(x*dz)+std::abs(z*dx);
    if(!core::attack::gameplay()||std::abs(feet.y-lean.from.y)>.6f||std::abs(over)>1.f||aside>1.f){mLean.reset();mExecutor.reset(player);return false;}
    if(++lean.ticks>80)lean.back=true;
    if(lean.back){ // Given up, but not while hanging over the edge.
        if(over>.3f&&lean.ticks<120){mExecutor.steer(player,{lean.from.x+.5f,feet.y,lean.from.z+.5f},false,false,true);return true;}
        mLean.reset();retryV16Route(player,"V21 bridge support not reachable");return true;
    }
    if(over<.64f||aside>.2f){
        lean.still=0;mExecutor.steer(player,{lean.from.x+.5f+.8f*dx,feet.y,lean.from.z+.5f+.8f*dz},false,false,true);return true;
    }
    if(++lean.still<4){mExecutor.steer(player,feet,false,false,true);return true;} // No step with a hand full of blocks.
    const auto work=lean;mLean.reset();
    if(!beginV21Place(player,work.place,work.item)){mLean=work;mLean->back=true;}
    return true;
}
// Whether a look from here at the middle of that face meets nothing else.
bool Bot::faceVisible(sdk::Player* player,const PlaceTask& t)const{
    const auto c=sdk::blockCenter(t.click);const auto eye=eyePosition(player->position());
    const sdk::Vec3 point{c.x+.46f*(t.target.x-t.click.x),c.y+.46f*(t.target.y-t.click.y),c.z+.46f*(t.target.z-t.click.z)};
    const auto hit=v19Ray(World::get(),eye,AimController::angles(eye,point));return hit.valid&&hit.pos==t.click&&hit.face==t.face;
}
// A touch reaches the game some ticks later. Whoever is still sliding looks past the edge by then.
sdk::Vec3 Bot::restingEye(sdk::Player* player) const {
    auto eye=eyePosition(player->position());
    if(std::hypot(mSlideX,mSlideZ)<.4f){eye.x+=1.2f*mSlideX;eye.z+=1.2f*mSlideZ;}
    return eye;
}
int Bot::tickV21Place(sdk::Player* player){
    if(!player||!mV21Place)return -1;
    const auto t=*mV21Place;auto& w=World::get();
    auto eye=eyePosition(player->position());auto rot=player->rotation();auto hit=v19Ray(w,eye,rot);
    PlacementProgress::Observation observation;
    observation.placed=terrain14::name(w,t.target)==mV21PlaceBlock;
    observation.gameplay=core::attack::gameplay();observation.targetEmpty=w.classify(t.target)==World::Class::Air;
    observation.supportSafe=placementSupport(mV21PlaceKind,t.click);observation.hazard=mV21PlaceKind==PlaceKind::Terrain&&terrain14::fluidAdjacent(w,t.target);
    const auto on=[&](const auto& seen){return seen.valid&&seen.pos==t.click&&seen.face==t.face;};
    observation.aligned=on(hit)&&on(v19Ray(w,restingEye(player),rot));
    const auto action=mPlaceProgress.tick(observation);
    auto finish=[&](int result){
        if(result<0)mLastPlaceFailure=std::string(mPlaceProgress.reason());
        resetV21Place();mV12Selected=false;return result;
    };
    switch(action){
    case PlacementProgress::Action::Complete:
        // Opening a workstation, or observing one placed by the player before
        // our use press, does not give the bot permission to recover it.
        if(mPlaceProgress.requested()&&mV21PlaceKind==PlaceKind::Terrain){
            if(mV21PlaceItem=="crafting_table")rememberV36Station(t.target,mV21PlaceItem);
            if(mV21PlaceItem=="furnace")mV22FurnacePlaced=true;
        }
        return finish(1);
    case PlacementProgress::Action::Failed:return finish(-1);
    case PlacementProgress::Action::Press: {
        std::string error;
        if (!refreshV13(player,error) || !v13::holding(mV13Inventory,mV21PlaceItem)) {
            if (!mPlaceReselected && error.empty()) {
                const auto &bar=mV13Inventory.hotbar;
                const auto it=std::find(bar.begin(),bar.end(),mV21PlaceItem);
                if(it!=bar.end() && core::attack::selectSlot(static_cast<int>(it-bar.begin())+1)){
                    mPlaceReselected=true;
                    mPlaceProgress.reset();
                    return 0;
                }
            }
            mPlaceProgress.abort("required placement item not confirmed in hand");
            return finish(-1);
        }
        if(!core::attack::pressUse()){mPlaceProgress.abort("placement input unavailable");return finish(-1);}return 0;
    }
    case PlacementProgress::Action::Release:core::attack::releaseUse();return 0;
    case PlacementProgress::Action::Aim:{
        auto c=sdk::blockCenter(t.click);sdk::Vec3 point{c.x+.46f*(t.target.x-t.click.x),c.y+.46f*(t.target.y-t.click.y),c.z+.46f*(t.target.z-t.click.z)};
        auto a=mV21PlaceAim.tick(rot,AimController::angles(eye,point),.12f);
        if(a.state==AimController::State::Failed||!core::actions.applyTurnDelta){mPlaceProgress.abort("placement aim unavailable");return finish(-1);}
        if(a.delta.x||a.delta.y)core::actions.applyTurnDelta(player,a.delta);return 0;
    }
    case PlacementProgress::Action::Wait:return 0;
    }
    return finish(-1);
}
void Bot::resetStationRecovery(){
    mRejectedStationSites.clear();mStationApproachChoices.clear();mStationApproachGoal.reset();
    mStationSearch.reset();mStationStands.clear();mStationTried.clear();
    mStationSeeking=mStationTravelling=mStationTerrainTravelling=false;mStationTravelTicks=mStationMoves=mStationFailures=0;
    mStationLost=mStationPause=mStationMissed=0;
}
// The player slid or was pushed away from a workstation: look again from here,
// then walk back to it.
bool Bot::returnToStation(sdk::Player* player,const BlockPos& station){
    if(!player||++mStationLost>4)return false;
    mExecutor.reset(player);
    if(mStationLost==1)return true;
    const auto& world=World::get();
    Goal goal{Goal::Type::Near,station.x,station.y,station.z,1,{}};
    // Right beside it something else may be in the way, such as the furnace placed later.
    if(const auto way=combat::nearest(world,standingBlock(player),150,[&](const BlockPos& cell){
        return distSq(cell,station)<=9&&v19Aim(world,combat::eyeIn(cell),station).has_value();
    }))goal={Goal::Type::Block,way->end.x,way->end.y,way->end.z,0,{}};
    else if(goal.isInGoal(standingBlock(player)))return false;
    mGoal=goal;mMode=Mode::Goto;mStationTerrainTravelling=true;mStationSeeking=false;mStationTravelTicks=0;
    mV36RouteGoal.reset();mV36BlockedEdges.clear();mRouteFailures=0;mV16PathDelay=0;mV14RouteBlocks=0;
    log("station: out of view, walking back to it");return true;
}
// Looks at a workstation: 1 with the crosshair on it, 0 while turning, -1 when it cannot be seen from here.
int Bot::turnToStation(sdk::Player* player,const BlockPos& station,AimController& aim){
    const auto& world=World::get();const auto eye=eyePosition(player->position());
    const auto hit=v19Ray(world,eye,player->rotation()),later=v19Ray(world,restingEye(player),player->rotation());
    const bool on=hit.valid&&hit.pos==station&&later.valid&&later.pos==station;
    if(on&&!mStationMissed)return 1;
    const auto desired=mStationMissed?v19AimPast(world,eye,station,mStationMissed):v19Aim(world,eye,station);
    if(!desired||!core::actions.applyTurnDelta)return on?1:-1;
    const auto step=aim.tick(player->rotation(),*desired,.25f);
    if(step.state!=AimController::State::Turning)return on?1:-1; // Aligned: unless there is still something else in front.
    if(step.delta.x||step.delta.y)core::actions.applyTurnDelta(player,step.delta);
    return 0;
}
void Bot::failStationRecovery(sdk::Player* player,const std::string& why){
    if(mStationTerrainTravelling){mMode=Mode::Idle;mGoal.reset();mStationTerrainTravelling=false;}
    core::attack::release();mExecutor.reset(player);mStationSeeking=mStationTravelling=false;mStationSearch.reset();
    mV24LastUi="station recovery: "+why;mV30LastUiFailure=mV24LastUi;log(mV24LastUi);
    if(mV20Wait&&mV20Wait->action=="smelt")mV22Phase=-1;else mV21CraftPhase=-1;
    core::v23::watch(false);
}
// Digs `p` out and comes back to the workstation step.
bool Bot::digForStation(sdk::Player* player,const BlockPos& p){
    const auto feet=standingBlock(player);
    if(!beginTerrain14(player,p))return false;
    mGoal=Goal{Goal::Type::Block,feet.x,feet.y,feet.z,0,{}};mMode=Mode::Goto;mStationTerrainTravelling=true;mStationSeeking=false;
    mV36RouteGoal.reset();mV36BlockedEdges.clear();mRouteFailures=0;
    mStationTravelTicks=0;++mStationMoves;return true;
}
bool Bot::digStationNiche(sdk::Player* player){
    if(!Settings::get().getBool("allowBreak")||!Settings::get().getBool("v14Dig",true))return false;
    for(const auto& p:station::niches(World::get(),standingBlock(player),mRejectedStationSites))if(digForStation(player,p)){
        log("station: no room here, digging some out");return true;
    }
    return false;
}
int Bot::approachStation(sdk::Player* player){
    if(!player||!core::attack::gameplay()||mStationMoves>=6){mStationSeeking=false;return -1;}
    const auto feet=standingBlock(player);auto& world=World::get();
    // Use the existing verified terrain-break executor, returning to this same
    // retained workstation task after clearing one disposable covering block.
    if(Settings::get().getBool("allowBreak")&&Settings::get().getBool("v14Dig",true)){
        for(auto p:station::clearableTargets(world,feet,mRejectedStationSites))if(digForStation(player,p)){
            log("station: clearing disposable cover from safe support");return 1;
        }
    }
    if(mStationSeeking&&feet!=mStationFrom)mStationSeeking=mStationFar=false; // Moved meanwhile: look again from here.
    const auto nothing=[&]{
        mStationSeeking=false;
        if(mStationFar=!mStationFar;mStationFar)return 0; // Up in a tree, say: the ground may be well below.
        return digStationNiche(player)?1:-1;
    };
    if(!mStationSeeking){
        mStationSeeking=true;mStationFrom=feet;mStationSearch.reset();mStationStands.clear();
        mStationApproachChoices=mStationFar?station::nearby(feet,14,-16,6):station::nearby(feet,10,-4,4);
        log(mStationFar?"station: looking farther around":"station: looking for a better place nearby");
    }
    // A few milliseconds per tick: collect every place that would do, then
    // look for the way to the nearest one.
    if(!mStationSearch){
        const auto until=std::chrono::steady_clock::now()+std::chrono::milliseconds(8);
        while(!mStationApproachChoices.empty()){
            if(std::chrono::steady_clock::now()>=until)return 0;
            const auto stand=mStationApproachChoices.back();mStationApproachChoices.pop_back();
            if(std::find(mStationTried.begin(),mStationTried.end(),stand)==mStationTried.end()&&station::usefulStand(world,stand))
                mStationStands.push_back(stand);
        }
        if(mStationStands.empty())return nothing();
        bool blocks=false;for(const auto& [id,count]:mV13Inventory.stock)if(count>0&&v21::buildingBlock(id)){blocks=true;break;}
        const auto best=[&](const char* kind){return v12::availableTier(mV12Hotbar,mV13Inventory.stock,kind);};
        const DigTools tools{best("pickaxe"),best("shovel"),best("axe"),best("hoe")};
        const bool dig=Settings::get().getBool("allowBreak")&&Settings::get().getBool("v14Dig",true); // Leaves and soil need no tool.
        const bool place=blocks&&Settings::get().getBool("allowPlace")&&Settings::get().getBool("v21Bridge",true);
        mStationSearch=station::approachSearch(feet,std::exchange(mStationStands,{}),dig,place,tools);
        return 0;
    }
    if(!mStationSearch->run(std::numeric_limits<int>::max(),8))return 0;
    const auto path=station::approachPath(*mStationSearch);
    mStationSearch.reset();
    if(!path)return nothing();
    mStationSeeking=mStationFar=false;
    const auto stand=path->edges.back().dest;
    mStationApproachGoal=stand;mStationTried.push_back(stand);
    mStationTravelling=true;mStationTravelTicks=0;++mStationMoves;
    if(station::walkingOnly(*path)){mExecutor.setPath(path);log("station: walking to another support position");return 1;}
    Goal goal;goal.type=Goal::Type::Block;goal.x=stand.x;goal.y=stand.y;goal.z=stand.z;
    mExecutor.reset(player);mGoal=goal;mMode=Mode::Goto;mStationTerrainTravelling=true;
    mV36RouteGoal.reset();mV36BlockedEdges.clear();mRouteFailures=0;mV16PathDelay=0;mV14RouteBlocks=0;
    log("station: approaching support using verified digging/placement");
    return 1;
}
// UI bridge: fixed layout profile based on user's Pocket UI screenshot. Never forge inventory.
bool Bot::tickV21Craft(sdk::Player* player){
    if(!mV20Wait||!Settings::get().getBool("v21AutoCraft",true)||mV20Wait->action!="craft")return false;
    auto step=*mV20Wait;auto& w=World::get();bool hud=core::attack::gameplay(),ui=core::attack::uiReady();
    // Client UI pulse is allowed to send input, but must not read player memory on a different thread.
    if(!player&&(mV21CraftPhase==0||mV21CraftPhase==15||mV21CraftPhase==17||mV21CraftPhase==20||mV21CraftPhase==21))return true;
    auto fail=[&](const char* why){if(mCraftRecipeItem=="bread"||mCraftRecipeItem=="wheat")mNoBread=true;if(combat::isSpear(mCraftRecipeItem))mNoSpear=true;if(mV21Station&&terrain14::name(w,*mV21Station)=="crafting_table")mRecoveryStationSeen=mV21Station;mV24LastUi="craft phase "+std::to_string(mV21CraftPhase)+": "+why+"; "+core::v23::status()+"; "+core::v23::outputStatus();mV30LastUiFailure=mV24LastUi;core::attack::release();core::attack::releaseUse();core::attack::keyUp();core::v23::watch(false);resetV21Place();mV21CraftPhase=-1;log("V24 "+mV24LastUi);return false;};
    if(mV21CraftPhase<0)return false;
    auto phase=[&](int n){mV21CraftPhase=n;mV21CraftTicks=0;mV24LastUi="craft "+step.item+" phase "+std::to_string(n)+"; "+core::attack::uiStatus();
        if(n!=5&&n!=6)log("V24 "+mV24LastUi);};
    if(mV21CraftPhase==0){if(!hud)return false;
        std::string err;if(!refreshV13(player,err))return false;
        mCraftStockBefore=mV13Inventory.stock;
        mCraftRecipeItem=v12::craftRecipeItem(step.item,mCraftStockBefore);
        if(mCraftRecipeItem.empty())return fail("no exact plank recipe for owned wood; refusing an unrelated species");
        // The game shows no recipe whose result has nowhere to go. Without anything to spare, the ingredients may still make room.
        if(!inventorypressure::hasRoom(mV13Inventory,mCraftRecipeItem,false)&&Settings::get().getBool("discardExcessStone",true)&&
           (!v13::mergeableHotbarStack(mV13Inventory).empty()||[&]{inventorypressure::Last last;return pickDiscard(mCraftRecipeItem,last).has_value();}())){
            mPressurePoll=0;if(tickInventoryPressure(player,mCraftRecipeItem,false))return true;
        }
        mV21CraftBefore=v12::quantity(mV13Inventory.stock,step.item);if(mV21CraftBefore>=mV20Expected)return false;
        if(++mV21CraftAttempts>64)return fail("attempt limit");mV21Query=v21::query(step.item);mV21CraftIndex=-8;
        if(step.station=="inventory"){if(!core::attack::keyDown('E'))return fail("inventory key unavailable");phase(1);return true;}
        if(step.station!="crafting_table")return fail("station unsupported");
        if(!w.refresh(player->dimension()?player->dimension()->blockSource():nullptr))return fail("world unavailable");
        auto feet=standingBlock(player);mV21Station.reset();
        std::optional<BlockPos> hidden;
        for(int dx=-3;dx<=3&&!mV21Station;++dx)for(int dz=-3;dz<=3&&!mV21Station;++dz)for(int dy=-1;dy<=2;++dy){
            const BlockPos p{feet.x+dx,feet.y+dy,feet.z+dz};
            if(terrain14::name(w,p)!="crafting_table"||std::find(mUselessStations.begin(),mUselessStations.end(),p)!=mUselessStations.end())continue;
            if(directBreakInReach(player,p)){mV21Station=p;break;}
            hidden=p;
        }
        if(!mV21Station&&v12::quantity(mV13Inventory.stock,"crafting_table")<1){
            if(hidden&&returnToStation(player,*hidden))return true;
            if(hidden&&mUselessStations.size()<32){ // Make another one.
                log("The crafting table cannot be reached; doing without it");
                mUselessStations.push_back(*hidden);replanSupply(player);return true;
            }
            return fail("crafting_table is not owned; placement cannot start");
        }
        if(!mV21Station&&std::find(mV12Hotbar.begin(),mV12Hotbar.end(),"crafting_table")==mV12Hotbar.end()){
            mInventoryRequired="crafting_table";mEquippingArmor=false;mV37HotbarPhase=0;return true;
        }
        if(!mV21Station){for(const auto& candidate:station::placements(w,feet,mRejectedStationSites)){if(beginV21Place(player,candidate,"crafting_table")){mV21Station=candidate.target;phase(20);return true;}}if(approachStation(player)>=0)return true;return fail("no reachable safe support for table");}
        mV21PlaceAim.resetTarget();phase(21);return true;
    }
    if(++mV21CraftTicks>200&&mV21CraftPhase!=20)return fail("screen or aim timeout");
    if(mV21CraftPhase==20){int r=tickV21Place(player);if(r<0){
        if(mV21Station)mRejectedStationSites.push_back(*mV21Station);
        log("table placement retry: "+mLastPlaceFailure);
        if(++mStationFailures>=8){
            phase(0);mStationFailures=0;
            if(approachStation(player)>=0)return true;
            return fail("table placement failed; no reachable alternative support");
        }
        phase(0);return true;
    }if(r>0){mV21PlaceAim.resetTarget();phase(21);}return true;}
    if(mV21CraftPhase==21){if(!hud||!mV21Station)return fail("table screen changed");
        const int turning=turnToStation(player,*mV21Station,mV21PlaceAim);
        if(turning>0){if(!core::attack::pressUse())return fail("table use failed");phase(22);return true;}
        if(turning<0&&returnToStation(player,*mV21Station)){phase(0);return true;}
        return turning<0?fail("table unreachable"):true;}
    if(mV21CraftPhase==22){core::attack::releaseUse();phase(2);return true;}
    if(mV21CraftPhase==1){core::attack::keyUp();phase(2);return true;}
    if(mV21CraftPhase==16){
        core::attack::keyUp();
        phase(17);
        return true;
    }
    if(mV21CraftPhase==17){
        if(!player || !hud || mV21CraftTicks<4)return true;
        core::v23::watch(true);
        phase(0);
        return true;
    }
    if(mV21CraftPhase==2){
        // An animal in between gets the touch meant for the table.
        if(hud&&!ui&&mV21Station&&step.station=="crafting_table"&&mV21CraftTicks>=40&&mStationMissed<3){
            ++mStationMissed;log("The table did not open; touching another spot of it");mV21PlaceAim.resetTarget();phase(21);return true;
        }
        if(!ui||mV21CraftTicks<10)return true;
        // Prefer observed recipe slots, never a guessed index. Native auto-place semantics experimental.
        if(!mV24SkipNativeRecipe){auto action=core::v23::quickMove("recipe_book",mCraftRecipeItem,1);
            if(action==core::v23::Move::Sent){log("Native craft-one requested: "+mCraftRecipeItem+" for goal "+step.item);mV23CraftNativeWait=1;phase(13);return true;}
            if(action==core::v23::Move::NoMatch && mV21CraftTicks>=60 && !mCraftReopened){
                if(!core::attack::keyDown(27,true))return fail("recipe book close key unavailable");
                mCraftReopened=true;
                phase(16);
                log("Recipe absent after scan; reopening once for "+mCraftRecipeItem);
                return true;
            }
            if(action==core::v23::Move::Rejected)return fail("native recipe request rejected");}
        if(mV21CraftTicks<160)return true;
        const std::string reason="native recipe not observed: "+mCraftRecipeItem;
        return fail(reason.c_str());
    }
    if(mV21CraftPhase==13){if(mV21CraftTicks<12)return true;if(hud){phase(15);return true;}if(!ui||!core::attack::keyDown(27,true))return fail("close key");phase(14);return true;}
    if(mV21CraftPhase==14){core::attack::keyUp();phase(15);return true;}
    if(mV21CraftPhase==15){if(!hud||mV21CraftTicks<8)return true;std::string err;if(!refreshV13(player,err))return fail("inventory verification failed");int count=v12::quantity(mV13Inventory.stock,step.item);
        if(count<=mV21CraftBefore){
            if(mV21CraftTicks<100)return true;
            // Retry only when the entire owned snapshot is unchanged. An ingredient
            // loss or ambiguous mutation must never trigger another craft action.
            if(mCraftNoGainRetries<1&&mCraftStockBefore==mV13Inventory.stock&&(v13::hotbarRoom(mV13Inventory)||v13::inventoryRoom(mV13Inventory))){
                ++mCraftNoGainRetries;core::v23::watch(true);phase(0);
                log("Craft unchanged after native request; reopening once for fresh recipe context: "+step.item);return true;
            }
            const auto reason="native craft unconfirmed: item="+step.item+" before="+std::to_string(mV21CraftBefore)+" after="+std::to_string(count)+" free_slot="+std::to_string(v13::hotbarRoom(mV13Inventory)||v13::inventoryRoom(mV13Inventory));
            return fail(reason.c_str());
        }
        log("V25 craft verified: "+step.item+" +"+std::to_string(count-mV21CraftBefore));mV23CraftNativeWait=0;phase(0);mV20Poll=19;return count<mV20Expected;}
    return fail("unknown UI state");
}
Pathfinder::Swim Bot::swimPolicy() const {
    using enum Pathfinder::Swim;
    if(!Settings::get().getBool("allowSwim",true)||mSwimTrouble>=3||mDirectBreakTarget||mPickup||mV21Place||
       mEndTravelling||mPortalReturning)return Never;
    switch(mMode){
    case Mode::Follow:return Float;
    case Mode::Mine:case Mode::GotoBlock:return Cross;
    case Mode::Explore:return mExploreFailures>=4?Cross:Never; // Land first.
    case Mode::Goto:if(mHuntTravelling&&mV20Wait&&mV20Wait->action=="seek"&&mSurveyEndCenter)return Cross; // From a lake nobody digs down.
        return ((mFall.fetching&&!mFall.arming)||mSupplySession.goal.empty())&&!mStationTravelling&&!mStationTerrainTravelling&&!mStrongholdTravelling?Float:Cross;
    default:return Never;
    }
}
// In deep water on purpose, or near enough to the surface to go on from there.
bool Bot::tickSwim(sdk::Player* player,const BlockPos& feet){
    const World& world=World::get();
    if(mLiquidTicks>0||swimPolicy()==Pathfinder::Swim::Never||!swim::surface(world,feet))return false;
    mSubmerged=liquid::wet(world,{feet.x,feet.y+1,feet.z})?mSubmerged+1:0;
    if(mSubmerged>100){++mSwimTrouble;mSubmerged=0;log("Cannot stay at the surface");return false;}
    if(!mExecutor.hasPath())mExecutor.steer(player,feetPosition(player->position()),true); // Afloat while planning.
    return true;
}
bool Bot::beginLiquidEscape(sdk::Player* player){
    if(mLiquidTicks>0)return true;
    const auto feet=playerFeetBlock(player->position());
    if(!feet||mLiquidEscapes>=8)return false;
    if(!liquid::wet(World::get(),*feet)&&!liquid::wet(World::get(),{feet->x,feet->y+1,feet->z}))return false; // Fire and the like.
    ++mLiquidEscapes;mLiquidTicks=1;mShoreDelay=0;
    resetV21Place();resetV21Combat();resetV18Torch();mV18TorchRequested=false;
    core::attack::releaseSlot();core::attack::release();
    mDirectBreakTarget.reset();mV14RouteDig=mV26FloorBreak=false;mV12Selected=false;mV12ToolDelay=0;
    mExecutor.reset(player);mRoutePlanner.clear();mV14EdgeDest.reset();
    log("In deep liquid; swimming to the nearest shore");
    return true;
}
void Bot::tickLiquidEscape(sdk::Player* player,const BlockPos& feet){
    const auto& world=World::get();
    const bool idle=mMode==Mode::Idle;
    if(!core::attack::gameplay()){mExecutor.pause(player);return;}
    if(liquid::shore(world,feet)&&std::abs(standingPosition(world,feetPosition(player->position())).y-feet.y)<.1f){
        mLiquidTicks=0;mExecutor.reset(player);mRoutePlanner.clear();
        log(idle?"Back on solid ground":"Back on solid ground; resuming task");return;
    }
    if(++mLiquidTicks>1200&&!idle){
        mExecutor.pause(player);stop();log("No shore reached; task stopped");return;
    }
    if(const auto top=swim::surface(world,feet)){ // Afloat: the shortest way out, however far.
        if(!mExecutor.hasPath()&&--mShoreDelay<0){
            Goal land;land.type=Goal::Type::Land;
            Pathfinder::Budget budget;budget.swim=Pathfinder::Swim::Cross;budget.maxNodes=5000;
            auto route=mRoutePlanner.next(*top,land,budget,12);
            if(route.status==RoutePlanner::Status::Ready)mExecutor.setPath(std::move(route.path));
            else if(route.status==RoutePlanner::Status::NoRoute){
                mShoreDelay=200;mRoutePlanner.clear();
                log(idle?"No shore in sight; staying at the surface until !stop;":"No shore in sight; staying at the surface");
            }
        }
        if(mExecutor.hasPath()){if(mExecutor.tick(player))mRoutePlanner.clear();}
        else mExecutor.steer(player,feetPosition(player->position()),true);
        return;
    }
    mExecutor.reset(player);
    if(liquid::shore(world,feet)){mExecutor.steer(player,sdk::blockCenter(feet),false);return;} // Only the feet still have to come down.
    const auto step=liquid::nextStep(world,feet);
    mExecutor.steer(player,sdk::blockCenter(step?step->towards:feet),!step||step->next.y>=feet.y);
}
void Bot::resetV21Combat(){
    mHuntWeaponReady=false;
    if(mFight.covering)resetV21Place();
    if(mV21Combat){core::attack::release();core::attack::releaseUse();core::attack::keyUp();}
    mV21Combat=false;mV21CombatPoll=0;mFight={};mV21CombatAim.resetTarget();
}
// Monsters around the player with a visible body, nearest first.
std::vector<combat::Threat> Bot::threats(sdk::Player* player){
    std::vector<combat::Threat> found;
    const sdk::Vec3 near{8.f,4.f,8.f},far{14.f,6.f,14.f};
    std::vector<void*> creepers;
    const auto isPlayer=sdk::actorIsPlayer();
    const auto valid=[](const sdk::NearbyActors& a){return a.begin&&a.end>=a.begin&&a.end-a.begin<=128;};
    std::vector<std::pair<void*,bool>> bodies;
    const auto gather=[&](const sdk::Vec3& range,int type,bool shoots){
        const sdk::NearbyActors actors(player,range,type);
        if(!valid(actors))return;
        for(auto it=actors.begin;it!=actors.end;++it)
            if(it->mActor&&it->mActor!=player&&!isPlayer(it->mActor)&&
               std::none_of(bodies.begin(),bodies.end(),[&](const auto& b){return b.first==it->mActor;}))bodies.push_back({it->mActor,shoots});
    };
    gather(near,combat::kWitherSkeleton,false);
    std::vector<void*> swords;
    if(const sdk::NearbyActors actors(player,far,combat::kWitherSkeleton);valid(actors))for(auto it=actors.begin;it!=actors.end;++it)swords.push_back(it->mActor);
    const auto known=bodies.size();
    gather(far,combat::kSkeletons,true);
    bodies.erase(std::remove_if(bodies.begin()+std::ptrdiff_t(known),bodies.end(),[&](const auto& b){return std::find(swords.begin(),swords.end(),b.first)!=swords.end();}),bodies.end());
    const sdk::Vec3 fire{22.f,14.f,22.f}; // They shoot from 16 blocks away.
    gather(fire,combat::kBlaze,true);
    gather(near,combat::kMonsters,false);
    if(bodies.empty())return found;
    if(const sdk::NearbyActors actors(player,near,combat::kCreeper);valid(actors))for(auto it=actors.begin;it!=actors.end;++it)creepers.push_back(it->mActor);
    // Peaceful ones are, until one of them has struck: then whoever is beside the player did.
    const auto here=feetPosition(player->position());
    const auto beside=[&](void* actor){const auto at=static_cast<sdk::Actor*>(actor)->position();return std::hypot(at.x-here.x,at.z-here.z)<3.f&&std::abs(at.y-here.y)<2.5f;};
    std::vector<void*> tame;
    const auto spare=[&](int type){
        const sdk::NearbyActors actors(player,far,type);
        if(valid(actors))for(auto it=actors.begin;it!=actors.end;++it)tame.push_back(it->mActor);
    };
    for(const int type:combat::kPeaceful)spare(type);
    // Piglins leave anyone wearing gold alone.
    if(std::any_of(mVerifiedArmor.begin(),mVerifiedArmor.end(),[](const auto& a){return a.second>0&&a.first.starts_with("golden_");}))spare(combat::kPiglin);
    const auto isTame=[&](void* actor){return std::find(tame.begin(),tame.end(),actor)!=tame.end();};
    // In the End the dragon strikes as well: there it takes one that stays at the player's side.
    const bool dragonfight=mV20Wait&&mV20Wait->action=="dragon"&&!awayFromDragon(player);
    if(dragonfight)mDragon.crowded=std::any_of(tame.begin(),tame.end(),beside)?mDragon.crowded+4:0;
    const bool accused=mStruck>0&&(!dragonfight||mDragon.crowded>40)&&std::none_of(bodies.begin(),bodies.end(),[&](const auto& b){return !isTame(b.first)&&beside(b.first);});
    std::erase_if(bodies,[&](const auto& b){return isTame(b.first)&&!(accused&&beside(b.first));});
    if(player->dimension()&&player->dimension()->id()==2)if(const sdk::NearbyActors actors(player,far,dragon::kDragon);valid(actors)) // Not one for the usual fight.
        for(auto it=actors.begin;it!=actors.end;++it)std::erase_if(bodies,[&](const auto& b){return b.first==it->mActor;});
    std::vector<void*> blazes;
    if(const sdk::NearbyActors actors(player,fire,combat::kBlaze);valid(actors))for(auto it=actors.begin;it!=actors.end;++it)blazes.push_back(it->mActor);
    const auto isBlaze=[&](void* actor){return std::find(blazes.begin(),blazes.end(),actor)!=blazes.end();};
    const auto eye=eyePosition(player->position());
    std::vector<void*> tiny;
    if(const sdk::NearbyActors actors(player,near,combat::kSilverfish);valid(actors))for(auto it=actors.begin;it!=actors.end;++it)tiny.push_back(it->mActor);
    for(const auto& [actor,shoots]:bodies){
        const auto at=static_cast<sdk::Actor*>(actor)->position();
        const bool small=std::find(tiny.begin(),tiny.end(),actor)!=tiny.end();
        // Swings that keep missing may be going over something very small.
        for(const float height:small?std::array{.15f,.25f,.1f}:mFight.swings%6<4?std::array{.8f,1.4f,.25f}:std::array{.25f,.8f,1.4f}){
            const sdk::Vec3 aim{at.x,at.y+height,at.z};
            const float dx=aim.x-eye.x,dy=aim.y-eye.y,dz=aim.z-eye.z,range=std::sqrt(dx*dx+dy*dy+dz*dz);
            if(!std::isfinite(range)||range<.2f)continue;
            if(combat::clearLine(World::get(),eye,aim)){found.push_back({at,aim,range,std::hypot(dx,dz),shoots,std::find(creepers.begin(),creepers.end(),actor)!=creepers.end(),actor,isBlaze(actor),small});break;}
        }
    }
    std::sort(found.begin(),found.end(),[](const auto& a,const auto& b){return a.range<b.range;});
    return found;
}
// Monsters to walk around, with the room they need: creepers above all.
std::vector<Pathfinder::Shun> Bot::wideBerth(sdk::Player* player)const{
    std::vector<Pathfinder::Shun> found;
    if(!player||!Settings::get().getBool("v21Combat",true)||!sdk::nearbyAvailable()||!player->dimension()||player->dimension()->id()!=0)return found;
    std::vector<void*> known;
    const auto add=[&](int type,int radius,int wall){
        const sdk::NearbyActors actors(player,{20.f,8.f,20.f},type);
        if(!actors.begin||actors.end<actors.begin||actors.end-actors.begin>128)return;
        for(auto it=actors.begin;it!=actors.end;++it){
            if(!it->mActor||it->mActor==player||std::find(known.begin(),known.end(),it->mActor)!=known.end())continue;
            known.push_back(it->mActor);
            if(const auto at=static_cast<sdk::Actor*>(it->mActor)->position();radius&&found.size()<8&&usablePlayerPosition(at))found.push_back({feetBlock(at),radius,wall});
        }
    };
    for(const int type:combat::kPeaceful)add(type,0,0);
    add(combat::kCreeper,6,30);add(combat::kMonsters,4,10);
    return found;
}
// Plans anew once one of them comes near the way ahead.
void Bot::keepAway(sdk::Player* player){
    if(mBerthTicks>0&&!--mBerthTicks)mBerth.clear();
    if(mBerthPause>0){--mBerthPause;return;}
    if(mTicks%5||mBerthTicks>540||!mExecutor.hasPath()||mPickup||mExecutor.swimming())return;
    auto around=wideBerth(player);
    if(std::none_of(around.begin(),around.end(),[&](const auto& s){return mExecutor.passes(s.at,s.radius-1.5f,14);}))return;
    // There may be no way around it, or it sits in a hole beside the way and never leaves.
    if(const auto here=standingBlock(player);!mBerthAt||distSq(here,*mBerthAt)>64){mBerthAt=here;mBerthHere=0;}
    else if(++mBerthHere>=4){mBerthHere=0;mBerthPause=1200;mBerthTicks=0;mBerth.clear();mRoutePlanner.clear();mExecutor.reset();log("No way around that monster; going on past it");return;}
    mBerth=std::move(around);mBerthTicks=600;
    mRoutePlanner.clear();mExecutor.reset();mV14EdgeDest.reset();
    log("Monster on the way; walking around it");
}
// The next step towards a monster; searched again now and then as both move.
std::optional<combat::Way> Bot::fightWay(sdk::Player* player,const sdk::Vec3& target){
    const auto here=standingBlock(player);
    if(++mFight.wayAge>8||here!=mFight.wayFrom||mFight.ticks<3){
        mFight.way=combat::approach(World::get(),here,target);mFight.wayFrom=here;mFight.wayAge=0;
    }
    return mFight.way;
}
// A block into the line of fire of an archer that is out of reach.
bool Bot::takeCover(sdk::Player* player,const combat::Threat& archer){
    if(mCoverTicks>1600||!Settings::get().getBool("allowPlace"))return false;
    const auto block=std::find_if(mV12Hotbar.begin(),mV12Hotbar.end(),[](const auto& id){return v21::buildingBlock(id);});
    if(block==mV12Hotbar.end())return false;
    const auto me=feetPosition(player->position());
    const sdk::Vec3 from{me.x,me.y+1.2f,me.z},to{archer.at.x,archer.at.y+1.5f,archer.at.z};
    const float length=std::hypot(to.x-from.x,to.y-from.y,to.z-from.z);
    std::optional<BlockPos> last;
    for(float d=.5f;d<std::min(3.5f,length-1);d+=.2f){
        const float t=d/length;
        const auto cell=feetBlock({from.x+(to.x-from.x)*t,from.y+(to.y-from.y)*t,from.z+(to.z-from.z)*t});
        if(last==cell)continue;
        last=cell;
        const bool occupied=std::abs(cell.x+.5f-me.x)<.85f&&std::abs(cell.z+.5f-me.z)<.85f&&cell.y<me.y+1.85f&&cell.y+1>me.y;
        if(occupied||(!beginV21Place(player,{cell,{cell.x,cell.y-1,cell.z},1},*block)&&!beginV21Place(player,{cell,{cell.x,cell.y-1,cell.z},1},*block,PlaceKind::Blueprint)))continue;
        mFight.covering=true;mCoverTicks+=400;log("Taking cover from an archer");return true;
    }
    return false;
}
bool Bot::creeperBeside(sdk::Player* player)const{
    const sdk::NearbyActors actors(player,{combat::kLit,combat::kLit,combat::kLit},combat::kCreeper);
    return actors.begin&&actors.end>actors.begin;
}
// Hit it while there is time, then run before it blows up, and start over.
bool Bot::tickCreeper(sdk::Player* player,const std::vector<combat::Threat>& seen){
    const auto me=feetPosition(player->position());
    const auto apart=[&](const combat::Threat& t){return std::hypot(t.at.x-me.x,t.at.y-me.y,t.at.z-me.z);};
    const combat::Threat* lit=nullptr;
    for(const auto& t:seen)if(t.creeper&&(!lit||apart(t)<apart(*lit)))lit=&t;
    if(!lit||apart(*lit)>combat::kSafe){mFuse=0;mFleeing=false;return false;}
    if(mFuse>0||apart(*lit)<combat::kLit+.4f)++mFuse; // It may have been closer a moment ago.
    if(!mFleeing&&mFuse<combat::kFuse)return false;
    const auto here=standingBlock(player);
    if(!mFleeing||++mFight.wayAge>6||here!=mFight.wayFrom){
        mFight.way=combat::escape(World::get(),here,lit->at);mFight.wayFrom=here;mFight.wayAge=0;
        if(!mFleeing&&mFight.way)log("Running from a creeper");
        mFleeing=mFight.way.has_value();
    }
    if(!mFleeing)return false; // Nowhere to go: keep hitting it.
    mFight.last.reset();mFight.quiet=0;mFight.apart=0;
    core::attack::keyUp();
    mExecutor.steer(player,sdk::blockCenter(mFight.way->first.cell),mFight.way->first.jump,!mFight.way->first.jump);
    return true;
}
// Whether to close a screen because of a monster. Asked twice a second.
// A monster that close to a player with their hands full.
bool Bot::beset(sdk::Player* player,float reach){
    if(!Settings::get().getBool("v21Combat",true)||!mV13Live||!sdk::nearbyAvailable()||!sdk::actorIsPlayer()||
       !player->dimension()||!World::get().refresh(player->dimension()->blockSource()))return false;
    const auto seen=threats(player);
    return std::any_of(seen.begin(),seen.end(),[&](const auto& t){return !t.shoots&&t.flat<=reach;});
}
bool Bot::disturbed(sdk::Player* player){
    if(!player||!Settings::get().getBool("v21Combat",true)||!mV13Live||!sdk::nearbyAvailable()||!sdk::actorIsPlayer())return false;
    if(mStruck>=50)return true;
    if(mV21CombatPoll<0){mV21CombatPoll=std::min(0,mV21CombatPoll+10);return false;}
    const auto seen=threats(player);
    return std::any_of(seen.begin(),seen.end(),[](const auto& t){return t.shoots||t.flat<=4.f;});
}
// True once the hand holds what is in that slot.
bool Bot::holdInFight(int slot){
    if(mFight.held!=slot){
        if(!core::attack::selectSlot(slot))return false;
        mFight.held=slot;mFight.swap=3;return false;
    }
    if(mFight.swap>0)--mFight.swap;
    return !mFight.swap;
}
// The nearest fireball in the air. One that is gone right beside the player
// has hit it, unless the shield was up or there was a wall in between.
std::optional<sdk::Vec3> Bot::incomingFire(sdk::Player* player){
    const auto me=feetPosition(player->position());
    const auto apart=[&](const sdk::Vec3& p){return std::hypot(p.x-me.x,p.y-me.y-.9f,p.z-me.z);};
    std::vector<std::pair<void*,sdk::Vec3>> now;std::optional<sdk::Vec3> nearest;
    const sdk::NearbyActors actors(player,{16.f,10.f,16.f},combat::kFireball);
    if(actors.begin&&actors.end>=actors.begin&&actors.end-actors.begin<=128)for(auto it=actors.begin;it!=actors.end;++it){
        if(!it->mActor)continue;
        const auto at=static_cast<sdk::Actor*>(it->mActor)->position();
        if(!usablePlayerPosition(at))continue;
        now.push_back({it->mActor,at});
        if(!nearest||apart(at)<apart(*nearest))nearest=at;
    }
    for(const auto& [ball,at]:mFireballs)
        if(mBlazes.crouched<=5&&apart(at)<2.6f&&std::none_of(now.begin(),now.end(),[&](const auto& b){return b.first==ball;})&&
           (combat::clearLine(World::get(),at,{me.x,me.y+.9f,me.z})||combat::clearLine(World::get(),at,eyePosition(player->position())))){
            mHurt=std::min(20,mHurt+(mSinceWound<5?4:7));mSinceWound=0; // The blow, and five seconds of burning.
        }
    mFireballs=std::move(now);
    return nearest;
}
std::vector<sdk::Vec3> Bot::blazesAround(sdk::Player* player)const{
    std::vector<sdk::Vec3> found;
    const sdk::NearbyActors actors(player,{18.f,12.f,18.f},combat::kBlaze);
    if(actors.begin&&actors.end>=actors.begin&&actors.end-actors.begin<=128)for(auto it=actors.begin;it!=actors.end;++it)
        if(it->mActor)if(const auto at=static_cast<sdk::Actor*>(it->mActor)->position();usablePlayerPosition(at))found.push_back(at);
    return found;
}
bool Bot::holdBlaze(int slot){
    auto& b=mBlazes;
    if(b.held!=slot){if(core::attack::selectSlot(slot)){b.held=slot;b.swap=3;}return false;}
    if(b.swap>0)--b.swap;
    return !b.swap;
}
sdk::Vec2 Bot::faceBlaze(sdk::Player* player,const sdk::Vec3& at){return faceAngles(player,AimController::angles(eyePosition(player->position()),at));}
sdk::Vec2 Bot::faceAngles(sdk::Player* player,const sdk::Vec2& desired){
    const auto rotation=player->rotation();
    const auto aim=mV21CombatAim.tick(rotation,desired);
    if(aim.state==AimController::State::Failed)mV21CombatAim=AimController{}; // Knocked about: learn the controls anew.
    else if(aim.state==AimController::State::Aligned)mV21CombatAim.resetTarget();
    if((aim.delta.x||aim.delta.y)&&core::actions.applyTurnDelta)core::actions.applyTurnDelta(player,aim.delta);
    return AimController::error(desired,rotation);
}
bool Bot::insideFort(sdk::Player* player)const{
    if(!mFort)return false;
    const auto feet=feetPosition(player->position());const auto& cell=mFort->plan.cell;
    const auto at=feetBlock({feet.x,float(cell.y)+.1f,feet.z});
    return (at==cell||at==bunker::rear(mFort->plan))&&feet.y>cell.y-.2f&&feet.y<cell.y+2.4f;
}
std::vector<sdk::Vec3> Bot::dropsInYard(sdk::Player* player)const{
    std::vector<sdk::Vec3> found;
    const auto& side=bunker::kSides[mFort->plan.window];const auto& cell=mFort->plan.cell;
    const sdk::NearbyActors actors(player,{6.f,3.f,6.f},64);
    if(!actors.begin||actors.end<actors.begin||actors.end-actors.begin>256)return found;
    for(auto it=actors.begin;it!=actors.end;++it){
        if(!it->mActor)continue;
        const auto at=static_cast<sdk::Actor*>(it->mActor)->position();
        if(!usablePlayerPosition(at)||thrownAway(it->mActor,at))continue;
        const float x=at.x-cell.x-.5f,z=at.z-cell.z-.5f,along=x*side.x+z*side.z,across=std::abs(x*side.z)+std::abs(z*side.x),up=at.y-cell.y;
        if(along>1.2f&&along<5.f&&across<1.8f&&up>-.6f&&up<1.f&&combat::standable(World::get(),feetBlock(at)))found.push_back(at);
    }
    return found;
}
void Bot::dropFort(sdk::Player* player,const std::string& why){
    core::attack::release();resetV21Place();mTower.left=0;mExecutor.pause(player);
    if(mBadForts.size()>=16)mBadForts.erase(mBadForts.begin());
    if(mFort)mBadForts.push_back(mFort->plan.cell);
    mFort.reset();mNoFort=200;log("Hunt: "+why);
}
// Brings the shelter into that state, one block after the other. 0 while at it,
// 1 once it is, 2 with the player in place as well, -1 when it cannot be done.
int Bot::tickBunker(sdk::Player* player,bunker::Front front,float back){
    auto& fort=*mFort;const auto& world=World::get();const auto& cell=fort.plan.cell;
    const auto stop=[&]{if(fort.digging){core::attack::release();fort.digging=false;}};
    const auto failed=[&]{fort.ticks=0;return ++fort.failures>8?-1:0;};
    if(mV21Place){
        if(!mPlaceProgress.requested()&&!faceVisible(player,*mV21Place)){resetV21Place();mBlazes.held=0;return 0;} // Pushed since: another face, then.
        const int placed=tickV21Place(player);
        if(!placed)return 0;
        mBlazes.held=0;fort.ticks=0;
        if(placed<0){resetV21Place();return failed();}
        fort.failures=0;return 0;
    }
    if(mTower.left>0){
        tickTower(player);mBlazes.held=0;
        if(mTower.left<=0){std::erase(mScaffold,bunker::rear(fort.plan));if(mTowerFailedAt){mTowerFailedAt.reset();return failed();}}
        return 0;
    }
    const auto feet=feetPosition(player->position());
    const auto step=bunker::next(world,fort.plan,feet.y>cell.y+.9f,front);
    if(step.job!=bunker::Job::Dig)stop();
    if(!fort.ready)back=1.f;
    auto place=sdk::blockCenter(cell);
    place.x-=back*bunker::kSides[fort.plan.window].x;place.z-=back*bunker::kSides[fort.plan.window].z;
    const bool settled=std::hypot(feet.x-place.x,feet.z-place.z)<=(fort.ready?.13f:.15f);
    if(step.job==bunker::Job::None){
        fort.ticks=0;
        if(!settled&&fort.ready)mExecutor.steer(player,place,false);else mExecutor.pause(player);
        return settled?2:1;
    }
    const int tool=step.job==bunker::Job::Dig?v12::choose(mV12Hotbar,{"pickaxe",1}):0;
    if(step.job==bunker::Job::Dig&&tool<1&&fort.tools<3){ // It broke. The next one is in the bag: with a sword stone takes for ever.
        std::string next;int least=99;
        for(const auto& [id,count]:mV13Inventory.stock)if(const int tier=v12::tier(id,"pickaxe");count>0&&tier>0&&tier<least){least=tier;next=id;}
        if(intoFort(next)){++fort.tools;stop();mExecutor.pause(player);log("Hunt: another pickaxe for the shelter");return 0;}
    }
    if(++fort.ticks>(step.job==bunker::Job::Dig&&tool<1?500:160)){stop();return failed();}
    // No block goes where a body is.
    const bool inTheWay=step.job==bunker::Job::Place&&std::abs(feet.x-step.at.x-.5f)<.85f&&std::abs(feet.z-step.at.z-.5f)<.85f&&step.at.y<cell.y+2;
    if(!settled&&(inTheWay||(fort.ready?fort.ticks%40>30:fort.ticks%40<30))){stop();mExecutor.steer(player,place,false);return 0;} // A window is shut from anywhere inside.
    mExecutor.pause(player);
    const auto eye=eyePosition(player->position());
    // What closes window and slot has to go quickly, the others had better not burn.
    const bool window=step.at==bunker::wall(fort.plan,fort.plan.window,0)||step.at==bunker::wall(fort.plan,fort.plan.window,1);
    const auto soft=[](const std::string& id){return id=="netherrack"||id=="dirt";};
    auto block=std::find_if(mV12Hotbar.begin(),mV12Hotbar.end(),[&](const auto& id){return v21::buildingBlock(id)&&!v12::woodPlanks(id)&&soft(id)==window;});
    if(block==mV12Hotbar.end())block=std::find_if(mV12Hotbar.begin(),mV12Hotbar.end(),[](const auto& id){return v21::buildingBlock(id);});
    if(block!=mV12Hotbar.end())fort.refill=false;
    switch(step.job){
    case bunker::Job::Place:
        if(block==mV12Hotbar.end())return moreBlocks()?0:-1;
        if(!beginV21Place(player,{step.at,{step.at.x,step.at.y-1,step.at.z},1},*block,PlaceKind::Blueprint)&&fort.ticks%10==0)return failed();
        return 0;
    case bunker::Job::Climb:
        if(block==mV12Hotbar.end())return moreBlocks()?0:-1;
        if(!holdBlaze(int(block-mV12Hotbar.begin())+1))return 0;
        mTower={};mTower.cell=step.at;mTower.item=*block;mTower.left=1;return 0;
    case bunker::Job::Dig:{
        if(!holdBlaze(tool>0?tool:std::max(1,mBlazes.sword)))return 0;
        faceBlaze(player,sdk::blockCenter(step.at));
        const auto hit=v19Ray(world,eye,player->rotation());
        if(!hit.valid||hit.pos!=step.at)stop();
        else if(!fort.digging)fort.digging=core::attack::press();
        return 0;
    }
    case bunker::Job::Quench:{ // One blow at its foot puts a fire out.
        if(fort.digging){stop();return 0;}
        const sdk::Vec3 foot{step.at.x+.5f,float(step.at.y)+.02f,step.at.z+.5f};
        const auto off=faceBlaze(player,foot);
        if(fort.ticks%8==0&&std::abs(off.x)<3.f&&std::abs(off.y)<3.f)fort.digging=core::attack::press();
        return 0;
    }
    default:return 0;
    }
}
// The next stack for the shelter, from the inventory to the hotbar. False when there is none.
bool Bot::moreBlocks(){
    const auto& bag=mV13Inventory;std::string item;int most=0;
    for(const auto& [id,count]:bag.stock)if(count>most&&v21::buildingBlock(id)&&!v12::woodPlanks(id)){most=count;item=id;}
    return intoFort(item);
}
bool Bot::intoFort(const std::string& item){
    const auto& bag=mV13Inventory;
    if(item.empty()||!mInventoryRequired.empty()||(!v13::hotbarRoom(bag)&&(!v13::inventoryRoom(bag)||v13::mealSpare(bag).empty())))return false;
    mFort->refill=true;mFort->ticks=0;
    mInventoryRequired=item;mEquippingArmor=false;mV37HotbarPhase=0;return true;
}
// Chooses the place for a shelter near the spawner. False when there is none.
static constexpr int kFortSight=24;
bool Bot::planFort(const BlockPos& here,const BlockPos& spawner){
    if(mFort&&distSq(mFort->plan.cell,spawner)>18*18)mFort.reset();
    if(mFort)return true;
    if(mNoFort)return false;
    const auto& world=World::get();
    // A spawner works while a player is within 16 blocks of it. Best is a place
    // on that border, put up in peace from the cell outside; otherwise one closer.
    const auto away=[&](const BlockPos& cell,int side){ // from the eyes of the player, back against the wall
        const float x=cell.x-spawner.x-.19f*bunker::kSides[side].x,z=cell.z-spawner.z-.19f*bunker::kSides[side].z,y=cell.y+1.12f-spawner.y;
        return std::sqrt(x*x+y*y+z*z);
    };
    if(distSq(here,spawner)>18*18&&!mCloserFort)for(const bool yard:{true,false}){ // From outside: any place on that border, the route will show.
        std::optional<bunker::Plan> best;double bestAway=1e9;
        for(int y=-5;y<=5;++y)for(int x=-18;x<=18;++x)for(int z=-18;z<=18;++z){
            const BlockPos cell{spawner.x+x,spawner.y+y,spawner.z+z};
            const int d=x*x+y*y+z*z;if(d<14*14||d>18*18||distSq(cell,here)>=bestAway)continue;
            const int side=bunker::towards(cell,spawner);const bunker::Plan p{bunker::beside(cell,side),side};
            if(away(cell,side)<16.1f||away(p.cell,side)>15.85f||!combat::standable(world,cell)||!bunker::fits(world,p,yard)||
               std::any_of(mBadForts.begin(),mBadForts.end(),[&](const BlockPos& bad){return distSq(bad,p.cell)<=5;}))continue;
            best=p;bestAway=distSq(cell,here);
        }
        if(best){mFort=Fort{};mFort->plan=*best;return true;}
    }
    for(const bool border:{true,false})for(const bool yard:{true,false}){
        if(border&&mCloserFort)continue;
        const auto plan=[&](const BlockPos& cell){const int side=bunker::towards(cell,spawner);return bunker::Plan{bunker::beside(cell,side),side};};
        const auto good=[&](const BlockPos& cell){
            const auto d=distSq(spawner,cell);
            if(d<11*11||d>17*17||std::abs(cell.y-spawner.y)>5||!combat::standable(world,cell))return false;
            const auto p=plan(cell);
            if(std::any_of(mBadForts.begin(),mBadForts.end(),[&](const BlockPos& bad){return distSq(bad,p.cell)<=5;}))return false;
            return (border?away(cell,p.window)>=16.1f&&away(p.cell,p.window)<=15.85f:d<=15*15)&&bunker::fits(world,p,yard);
        };
        if(const auto way=good(here)?std::optional(combat::Way{{},here,0}):combat::nearest(world,here,1500,good)){
            mFort=Fort{};mFort->plan=plan(way->end);return true;
        }
    }
    // From farther off not all of it can be seen: a little closer it is worth another look.
    if(std::abs(here.y-spawner.y)<=5&&distSq(here,spawner)<=kFortSight*kFortSight)mNoFort=distSq(here,spawner)<=20*20?600:100;
    return false;
}
// To that place. False when there is none.
bool Bot::prepareFort(sdk::Player* player,const BlockPos& spawner){
    const auto here=standingBlock(player);
    if(!planFort(here,spawner))return false;
    const auto cell=bunker::rear(mFort->plan);
    if(here==cell)return true; // The fight goes on from there.
    if(++mFort->failures>6){dropFort(player,"no way to the shelter");return false;}
    beginHuntLeg(player,Goal{Goal::Type::Block,cell.x,cell.y,cell.z,0,{}},Hunt::Leg::Search);return true;
}
// Fights from inside. A blaze that sees the player stays away and throws fire,
// one that has lost sight of them comes closer. So the window opens only for a
// moment, with the shield up, to call them; they are struck through the slot at
// the feet. False to let the hunt pick up what fell.
bool Bot::holdFort(sdk::Player* player,std::vector<combat::Threat> seen,const std::optional<sdk::Vec3>& fire,int lost){
    constexpr int kCall=30,kStill=90;           // ticks at the open window, and without a sound before the next call
    constexpr float kStrike=.6f,kAway=.95f;     // how far back the player stands to strike, and to be out of reach
    constexpr std::size_t kCrowd=4;             // more than that at the window: wait
    auto& b=mBlazes;auto& fort=*mFort;fort.away=0;
    constexpr float kAhead=.1f,kRest=1.19f; // how far behind the middle of the first cell the player stands
    const auto insideAt=[&](const sdk::Vec3& at){
        const auto cell=feetBlock({at.x,float(fort.plan.cell.y)+.1f,at.z});
        return (cell==fort.plan.cell||cell==bunker::rear(fort.plan)||cell==bunker::wall(fort.plan,fort.plan.window,0))&&std::abs(at.y-fort.plan.cell.y)<1.5f;
    };
    const auto front=[&](bunker::Front wanted,float back){
        const int state=tickBunker(player,wanted,back);
        b.safe=state>0&&(wanted==bunker::Front::Shut||wanted==bunker::Front::Slot); // Nobody sees the player.
        if(state<0)dropFort(player,"no place for a shelter here");
        return state;
    };
    const auto sill=sdk::blockCenter(bunker::wall(fort.plan,fort.plan.window,0));
    const auto intruder=std::find_if(seen.begin(),seen.end(),[&](const auto& t){
        if(t.range>combat::kReach)return false;
        // It came in, or it stands in the doorway, where no block goes as long as it does.
        return !fort.ready||(t.flat<1.4f&&insideAt(t.at))||
               (fort.ready&&std::abs(t.at.x-sill.x)<.85f&&std::abs(t.at.z-sill.z)<.85f&&t.at.y>fort.plan.cell.y-1.8f&&t.at.y<fort.plan.cell.y+2.f);
    });
    if(intruder!=seen.end()){
        if(mV21Place){resetV21Place();b.held=0;}
        mTower.left=0;
        if(fort.digging){core::attack::release();fort.digging=false;}
        const bool armed=holdBlaze(b.sword);const auto off=faceBlaze(player,intruder->aim);b.safe=false;
        if(armed&&!b.wait&&std::abs(off.x)<8.f&&std::abs(off.y)<8.f&&core::attack::press()){b.pressed=true;b.wait=combat::kSwing;}
        mExecutor.pause(player);return true;
    }
    if(!fort.ready){
        if(front(bunker::Front::Shut,kRest)>0){fort.ready=true;fort.failures=0;log("Hunt: shelter ready near the spawner");}
        return true;
    }
    if(++mHunt.ticks%20==0&&!fort.last){
        std::string error;
        if(refreshV13(player,error)){
            const int owned=v12::quantity(mV13Inventory.stock,mV20Wait->item);
            if(owned>mHunt.owned)log("Hunt: "+std::to_string(owned)+" of "+std::to_string(mV20Expected)+" "+mV20Wait->item);
            mHunt.owned=owned;
            if(owned>=mV20Expected){fort.last=true;fort.empty=0;log("Hunt: enough of them; finishing off those around");}
        }
    }
    const auto around=blazesAround(player);const auto me=feetPosition(player->position());const auto eye=eyePosition(player->position());
    const auto& side=bunker::kSides[fort.plan.window];const auto middle=sdk::blockCenter(fort.plan.cell);
    const auto ahead=[&](float along,float up){return sdk::Vec3{middle.x+along*side.x,fort.plan.cell.y+up,middle.z+along*side.z};};
    const auto drops=dropsInYard(player);
    // Those far below or above never come; on the way out only the others matter.
    const bool alone=std::none_of(around.begin(),around.end(),[&](const auto& p){return std::abs(p.y-me.y)<6.f&&std::hypot(p.x-me.x,p.z-me.z)<(fort.last?13.f:18.f);});
    fort.empty=alone?fort.empty+1:0;
    const BlockPos out{2*bunker::rear(fort.plan).x-fort.plan.cell.x,fort.plan.cell.y,2*bunker::rear(fort.plan).z-fort.plan.cell.z}; // behind the rear wall
    const auto exit=sdk::blockCenter(out);
    const bool clear=std::none_of(around.begin(),around.end(),[&](const auto& p){return std::hypot(p.x-exit.x,p.z-exit.z)<3.f&&std::abs(p.y-fort.plan.cell.y)<4.f;});
    // Healed, and by now they have forgotten the player.
    if(fort.last&&!fort.fetch&&((fort.still>70&&lost<=2&&clear&&(drops.empty()||fort.leaving>400))||++fort.leaving>2400)){
        const int state=insideFort(player)?front(bunker::Front::Back,kRest):1;
        if(state>0||!mFort){
            mFort.reset();b.done=true;log("Hunt: leaving the shelter");
            if(const auto near=nests(player);!near.empty()){mRoutePlanner.clear();mExecutor.reset(player);mFlight=Flight{near.front().at,54};}
            return false;
        }
        return true;
    }
    if(b.resting&&lost>=12){fort.fetch=0;front(bunker::Front::Shut,kRest);return true;}
    // What fell outside is worth a quick trip while nothing is near: they take three seconds to aim.
    if(fort.rest>0)--fort.rest;
    // Among many blazes there is always one beside some of it: then what lies free.
    auto loose=drops;
    std::erase_if(loose,[&](const auto& d){return std::any_of(around.begin(),around.end(),[&](const auto& p){return std::hypot(p.x-d.x,p.y-d.y,p.z-d.z)<3.f;});});
    const int pause=around.size()>=kCrowd?400:100;
    if(fort.fetch>0){
        const auto nearest=std::min_element(loose.begin(),loose.end(),[&](const auto& a,const auto& c){return std::hypot(a.x-me.x,a.z-me.z)<std::hypot(c.x-me.x,c.z-me.z);});
        if(--fort.fetch==0||loose.empty()||lost>10){fort.fetch=0;fort.rest=pause;}
        else if(insideFort(player)&&front(bunker::Front::Open,kAhead)<=0)return true;
        else{ // From cell to cell, around whatever burns out there.
            const auto from=standingBlock(player),goal=feetBlock(*nearest);
            const auto way=combat::nearest(World::get(),from,200,[&](const BlockPos& cell){return cell==goal;});
            core::attack::keyUp();b.safe=false;
            if(from==goal){mExecutor.pause(player);return true;}
            if(way){mExecutor.steer(player,sdk::blockCenter(way->first.cell),way->first.jump,false);return true;}
            fort.fetch=0;fort.rest=pause;
        }
    }else if(!loose.empty()&&!fort.rest&&lost<=(loose.size()<drops.size()?3:6)&&b.guard<=0){fort.fetch=140;return true;}
    if(!insideFort(player))return false;
    if(!fort.last&&fort.vain>1600&&(clear||fort.vain>2400)){ // They sit on the walls, or are stuck somewhere.
        if(const int state=front(bunker::Front::Back,kRest);state>0||!mFort){
            const auto at=mFort?mFort->plan.cell:standingBlock(player);
            dropFort(player,"nobody comes to the window here, trying another place");
            leaveNest(at);return false;
        }
        return true;
    }
    if(!fort.last&&fort.empty>1000){ // Nobody comes.
        if(front(bunker::Front::Open,kAhead)<=0)return true;
        if(!mCloserFort){mCloserFort=true;mFort.reset();log("Hunt: nobody comes here, going closer");}else mHunt.camp=900;
        return false;
    }
    // Whoever is in reach: the nearest visible part of the body.
    std::optional<sdk::Vec3> aim;float best=combat::kReach+.1f;
    const auto offer=[&](const sdk::Vec3& at){
        for(const float up:{.8f,.45f,.3f,.15f,.05f}){
            const auto clamp=[](float v,float c){return std::clamp(v,c-.25f,c+.25f);};
            const sdk::Vec3 point{clamp(eye.x,at.x),at.y+up,clamp(eye.z,at.z)};
            const float range=std::hypot(point.x-eye.x,point.y-eye.y,point.z-eye.z);
            if(range<best&&combat::clearLine(World::get(),eye,point)){best=range;aim=point;return;}
        }
    };
    for(const auto& p:around)offer(p);
    for(const auto& t:seen)if(!t.blaze)offer(t.at);
    const bool near=std::any_of(around.begin(),around.end(),[&](const auto& p){
        const float along=(p.x-middle.x)*side.x+(p.z-middle.z)*side.z,across=std::abs((p.x-middle.x)*side.z)+std::abs((p.z-middle.z)*side.x),up=p.y-fort.plan.cell.y;
        return along>1.2f&&along<3.6f&&across<1.2f&&up>-1.f&&up<2.4f;});
    const bool open=fort.call>0,due=fort.still>kStill&&!alone&&!b.resting&&!fort.last;
    // Far enough back while there are plenty, so that the spawner makes no more.
    const float strike=fort.last?kAway:kStrike;
    const float back=aim||near||open||due?strike:fort.last||around.size()>=kCrowd?kRest:kAhead;
    const int state=front(open?bunker::Front::Window:bunker::Front::Slot,back);
    if(state<=0)return true;
    if(b.safe&&std::none_of(mV12Hotbar.begin(),mV12Hotbar.end(),[](const auto& id){return v21::buildingBlock(id);})&&moreBlocks())return true; // Now rather than with the window open.
    if(fort.call>0)--fort.call;
    fort.vain=alone?0:fort.vain+1;
    if(aim){
        fort.vain=0;
        const bool armed=holdBlaze(b.sword);const auto off=faceBlaze(player,*aim);b.safe=false;fort.still=0;
        if(armed&&!b.wait&&std::abs(off.x)<3.f&&std::abs(off.y)<4.f&&core::attack::press()){b.pressed=true;b.wait=combat::kSwing;}
        return true;
    }
    if(open){
        fort.still=0;
        const auto nearest=std::find_if(seen.begin(),seen.end(),[](const auto& t){return t.blaze;});
        faceBlaze(player,fire?*fire:nearest!=seen.end()?nearest->aim:ahead(4,1.6f));
        if(b.shield){holdBlaze(b.shield);b.shielded=true;++b.crouched;mExecutor.steer(player,me,false,false,true);}
        return true;
    }
    faceBlaze(player,ahead(1.7f,.1f));
    if(near)holdBlaze(b.sword);
    ++fort.still;
    if(due&&state==2)fort.call=kCall; // By now they have forgotten the player, and need three seconds to aim.
    return true;
}
// Well away from there, for a while.
void Bot::leaveNest(const BlockPos& at){mRoutePlanner.clear();mFlight=Flight{at,40};mNoFort=0;}
void Bot::beginFlight(sdk::Player* player,const BlockPos& from,bool hurt){
    if(mV21Combat)resetV21Combat();
    resetV21Place();core::attack::release();core::attack::releaseUse();core::attack::keyUp();mDirectBreakTarget.reset();mV14RouteDig=false;mV14EdgeDest.reset();
    mEatItem.clear();mEatHeld=false;mEatTicks=0;mV12Selected=false;mHuntWeaponReady=false;mRest=0;
    if(mFort&&(mFort->refuge||hurt)){mFort.reset();mTower.left=0;mBlazes.safe=true;} // A place near the spawner is chosen anew later.
    mExecutor.reset(player);mRoutePlanner.clear();mFlight=Flight{from};mFlight->hurt=hurt;
    if(blazesAround(player).size()>2)mFlight->radius=48; // They follow.
}
// The Nether leaves nobody in peace for long: walls to recover behind. True while
// it is at it.
bool Bot::tickRefuge(sdk::Player* player){
    auto& world=World::get();auto& b=mBlazes;auto* dimension=player->dimension();
    const bool active=mFort&&mFort->refuge;
    const auto leave=[&](const char* why){
        core::attack::release();core::attack::keyUp();resetV21Place();mTower.left=0;mFort.reset();mRest=0;
        b.held=0;b.safe=true;b.pressed=false;mV12Selected=false;mHuntWeaponReady=false;mV12ToolDelay=0;mV7Aim.resetTarget();
        mExecutor.reset(player);log(why);return false;
    };
    if(active&&(mFort->ready||mFort->refill)&&!mInventoryRequired.empty()&&insideFort(player))return false; // The food is on its way to the hotbar.
    if(!core::attack::gameplay()||!dimension||!world.refresh(dimension->blockSource()))return active;
    const int lost=healthLost(player);const auto here=standingBlock(player);
    if(!active){
        if(mRest<=0||mFort||mNoFort||lost<8||dimension->id()==2||!mV13Live||mV21Combat||mV21Place||mDirectBreakTarget||
           !Settings::get().getBool("allowPlace",true)||beset(player,6.f))return false;
        if(const auto seen=threats(player);std::any_of(seen.begin(),seen.end(),[](const auto& t){return (t.blaze||t.shoots)&&t.range<20.f;})){mNoFort=40;return false;} // Not under fire: it takes ten seconds.
        std::string error;if(!refreshV13(player,error))return false;
        int blocks=0;for(const auto& id:mV12Hotbar)if(v21::buildingBlock(id)&&!v12::woodPlanks(id))blocks=std::max(blocks,v12::quantity(mV13Inventory.stock,id));
        bunker::Plan plan;
        const auto good=[&](const BlockPos& cell){
            if(!combat::standable(world,cell))return false;
            for(int side=0;side<4;++side){
                const bunker::Plan p{bunker::beside(cell,side),side};
                if(bunker::fits(world,p,false)&&std::none_of(mBadForts.begin(),mBadForts.end(),[&](const BlockPos& bad){return distSq(bad,p.cell)<=2;})){plan=p;return true;}
            }
            return false;
        };
        if(blocks<16||!(good(here)||combat::nearest(world,here,250,good))){mNoFort=400;return false;}
        mFort=Fort{};mFort->plan=plan;mFort->refuge=true;b.held=0;b.pressed=false;
        core::attack::release();core::attack::keyUp();mExecutor.reset(player);log("Walling in to recover");
    }
    auto& fort=*mFort;b.safe=fort.ready;
    if(fort.ready&&lost>2)mHealTicks=std::max(mHealTicks,200);
    if(b.pressed){core::attack::release();b.pressed=false;}
    if(!fort.ready&&(mV21Combat||beset(player,3.5f))){ // Not with somebody in the doorway.
        if(mV21Place){resetV21Place();b.held=0;}
        mTower.left=0;
        if(tickV21Combat(player))return true;
        if(!mFort)return false;
    }
    if(++fort.leaving>6000)return leave("Recovered as far as possible; going on");
    if(fort.ready&&lost>2&&fort.leaving%20==0){ // Too hungry to heal and nothing to eat: waiting would not help.
        const auto food=core::hunger(player);
        if(!food||*food>=18||!v12::chooseMeal(mV13Inventory.stock,mV12Hotbar,*food,true,healing(player),lost>=8).item.empty())fort.starved=0;
        else if(++fort.starved>=10){
            const bool hunting=mV20Wait&&mV20Wait->action=="hunt"&&!mSupplySession.goal.empty();
            leave("Nothing left to eat; going on without healing");
            if(hunting){const int steps=mV19SupplyBatches;stop();mSupplySession.progress(steps);}
            return hunting;
        }
    }
    if(!insideFort(player)){
        const auto way=combat::nearest(world,here,250,[&](const BlockPos& cell){return cell==bunker::rear(fort.plan);});
        if(!way||++fort.away>200){dropFort(player,"no way into the refuge");return leave("Going on without a rest");}
        mExecutor.steer(player,sdk::blockCenter(way->first.cell),way->first.jump);return true;
    }
    if(lost<=2)fort.healed=true;
    const int state=tickBunker(player,fort.healed&&fort.ready?bunker::Front::Back:bunker::Front::Shut,1.f);
    if(state<0){dropFort(player,"no place for a refuge here");return leave("Going on without a rest");}
    if(state>0&&!fort.ready){fort.ready=true;fort.failures=0;mHealTicks=std::max(mHealTicks,1200);}
    else if(state>0&&fort.healed)return leave("Recovered; going on");
    return true;
}
// Gravel or sand came down on the player's head, where no route begins: out of it
// first. From inside a block the crosshair is on that block, wherever it points.
bool Bot::tickBuried(sdk::Player* player){
    auto* dimension=player->dimension();auto& world=World::get();
    const auto over=[&]{
        if(mBuried){core::attack::release();mBuried=0;mV12Selected=false;mV12ToolDelay=0;mV7Aim.resetTarget();mHuntWeaponReady=false;mFight.held=0;mBlazes.held=0;}
        return false;
    };
    if((mMode==Mode::Idle&&!mV20Wait&&mSupplySession.goal.empty())||!mV13Live||!core::attack::gameplay()||!dimension||!world.refresh(dimension->blockSource()))return over();
    const auto head=feetBlock(eyePosition(player->position()));
    if(!terrain14::falling(terrain14::name(world,head)))return over();
    if(!mBuried){
        std::string error;if(!refreshV13(player,error))return false;
        if(mV21Combat)resetV21Combat();
        resetV21Place();core::attack::release();core::attack::releaseUse();core::attack::keyUp();
        mDirectBreakTarget.reset();mV14RouteDig=false;mV14EdgeDest.reset();mExecutor.reset(player);mRoutePlanner.clear();
        log("Buried; digging the head free");
    }
    mExecutor.pause(player);
    if(++mBuried>400)return over(); // Not to be had: whatever else there is to do.
    const int shovel=v12::choose(mV12Hotbar,{"shovel",1});
    if(mBuried==1){core::attack::selectSlot(std::max(shovel,1));return true;}
    if(mBuried>4&&mBuried%40==5){core::attack::release();return true;} // Anew now and then, in case the press was not seen.
    if(mBuried>4&&mBuried%40==7)core::attack::press();
    return true;
}
int Bot::healing(sdk::Player* player)const{
    const int lost=healthLost(player);const auto* dimension=player->dimension();
    return lost>=(dimension&&dimension->id()==0?8:5)?v12::Badly:lost>=3?v12::Hurt:v12::Unhurt;
}
bool Bot::canHeal(sdk::Player* player){
    const auto hunger=core::hunger(player);
    if(!hunger)return false;
    if(*hunger>=18)return true;
    std::string error;
    return refreshV13(player,error)&&!v12::chooseMeal(mV13Inventory.stock,mV12Hotbar,*hunger,true,healing(player),starving(player)).item.empty(); // As tickEating chooses.
}
// Where nobody is around: until the health has come back.
bool Bot::tickRest(sdk::Player* player){
    if(mRestPause>0)--mRestPause;
    if(mRest<=0)mNook.reset();
    if(mRest<=0){ // At half its health any monster may be the last: out in the Overworld a rest costs little.
        if(mTicks%20||mRestPause>0||mStruck>0||healthLost(player)<10||mV21Combat||mDirectBreakTarget||mV21Place||mFort||mFlight||!mV13Live||!mInventoryRequired.empty()||
           (mMode==Mode::Idle&&!mV20Wait&&mSupplySession.goal.empty())||!core::attack::gameplay()||!player->dimension()||player->dimension()->id()!=0||
           inDeepWater(player)||!threats(player).empty()||!canHeal(player))return false;
        mRest=800;log(core::health(player)?"Badly hurt, "+std::to_string(20-healthLost(player))+" of 20 left; resting first":"Seems badly hurt by estimate, as the health cannot be read; resting first");
    }
    if(mStruck>50){mRest=0;mRestPause=200;}
    else if(--mRest%10==0&&(healthLost(player)<=4||!threats(player).empty()))mRest=mRestMore=0;
    else if(!mRest){
        if(healthLost(player)>=8&&++mRestMore<=4&&canHeal(player))mRest=400;
        else {mRestMore=0;mRestPause=2400;}
    }
    if(!mRest||inDeepWater(player)||mV21Combat||mDirectBreakTarget||mV21Place||mFort||!core::attack::gameplay())return false;
    mHealTicks=std::max(mHealTicks,20);
    // No hole and no walls to be had: then at least not in the open, but where the fewest sides are.
    if(const auto here=standingBlock(player);mNookAge<=0||!mNook){
        mNook=here;mNookAge=400;int best=combat::walls(World::get(),here);
        for(const int wanted:{3,2})if(best<wanted)if(const auto way=combat::nearest(World::get(),here,250,[&](const BlockPos& cell){return combat::walls(World::get(),cell)>=wanted&&!combat::ledge(World::get(),cell);})){
            mNook=way->end;best=wanted;break;
        }
    }else{
        --mNookAge;
        if(here!=*mNook&&mEatItem.empty()){
            if(const auto way=combat::nearest(World::get(),here,300,[&](const BlockPos& cell){return cell==*mNook;})){
                mExecutor.steer(player,sdk::blockCenter(way->first.cell),way->first.jump);return true;
            }
            mNook=here;
        }
    }
    mExecutor.pause(player);return true;
}
// Raw meat is no loss any more.
bool Bot::starving(sdk::Player* player){
    const auto* dimension=player->dimension();
    return healthLost(player)>=(dimension&&dimension->id()==0&&!mSupplySession.goal.empty()?13:8);
}
bool Bot::armored(sdk::Player*)const{
    const auto plate=[](const auto& piece){return piece.second>0&&piece.first.ends_with("_chestplate");};
    return std::any_of(mVerifiedArmor.begin(),mVerifiedArmor.end(),plate)||std::any_of(mV13Inventory.stock.begin(),mV13Inventory.stock.end(),plate);
}
void Bot::watchSky(sdk::Player* player){
    auto* dimension=player->dimension();
    if(mTicks%20||!dimension||dimension->id()!=0||!core::attack::gameplay())return;
    bool outside=false;const auto isPlayer=sdk::actorIsPlayer();
    if(!mNight.read()&&isPlayer&&sdk::nearbyAvailable()&&World::get().refresh(dimension->blockSource())){
        const sdk::NearbyActors actors(player,{40.f,20.f,40.f},combat::kUndead);const auto& world=World::get();
        if(actors.begin&&actors.end>=actors.begin&&actors.end-actors.begin<=128)for(auto it=actors.begin;it!=actors.end&&!outside;++it){
            if(!it->mActor||it->mActor==player||isPlayer(it->mActor))continue;
            const auto at=feetBlock(static_cast<sdk::Actor*>(it->mActor)->position());const BlockPos below{at.x,at.y-1,at.z};
            // Neither those of the desert nor those in the water burn by day.
            outside=world.canWalkOn(below)&&world.classify(at)==World::Class::Air&&openToSky(world,at)&&!terrain14::name(world,below).ends_with("sand");
        }
    }
    if(mNight.look(core::sky::darken(dimension->afterId()),outside,mTicks))
        log(std::string(mNight.dark()?"Night has fallen":"It is day")+(mNight.read()?", as the game says":", going by the monsters outside"));
}
bool Bot::sheltered(sdk::Player* player)const{return insideFort(player)||(mBurrow&&mBurrow->stage==Burrow::Stage::Rest);}
static bool burrowFits(const World& world,const BlockPos& feet,const v12::Hotbar& hotbar){
    if(!combat::standable(world,feet))return false;
    for(int d=1;d<=4;++d){
        const BlockPos p{feet.x,feet.y-d,feet.z};
        if(!world.canWalkOn(p)||terrain14::hazard(world,p))return false;
        if(d==4)break;
        if(!terrain14::diggable(world,p))return false;
        const auto need=v12::requirement(std::string(terrain14::name(world,p)));
        if(need.minimum>0&&v12::choose(hotbar,need)<1)return false; // By hand that takes too long.
        for(const auto& side:bunker::kSides)if(!world.canWalkOn({p.x+side.x,p.y,p.z+side.z}))return false;
    }
    return true;
}
// To recover in the open takes half a minute without a monster. Three blocks
// down with a lid on top nobody comes along, and it costs a few seconds.
bool Bot::tickBurrow(sdk::Player* player){
    using Stage=Burrow::Stage;
    if(mNoBurrow>0)--mNoBurrow;
    if(!mBurrow&&((mRest<=0&&mHide==Until::No)||mNoBurrow))return false;
    auto* dimension=player->dimension();auto& world=World::get();
    const int lost=healthLost(player);const auto here=standingBlock(player);
    if(!mBurrow){
        if(mFort||(lost<4&&mHide==Until::No)||!dimension||dimension->id()!=0||!mV13Live||mV21Combat||mV21Place||mDirectBreakTarget||mTower.left>0||mLiquidTicks||inDeepWater(player)||
           !core::attack::gameplay()||!mInventoryRequired.empty()||!Settings::get().getBool("allowBreak",true)||!Settings::get().getBool("allowPlace",true)||
           beset(player,5.f)||!world.refresh(dimension->blockSource())||(mHide==Until::No&&!canHeal(player)))return false;
        if(const auto seen=threats(player);mStruck>40&&std::any_of(seen.begin(),seen.end(),[](const auto& t){return t.shoots;}))return false; // Not under fire: it takes some seconds.
        const auto good=[&](const BlockPos& cell){return burrowFits(world,cell,mV12Hotbar);};
        std::optional<BlockPos> at;
        if(good(here))at=here;else if(const auto way=combat::nearest(world,here,250,good))at=way->end;
        if(!at){mNoBurrow=200;return false;}
        mBurrow=Burrow{};mBurrow->top=*at;mBlazes.held=0;
        core::attack::release();core::attack::keyUp();mExecutor.reset(player);log(mHide==Until::Day?"Digging in until it is day":mHide==Until::Night?"Digging in until it is night":"Digging in to recover");
    }
    auto& b=*mBurrow;
    const auto idleHands=[&]{if(b.digging){core::attack::release();b.digging=false;}};
    const auto leave=[&](const char* why,int pause){
        idleHands();if(mV21Place)resetV21Place();
        for(int d=0;d<=3;++d)std::erase(mScaffold,BlockPos{b.top.x,b.top.y-d,b.top.z});
        mBurrow.reset();mHide=Until::No;mNoBurrow=pause;mRest=mRestMore=0;mRestPause=200;mTower.left=0;mBlazes.held=0;
        mV12Selected=false;mHuntWeaponReady=false;mV12ToolDelay=0;mV7Aim.resetTarget();mRoutePlanner.clear();mExecutor.reset(player);
        if(why)log(why);return false;
    };
    if(!dimension||!world.refresh(dimension->blockSource()))return leave(nullptr,200);
    if(!core::attack::gameplay()){idleHands();return !mInventoryRequired.empty()?false:true;}
    const auto feet=feetPosition(player->position());const auto rotation=player->rotation();const auto middle=sdk::blockCenter(b.top);
    const BlockPos lid{b.top.x,b.top.y-1,b.top.z};
    const auto enter=[&](Stage next){b.stage=next;b.ticks=0;};
    const auto block=std::find_if(mV12Hotbar.begin(),mV12Hotbar.end(),[](const auto& id){return v21::buildingBlock(id)&&!v12::woodPlanks(id);});
    // Straight up or down, with what is best for it.
    const auto dig=[&](const BlockPos& at,float pitch){
        const int tool=v12::choose(mV12Hotbar,v12::requirement(std::string(terrain14::name(world,at))));
        const int slot=tool>0?tool:block!=mV12Hotbar.end()?int(block-mV12Hotbar.begin())+1:1;
        if(mBlazes.held!=slot)idleHands();
        if(!holdBlaze(slot))return;
        faceAngles(player,{pitch,rotation.y});
        const auto hit=v19Ray(world,eyePosition(player->position()),player->rotation());
        if(!hit.valid||hit.pos!=at)idleHands();else if(!b.digging)b.digging=core::attack::press();
    };
    if(b.stage!=Stage::Rest&&++b.ticks>(b.stage==Stage::Open?500:b.stage==Stage::Close?320:240))return leave("No shelter here; going on",1200);
    if((b.stage==Stage::Dig||b.stage==Stage::Close)&&(here.x!=b.top.x||here.z!=b.top.z)){ // Slipped off, or pushed.
        idleHands();if(mV21Place)resetV21Place();
        if(++b.slips>3)return leave(nullptr,200);
        enter(Stage::Go);return true;
    }
    if((b.stage==Stage::Go||b.stage==Stage::Dig)&&feet.y>b.top.y-1.5f&&(beset(player,3.f)||mStruck>50))return leave(nullptr,60); // Not with somebody at its heels.
    if((b.stage==Stage::Rest||b.stage==Stage::Open)&&(std::hypot(feet.x-middle.x,feet.z-middle.z)>1.5f||feet.y>b.top.y+2||feet.y<b.top.y-6))return leave(nullptr,200); // No longer there.
    if(b.stage==Stage::Rest&&b.rested>20&&mStruck>0){ // The lid once more, if it is only that.
        if(world.canWalkOn(lid)||block==mV12Hotbar.end()||++b.again>2)return leave("No peace in this hole; going on",400);
        b.failures=0;b.rested=0;enter(Stage::Close);
    }
    switch(b.stage){
    case Stage::Go:{
        if(here.x!=b.top.x||here.z!=b.top.z){
            const auto way=combat::nearest(world,here,300,[&](const BlockPos& cell){return cell==b.top;});
            if(!way)return leave(nullptr,200);
            mExecutor.steer(player,sdk::blockCenter(way->first.cell),way->first.jump);return true;
        }
        if(std::hypot(feet.x-middle.x,feet.z-middle.z)>.15f)mExecutor.steer(player,middle,false);else enter(Stage::Dig);
        return true;
    }
    case Stage::Dig:{
        std::optional<BlockPos> next;
        for(int d=1;d<=3&&!next;++d)if(const BlockPos p{b.top.x,b.top.y-d,b.top.z};world.canWalkOn(p))next=p;
        mExecutor.pause(player);
        if(next){dig(*next,89.f);return true;}
        idleHands();if(feet.y<b.top.y-2.8f)enter(Stage::Close);
        return true;
    }
    case Stage::Close:{
        mExecutor.pause(player);
        if(mV21Place){
            const int placed=tickV21Place(player);if(!placed)return true;
            mBlazes.held=0;resetV21Place();if(placed<0)++b.failures;
            return true;
        }
        const bool closed=world.canWalkOn(lid);
        if(!closed&&block==mV12Hotbar.end()&&b.ticks<60){ // What was dug out is still on its way into the bag.
            if(b.ticks%10==0){std::string error;(void)refreshV13(player,error);}
            return true;
        }
        if(closed||block==mV12Hotbar.end()||b.failures>3||b.ticks>300){
            log(mHide==Until::Day?"Sheltered until it is day":mHide==Until::Night?"Sheltered until it is night":closed?"Sheltered; recovering":"No lid for the shelter; recovering in the hole");enter(Stage::Rest);return true;
        }
        if(!beginV21Place(player,{lid,{lid.x,lid.y-1,lid.z},1},*block,PlaceKind::Blueprint)&&b.ticks%10==0)++b.failures;
        return true;
    }
    case Stage::Rest:{
        mExecutor.pause(player);mHealTicks=std::max(mHealTicks,200);++b.rested;
        if(b.rested%20==0){ // Too hungry to heal and nothing to eat: waiting would not help.
            const auto food=core::hunger(player);
            if(!food||canHeal(player))b.starved=0;else ++b.starved;
        }
        if(mHide!=Until::No){
            const bool day=mHide==Until::Day,over=day?!mNight.dark():!mNight.day(mTicks);
            if(!over&&b.rested<=(day?11000:16000)){if(b.rested%2400==0)log(day?"Still night; waiting in the shelter":"Still day; waiting in the shelter");return true;}
            if(!over)mNight.doubt(); // Neither lasts that long.
            if(day&&beset(player,6.f)&&++b.starved<1200)return true; // Somebody waits up there; the sun sees to most of them.
            log(day?"It is day; going on":"It is night; going on");enter(Stage::Open);return true;
        }
        if(lost<=1||b.rested>4800||b.starved>=10){log(lost<=1?"Recovered; going on":"Recovered as far as possible; going on");enter(Stage::Open);}
        return true;
    }
    case Stage::Open:{ // The lid away, and back up on what was dug out.
        if(mTower.left>0){tickTower(player);mBlazes.held=0;return true;}
        mExecutor.pause(player);
        if(feet.y>b.top.y-.5f)return leave(nullptr,600); // What was the lid is the ground now.
        if(world.canWalkOn(lid)){dig(lid,-89.f);return true;}
        idleHands();
        if(block==mV12Hotbar.end()||mTowerFailedAt){mTowerFailedAt.reset();return leave(nullptr,600);} // The route planner digs its way out.
        if(!holdBlaze(int(block-mV12Hotbar.begin())+1))return true;
        mTower={};mTower.cell=here;mTower.item=*block;mTower.left=b.top.y-here.y;return true;
    }
    }
    return true;
}

// The closest thing to eat that only has to be broken, of all that was seen on the way.
std::optional<BlockPos> Bot::knownFood(sdk::Player* player,double within,const char* what)const{
    if(!player||!Settings::get().getBool("allowBreak",true))return {};
    return mOres.recall(World::get(),standingBlock(player),what,within,[&](const BlockPos& p){return blacklisted(p);});
}
int Bot::mealsToCarry(const std::string& goal)const{
    if(!Settings::get().getBool("saveFood",true)||goal=="food")return 0; // That one counts for itself.
    return mBeat||goal.ends_with("_prep")?16:6;
}
bool Bot::onOwnWay()const{
    return mMode==Mode::Goto&&mGoal&&mOwnWay&&mSupplySession.goal.empty()&&!mBackToWork&&!mBeat&&mGoal->type==mOwnWay->type&&mGoal->x==mOwnWay->x&&mGoal->y==mOwnWay->y&&mGoal->z==mOwnWay->z;
}
// Running takes a point of hunger every forty blocks, walking next to nothing. Whoever
// runs without provisions eats up every animal it finds and never has any to spare.
void Bot::watchLarder(sdk::Player* player){
    if(mTicks%20||!mV13Live)return;
    if(mTicks%200==0&&core::attack::gameplay()&&mInventoryRequired.empty()&&!mV20Wait){std::string error;(void)refreshV13(player,error);}
    const auto* dimension=player->dimension();const auto hunger=core::hunger(player);
    const bool busy=mMode!=Mode::Idle||mV20Wait||!mSupplySession.goal.empty();
    // On a full stomach wounds heal and running costs nothing yet: below nine legs it does.
    const bool low=hunger&&*hunger<(mWalking?20:18)&&v12::quantity(mV13Inventory.stock,"cooked_food")<(mWalking?4:3);
    const bool walk=low&&busy&&dimension&&dimension->id()==0&&Settings::get().getBool("saveFood",true)&&threats(player).empty();
    if(walk&&!mWalking&&mTicks-mWalkSaid>6000){mWalkSaid=mTicks;log("Hardly any food left; walking instead of running to save it");}
    mWalking=walk;mExecutor.walk(walk);
}
bool Bot::betterMeal(sdk::Player* player){
    if(!mV20Wait||mV20Wait->action!="hunt"||mV20Wait->item!="raw_food"||mSupplySession.goal.empty()||mHunt.hits>0||!player->dimension()||player->dimension()->id()!=0)return false;
    const auto& stock=mV13Inventory.stock;const auto hunger=core::hunger(player);const auto me=feetPosition(player->position());
    std::string why;
    if(const int raw=v12::quantity(stock,"raw_food");hunger&&!v12::quantity(stock,"cooked_food")&&raw>0&&!huntDrop(player)&&
       (*hunger<=6||(raw>1&&(*hunger<=10||healthLost(player)>=6))))why="Hungry; cooking what there is before hunting on";
    else if(!mFoodPause)if(const auto at=knownFood(player,48.)){
        const auto prey=findPrey(player,huntProfile(player));
        if(!prey||prey->flat>std::hypot(at->x+.5f-me.x,at->z+.5f-me.z))why="Something to eat grows here: "+std::string(terrain14::name(World::get(),*at));
    }
    if(why.empty())return false;
    const int steps=mV19SupplyBatches;stop();mSupplySession.progress(steps);log(why);return true;
}
// The way back to it can be long: animals are where they are.
std::vector<std::string> Bot::backToWork(sdk::Player* player){
    if(player&&mWorkedAt&&distSq(*mWorkedAt,standingBlock(player))>24*24){
        const auto place=*mWorkedAt;const auto task=mAfterFood;
        mV13CommandPlayer=player;auto said=executeCommand("goto "+std::to_string(place.x)+" "+std::to_string(place.y)+" "+std::to_string(place.z));
        mAfterFood=task;mBackToWork=mMode==Mode::Goto;
        if(mBackToWork){said.insert(said.begin(),"Back to where the work is, then on with "+task);return said;}
    }
    const auto task=std::exchange(mAfterFood,{});mWorkedAt.reset();mBackToWork=false;
    queueCommand(task);return {"Got it; on with "+task};
}
std::string Bot::currentTask()const{
    if(mMode==Mode::Mine)return "mine "+mMineTarget+(mMineRemaining>0?" "+std::to_string(mMineRemaining):std::string{});
    if(onOwnWay())return "goto "+std::to_string(mGoal->x)+(mGoal->type==Goal::Type::XZ?std::string{}:" "+std::to_string(mGoal->y))+" "+std::to_string(mGoal->z);
    return mMode==Mode::Farm?"farm":mMode==Mode::Explore?"explore":std::string{};
}
// The pickaxe wore out in the middle of a plain task: another one, then on with it.
bool Bot::fetchTool(sdk::Player* player,int tier){
    const auto task=std::exchange(mErrandTask,{});
    if(task.empty()||tier<1||tier>3||!mAfterFood.empty()||!player->dimension()||player->dimension()->id()!=0||!Settings::get().getBool("carryOn",true))return false;
    const char* tool=tier==1?"wooden_pickaxe":tier==2?"stone_pickaxe":"iron_pickaxe";const auto place=standingBlock(player);
    log("The tool is worn out; making a "+std::string(tool)+", then on with "+task);
    mV13CommandPlayer=player;for(auto& message:executeCommand("supply "+std::string(tool)+" 1"))log(message);mV13CommandPlayer=nullptr;
    if(mSupplySession.goal.empty())return false;
    mAfterFood=task;mWorkedAt=place;return true;
}
bool Bot::tickLarder(sdk::Player* player){
    if(mBackToWork&&mMode==Mode::Idle&&core::attack::gameplay()){if(!mMelons)mWorkedAt.reset();mMelons=false;for(const auto& message:backToWork(player))log(message);return true;}
    const bool session=!mSupplySession.goal.empty(),passing=onOwnWay();
    if(mTicks%40||!mV13Live||mV20Wait||(session?mSupplySession.paused||mMode!=Mode::Mine:mBeat||!mAfterFood.empty()||(mMode!=Mode::Mine&&mMode!=Mode::Farm&&mMode!=Mode::Explore&&!passing))||
       mPickup||mDirectBreakTarget||mV21Combat||mV21Place||mV12Slot||!mInventoryRequired.empty()||mFort||mBurrow||mFlight||inDeepWater(player)||!core::attack::gameplay()||
       !player->dimension()||player->dimension()->id()!=0||!Settings::get().getBool("saveFood",true))return false;
    const auto hunger=core::hunger(player);if(!hunger)return false;
    const auto& stock=mV13Inventory.stock;std::string error;
    const auto task=currentTask();const auto place=standingBlock(player);
    // Melons on the way: a few of them are as good as a hunt and cost no more than the steps there.
    const int enough=session?mealsToCarry(mSupplySession.goal):6;
    const auto few=[&]{return (v12::quantity(stock,"cooked_food")+(session?v12::quantity(stock,"hay_block")*3:0))*2<enough;};
    const bool starving=!session&&*hunger<=8&&!mLarderPause;
    if(!mFoodPause&&!starving&&few()&&!v12::foodBlock(mMineTarget)&&mMineTarget!="food_block"&&(!passing||*hunger<=17))
        if(knownFood(player,passing?14.:24.,enough>6?"food_block":"melon_block")&&refreshV13(player,error)&&few()){
            if(session){const int steps=mV19SupplyBatches;stop();mSupplySession.progress(steps);log("Something to eat grows here");return true;}
            if(task.empty())return false;
            const int slices=std::max(3,(enough-v12::quantity(stock,"cooked_food"))*3);
            stop();mFoodPause=1200;log("Melons grow here; taking some along, then on with "+task);
            mV13CommandPlayer=player;for(auto& message:executeCommand("mine melon_block "+std::to_string(slices)))log(message);mV13CommandPlayer=nullptr;
            if(mMode!=Mode::Mine){queueCommand(task);return true;}
            mAfterFood=task;mBackToWork=mMelons=true;mWorkedAt.reset();if(!passing)mWorkedAt=place;return true;
        }
    if(!starving||!refreshV13(player,error)||v12::quantity(stock,"cooked_food")>0||!v12::chooseMeal(stock,mV12Hotbar,*hunger,true,v12::Badly).item.empty()||task.empty())return false;
    stop();log("Hungry and nothing left to eat; food first, then on with "+task);
    mV13CommandPlayer=player;for(auto& message:executeCommand("supply food 6"))log(message);mV13CommandPlayer=nullptr;
    if(mSupplySession.goal.empty()){mLarderPause=12000;queueCommand(task);}else{mAfterFood=task;mWorkedAt=place;}
    return true;
}
// They take three seconds to aim: out of their range before that, stopping for nothing.
// Crouched behind the shield, turned towards the nearest of those that shoot.
// False without a shield, or when none of them can see the player.
bool Bot::holdOut(sdk::Player* player){
    const auto shield=std::find(mV12Hotbar.begin(),mV12Hotbar.end(),"shield");
    if(shield==mV12Hotbar.end())return false;
    const auto eye=eyePosition(player->position());
    std::optional<sdk::Vec3> nearest;float range=24.f;
    const auto offer=[&](const sdk::Vec3& aim){
        const float r=std::hypot(aim.x-eye.x,aim.y-eye.y,aim.z-eye.z);
        if(r<range&&combat::clearLine(World::get(),eye,aim)){range=r;nearest=aim;}
    };
    for(const auto& p:blazesAround(player))offer({p.x,p.y+1.2f,p.z});
    for(const auto& t:threats(player))if(t.shoots)offer(t.aim);
    if(!nearest)return false;
    faceBlaze(player,*nearest);holdBlaze(int(shield-mV12Hotbar.begin())+1);
    mExecutor.steer(player,feetPosition(player->position()),false,false,true);return true;
}
bool Bot::tickFlight(sdk::Player* player){
    auto& world=World::get();auto* dimension=player->dimension();
    // First of all, in every dimension: it once stood still above ground, and the bot with it.
    if(mFlightPoll>0)--mFlightPoll;
    if(mFlightPause>0)--mFlightPause;
    if(!dimension||(dimension->id()!=1&&!(mFlight&&mFlight->hurt))){mFlight.reset();return false;}
    if(!core::attack::gameplay())return false;
    const auto me=feetPosition(player->position());
    const auto note=[&](const BlockPos& at){ // Not back there for a while.
        const auto old=std::find_if(mNests.begin(),mNests.end(),[&](const Danger& d){return distSq(d.at,at)<=100;});
        if(old!=mNests.end()){old->ticks=std::max(old->ticks,1800);return;}
        if(mNests.size()>=12)mNests.erase(std::min_element(mNests.begin(),mNests.end(),[](const Danger& x,const Danger& y){return x.ticks<y.ticks;}));
        mNests.push_back({at,1800});
    };
    if(!mFlight){
        const bool wanted=mV20Wait&&mV20Wait->action=="hunt"&&mV20Wait->item=="blaze_rod"&&!mBlazes.done;
        const bool travelling=mPortalReturning||(mV20Wait&&mV20Wait->action=="hunt");
        if(wanted||!travelling||mFlightPoll>0||mFlightPause>0||(mFort&&mFort->ready&&insideFort(player))||!mV13Live||mTower.left||!sdk::nearbyAvailable()||!sdk::actorIsPlayer()||!world.refresh(dimension->blockSource()))return false;
        mFlightPoll=4;
        const auto eye=eyePosition(player->position());
        auto seen=blazesAround(player);const auto range=[&](const sdk::Vec3& p){return std::hypot(p.x-eye.x,p.y+.8f-eye.y,p.z-eye.z);};
        std::erase_if(seen,[&](const auto& p){return range(p)>17.5f||!combat::clearLine(world,eye,{p.x,p.y+1.4f,p.z});});
        std::sort(seen.begin(),seen.end(),[&](const auto& p,const auto& q){return range(p)<range(q);});
        if(seen.empty()||(seen.size()==1&&range(seen.front())<=combat::kReach+.2f))return false; // One at arm's length is soon dead.
        for(const auto& p:seen)note(feetBlock(p));
        beginFlight(player,feetBlock(seen.front()),false);log("Running from blazes");
    }
    auto& run=*mFlight;
    const auto finish=[&](const char* why,int pause=0){
        if(mBlazes.pressed){core::attack::release();mBlazes.pressed=false;}
        mFlight.reset();mFlightPause=pause;mRoutePlanner.clear();mExecutor.reset(player);mV12Selected=false;mHuntWeaponReady=false;log(why);
        if(healthLost(player)>=6)mRest=800;
        return false;
    };
    if(++run.ticks>800||!world.refresh(dimension->blockSource()))return finish("Running no further",200);
    const auto here=standingBlock(player);
    const double away=std::hypot(here.x-run.from.x,here.z-run.from.z);
    if(run.ticks%10==0){
        const auto seen=threats(player);
        for(const auto& t:seen)if(t.blaze)note(feetBlock(t.at));
        const auto all=blazesAround(player);
        const auto blaze=std::find_if(all.begin(),all.end(),[&](const auto& p){return std::hypot(p.x-me.x,p.y-me.y,p.z-me.z)<40.f&&combat::clearLine(world,eyePosition(player->position()),{p.x,p.y+1.f,p.z});}); // As long as they see the player, they come.
        const bool followed=blaze!=all.end()||!seen.empty();
        if(!followed&&(away>=run.radius||run.ticks>200))return finish(run.hurt?"Away from the fight":"Away from the blazes");
        if(followed&&away>=run.radius-2){ // They came along.
            run.from=feetBlock(blaze!=all.end()?*blaze:seen.front().at);run.radius=32;mExecutor.reset(player);mRoutePlanner.clear();
        }
    }
    auto& b=mBlazes;
    if(b.pressed){core::attack::release();b.pressed=false;}
    if(b.wait>0)--b.wait;
    if(run.blows<60){ // One right in the way.
        const auto eye=eyePosition(player->position());
        auto bodies=blazesAround(player);
        if(run.ticks%2==0||mStruck)for(const auto& t:threats(player))if(!t.blaze&&!t.creeper&&t.range<=combat::kReach)bodies.push_back(t.at);
        for(const auto& p:bodies){
            const sdk::Vec3 aim{std::clamp(eye.x,p.x-.25f,p.x+.25f),std::clamp(eye.y,p.y+.2f,p.y+1.6f),std::clamp(eye.z,p.z-.25f,p.z+.25f)};
            if(std::hypot(aim.x-eye.x,aim.y-eye.y,aim.z-eye.z)>combat::kReach||!combat::clearLine(world,eye,aim))continue;
            const int sword=v12::choose(mV12Hotbar,{"sword",1});if(sword<1)break;
            ++run.blows;
            const bool armed=holdBlaze(sword);const auto off=faceBlaze(player,aim);
            if(armed&&!b.wait&&std::abs(off.x)<8.f&&std::abs(off.y)<8.f&&core::attack::press()){b.pressed=true;b.wait=combat::kSwing;}
            if(const auto on=mExecutor.heading())mExecutor.steer(player,*on,false,false);else mExecutor.pause(player);
            return true;
        }
    }
    if(run.cornered>0){
        --run.cornered;
        if(holdOut(player))return true;
        run.cornered=0;
    }
    if(!mExecutor.hasPath()){
        Pathfinder::Budget budget;budget.maxNodes=6000;budget.ledges=kLedge;budget.shun=nests(player);budget.shun.push_back({run.from,64});
        const auto route=mRoutePlanner.next(here,Goal{Goal::Type::Away,run.from.x,run.from.y,run.from.z,run.radius,{}},budget,12);
        if(route.status==RoutePlanner::Status::Searching)return true;
        if(route.status!=RoutePlanner::Status::Ready){
            if(++run.failures<=4)return true;
            if(run.stands>=6||!holdOut(player))return finish("No way to run from here",200);
            run.failures=0;run.cornered=160;if(!run.stands++)log("No way to run from here; behind the shield");
            return true;
        }
        mExecutor.setPath(route.path);
    }
    if(mExecutor.tick(player)){
        mExecutor.reset(player);mRoutePlanner.clear();
        if(++run.failures>8)return finish("No way to run from here",200);
    }
    return true;
}
// Keeps track of what has hit the player. Where the health cannot be read, it is
// estimated from that: a blow throws them up without a jump.
void Bot::trackWounds(sdk::Player* player){
    if(mStruck>0)--mStruck;
    const bool jumped=mExecutor.takeJump(),walked=mExecutor.takeWalk();
    if(!player)return;
    if(const auto health=core::health(player)){
        if(*health<=mHealthSeen-.75f)mStruck=60; // Through armor an arrow takes little more than one.
        if(mHealthTold!=1){mHealthTold=1;log("Health is read from the game: "+std::to_string(int(std::ceil(*health)))+" of 20");}
        mHealthSeen=*health;mHurt=std::clamp(int(std::ceil(20.f-*health)),0,20);return; // To go on from, should the reading fail for once.
    }
    if(!mHealthTold&&++mHealthWait>1200){mHealthTold=-1;log("Health cannot be read here ("+core::healthSource()+"); going by an estimate");}
    const auto at=player->position();
    if(!usablePlayerPosition(at)||!player->dimension()||!World::get().refresh(player->dimension()->blockSource()))return;
    mSinceJump=jumped?0:mSinceJump+1;mSinceWalk=walked?0:mSinceWalk+1;++mSinceWound;
    const float rise=at.y-mWoundAt.y,dx=at.x-mWoundAt.x,dz=at.z-mWoundAt.z;
    const auto wound=[&](int points){mHurt=std::min(20,mHurt+points);mSinceWound=0;mStruck=60;};
    const bool protectedWell=std::any_of(mVerifiedArmor.begin(),mVerifiedArmor.end(),[](const auto& a){return a.second>0&&a.first.ends_with("_chestplate");});
    // The phone's own auto-jump lifts a body as well, but only one that walks up to a step.
    const auto autoJump=[&]{
        if(mSinceWalk>3)return false;
        const auto feet=feetBlock({at.x,mWoundAt.y,at.z});
        for(int x=-1;x<=1;++x)for(int z=-1;z<=1;++z)if((x||z)&&combat::standable(World::get(),{feet.x+x,feet.y+1,feet.z+z}))return true;
        return false;
    };
    // The player jumps by hand, too, and there is snow to step on: a lift is a blow only with somebody there to deal it.
    const auto culprit=[&]{
        const auto isPlayer=sdk::actorIsPlayer();if(!isPlayer||!sdk::nearbyAvailable())return false;
        const auto near=[&](int type,float reach){
            const sdk::NearbyActors actors(player,{reach,reach,reach},type);
            if(!actors.begin||actors.end<actors.begin||actors.end-actors.begin>128)return false;
            for(auto it=actors.begin;it!=actors.end;++it)if(it->mActor&&it->mActor!=player&&!isPlayer(it->mActor))return true;
            return false;
        };
        return near(combat::kMonsters,5.f)||near(combat::kSkeletons,20.f)||near(combat::kBlaze,22.f)||near(dragon::kDragon,20.f)||
            std::any_of(combat::kPeaceful.begin(),combat::kPeaceful.end(),[&](int type){return near(type,4.f);});
    };
    if(std::abs(rise)<4.f){
        // A blow lifts the body, jump or no jump, and throws it aside faster than any step of its own changes.
        // Against a wall it only lifts it: then it counts where nothing else could have.
        const bool thrown=std::hypot(dx,dz)>.2f&&std::hypot(dx-mWoundStepX,dz-mWoundStepZ)>.26f&&rise-mWoundRise>.2f;
        const bool struck=rise>.15f&&rise<.47f&&mSinceWound>9&&!inDeepWater(player)&&(thrown||(mWoundRise<.02f&&mSinceJump>4&&std::abs(rise-.42f)>.004f&&!autoJump()))&&culprit();
        if(struck)wound(protectedWell?3:5);
        if(rise>=0.f){ // Landed, if it was falling.
            if(const float fell=mWoundPeak-mWoundAt.y;!struck&&mWoundRise<-.3f&&fell>3.6f&&!inDeepWater(player))wound(int(fell-3.f));
            mWoundPeak=at.y;
        }
    }else mWoundPeak=at.y; // Moved by the game.
    mWoundRise=rise;mWoundStepX=dx;mWoundStepZ=dz;mWoundAt=at;
    if(terrain14::burning(World::get(),standingBlock(player))&&mSinceWound>9)wound(1);
    if(mHurt>0&&++mHurtTicks>=80){ // It heals by one every four seconds, unless too hungry.
        const auto food=core::hunger(player);
        if(!food||*food>=18||mHurtTicks>=400){mHurtTicks=0;--mHurt;} // An estimate does not stand for ever.
    }
}
int Bot::healthLost(sdk::Player* player)const{
    if(const auto health=core::health(player))return std::clamp(int(std::ceil(20.f-*health)),0,20);
    return mHurt;
}
// Blazes are hunted, not only fought off. Between their volleys one at a time is
// run down with the sword, the shield goes up against those, and after a hit
// the player heals where they cannot see it.
bool Bot::tickBlazes(sdk::Player* player){
    auto& b=mBlazes;auto& world=World::get();
    const auto leave=[&]{
        b.safe=true;if(mFort)mFort->digging=false;
        if(b.active){core::attack::release();core::attack::keyUp();b.active=false;b.crouched=0;b.held=0;mV12Selected=false;mV12ToolDelay=0;mV7Aim.resetTarget();mHuntWeaponReady=false;mExecutor.reset(player);}
        return false;
    };
    if(!mV20Wait||mV20Wait->item!="blaze_rod"||!core::attack::gameplay()||!mV13Live||mDirectBreakTarget||(mV21Place&&!b.resting&&!mFort)||!sdk::nearbyAvailable()||!sdk::actorIsPlayer()||
       !player->dimension()||player->dimension()->id()!=1||b.done)return leave();
    if(!std::exchange(b.shielded,false))b.crouched=0; // The shield is no longer up.
    const auto fire=incomingFire(player);
    if(fire)b.guard=12;else if(b.guard>0)--b.guard;
    if(!mInventoryRequired.empty()&&((b.safe&&(b.resting||insideFort(player)))||(mFort&&mFort->refill&&insideFort(player))))return leave(); // Out of their sight there is time to get the food out.
    const bool inside=insideFort(player);
    if(!inside&&!b.active&&!b.guard&&++b.poll%4)return false;
    auto seen=threats(player);
    // What is right beside the player comes first, and so do creatures with a bow.
    if(!inside&&std::any_of(seen.begin(),seen.end(),[](const auto& t){return !t.blaze&&t.flat<(t.shoots?14.f:4.f);})&&!b.guard)return leave();
    std::erase_if(b.shunned,[](auto& old){return --old.second<=0;});
    if(!inside)std::erase_if(seen,[&](const auto& t){return !t.blaze||(t.range>6.f&&std::any_of(b.shunned.begin(),b.shunned.end(),[&](const auto& old){return old.first==t.actor;}));});
    const int lost=healthLost(player);const bool known=core::health(player).has_value();
    if(lost)mHealTicks=std::max(mHealTicks,200);
    b.safe=!b.guard&&std::none_of(seen.begin(),seen.end(),[](const auto& t){return t.range<18.f;});
    if(lost>=(known?8:6)&&!b.resting){b.resting=true;b.hide.reset();b.hideTicks=0;log("Hunt: falling back to heal");}
    if(b.cover>0)--b.cover;
    if(b.resting&&lost<=(known?2:1)&&!b.cover&&(seen.size()<3||inside)){b.resting=false;b.hide.reset();log("Hunt: healed, going on");}
    if(!b.resting)b.hungry=0;
    else if(++b.hungry%20==0){ // Too hungry to heal and nothing to eat: waiting would not help.
        const auto food=core::hunger(player);
        if(!food||*food>=18||!v12::chooseMeal(mV13Inventory.stock,mV12Hotbar,*food,true,healing(player),lost>=8).item.empty())b.hungry=0;
        else if(b.hungry>=600){
            if(mSupplySession.goal.empty())return pauseHunt(player,"hurt, hungry and nothing left to eat; add cooked food and use resume");
            const int steps=mV19SupplyBatches;
            stop();mSupplySession.progress(steps);log("Hunt: hurt, hungry and nothing left to eat; food first");return true;
        }
    }
    if(seen.empty()&&!b.guard&&!b.resting&&!inside){if(!b.active||++b.quiet>30)return leave();}
    else b.quiet=0;
    if(!b.active){
        std::string error;if(!refreshV13(player,error))return false;
        b.sword=v12::choose(mV12Hotbar,{"sword",1});b.shield=0;
        for(int i=0;i<9;++i)if(mV12Hotbar[i]=="shield")b.shield=i+1;
        if(b.sword<1)return false;
        if(mHuntTravelling)endHuntLeg(player);
        if(mV21Combat)resetV21Combat();
        core::attack::release();mExecutor.reset(player);b.active=true;b.held=b.swap=b.wait=0;b.pressed=false;mV21CombatAim.resetTarget();
    }
    if(b.pressed){core::attack::release();b.pressed=false;}
    if(b.wait>0)--b.wait;
    const auto me=feetPosition(player->position());const auto here=standingBlock(player);
    if(inside||(mFort&&mFort->fetch>0))if(holdFort(player,std::move(seen),fire,lost))return true;
    if(inside)return leave();
    if(mV21Place){resetV21Place();b.held=0;} // Left over from the shelter: it would keep the player from eating.
    if(!mFort&&!mNoFort&&++b.plan%20==0)for(const auto& spot:mHunt.fortress)
        if(spot.spawner&&distSq(*spot.spawner,here)<=26*26&&std::abs(spot.spawner->y-here.y)<=6&&planFort(here,*spot.spawner))break;
    const bool home=mFort&&mFort->ready&&distSq(mFort->plan.cell,here)<=8*8;
    if(mFort&&distSq(mFort->plan.cell,here)<30*30&&(home||!(std::any_of(seen.begin(),seen.end(),[](const auto& t){return t.range<=combat::kReach;})))&&++mFort->away<400) // Back behind the walls, whatever flies about.
        if(const auto way=combat::nearest(world,here,1500,[&](const BlockPos& cell){return cell==(mFort->ready?mFort->plan.cell:bunker::rear(mFort->plan));})){
            mExecutor.steer(player,sdk::blockCenter(way->first.cell),way->first.jump,!way->first.jump);return true;
        }
    if(lost>=10&&!seen.empty()&&mFlightPause<=0){ // Not again from behind a corner: well away, and behind walls there.
        const auto from=feetBlock(seen.front().at);
        leave();if(mFort&&!mFort->ready)mFort.reset();
        beginFlight(player,from,true);log("Too hurt to fight; running");return true;
    }
    // The one to go for: near, and not hovering out of reach.
    const combat::Threat* quarry=nullptr;float best=1e9f;
    for(const auto& t:seen){
        const float up=std::abs(t.at.y-me.y),score=t.flat+(up>2.5f?12+2*up:up)-(t.actor==b.quarry?5.f:0.f);
        if(score<best){best=score;quarry=&t;}
    }
    b.quarry=quarry?quarry->actor:nullptr;
    const bool reach=quarry&&quarry->range<=combat::kReach+.2f;
    // Too many at once: from behind a corner they come one by one.
    const bool many=std::count_if(seen.begin(),seen.end(),[](const auto& t){return t.range<18.f;})>=3;
    if(many&&!b.resting&&!reach){b.resting=true;b.cover=100;b.hide.reset();b.hideTicks=0;mHurt=std::max(mHurt,2);log("Hunt: too many blazes in the open, taking cover");}
    if(b.dash>0)--b.dash;
    if(b.guard<=0||reach)b.stood=std::max(0,b.stood-1);
    else if(++b.stood>400&&!b.resting){ // Shot at from afar for ever: they are not coming any closer here.
        b.stood=0;b.dash=b.cover=100;b.resting=true;b.hide.reset();b.hideTicks=0;mHurt=std::max(mHurt,2);mHunt.camp+=300;
        log("Hunt: they keep their distance here, taking cover");
    }
    if(b.guard>0&&b.shield&&!b.dash&&!(quarry&&quarry->range<4.f)){ // A volley.
        if(fire)b.from=*fire;
        else if(quarry)b.from=quarry->aim;
        if(b.from)faceBlaze(player,*b.from);
        holdBlaze(b.shield);b.shielded=true;++b.crouched;
        mExecutor.steer(player,me,false,false,true);return true;
    }
    b.crouched=0;
    b.exposed=b.resting&&!seen.empty()?b.exposed+1:std::max(0,b.exposed-1);
    if(b.resting&&!reach){
        if(!seen.empty()&&(!b.hide||here==*b.hide||++b.hideTicks>60)){
            const auto way=combat::shelter(world,here,seen,900);
            b.hide=way?std::optional(way->end):std::nullopt;b.hideTicks=0;
        }
        if(b.hide&&here!=*b.hide)if(const auto way=combat::nearest(world,here,900,[&](const BlockPos& cell){return cell==*b.hide;})){
            mExecutor.steer(player,sdk::blockCenter(way->first.cell),way->first.jump,!way->first.jump);return true;
        }
        if(!seen.empty()&&(!b.hide||b.exposed>200)&&mFlightPause<=0){ // Nowhere to hide: they win any longer fight in the open.
            const auto from=feetBlock(quarry?quarry->at:seen.front().at);
            leave();b.exposed=0;beginFlight(player,from,false);log("Running from blazes");return true;
        }
        if(quarry&&b.shield){faceBlaze(player,quarry->aim);holdBlaze(b.shield);b.shielded=true;++b.crouched;mExecutor.steer(player,me,false,false,true);return true;}
        mExecutor.pause(player);return true;
    }
    if(!quarry){mExecutor.pause(player);return true;}
    const bool armed=holdBlaze(b.sword);
    const auto off=faceBlaze(player,quarry->aim);
    const float width=std::max(5.f,16.f/std::max(quarry->range,.5f)); // half a body, in degrees
    if(armed&&reach&&!b.wait&&std::abs(off.x)<width&&std::abs(off.y)<width&&core::attack::press()){b.pressed=true;b.wait=combat::kSwing;b.stuck=0;}
    std::optional<combat::Step> step;
    if(quarry->flat<2.1f)step=combat::step(world,here,quarry->aim,true,true); // Out of its reach, not of the sword's.
    else if(!reach){
        if(++b.wayAge>8||here!=b.wayFrom){b.way=combat::approach(world,here,quarry->aim,true);b.wayFrom=here;b.wayAge=0;}
        if(b.way)step=b.way->first;
        else if(++b.stuck>60){b.stuck=0;b.shunned.push_back({quarry->actor,600});b.quarry=nullptr;}
    }
    if(step)mExecutor.steer(player,sdk::blockCenter(step->cell),step->jump,!step->jump&&quarry->range>3.5f);
    else mExecutor.pause(player);
    return true;
}
// Out of a fire before anything else.
bool Bot::tickFire(sdk::Player* player){
    if((mMode==Mode::Idle&&!mV20Wait&&mSupplySession.goal.empty())||!core::attack::gameplay()||insideFort(player))return false;
    const auto step=combat::leaveFire(World::get(),feetPosition(player->position()));
    if(!step){
        if(mBurning){mBurning=false;mExecutor.reset(player);}
        return false;
    }
    if(!mBurning){mBurning=true;core::attack::release();core::attack::keyUp();mV11Primed=false;log("Stepping out of a fire");}
    mExecutor.steer(player,sdk::blockCenter(step->cell),step->jump,!step->jump);return true;
}
int Bot::weaponSlot()const{
    int slot=-1;for(const char* kind:{"sword","axe","pickaxe"})if(slot<1)slot=v12::choose(mV12Hotbar,{kind,1});
    return slot;
}
// Whatever the bot is at: whoever stands still and is hit three times without hitting back has to get away.
bool Bot::leavesFire(sdk::Player* player){
    if(mPinnedAge>0&&--mPinnedAge==0)mPinned=0;
    if(mStruck!=60)return false; // Set the moment a blow lands.
    const auto me=feetPosition(player->position());
    if(!mPinned||std::hypot(me.x-mPinnedAt.x,me.y-mPinnedAt.y,me.z-mPinnedAt.z)>2.5f){mPinned=0;mPinnedAt=me;}
    ++mPinned;mPinnedAge=160;
    if(mPinned<3||healthLost(player)<6||mFlight||mBlazes.active||mFort||mBurrow||mLiquidTicks||!core::attack::gameplay()||!mV13Live||
       !player->dimension()||player->dimension()->id()==2||!sdk::nearbyAvailable()||!sdk::actorIsPlayer()||!World::get().refresh(player->dimension()->blockSource()))return false;
    const auto seen=threats(player);
    if(seen.empty())return false; // Fire, or a fall: running does not help.
    const auto from=std::find_if(seen.begin(),seen.end(),[](const auto& t){return t.shoots;});
    mPinned=0;mFlightPause=0;beginFlight(player,feetBlock((from==seen.end()?seen.front():*from).at),true);
    log("Hit again and again on one spot; leaving");return true;
}
bool Bot::underAttack(sdk::Player* player){
    if(!player||!core::attack::gameplay()||!mV13Live||!player->dimension()||player->dimension()->id()==2||mBlazes.active||(!mV21Combat&&mStruck<=0)||
       !sdk::nearbyAvailable()||!sdk::actorIsPlayer()||!World::get().refresh(player->dimension()->blockSource()))return false;
    return mV21Combat||!threats(player).empty();
}
bool Bot::tickV21Combat(sdk::Player* player){
    // Each fight in a row that leads nowhere leaves more time for the task.
    const auto end=[&](const char* why,bool failed=false){
        int pause=0;
        if(failed||(mV21Combat&&!mFight.swings))pause=std::min(200,20<<std::min(mFightTrouble++,4));
        else if(mV21Combat)mFightTrouble=0;
        if(mV21Combat)mHealTicks=1200;
        if(mV21Combat&&healthLost(player)>=8)mRest=800;
        if(mV21Combat&&mFight.danger&&sdk::nearbyAvailable()){ // Dead, so its place is safe again.
            const sdk::NearbyActors actors(player,{40.f,24.f,40.f},combat::kSkeletons);
            if(std::none_of(actors.begin,actors.end,[&](const auto& a){return a.mActor==mFight.archer;}))
                std::erase_if(mDangers,[&](const Danger& d){return d.at==*mFight.danger;});
        }
        if(mV21Combat){
            const bool covered=mFight.covered;
            resetV21Combat();mV12Selected=false;mV12ToolDelay=0;mV11Primed=false;mV11HeldTicks=0;mV7Aim.resetTarget();
            // The fight may have moved the player: walk back before digging on.
            if(!mRecoveringPortableStation){mDirectBreakTarget.reset();mV14RouteDig=false;mV14EdgeDest.reset();}
            mExecutor.reset(player);log(why);
            if(covered&&mPickup)loseDrop(player,"an archer covers it");
        }
        mV21CombatPoll=-pause;return false;
    };
    if(!Settings::get().getBool("v21Combat",true)||(mMode==Mode::Idle&&!mV20Wait&&mSupplySession.goal.empty())||!core::attack::gameplay()||!mV13Live||mV18TorchPos||
       !sdk::nearbyAvailable()||!sdk::actorIsPlayer())return end("V21 defense ended; resuming task");
    // Even while monsters are being ignored, not one that strikes or a creeper about to blow up.
    const bool ignoring=!mV21Combat&&++mV21CombatPoll<4&&mStruck<56;
    if(ignoring&&(mV21CombatPoll%4||!creeperBeside(player)))return false;
    if(!ignoring)mV21CombatPoll=0;
    auto seen=threats(player);
    std::erase_if(seen,[](const auto& t){return t.blaze&&t.range>combat::kReach+.2f;}); // Hovering out of reach they only win: better to run.
    const auto me=feetPosition(player->position());
    // Afloat, only what gets within reach is worth a blow; from anything else the player swims away.
    const bool afloat=inDeepWater(player);
    if(afloat&&std::none_of(seen.begin(),seen.end(),[](const auto& t){return t.range<=combat::kReach+.2f&&!t.creeper;}))
        return end("Swimming away; resuming task");
    if(!mV21Combat){
        const bool travelling=!mDirectBreakTarget&&!mBlazes.resting&&(mExecutor.hasPath()||mMode==Mode::Goto||mMode==Mode::Explore||mMode==Mode::Follow||mMode==Mode::GotoBlock);
        const auto ahead=mExecutor.heading();
        if(std::none_of(seen.begin(),seen.end(),[&](const auto& t){
            if(ignoring)return t.creeper&&std::hypot(t.at.x-me.x,t.at.y-me.y,t.at.z-me.z)<combat::kLit;
            return combat::worthStopping(t,me,travelling,ahead);
        }))return false;
        std::string error;if(!refreshV13(player,error))return false;
        const int slot=weaponSlot();
        // Archers keep their distance: with bare hands one alone can still be cornered, more only cost health.
        if(const auto archer=std::find_if(seen.begin(),seen.end(),[](const auto& t){return t.shoots;});slot<1&&(seen.size()>1||healthLost(player)>=8)&&archer!=seen.end()&&archer->range>combat::kReach&&mFlightPause<=0){
            beginFlight(player,feetBlock(archer->at),true);if(mDangers.size()<8)mDangers.push_back({standingBlock(player),1200});
            log("Nothing to fight an archer with; running");return true;
        }
        mExecutor.reset(player);core::attack::release();mV11Primed=false;mV11HeldTicks=0;
        if(!core::attack::selectSlot(std::max(slot,1)))return false; // Bare hands are better than ignoring it.
        mFight={};mFight.sword=mFight.held=std::max(slot,1);
        mFight.passing=travelling&&!(mStruck>0&&healthLost(player)>=6); // One that is at its heels strikes again and again.
        if(mSpearVain<4&&Settings::get().getBool("useSpear",true))for(int i=0;i<9;++i)if(combat::isSpear(mV12Hotbar[i])&&(!mFight.spear||mV12Hotbar[i]!="wooden_spear"))mFight.spear=i+1;
        for(int i=0;i<9;++i)if(mV12Hotbar[i]=="shield")mFight.shield=i+1;
        mV21Combat=true;mV21CombatAim.resetTarget();mV21CombatPoll=0;mFurnaceLeft=false;mFalseAlarms=0;
        log("V21 nearby monster; defending");return true;
    }
    if(mFight.covering){
        const bool cornered=std::any_of(seen.begin(),seen.end(),[](const auto& t){return !t.shoots&&t.flat<combat::kPersonal;});
        const bool late=++mFight.cover>30; // Standing there in plain sight for longer costs more than it saves.
        const int placed=cornered||late?-1:tickV21Place(player);
        if(!placed)return true;
        if(cornered||late)resetV21Place();
        mFight.covering=false;mFight.swings=1; // The next fight may start soon.
        return end(placed>0?"Behind cover; resuming task":"No cover here; moving on with the task");
    }
    // As long as blows land it goes on, however many come one after the other.
    if(++mFight.ticks>1600||++mFight.barren>300)return end("V21 combat timeout; moving on with the task",true);
    // Losing: away, as long as there is a way.
    // Swords wear out, often right now.
    if(std::string error;mFight.ticks%30==0&&refreshV13(player,error)){
        if(mFight.spear&&!combat::isSpear(mV12Hotbar[std::size_t(mFight.spear-1)]))mFight.spear=0;
        if(const int slot=weaponSlot();slot>0&&slot!=mFight.sword&&v12::tier(mV12Hotbar[std::size_t(mFight.sword-1)],"sword")<1)mFight.sword=slot;
    }
    // Several of them at once win sooner.
    const auto close=std::count_if(seen.begin(),seen.end(),[](const auto& t){return !t.shoots&&!t.tiny&&t.flat<5.f;});
    // With bare hands: not against several with an archer among them, nor for long after one that steps back.
    const bool bare=mFight.sword==1&&weaponSlot()<1&&(seen.size()>1||mFight.apart>40)&&std::any_of(seen.begin(),seen.end(),[](const auto& t){return t.shoots;});
    if(healthLost(player)>=(bare?6:close>=3?9:close==2?11:13)&&!seen.empty()&&!seen.front().creeper&&mFlightPause<=0){
        beginFlight(player,feetBlock(seen.front().at),true);log("Too hurt to fight; running");return true;
    }
    if(mFight.pressed&&--mFight.hold<=0){core::attack::release();mFight.pressed=false;}
    if(mFight.wait>0)--mFight.wait;
    if(mFight.thrust>0)--mFight.thrust;
    if(mFight.jabTicks>0){ // Whatever a blow hits is thrown back and up.
        const auto it=std::find_if(seen.begin(),seen.end(),[&](const auto& t){return t.actor==mFight.jabbed;});
        if(it==seen.end()||it->flat>mFight.jabbedFlat+.35f||it->at.y>mFight.jabbedAt.y+.2f){
            mFight.jabTicks=mFight.vain=mPinned=0;if(mFight.thrusted)mSpearVain=0;
        }else if(--mFight.jabTicks==0){
            ++mFight.vain;
            if(mFight.thrusted&&++mSpearVain>=4){mFight.spear=0;log("The spear hits nothing here; back to the sword");}
        }
    }
    // Something is in between that cannot be seen from here: no use standing there.
    if(mFight.vain>=7){
        const auto from=std::find_if(seen.begin(),seen.end(),[&](const auto& t){return t.actor==mFight.jabbed;});
        if(from!=seen.end()&&from->shoots&&mFlightPause<=0){beginFlight(player,feetBlock(from->at),true);log("No blow gets through to this archer; leaving");return true;}
        return end("No blow gets through; moving on with the task",true);
    }
    if(tickCreeper(player,seen))return true;
    // On the way somewhere, whatever falls behind or only shoots from afar stays there: they are slower.
    // Not so a creeper that hisses already: it goes on as soon as the player comes back.
    if(mFight.passing&&mFight.ticks>10&&std::none_of(seen.begin(),seen.end(),[](const auto& t){return t.flat<=(t.creeper?9.f:t.shoots?5.f:3.5f);}))
        return end("Monster left behind; moving on with the task");
    // The portal room: nothing is worth going near its lava for.
    const bool room=mV20Wait&&mV20Wait->item=="end_portal"&&!mRoomDangers.empty();
    const auto target=std::find_if(seen.begin(),seen.end(),[](const auto& t){return t.flat<=7.f||t.shoots;});
    if(mFight.shelter&&(target==seen.end()||(target->shoots&&target->range>combat::kReach+.2f))){
        // Archers come after the player. The rest of the time goes to healing.
        core::attack::keyUp();
        if(standingBlock(player)==*mFight.shelter){
            mExecutor.pause(player);
            return ++mFight.quiet<60?true:end("V21 defense ended; resuming task");
        }
        if(const auto way=combat::nearest(World::get(),standingBlock(player),100,[&](const BlockPos& cell){return cell==*mFight.shelter;})){
            mExecutor.steer(player,sdk::blockCenter(way->first.cell),way->first.jump,!way->first.jump);return true;
        }
        mFight.shelter.reset();
    }
    if(target==seen.end()){ // Around the corner, or knocked back and about to return.
        core::attack::keyUp();
        if(mFight.last&&!room&&++mFight.chase<100)if(const auto way=fightWay(player,*mFight.last)){
            mExecutor.steer(player,sdk::blockCenter(way->first.cell),way->first.jump,!way->first.jump);return true;
        }
        mFight.last.reset();mExecutor.pause(player);
        return ++mFight.quiet<20?true:end("V21 defense ended; resuming task");
    }
    mFight.quiet=mFight.chase=0;mFight.last=target->aim;
    const auto eye=eyePosition(player->position());
    const bool guard=mFight.shield&&target->shoots&&target->range>combat::kReach+.2f;
    const bool creep=guard&&mFight.apart<=30; // Archers step back faster than anybody crouches along: then at a run.
    const auto rotation=player->rotation(),desired=AimController::angles(eye,target->aim);
    const auto aim=mV21CombatAim.tick(rotation,desired);
    if(aim.state==AimController::State::Failed){
        if(++mFight.lost>3)return end("V21 combat aim failed; moving on with the task",true);
        mV21CombatAim=AimController{}; // Knocked about: learn the controls anew.
    }else if(aim.state==AimController::State::Aligned)mV21CombatAim.resetTarget(); // It moves on, and so does the time limit.
    if((aim.delta.x||aim.delta.y)&&core::actions.applyTurnDelta)core::actions.applyTurnDelta(player,aim.delta);
    const auto off=AimController::error(desired,rotation);
    const float width=std::max(5.f,16.f/std::max(target->range,.5f)); // half a body, in degrees
    const bool spearing=mFight.spear&&!creep&&!mFight.thrust&&target->range>combat::kSpearNear+(mFight.held==mFight.spear?0.f:.4f)&&target->range<combat::kSpearFar+2.f;
    if(spearing){
        if(holdInFight(mFight.spear)&&!mFight.wait&&mFight.ticks>4&&target->range<=combat::kSpearFar&&std::abs(off.x)<width*.7f&&std::abs(off.y)<width*.7f){
            core::attack::keyUp();
            if(core::attack::press()){
                mFight.pressed=true;mFight.hold=1;mFight.wait=5;mFight.thrust=combat::kThrust;++mFight.swings;mFight.apart=mFight.barren=0;
                mFight.jabbed=target->actor;mFight.jabbedAt=target->at;mFight.jabbedFlat=target->flat;mFight.jabTicks=12;mFight.thrusted=true;
            }
        }
    }else if(!guard&&!mFight.wait&&mFight.ticks>4&&target->range<=combat::kReach+.2f&&std::abs(off.x)<width&&std::abs(off.y)<width){
        core::attack::keyUp(); // lowers the shield
        if(holdInFight(mFight.sword)&&core::attack::press()){
            // After two in vain the button stays down for a moment: that clears vines and the like.
            mFight.pressed=true;mFight.hold=mFight.vain>=2?14:1;mFight.wait=combat::kSwing+(mFight.vain>=2?8:0);++mFight.swings;mFight.apart=mFight.barren=0;
            if(mFight.jabTicks<=0){mFight.jabbed=target->actor;mFight.jabbedAt=target->at;mFight.jabbedFlat=target->flat;mFight.jabTicks=9;mFight.thrusted=false;}
        }
    }
    // Stay just out of its reach, and go after what keeps its distance.
    const auto here=standingBlock(player);
    if(afloat){core::attack::keyUp();mExecutor.steer(player,me,true);return true;}
    std::optional<combat::Step> step;
    const bool far=target->range>combat::kReach+.2f; // or in a hole, however near it looks from above
    const bool careful=(player->dimension()&&player->dimension()->id()!=0)||(mV20Wait&&(mV20Wait->action=="cast"||mV20Wait->item=="end_portal")); // Lava and long drops all over.
    // The portal room has open lava, and silverfish push: back to where no blow ends in it, and let them come.
    if(room&&!target->shoots&&combat::exposed(World::get(),here)){
        if(const auto way=combat::nearest(World::get(),here,400,[&](const BlockPos& cell){return !combat::exposed(World::get(),cell);}))step=way->first;
    }
    if(!step&&(!room||target->shoots)&&careful&&!target->shoots&&target->flat<6.f&&combat::thrownDown(World::get(),here,target->at)){
        if(const auto way=combat::firmGround(World::get(),here,target->at);way&&way->steps<=6)step=way->first;
    }
    if(step){}
    else if(!far&&target->flat<(mFight.spear&&mFight.wait>0?3.1f:combat::kPersonal)&&!target->shoots&&!target->tiny)step=combat::step(World::get(),here,target->aim,true,careful);
    else if(far&&++mFight.apart>(target->shoots?0:30)){
        const auto way=fightWay(player,target->aim);
        if(target->shoots&&mFight.apart%20==1){
            const auto archers=std::count_if(seen.begin(),seen.end(),[](const auto& t){return t.shoots;});
            const bool armoured=std::any_of(mVerifiedArmor.begin(),mVerifiedArmor.end(),[](const auto& a){return a.second>0&&a.first.ends_with("_chestplate");});
            if(!way||(!armoured&&(archers>1||way->steps>8||(mFight.apart>80&&healthLost(player)>=6)))){ // It keeps its distance and wins that way.
                const bool again=std::any_of(mDangers.begin(),mDangers.end(),[&](const Danger& d){return distSq(d.at,here)<=16;});
                if(again)mFight.covered=true;
                else if(mDangers.size()<8)mDangers.push_back({here,3600}),mFight.danger=here,mFight.archer=target->actor;
                if(mMode==Mode::Mine&&!mRecoveringPortableStation&&!mPickup){mGoal.reset();mScanState.reset();mPendingScan.reset();}
                // It hid from this one a moment ago, came out and was shot at again: well away from here.
                if(mHidAt&&mTicks-mHidAt<900&&healthLost(player)>=5&&mFlightPause<=0){
                    mHidAt=0;beginFlight(player,feetBlock(target->at),true);log("No use hiding from this archer; leaving");return true;
                }
                const bool rush=mFight.passing&&healthLost(player)<10; // Quicker past it than behind a wall, while that is not too risky.
                if(!rush&&takeCover(player,*target))return true;
                if(!rush&&mCoverTicks<=1600)if(const auto hide=combat::shelter(World::get(),here,seen);hide&&hide->steps<=6){
                    mCoverTicks+=400;mFight.shelter=hide->end;mFight.quiet=0;mHidAt=mTicks;log("Hiding from an archer");return true;
                }
            }
        }
        if(way)step=way->first;
        else step=combat::step(World::get(),here,target->aim,false);
        if(room&&step&&combat::exposed(World::get(),step->cell))step.reset();
        if(!step&&mFight.apart>(target->shoots?10:60))return end("V21 monster out of reach; moving on with the task",true);
    }
    // A shield in the hand stops what comes from the front while the player crouches.
    if(guard&&(creep||!step))holdInFight(mFight.shield);else if(!spearing&&mFight.held!=mFight.sword)holdInFight(mFight.sword);
    if(step){ // Crouching keeps the player from stepping off a ledge.
        core::attack::keyUp();
        mExecutor.steer(player,sdk::blockCenter(step->cell),step->jump,!step->jump&&target->range>(guard?2.5f:4.f),creep&&step->cell.y>me.y-.5f);return true;
    }
    if(guard){mExecutor.steer(player,feetPosition(player->position()),false,false,true);return true;}
    mExecutor.pause(player);
    if(!mFight.pressed&&target->flat<combat::kPersonal){ // Cornered: a shield in the other hand helps.
        if(Settings::get().getBool("v21ShieldUse",false))core::attack::pressUse();else core::attack::keyDown(16);
    }
    return true;
}
void Bot::resetV22Smelt(){
    mFurnaceContextRetries=0;mBatchCut=false;
    mV36DrainTicks=0;
    if(mV22Phase>0)core::attack::release();
    mV22Phase=mV22Ticks=mV22WaitTicks=0;
    mV22Input=mV22Fuel=mV22Wanted=mV22Baseline=0;mV22FurnacePlaced=false;
    mV22Raw.clear();mV22Transfer.clear();mV22Source={};mV22Furnace.reset();mV22Aim.resetTarget();
}
int Bot::freeFurnaces(sdk::Player* player){
    int free=v12::quantity(mV13Inventory.stock,"furnace");const auto feet=standingBlock(player);
    for(int dx=-3;dx<=3;++dx)for(int dz=-3;dz<=3;++dz)for(int dy=-1;dy<=2;++dy){
        const BlockPos p{feet.x+dx,feet.y+dy,feet.z+dz};
        if(terrain14::name(World::get(),p)=="furnace"&&directBreakInReach(player,p)&&std::find(mUselessStations.begin(),mUselessStations.end(),p)==mUselessStations.end()&&
           std::none_of(mKilns.begin(),mKilns.end(),[&](const Kiln& k){return k.at==p;}))++free;
    }
    return free;
}
bool Bot::tickV22Smelt(sdk::Player* player){
    if(!mV20Wait||mV20Wait->action!="smelt")return false;
    if(!player&&(mV22Phase==0||mV22Phase==1||mV22Phase==2||mV22Phase==30||mV22Phase==54))return true;
    auto fail=[&](const char* why){const int failedPhase=mV22Phase;core::attack::release();resetV21Place();mV22Phase=-1;mV30LastUiFailure=std::string("smelt phase ")+std::to_string(failedPhase)+": "+why+"; "+core::v23::status()+"; "+core::v23::outputStatus();log(std::string("V22 smelt paused: ")+why);return false;};
    if(mV22Phase<0)return false;
    auto& cfg=Settings::get();if(!cfg.getBool("v22AutoSmelt",true)){if(mV22Phase>0)return fail("disabled");return false;}
    const auto step=*mV20Wait;auto& w=World::get();const bool hud=core::attack::gameplay(),ui=core::attack::uiReady();
    auto phase=[&](int n){mV22Phase=n;mV22Ticks=0;mV24LastUi="V37 smelt "+step.item+" phase "+std::to_string(n);};
    auto read=[&](){std::string err;return player&&refreshV13(player,err);};
    auto count=[&](const std::string& id){return v12::quantity(mV13Inventory.stock,id);};
    auto sourceClick=[&](const std::string& id,int next,int amount){
        if(mV22Transfer!=id){
            mV22Transfer=id;
            mV22Source.start(v22::slot(mV13Inventory,id));
        }
        const auto action=core::v23::quickMove(mV22Source.collection(),id,std::clamp(amount,1,64));
        if(action==core::v23::Move::Sent){phase(next);log("V23 native furnace transfer requested: "+id);return 1;}
        if(action==core::v23::Move::Rejected)return -1;
        if(action==core::v23::Move::NoMatch){
            if(!mV22Source.tryOther())return -1;
            mV22Ticks=0;
        }
        return 0;
    };
    auto furnaceName=[&](const BlockPos& p){auto n=terrain14::name(w,p);return n=="furnace"||n=="lit_furnace";};
    if(mV22Phase==0){
        if(!hud)return false;
        if(!read())return fail("inventory unavailable");
        if(mV22Input>0&&mV22Furnace&&furnaceName(*mV22Furnace)){ // Back to the batch in there.
            if(!directBreakInReach(player,*mV22Furnace)&&returnToStation(player,*mV22Furnace))return true;
            mV22Aim.resetTarget();phase(2);return true;
        }
        if(!w.refresh(player->dimension()?player->dimension()->blockSource():nullptr))return fail("world unavailable");
        std::erase_if(mKilns,[&](const Kiln& k){return OreMap::sent(w,k.at)&&!furnaceName(k.at);}); // Broken: what was in it lies around.
        int burning=0;for(const auto& k:mKilns)if(k.result==step.item)burning+=k.wanted;
        const int open=mV20Expected-count(step.item)-burning,spare=freeFurnaces(player);
        mV22Result=step.item;mV22Wanted=std::max(0,open);mV22Leave=false;mV22WaitTicks=mV36DrainTicks=mV22Fuel=0;mV22Transfer.clear();mV22Source={};
        mFurnaceContextRetries=0;mBatchCut=false;
        if(open>0){
            int others=0; // Other meat that burns alongside has a furnace of its own.
            if(step.item.starts_with("cooked_"))for(const char* raw:{"beef","porkchop","mutton","chicken"})others+=std::string("cooked_")+raw!=step.item&&count(raw)>=3;
            const int share=std::clamp(std::min(v22::furnacesFor(open),v22::kFurnaces-int(mKilns.size())-others),1,std::max(1,spare-others));
            mV22Wanted=std::min(64,(open+share-1)/share);mV22Leave=mV22Wanted<open||!mKilns.empty(); // The first one is done first, so that is where to wait.
        }else if(!mKilns.empty()&&spare>0&&int(mKilns.size())<v22::kFurnaces){ // Meat for the same stop.
            for(const char* meal:{"cooked_beef","cooked_porkchop","cooked_mutton","cooked_chicken"}){
                const int raw=count(v22::ingredient(meal));
                if(raw<1||count("coal")<v22::fuelFor(raw)||std::any_of(mKilns.begin(),mKilns.end(),[&](const Kiln& k){return k.result==meal;}))continue;
                mV22Result=meal;mV22Wanted=std::min(64,raw);mV22Leave=true;break;
            }
        }
        // All of them burn, or there is no place for another one: empty the first.
        const auto collect=[&]{
            const auto k=mKilns.front();mV22Leave=false;mV22Furnace=k.at;mV22Raw=k.raw;mV22Result=k.result;mV22Wanted=mV22Input=k.wanted;
            mV22Fuel=v22::fuelFor(k.wanted);mV22FurnacePlaced=k.placed;mV22Baseline=count(k.result);mV22Aim.resetTarget();
            if(directBreakInReach(player,k.at)||!returnToStation(player,k.at))phase(2);
            return true;
        };
        if(!mV22Wanted){if(mKilns.empty())return false;return collect();}
        mV22Baseline=count(mV22Result);
        mV22Raw=v22::ingredient(mV22Result);if(mV22Raw.empty())return fail("unknown recipe");
        if(count(mV22Raw)<mV22Wanted||count("coal")<v22::fuelFor(mV22Wanted)){if(!mKilns.empty())return collect();return fail("missing raw material or coal");}
        auto feet=standingBlock(player);mV22Furnace.reset();mV22FurnacePlaced=false;
        std::optional<BlockPos> hidden;
        for(int dx=-3;dx<=3&&!mV22Furnace;++dx)for(int dz=-3;dz<=3&&!mV22Furnace;++dz)for(int dy=-1;dy<=2;++dy){
            const BlockPos p{feet.x+dx,feet.y+dy,feet.z+dz};
            if(!furnaceName(p)||std::find(mUselessStations.begin(),mUselessStations.end(),p)!=mUselessStations.end()||
               std::any_of(mKilns.begin(),mKilns.end(),[&](const Kiln& k){return k.at==p;}))continue;
            if(directBreakInReach(player,p)){mV22Furnace=p;break;}
            hidden=p;
        }
        if(!mV22Furnace){
            if(count("furnace")<1){
                if(!mKilns.empty())return collect();
                if(hidden&&returnToStation(player,*hidden))return true;
                if(hidden&&mUselessStations.size()<32){ // Make another one.
                    log("The furnace cannot be reached; doing without it");
                    mUselessStations.push_back(*hidden);replanSupply(player);return true;
                }
                return fail("no reachable furnace; place an empty furnace or move near one");
            }
            if(std::find(mV12Hotbar.begin(),mV12Hotbar.end(),"furnace")==mV12Hotbar.end()){
                mInventoryRequired="furnace";mEquippingArmor=false;mV37HotbarPhase=0;return true;
            }
            const auto hides=[&](const BlockPos& p){ // Those that burn have to be emptied later.
                return std::any_of(mKilns.begin(),mKilns.end(),[&](const Kiln& k){return !seenPast(w,eyePosition(player->position()),k.at,p);});
            };
            for(const auto& candidate:station::placements(w,feet,mRejectedStationSites)){if(!hides(candidate.target)&&beginV21Place(player,candidate,"furnace")){mV22Furnace=candidate.target;phase(1);return true;}}
            if(!mKilns.empty())return mStationMoves<6&&digStationNiche(player)?true:collect();
            if(approachStation(player)>=0)return true;
            return fail("no reachable safe support for furnace");
        }
        mV22Aim.resetTarget();phase(2);return true;
    }
    ++mV22Ticks;
    if(mV22Phase==1){int r=tickV21Place(player);if(r<0){
        if(mV22Furnace)mRejectedStationSites.push_back(*mV22Furnace);
        log("furnace placement retry: "+mLastPlaceFailure);
        if(++mStationFailures>=8){
            phase(0);mStationFailures=0;
            if(approachStation(player)>=0)return true;
            return fail("furnace placement failed; no reachable alternative support");
        }
        phase(0);return true;
    }if(r>0){mV22Aim.resetTarget();phase(2);}return true;}
    if(mV22Phase==2){
        if(!hud||!mV22Furnace||!furnaceName(*mV22Furnace)||mV22Ticks>100)return fail("furnace unreachable");
        const int turning=turnToStation(player,*mV22Furnace,mV22Aim);
        if(turning>0){if(!core::attack::pressUse())return fail("open furnace failed");phase(3);return true;}
        if(turning<0&&returnToStation(player,*mV22Furnace)){phase(0);return true;}
        if(turning<0&&mV22Input>0&&!mKilns.empty()){ // Covered up since: what was in there is replaced.
            log("The furnace at "+std::to_string(mV22Furnace->x)+" "+std::to_string(mV22Furnace->y)+" "+std::to_string(mV22Furnace->z)+" is out of sight; leaving "+std::to_string(mV22Wanted)+" "+mV22Result+" behind");
            std::erase_if(mKilns,[&](const Kiln& k){return k.at==*mV22Furnace;});
            if(mUselessStations.size()<32)mUselessStations.push_back(*mV22Furnace);
            mStationLost=0;mV22Input=0;mV22Furnace.reset();
            if(!mKilns.empty()){phase(0);return true;}
            replanSupply(player);return true;
        }
        return turning<0?fail("furnace out of view"):true;
    }
    if(mV22Phase==3){core::attack::releaseUse();phase(4);return true;}
    if(mV22Phase==40){core::attack::keyUp();phase(41);return true;}
    if(mV22Phase==41){
        if(mV22Ticks>100)return fail("furnace context recovery: screen did not close");
        if(!hud||mV22Ticks<8)return true;
        // It never came: next time it may show its head without being minded.
        if(std::exchange(mFurnaceLeft,false))mV21CombatPoll=-(100<<std::min(mFalseAlarms++,4));
        core::v23::watch(true);mV22Aim.resetTarget();phase(2);return true;
    }
    if(mV22Phase==4){
        if(hud&&!ui&&mV22Ticks>=40&&mStationMissed<3){
            ++mStationMissed;log("The furnace did not open; touching another spot of it");mV22Aim.resetTarget();phase(2);return true;
        }
        if(mV22Ticks>160){
            if(++mFurnaceContextRetries>2)return fail("no safe native furnace context after two reopen attempts; automatic smelting paused");
            log("Furnace context not observed; reopening: "+core::v23::status());
            if(hud){core::v23::watch(true);mV22Aim.resetTarget();phase(2);return true;}
            if(!ui||!core::attack::keyDown(27,true))return fail("cannot close unobserved furnace context");
            phase(40);return true;
        }
        if(!ui||mV22Ticks<12||!core::v23::furnaceReady())return true;
        phase(mV22Input>0?10:50);return true;}
    if(mV22Phase>=50&&mV22Phase<=52){
        if(!ui||mV22Ticks>100)return fail("could not verify an empty furnace");
        const int index=mV22Phase-50;
        int existing=0;const auto inspected=core::v23::inspect(v22::furnaceSlots[index],"*",existing);
        if(inspected==core::v23::Move::Unavailable)return true;
        if(inspected==core::v23::Move::Rejected)return fail("furnace slot verification rejected");
        if(inspected!=core::v23::Move::NoMatch){
            if(!core::attack::keyDown(27,true))return fail("furnace occupied; close it and use an empty one");
            phase(53);return true;
        }
        phase(index==2?5:mV22Phase+1);return true;
    }
    if(mV22Phase==53){
        core::attack::keyUp();
        if(mV22Furnace&&mUselessStations.size()<32)mUselessStations.push_back(*mV22Furnace);
        log("Furnace already holds items; nothing moved, using another one");phase(54);return true;
    }
    if(mV22Phase==54){
        if(mV22Ticks>100)return fail("the occupied furnace's screen did not close");
        if(!hud||mV22Ticks<8)return true;
        replanSupply(player);return true;
    }
    // Whatever stopped it, take everything back and plan the rest from what is there.
    const auto cutShort=[&](const char* why){
        log(std::string("Smelting stopped early: ")+why+"; taking back what is left");
        mBatchCut=true;phase(12);return true;
    };
    if(mV22Phase==60){if(mV22Ticks<6)return true;if(!core::attack::keyDown(27,true))return fail("close furnace key failed");phase(61);return true;}
    if(mV22Phase==61){core::attack::keyUp();phase(62);return true;}
    if(mV22Phase==62){ // Left to itself; on to the next one.
        if(mV22Ticks>100)return fail("close screen timeout");
        if(!hud||mV22Ticks<8)return true;
        mV22Furnace.reset();mV22Input=0;phase(0);return true;
    }
    if(mV22Phase==30){ // wait for return to gameplay; never claim a batch from UI clicks alone
        if(mV22Ticks>100)return fail("close screen timeout");if(!hud||mV22Ticks<8)return true;
        if(!read())return fail("final inventory unavailable");int gained=count(mV22Result)-mV22Baseline;
        const auto done=std::find_if(mKilns.begin(),mKilns.end(),[&](const Kiln& k){return mV22Furnace&&k.at==*mV22Furnace;});
        if(done!=mKilns.end())mKilns.erase(done);
        if(gained<=0&&(!mBatchCut||++mStationRetries>2))return fail("no cooked/smelted items received; inspect native slots");
        log("V22 smelt verified: "+mV22Result+" +"+std::to_string(gained));
        if(gained>0)mStationRetries=0;
        if(mV22FurnacePlaced&&mV22Furnace)rememberV36Station(*mV22Furnace,"furnace");
        if(!mKilns.empty()){mV22Furnace.reset();mV22Input=0;phase(0);return true;}
        if(count(step.item)<mV20Expected){replanSupply(player);return true;}
        resetV22Smelt();return false;
    }
    if(mV22Phase==15){core::attack::keyUp();phase(30);return true;}
    if(!ui)return fail("furnace screen closed or changed");
    if((mV22Phase==10||mV22Phase==17)&&player&&mV22WaitTicks%10==5&&disturbed(player)){
        if(!core::attack::keyDown(27,true))return fail("close furnace key failed");
        log("Monster nearby: leaving the furnace alone for now");mFurnaceLeft=true;
        mV22WaitTicks=0;phase(40);return true;
    }
    if(mV22Phase==5||mV22Phase==7){
        if(mV22Ticks<8)return true;
        if(mV22Phase==5&&mV22Input>=mV22Wanted){phase(7);return true;}
        const int fuel=v22::fuelRequest(mV22Wanted,mV22Fuel);
        if(mV22Phase==7&&!fuel){
            if(mV22Leave&&mV22Furnace){
                log("Furnace "+std::to_string(mKilns.size()+1)+" burns: "+std::to_string(mV22Wanted)+" "+mV22Result);
                mKilns.push_back({*mV22Furnace,mV22Raw,mV22Result,mV22Wanted,mV22FurnacePlaced});phase(60);return true;
            }
            log("V22 furnace transfers issued; waiting for "+std::to_string(mV22Wanted)+" "+mV22Result);phase(10);return true;}
        const bool ore=mV22Phase==5;
        const auto state=sourceClick(ore?mV22Raw:"coal",ore?6:8,ore?mV22Wanted-mV22Input:fuel);
        if(state<0)return fail(ore?"native ingredient source empty or rejected":"native fuel source empty or rejected");
        if(!state&&mV22Ticks>60)return fail("native furnace transfer not serviced");
        return true;
    }
    if(mV22Phase==6){
        if(mV22Ticks<8)return true;
        int input=0;auto action=core::v23::inspect("furnace_ingredient_items",mV22Raw,input);
        if(action==core::v23::Move::Unavailable){if(mV22Ticks>120)return fail("native input observation timeout");return true;}
        if(action==core::v23::Move::Rejected)return fail("native input query rejected");
        if(action==core::v23::Move::NoMatch||input<=mV22Input)return fail("ingredient transfer not observed in furnace");
        mV22Input=input;phase(5);return true;
    }
    if(mV22Phase==8){
        // A coal item can be consumed as soon as the furnace ignites, so an empty
        // fuel slot is not a failed transfer. Require real output before success.
        if(mV22Ticks<8)return true;
        ++mV22Fuel;phase(7);return true;
    }
    if(mV22Phase==10){
        if(++mV22WaitTicks>=v22::kNoOutput)return cutShort("nothing came out for a while");
        if(mV22Ticks<20)return true;
        int output=0;auto action=core::v23::inspect("furnace_output_items",mV22Result,output);
        if(action==core::v23::Move::Unavailable)return true;
        if(action==core::v23::Move::Rejected)return fail("native output query rejected");
        phase(action==core::v23::Move::Sent?18:17);return true;
    }
    if(mV22Phase==18){
        if(++mV22WaitTicks>=v22::kNoOutput)return fail("output transfer timeout; check inventory space");
        auto action=core::v23::quickMove("furnace_output_items",mV22Result,64);
        if(action==core::v23::Move::Sent){mV22WaitTicks=0;phase(11);return true;}
        if(action==core::v23::Move::Rejected)return fail("native furnace output changed");
        if(action==core::v23::Move::NoMatch)phase(10);
        return true;
    }
    if(mV22Phase==11){if(mV22Ticks<12)return true;phase(10);return true;}
    if(mV22Phase==17){
        if(++mV22WaitTicks>=v22::kNoOutput)return cutShort("nothing came out for a while");
        int input=0;auto action=core::v23::inspect("furnace_ingredient_items",mV22Raw,input);
        if(action==core::v23::Move::Unavailable)return true;
        if(action==core::v23::Move::Rejected)return fail("native ingredient query rejected");
        // Empty input plus empty output after a transfer may mean the inventory
        // received the batch. Drain and close, then verify on the game thread.
        phase(action==core::v23::Move::NoMatch?12:10);return true;
    }
    if(mV22Phase==12||mV22Phase==13||mV22Phase==16){
        if(++mV36DrainTicks>200)return fail("furnace recovery timeout; free inventory space before retrying");
        if(mV22Ticks<8)return true;
        const int index=mV22Phase==12?0:mV22Phase==13?1:2;
        const auto expected=v22::expectedLeftovers(mV22Raw,mV22Result);
        auto action=core::v23::quickMove(v22::furnaceSlots[index],expected[index],64);
        if(action==core::v23::Move::Sent){mV22Ticks=0;return true;}
        if(action==core::v23::Move::NoMatch){phase(mV22Phase==12?13:mV22Phase==13?16:14);return true;}
        if(action==core::v23::Move::Rejected)return fail("furnace contents changed during recovery");
        if(mV22Ticks>100)return fail("native furnace recovery unavailable; furnace left in place");
        return true;
    }
    if(mV22Phase==14){if(mV22Ticks<6)return true;if(!core::attack::keyDown(27,true))return fail("close furnace key failed");phase(15);return true;}
    return fail("unknown smelting state");
}
// To walk there, or to dig out of what it has walled itself in with.
static bool wayToFrame(const BlockPos& feet,const Goal& goal,int nodes,std::size_t longest,bool room,bool& dig){
    dig=false;
    Pathfinder::Budget budget;budget.maxNodes=nodes;budget.timeoutMs=budget.failureTimeoutMs=30;
    const auto path=Pathfinder::calculate(feet,goal,budget);
    if(path&&station::walkingOnly(*path)&&path->edges.size()<=longest)return true;
    if(!room)return false;
    budget.digTerrain=true;budget.keep=[](const BlockPos& p){return !endportal::placed(terrain14::name(World::get(),p));};
    const auto through=Pathfinder::calculate(feet,goal,budget);return dig=through&&!through->edges.empty()&&through->edges.size()<=longest&&goal.isInGoal(through->edges.back().dest);
}
bool Bot::approachEndFrame(sdk::Player* player,const BlockPos& frame){
    if(++mEndMoves>60)return false;
    const auto feet=standingBlock(player);auto& world=World::get();
    if(mEndTried.empty()||mEndTried.front()!=frame)mEndTried={frame};
    mEndTried.push_back(feet);
    int searches=0;
    for(auto p:station::nearby(frame,2,0,1)){
        if(std::find(mEndTried.begin()+1,mEndTried.end(),p)!=mEndTried.end()||!endportal::stand(world,p)||(mEndCenter&&endportal::apart(p,*mEndCenter)<3))continue; // Never on the frames.
        auto eye=sdk::blockCenter(p);eye.y=p.y+1.62f;
        sdk::Vec3 top{frame.x+.5f,frame.y+.8f,frame.z+.5f};
        auto hit=v19Ray(world,eye,AimController::angles(eye,top));
        if(!hit.valid||hit.pos!=frame||hit.face!=1)continue;
        Goal goal;goal.type=Goal::Type::Block;goal.x=p.x;goal.y=p.y;goal.z=p.z;
        if(++searches>4)break;
        if(!wayToFrame(feet,goal,512,24,mEndCenter.has_value(),mEndDig))continue;
        mExecutor.reset(player);mGoal=goal;mMode=Mode::Goto;mEndTravelling=true;mEndTicks=0;
        mV36RouteGoal.reset();mV36BlockedEdges.clear();mRouteFailures=0;mV16PathDelay=0;mEndRaise=0;return true;
    }
    // The frames of a stronghold are above eye level: up on a few blocks beside them.
    if(blueprint::scaffoldItem(mV13Inventory.stock,3,true).empty()){log("End portal: a few building blocks are needed to reach the frames");return false;}
    std::vector<std::pair<BlockPos,int>> spots;
    for(auto p:station::nearby(frame,2,-3,0)){
        if(endportal::apart(p,*mEndCenter)<3||!combat::standable(world,p)||combat::ledge(world,p))continue;
        for(int up=1;up<=3&&world.canWalkThrough({p.x,p.y+up+1,p.z});++up){
            const auto eye=combat::eyeIn({p.x,p.y+up,p.z});
            const auto hit=v19Ray(world,eye,AimController::angles(eye,{frame.x+.5f,frame.y+.8f,frame.z+.5f}));
            if(!hit.valid||hit.pos!=frame||hit.face!=1)continue;
            spots.push_back({p,up});break;
        }
    }
    std::sort(spots.begin(),spots.end(),[&](const auto& a,const auto& b){return distSq(a.first,feet)<distSq(b.first,feet);});
    searches=0;
    for(const auto& [p,up]:spots){
        if(mTowerFailedAt&&p.x==mTowerFailedAt->x&&p.z==mTowerFailedAt->z&&spots.size()>1)continue;
        Goal goal;goal.type=Goal::Type::Block;goal.x=p.x;goal.y=p.y;goal.z=p.z;
        if(p!=feet){
            if(++searches>4)break;
            if(!wayToFrame(feet,goal,1024,999,mEndCenter.has_value(),mEndDig))continue;
        }
        mEndRaise=up;mEndTower=p;mEndTicks=0;mTowerFailedAt.reset();
        if(p==feet)return true;
        mExecutor.reset(player);mGoal=goal;mMode=Mode::Goto;mEndTravelling=true;
        mV36RouteGoal.reset();mV36BlockedEdges.clear();mRouteFailures=0;mV16PathDelay=0;return true;
    }
    return false;
}
// The frame is a small building of its own. Afterwards the preparation goes on.
void Bot::beginPortal(const netherportal::Works& works) {
    std::vector<BuildCell> cells;
    for(const auto& c:netherportal::construction(*mPortalBuildFrame))
        if(!netherportal::cellReady(World::get(),c))cells.push_back({c.position,"minecraft:"+c.item});
    for(const auto& p:works.room)cells.push_back({p,"minecraft:air"});
    beginBuild("Nether portal",std::move(cells));
    mPortalBuilding=true;
}
void Bot::finishPortal() {
    const int steps=mV19SupplyBatches;
    const auto frame=mPortalBuildFrame;
    stop();
    if(frame&&netherportal::ring(World::get(),*frame)){
        mPortalBookmarks[mPortalBuildDimension]=*frame;mPortalTries=0;
        mSupplySession.progress(steps);
        log("Nether portal frame verified; resuming parent preparation");
    }else if(++mPortalTries<3){
        mSupplySession.progress(steps);
        log("The portal frame is not whole yet; planning again");
    }else{
        mPortalTries=0;mPortalBuildFrame.reset(); // Its obsidian is mined again for the next one.
        log("Portal construction paused: the frame cannot be finished here; go somewhere flat and use resume");
    }
}
// Remembers the way since this dimension was entered.
void Bot::trackTrail(sdk::Player* player){
    if(++mTrailPoll%20||!player||!player->dimension())return;
    const int dimension=player->dimension()->id();const auto here=standingBlock(player);
    if(dimension!=mTrailDimension){
        mPortalLook=mTrailDimension>=0&&dimension>=0&&dimension<=1?10:0;
        mTrailDimension=dimension;mTrail.start(here);return;
    }
    mTrail.mark(here);
    // The player may have walked through a portal without the bot, and still wants to be led back to it.
    if(mPortalLook>0&&--mPortalLook>=0&&!mPortalBookmarks[dimension]&&World::get().refresh(player->dimension()->blockSource()))
        if(const auto frame=netherportal::findActive(World::get(),here)){mPortalBookmarks[dimension]=*frame;mPortalLook=0;}
}
void Bot::beginWayBack(sdk::Player* player,const Goal& goal){
    mPortalReturning=true;mMode=Mode::Goto;mGoal=goal;mPortalNearest=1e9;mEndTicks=0;mExecutor.reset(player);mRoutePlanner.clear();
    mV36RouteGoal.reset();mV36BlockedEdges.clear();mRouteFailures=0;mTrailFar=3;
}
// Sets out for the next stretch of the way back to the recorded portal, along the
// trail where there is one. False when the portal is right there.
bool Bot::nextWayBack(sdk::Player* player){
    const int dimension=player->dimension()?player->dimension()->id():-1;
    if(dimension<0||dimension>1||!mPortalBookmarks[dimension])return false;
    const auto portal=mPortalBookmarks[dimension]->origin;const auto here=standingBlock(player);
    if(distSq(portal,here)<=25)return false;
    Goal g{Goal::Type::Near,portal.x,portal.y+1,portal.z,3,{}};
    if(mTrailFar>0&&!mTrail.empty()&&dimension==mTrailDimension&&distSq(mTrail.origin(),portal)<=16*16&&distSq(portal,here)>32*32){
        mTrail.mark(here);
        if(const auto next=mTrail.back(mTrailFar))g={Goal::Type::Near,next->x,next->y,next->z,3,{}};
    }
    if(g.isInGoal(here))return false;
    beginWayBack(player,g);return true;
}
void Bot::workTowardsPortal(sdk::Player* player,const netherportal::Frame& frame){
    auto stands=netherportal::thresholds(frame);
    if(const auto open=netherportal::entryOptions(World::get(),frame);!open.empty()){
        stands.clear();for(const auto& entry:open)stands.push_back(entry.stand);
    }
    const auto first=stands.front();
    beginWayBack(player,Goal::any(first,std::move(stands)));
    log("Working the way to the portal");
}
bool Bot::tickNetherPortal(sdk::Player* player){
    if(!player||!mV20Wait||mV20Wait->item!="nether_portal")return false;
    auto fail=[&](const std::string& why){stop();log("Nether portal paused: "+why);return true;};
    if(!core::attack::gameplay()){core::attack::releaseUse();return true;}
    if(++mEndTotal>1200)return fail("operation timeout");
    auto& world=World::get();
    auto* dimension=player->dimension();
    if(!dimension||dimension->id()<0)return true; // Loading is not a dimension change.
    const int destination=dimension->id();
    const auto transition=netherportal::transition(mPortalDeparture,destination,mPortalWantedDimension);
    if(transition==netherportal::Transition::Unexpected||(!mEndEntering&&destination!=mPortalDeparture))
        return fail("unexpected destination dimension");
    if(mEndEntering&&transition==netherportal::Transition::Arrived){
        if(++mPortalArrivalTicks==1)mPortalBookmarks[destination].reset();
        const auto parent=mSupplySession.goal;
        const bool mustRecordReturn=destination==1&&parent=="end_prep";
        const int limit=mustRecordReturn?80:12;
        if(mPortalArrivalTicks==1||mPortalArrivalTicks%4==0){
            if(world.refresh(dimension->blockSource())){
                if(auto frame=netherportal::findActive(world,standingBlock(player)))
                    mPortalBookmarks[destination]=*frame;
            }
        }
        if(!mPortalBookmarks[destination]&&mPortalArrivalTicks<limit)return true;
        if(mustRecordReturn&&!mPortalBookmarks[destination])
            return fail("arrival verified but no active return portal loaded; move near it and use resume");
        const bool autoContinue=!mV19Supply.empty()&&!parent.empty();
        const int steps=mV19SupplyBatches;
        stop();if(autoContinue)mSupplySession.progress(steps);
        log(autoContinue?"Nether portal transition verified; resuming preparation":"Nether portal transition verified");return true;
    }
    if(mEndEntering){
        if(++mEndTicks<=140)return true;
        if(++mPortalReentries>2)return fail("dimension transition not observed");
        // Whoever has just come through a portal must leave it before it works again.
        mEndEntering=false;mEndTicks=0;mPortalStepOut=true;mExecutor.reset(player);
        log("The portal does nothing; stepping out and in again");
    }
    if(!world.refresh(dimension?dimension->blockSource():nullptr))return fail("world unavailable");
    if(!mNetherFrame){
        const auto feet=standingBlock(player);
        const int current=dimension?dimension->id():-1;
        if(current<0||current>1)return fail("Nether portal interaction requires Overworld or Nether");
        const auto& saved=mPortalBookmarks[current];
        if(saved&&distSq(saved->origin,feet)<=64&&netherportal::ring(world,*saved))mNetherFrame=saved;
        if(!mNetherFrame)mNetherFrame=netherportal::findActive(world,feet);
        if(!mNetherFrame)mNetherFrame=netherportal::find(world,feet);
        if(!mNetherFrame)return fail("no valid existing obsidian frame within scan radius");
        mPortalBookmarks[current]=*mNetherFrame;
        mEndPhase=1;mEndTicks=0;
    }
    const auto frame=*mNetherFrame;const auto base=frame.at(1,0);
    if(!netherportal::ring(world,frame))return fail("frame changed or interior obstructed");
    if(netherportal::active(world,frame)){
        core::attack::releaseUse();
        if(mEndEnter&&!mPortalRested&&dimension&&dimension->id()==0){ // The Nether is no place to arrive with half the hearts.
            mPortalRested=true;
            if(healthLost(player)>4&&threats(player).empty()){mRest=1200;log("Recovering before going through the portal");return true;}
        }
        if(!mEndEnter){stop();log("Nether portal ignition verified: six portal blocks observed");return true;}
        const auto feet=standingBlock(player);
        const bool inside=feet==frame.at(1,1)||feet==frame.at(2,1);
        if(!inside&&mPortalStepOut){ // The whole body has to be out of it.
            const auto me=feetPosition(player->position()),middle=sdk::blockCenter(frame.at(1,1)),out=sdk::blockCenter(feet);
            const float off=frame.alongX?me.z-middle.z:me.x-middle.x;
            if(std::abs(off)<.85f&&++mEndTicks<60){
                const float more=off<0?-.5f:.5f;
                mExecutor.steer(player,{out.x+(frame.alongX?0:more),out.y,out.z+(frame.alongX?more:0)},false);return true;
            }
            mPortalStepOut=false;mEndTicks=0;mExecutor.reset(player);
        }else if(inside&&!mPortalStepOut){
            mExecutor.reset(player);mEndEntering=true;mEndTicks=0;
            log("Standing inside the verified Nether portal; awaiting dimension change");return true;
        }
        auto entries=netherportal::entryOptions(world,frame);
        for(const auto& entry:entries)if(entry.stand==feet){
            auto path=std::make_shared<Path>();path->start=feet;path->edges={entry.step};
            mExecutor.setPath(path);mEndEntering=true;mEndTicks=0;
            log("Verified adjacent Nether portal step; awaiting dimension change");return true;
        }
        if(mExecutor.hasPath())return true; // Only a previously checked short approach.
        if(++mPortalApproachAttempts>4)return fail("portal approach retry limit");
        std::stable_sort(entries.begin(),entries.end(),[&](const auto& a,const auto& b){
            return distSq(a.stand,feet)<distSq(b.stand,feet);
        });
        int searches=0;
        for(const auto& entry:entries){
            if(++searches>6)break;
            Goal goal{Goal::Type::Block,entry.stand.x,entry.stand.y,entry.stand.z};
            Pathfinder::Budget budget;budget.maxNodes=512;budget.timeoutMs=budget.failureTimeoutMs=30;
            auto path=Pathfinder::calculate(feet,goal,budget);
            if(!path||!station::walkingOnly(*path)||path->edges.size()>24)continue;
            mExecutor.setPath(path);return true;
        }
        // Below or beside it, with rock in between: dig or build the way like any other.
        if(mPortalApproachAttempts<=3){workTowardsPortal(player,frame);return true;}
        return fail("no safe walking route to either portal opening");
    }
    if(mEndPhase==1){
        std::string error;if(!refreshV13(player,error))return fail("inventory unavailable");
        if(v12::quantity(mV13Inventory.stock,"flint_and_steel")<1)return fail("no owned flint and steel");
        int slot=0;for(int i=0;i<9;++i)if(mV12Hotbar[i]=="flint_and_steel"){slot=i+1;break;}
        if(!slot){mInventoryRequired="flint_and_steel";mEquippingArmor=false;mV37HotbarPhase=0;return true;}
        if(!core::attack::selectSlot(slot))return fail("flint and steel slot failed");
        mEndPhase=2;mEndTicks=0;mEndAim.resetTarget();return true;
    }
    ++mEndTicks;
    if(mEndPhase==2){
        auto eye=eyePosition(player->position());auto rotation=player->rotation();auto hit=v19Ray(world,eye,rotation);
        if(mEndTicks>5&&hit.valid&&hit.pos==base&&hit.face==1){
            std::string error;
            if(!refreshV13(player,error)||!v13::holding(mV13Inventory,"flint_and_steel"))
                return fail("held flint and steel could not be verified");
            if(!core::attack::pressUse())return fail("ignition input failed");mEndPhase=3;mEndTicks=0;return true;
        }
        sdk::Vec3 top{base.x+.5f,base.y+.8f,base.z+.5f};auto visible=v19Ray(world,eye,AimController::angles(eye,top));
        if(!visible.valid||visible.pos!=base||visible.face!=1||mEndTicks>80){
            if(approachEndFrame(player,base))return true;
            if(++mPortalApproachAttempts<=3){workTowardsPortal(player,frame);return true;}
            return fail("no safe visible approach to ignition support");
        }
        auto aim=mEndAim.tick(rotation,AimController::angles(eye,top),.3f);
        if(aim.state==AimController::State::Failed||!core::actions.applyTurnDelta)return fail("ignition aiming unavailable");
        if(aim.delta.x||aim.delta.y)core::actions.applyTurnDelta(player,aim.delta);return true;
    }
    if(mEndPhase==3){if(mEndTicks<2)return true;core::attack::releaseUse();mEndPhase=4;mEndTicks=0;return true;}
    if(mEndPhase==4){if(mEndTicks>80)return fail("ignition did not produce an observed portal");return true;}
    return fail("invalid ignition state");
}
bool Bot::tickEndExit(sdk::Player* player){
    if(!player)return true;
    auto* dimension=player->dimension();
    const int id=dimension?dimension->id():-1;
    auto finish=[&](const char* reason){mExecutor.reset(player);stop();log(reason);return true;};
    if(mEndEntering&&id==0){mBeat=false;return finish("End exit: Overworld transition verified");}
    if(id>=0&&id!=2)return finish("End exit: unexpected dimension instead of an observed return");
    if(!core::attack::gameplay()||!dimension)return true; // Never dismiss the credits.
    if(mEndEntering){
        if(++mEndTicks>120)return finish("End exit: Overworld transition was not observed");
        const auto over=playerFeetBlock(player->position());
        if(over&&mEndTicks>3&&!mExecutor.hasPath()&&World::get().refresh(dimension->blockSource())&&
           overExit(World::get(),*over))
            mExecutor.steer(player,sdk::blockCenter(*over),false); // Not to hang on to the rim.
        return true;
    }
    auto& world=World::get();
    const auto feet=playerFeetBlock(player->position());
    if(!feet||!world.refresh(dimension->blockSource()))return finish("End exit: world unavailable");
    const auto edge=endExitStep(world,*feet);
    if(!edge){
        // Still sliding from the way here, perhaps straight into it.
        if(overExit(world,*feet)){mExecutor.reset(player);mEndEntering=true;mEndTicks=0;log("End exit: inside the portal");return true;}
        if(mTickMoved>.02f&&mEndTicks<40){++mEndTicks;mExecutor.pause(player);return true;}
        // Pushed or slid off: back to where one step leads into it.
        if(mEndTicks<400)for(const auto& d:kExitCardinal) // On a block left there from the fight: down beside it.
            if(const BlockPos p{feet->x+d.x,feet->y,feet->z+d.z};world.canWalkThrough({p.x,p.y+1,p.z})&&overExit(world,p)){
                ++mEndTicks;mExecutor.steer(player,sdk::blockCenter(p),false);return true;
            }
        if(++mEndTicks<400)if(const auto way=combat::nearest(world,standingBlock(player),400,[&](const BlockPos& cell){return endExitStep(world,cell).has_value();})){
            mExecutor.steer(player,sdk::blockCenter(way->first.cell),way->first.jump);return true;
        }
        return finish("End exit: verified adjacent entry no longer available");
    }
    auto path=std::make_shared<Path>();path->start=*feet;path->edges.push_back(*edge);
    mExecutor.setPath(path);mEndEntering=true;mEndTicks=0;
    log("Taking one verified step into the observed End exit");
    return true;
}

// Up beside the frames, on blocks of its own.
void Bot::raiseAtPortal(sdk::Player* player){
    if(mTower.left>0){tickTower(player);if(mTower.left<=0){mEndRaise=0;mEndPhase=1;mEndTicks=0;}return;}
    if(++mEndTicks>100||standingBlock(player)!=mEndTower||blueprint::scaffoldItem(mV13Inventory.stock,mEndRaise,true).empty()||!beginTower(player,mEndRaise)){
        mEndRaise=0;mEndPhase=1;mEndTicks=0;
    }
}
bool Bot::tickEndPortal(sdk::Player* player){
    if(!mV20Wait||mV20Wait->action!="portal"||!player)return false;
    auto fail=[&](const std::string& why){
        const bool enter=mEndEnter||mEndOpenAt;stop();log("End portal paused: "+why);if(mBeat)mRescue.next=enter?"enterend":"stronghold";return true;
    };
    auto* dimension=player->dimension();
    if(mEndEntering&&dimension){
        const auto transition=netherportal::transition(mPortalDeparture,dimension->id(),2);
        if(transition==netherportal::Transition::Unexpected)return fail("unexpected destination dimension");
        if(transition==netherportal::Transition::Arrived){stop();log("End portal destination dimension verified");if(mBeat)queueCommand("dragon exit");else log("dragon starts the fight");return true;}
    }
    if(!core::attack::gameplay()){core::attack::releaseUse();return true;}
    if(++mEndTotal>7200)return fail("operation timeout");
    if(!dimension||dimension->id()<0)return true;
    if(mEndEntering){
        if(++mEndTicks>160)return fail("dimension transition not observed");
        return true;
    }
    if(dimension->id()!=0)return fail("End frame activation requires the Overworld");
    auto& world=World::get();if(!world.refresh(dimension->blockSource()))return fail("world unavailable");
    if(!mEndCenter){
        const auto feet=standingBlock(player);
        if(mSurveyEndCenter&&distSq(feet,*mSurveyEndCenter)<=24.*24.&&endportal::ring(world,*mSurveyEndCenter))
            mEndCenter=mSurveyEndCenter;
        else mEndCenter=endportal::find(world,feet);
        if(!mEndCenter)return fail("no complete 12-frame ring nearby; use endring or move nearer the portal room");
        mEndFrames=endportal::frames(*mEndCenter);
        std::erase_if(mEyesSet,[&](const auto& p){return std::find(mEndFrames.begin(),mEndFrames.end(),p)==mEndFrames.end();}); // Another portal.
        mRoomDangers=endportal::avoid(world,*mEndCenter);
        std::sort(mEndFrames.begin(),mEndFrames.end(),[&](auto a,auto b){return distSq(a,feet)<distSq(b,feet);});
        mEndPhase=1;mEndTicks=0;
    }
    if(!endportal::ring(world,*mEndCenter))return fail("frame ring changed");
    if(endportal::active(world,*mEndCenter)){
        core::attack::releaseUse();
        mEndOpenAt=standingBlock(player); // From here it can be reached.
        if(!mEndEnter){stop();log("End portal activation verified: all nine portal blocks observed");log("The End portal is open. Get ready for the dragon; enterend goes through");
            if(mBeat){
                std::string error,missing;
                if(refreshV13(player,error)){
                    const auto& stock=mV13Inventory.stock;int meals=0,sword=0;
                    for(const auto& [id,count]:stock)if(count>0){if(v12::cookedMeat(id))meals+=count;sword=std::max(sword,v12::tier(id,"sword"));}
                    const auto lack=[&](bool good,const char* what){if(!good)missing+=(missing.empty()?"":", ")+std::string(what);};
                    lack(v12::quantity(stock,"bow")>0,"a bow");lack(v12::quantity(stock,"arrow")>=24,"24 arrows");lack(sword>0,"a sword");lack(meals>=5,"5 cooked meals");lack(v21::buildingStock(stock)>=32,"32 blocks");
                }
                if(missing.empty())queueCommand("enterend");
                else{log("Before the dragon you still need "+missing);mSupplySession.clear();queueCommand("beatgame");}
            }
            return true;}
        const auto feet=standingBlock(player);
        auto frame=*std::min_element(mEndFrames.begin(),mEndFrames.end(),[&](auto a,auto b){return distSq(a,feet)<distSq(b,feet);});
        if(mTower.left>0||mEndRaise>0){raiseAtPortal(player);return true;}
        if(distSq(frame,feet)>5||feet.y<frame.y){if(approachEndFrame(player,frame))return true;return fail("active portal entry approach blocked");}
        auto inside=frame;
        inside.x=std::clamp(inside.x,mEndCenter->x-1,mEndCenter->x+1);
        inside.z=std::clamp(inside.z,mEndCenter->z-1,mEndCenter->z+1);
        auto path=std::make_shared<Path>();path->start=feet;
        PathEdge rim;rim.dest={frame.x,frame.y+1,frame.z};rim.kind=PathEdge::Kind::Ascend;rim.jump=true;rim.cost=8;
        PathEdge enter;enter.dest=inside;enter.kind=PathEdge::Kind::Descend;enter.cost=8;
        enter.enterPortal=true;path->edges={rim,enter};mExecutor.setPath(path);mEndEntering=true;mEndTicks=0;
        log("Verified active End portal; entering and awaiting dimension change");return true;
    }
    if(mTower.left>0||mEndRaise>0){raiseAtPortal(player);return true;}
    if(mEndIndex>=12&&++mEndRounds<3){mEndTried.clear();mEndIndex=0;mEndPhase=1;mEndTicks=mEndMoves=0;log("End portal not open yet; checking the frames again");return true;}
    if(mEndIndex>=12)return fail("frames attempted but portal did not activate; check remaining eyes and frame orientation");
    const auto frame=mEndFrames[mEndIndex];
    if(mEndRounds==0&&mEndPhase==1&&std::find(mEyesSet.begin(),mEyesSet.end(),frame)!=mEyesSet.end()){++mEndIndex;return true;} // Filled before it was interrupted.
    if(mEndPhase==1){
        std::string error;if(!refreshV13(player,error))return fail("inventory unavailable");
        mEndBefore=v12::quantity(mV13Inventory.stock,"ender_eye");if(mEndBefore<1)return fail("no owned ender eyes remaining");
        int slot=0;for(int i=0;i<9;++i)if(mV12Hotbar[i]=="ender_eye"){slot=i+1;break;}
        if(!slot){mInventoryRequired="ender_eye";mEquippingArmor=false;mV37HotbarPhase=0;return true;}
        if(!core::attack::selectSlot(slot))return fail("eye slot selection failed");
        mEndOldBlock=world.getBlock(frame);mEndPhase=2;mEndTicks=0;mEndAim.resetTarget();return true;
    }
    ++mEndTicks;
    if(mEndPhase==2){
        auto eye=eyePosition(player->position());auto rotation=player->rotation();
        auto hit=v19Ray(world,eye,rotation);
        if(mEndTicks>5&&hit.valid&&hit.pos==frame&&hit.face==1){
            std::string error;
            if(!refreshV13(player,error)||!v13::holding(mV13Inventory,"ender_eye"))
                return fail("held Eye of Ender could not be verified");
            mEndBefore=v12::quantity(mV13Inventory.stock,"ender_eye");
            mEndOldBlock=world.getBlock(frame);
            if(!core::attack::pressUse())return fail("eye use input failed");mEndPhase=3;mEndTicks=0;return true;
        }
        sdk::Vec3 top{frame.x+.5f,frame.y+.8f,frame.z+.5f};
        auto visible=v19Ray(world,eye,AimController::angles(eye,top));
        if(!visible.valid||visible.pos!=frame||visible.face!=1||mEndTicks>80){
            if(approachEndFrame(player,frame))return true;return fail("no safe visible approach to frame top");
        }
        auto aim=mEndAim.tick(rotation,AimController::angles(eye,top),.3f);
        if(aim.state==AimController::State::Failed||!core::actions.applyTurnDelta)return fail("frame aiming unavailable");
        if(aim.delta.x||aim.delta.y)core::actions.applyTurnDelta(player,aim.delta);return true;
    }
    if(mEndPhase==3){if(mEndTicks<2)return true;core::attack::releaseUse();mEndPhase=4;mEndTicks=0;return true;}
    if(mEndPhase==4){
        if(mEndTicks<12)return true;std::string error;if(!refreshV13(player,error))return fail("eye use verification unavailable");
        auto changed=endportal::eyeChange(mEndBefore,v12::quantity(mV13Inventory.stock,"ender_eye"),mEndOldBlock,world.getBlock(frame));
        if(changed==endportal::EyeChange::Unexpected)return fail("eye count changed without a verified frame change");
        if(changed==endportal::EyeChange::None&&mEndTicks<30)return true;
        if(changed==endportal::EyeChange::Inserted&&std::find(mEyesSet.begin(),mEyesSet.end(),frame)==mEyesSet.end())mEyesSet.push_back(frame);
        log(changed==endportal::EyeChange::Inserted?"End frame eye insertion verified":"End frame unchanged; continuing inspection");
        ++mEndIndex;mEndPhase=1;mEndTicks=0;return true;
    }
    return fail("invalid activation state");
}
// What appears on the ground right after Q is what was thrown away.
void Bot::beginDebrisWatch(sdk::Player* player){
    mLyingBefore.clear();mDebrisWatch=0;
    if(!sdk::nearbyAvailable())return;
    const sdk::NearbyActors actors(player,{8.f,8.f,8.f},64);
    if(actors.begin&&actors.end-actors.begin>256)return;
    if(actors.begin)for(auto it=actors.begin;it!=actors.end;++it)mLyingBefore.push_back(it->mActor); // With nothing there it is no list at all.
    mDebrisWatch=mDump&&!mDump->proven?30:8; // The first one until it lies still.
}
void Bot::tickDebrisWatch(sdk::Player* player){
    if(mDebris.empty())mDiscardHeading.reset();
    std::erase_if(mDebris,[](Debris& d){return --d.ticks<=0;});
    if(mDebrisWatch<=0||!player)return;
    --mDebrisWatch;
    const sdk::NearbyActors actors(player,{8.f,8.f,8.f},64);
    if(!actors.begin||actors.end-actors.begin>256)return;
    for(auto it=actors.begin;it!=actors.end;++it){
        if(!it->mActor||std::find(mLyingBefore.begin(),mLyingBefore.end(),it->mActor)!=mLyingBefore.end())continue;
        const auto at=static_cast<sdk::Actor*>(it->mActor)->position();
        const auto known=std::find_if(mDebris.begin(),mDebris.end(),[&](const auto& d){return d.actor==it->mActor;});
        if(known!=mDebris.end())*known={it->mActor,at,6000};
        else if(mDebris.size()<256)mDebris.push_back({it->mActor,at,6000}); // It lies there for five minutes.
    }
}
bool Bot::thrownAway(void* actor,const sdk::Vec3& at)const{
    return std::any_of(mDebris.begin(),mDebris.end(),[&](const auto& d){
        return d.actor==actor&&std::hypot(d.at.x-at.x,d.at.z-at.z)<5.f;
    });
}
// What must not be thrown away as junk: what was there before, and what the task needs.
// `meat`: raw meat counts as needed as long as there are not enough meals.
std::optional<v12::Stock> Bot::keptStock(bool meat)const{
    if(!mOwnedBefore)return {};
    auto kept=*mOwnedBefore;
    if(meat&&!mSupplySession.goal.empty()&&v12::quantity(mV13Inventory.stock,"cooked_food")<v21::netherFoodTarget)
        for(const auto* raw:{"beef","porkchop","mutton","chicken"})kept[raw]=inventorypressure::kNeeded;
    std::vector<std::string> open{mV19Supply,mSupplySession.goal,mMineTarget,mV13Drop,mCraftRecipeItem,mV20Wait?mV20Wait->item:std::string{}};
    for(std::size_t i=0;i<open.size()&&open.size()<256;++i){
        const auto item=open[i];if(item.empty()||kept[item]>=inventorypressure::kNeeded)continue;
        kept[item]=inventorypressure::kNeeded;
        if(item=="flint")kept["gravel"]=inventorypressure::kNeeded;
        if(const auto recipe=v12::recipes().find(item);recipe!=v12::recipes().end())for(const auto& [part,n]:recipe->second.ingredients)open.push_back(part);
    }
    return kept;
}
// Rather a few more things thrown away than a task that waits for the player.
std::optional<inventorypressure::Candidate> Bot::pickDiscard(const std::string& wanted,inventorypressure::Last& last)const{
    using namespace inventorypressure;
    auto kept=keptStock(true);const auto* before=kept?&*kept:nullptr;const int scaffold=mSupplySession.goal.empty()?0:24;
    last=Last::No;
    if(auto c=choose(mV13Inventory,wanted,v21::endBlockTarget,scaffold,before))return c;
    kept=keptStock();before=kept?&*kept:nullptr;
    if(auto c=choose(mV13Inventory,wanted,v21::endBlockTarget,scaffold,before))return c;
    last=Last::Junk;
    if(auto c=choose(mV13Inventory,wanted,v21::endBlockTarget,scaffold,before,last))return c;
    // One slot of the hotbar given up lets all the junk further down out.
    if(!stored(mV13Inventory,wanted,v21::endBlockTarget,scaffold,before,Last::Blocks))return {};
    last=Last::Blocks;
    if(auto c=choose(mV13Inventory,wanted,v21::endBlockTarget,scaffold,before,last))return c;
    last=Last::Cheap;return choose(mV13Inventory,wanted,v21::endBlockTarget,scaffold,before,last);
}
Bot::Waste Bot::wasteHere(sdk::Player* player,bool pressed)const{
    if(!player||!player->dimension()||player->dimension()->id()==2)return Waste::No; // The dragon does not wait, and there blocks are worth having.
    if(player->dimension()->id()!=0)return Waste::Lava;
    const auto here=standingBlock(player);
    const auto sky=[&](int dx,int dz){return openToSky(World::get(),{here.x+dx,here.y,here.z+dz});};
    const bool open=sky(0,0)||(mTidying&&(sky(1,0)||sky(-1,0)||sky(0,1)||sky(0,-1))); // One step under a roof is no reason to break off.
    if(open&&(pressed||mClearOut>0||(mV20Wait&&mV20Wait->action=="hunt")))return Waste::Open;
    const bool dry=mV20Wait&&mV20Wait->action=="cast"&&!(mForge&&mForge->wet); // The water would carry it back.
    return pressed||dry?Waste::Lava:Waste::No;
}
bool Bot::beginDump(sdk::Player* player,Waste waste,double within){
    if(mDump)return true;
    auto* dimension=player->dimension();auto& world=World::get();
    if(waste==Waste::No||mNoDump>0||mNoThrow>0||!dimension||mBurrow||mFort||mTower.left||mV21Place||inDeepWater(player)||disturbed(player)||
       !Settings::get().getBool("dumpInLiquid",true)||!world.refresh(dimension->blockSource()))return false;
    const auto here=standingBlock(player);
    if(!combat::standable(world,here)||std::abs(feetPosition(player->position()).y-here.y)>.2f)return false; // In the middle of a jump.
    if(mBadDumps.size()>32)mBadDumps.erase(mBadDumps.begin());
    const auto place=disposal::pool(world,here,waste==Waste::Lava);
    if(!place||distSq(place->stand,here)>within||std::any_of(mBadDumps.begin(),mBadDumps.end(),[&](const auto& b){return distSq(b,place->stand)<=2;})){
        mNoDump=100;return false;
    }
    core::attack::release();mV11Primed=false;mV11Warmup=mV11HeldTicks=0;
    mDump=Dump{};mDump->place=*place;mDump->pitch=place->aim.pitch;
    const auto& at=place->aim.at;
    log(std::string("Throwing things away into the ")+(place->aim.sink==disposal::Sink::Lava?"lava":"water")+" at "+std::to_string(at.x)+" "+std::to_string(at.y)+" "+std::to_string(at.z));
    mExecutor.pause(player);return true;
}
void Bot::leaveDump(sdk::Player* player,int pause,const char* why){
    if(!mDump)return;
    mDump.reset();mNoDump=pause;mTidying=false;mBlazes.held=0;mV12Selected=false;mHuntWeaponReady=false;mV12ToolDelay=0;
    mV7Aim.resetTarget();mRoutePlanner.clear();mExecutor.reset(player);
    if(why)log(why);
}
// Whether the first thing thrown did not end where it should; then a little further or shorter.
bool Bot::dumpMissed(sdk::Player* player){
    auto& d=*mDump;const auto& world=World::get();const auto feet=feetPosition(player->position());
    std::optional<sdk::Vec3> lies;
    for(const auto& thing:mDebris)if(thing.ticks>=5998)lies=thing.at;
    if(!lies){d.proven=true;return false;} // Gone, one with another that lies there, or not to be seen.
    const auto cell=feetBlock(*lies);const float flat=std::hypot(lies->x-feet.x,lies->z-feet.z);
    const auto liquid=[&](const BlockPos& p){const auto n=terrain14::name(world,p);return disposal::lava(n)||disposal::water(n);};
    if(liquid(cell)||liquid({cell.x,cell.y-1,cell.z})){d.proven=true;return false;}
    const float wanted=std::hypot(d.place.aim.at.x+.5f-feet.x,d.place.aim.at.z+.5f-feet.z);
    if(++d.shifts>3){
        mBadDumps.push_back(d.place.stand);leaveDump(player,2400,"What is thrown does not get there; leaving it for now");mTidyPoll=2400;return true;
    }
    d.pitch=std::clamp(d.pitch+(flat<wanted?-13.f:13.f),-35.f,80.f);return true;
}
bool Bot::tickDump(sdk::Player* player){
    using Stage=Dump::Stage;
    if(mNoDump>0)--mNoDump;
    if(mNoThrow>0)--mNoThrow;
    if(mClearOut>0)--mClearOut;
    if(!mDump||!core::attack::gameplay())return false;
    auto& d=*mDump;auto& world=World::get();d.seen=mTicks;
    const auto end=[&](int pause,bool bad){if(bad)mBadDumps.push_back(mDump->place.stand);leaveDump(player,pause);return false;};
    if(!player->dimension()||!world.refresh(player->dimension()->blockSource()))return end(200,false);
    const auto here=standingBlock(player);const auto feet=feetPosition(player->position());const auto& stand=d.place.stand;
    const bool busy=mDiscard.phase!=inventorypressure::Discard::Phase::Idle||!mInventoryRequired.empty();
    if(!busy&&disturbed(player))return end(200,false);
    if(d.stage!=Stage::Go&&here!=stand&&!busy){
        if(distSq(here,stand)>9||++d.slips>3)return end(200,false);
        d.stage=Stage::Go;d.ticks=0;
    }
    if(d.stage==Stage::Go){
        if(++d.ticks>300)return end(200,true);
        if(here!=stand){
            const auto way=combat::nearest(world,here,600,[&](const BlockPos& cell){return cell==stand;},[&](const BlockPos& cell){return disposal::besideLava(world,cell);});
            if(!way)return end(100,true);
            mExecutor.steer(player,sdk::blockCenter(way->first.cell),way->first.jump);return true;
        }
        auto middle=sdk::blockCenter(stand);middle.y=feet.y;
        if(std::hypot(feet.x-middle.x,feet.z-middle.z)>.16f){mExecutor.steer(player,middle,false,false,true);return true;}
        mExecutor.pause(player);d.stage=Stage::Ready;d.ticks=d.idle=mTidyPoll=0;return true;
    }
    if(const int room=inventorypressure::freeSlots(mV13Inventory);room>d.room){d.room=room;d.stale=0;}
    else if(++d.stale>400&&(d.pressing||mInventoryRequired.empty())){ // Something else jumps into every slot that is freed.
        core::attack::keyUp();mDiscard.reset();mPressurePoll=0;return end(2400,true);
    }
    if(busy||d.pressing)d.idle=0;
    else if(++d.idle>16){mTidyPoll=2400;return end(600,false);}
    return false;
}
// On the ground, that is. Half of it back in the bag: then not again for a while, whatever the reason.
bool Bot::thrownForNothing(sdk::Player* player,int count){
    int held=0;for(const auto& slot:mV13Inventory.slots)held+=std::max(0,slot.count);
    auto& t=mThrift;const auto here=standingBlock(player);
    if(!t.thrown||distSq(t.at,here)>64)t={0,held+count,here};
    t.thrown+=count;
    if(t.thrown<40||t.held-held>t.thrown/2){if(t.thrown>=200)t={};return false;}
    t={};return true;
}
// Underground whatever is thrown lands at the feet. Rather up into the open, everything out there, and back to the task.
bool Bot::climbOut(sdk::Player* player){
    if(mClimbs>=2||mTicks<mNextClimb||!player->dimension()||player->dimension()->id()!=0||!Settings::get().getBool("carryOn",true))return false;
    const bool session=!mSupplySession.goal.empty();const auto task=session?std::string{}:currentTask();
    if(!session&&task.empty())return false;
    const auto out=wayUp(World::get(),standingBlock(player),{});if(!out)return false;
    const int climbs=mClimbs+1;stop();mClimbs=climbs;mNextClimb=mTicks+6000;mSupplySession.waitingItem.clear();mClearOut=9000;
    mRescue.next=task;mRescue.to=*out;mRescue.walking=false;
    log("The bag is full; up to the surface to empty it, then on with the task");return true;
}
bool Bot::tickTidy(sdk::Player* player){
    using namespace inventorypressure;
    if(mTidyPoll>0){--mTidyPoll;return false;}
    if(mBurrow)return false;
    if(mDiscard.phase!=Discard::Phase::Idle||!mInventoryRequired.empty())return false;
    const auto waste=wasteHere(player,false);
    if(!mDump&&(waste==Waste::No||mNoThrow>0)){mTidying=false;mTidyPoll=mClearOut>0?0:20;return false;}
    const bool waiting=mMode==Mode::Idle&&((roaming()&&!mSeek.thrown&&!mSeek.settle)||(mRescue.walking&&mClearOut>0));
    const bool standing=mDump&&mDump->stage==Dump::Stage::Ready; // Everything else waits meanwhile.
    if(mClearOut>0&&mRescue.walking&&mMode!=Mode::Idle&&!standing)return false; // Not in the mouth of the tunnel: it has to go back in there.
    if(!waiting&&!standing&&mMode!=Mode::Mine&&mMode!=Mode::Goto&&mMode!=Mode::Explore)return false;
    if(!core::attack::gameplay()||!Settings::get().getBool("discardExcessStone",true)||!Settings::get().getBool("tidyInventory",true))return false;
    if((!standing&&(mPickup||mDirectBreakTarget))||mV21Place||mV12Slot||mV18TorchPos||mTower.left||mEndPhase||mEndTravelling||mPortalReturning||mV26LandingWait>0||mLiquidTicks||
       mV21Combat||mFort||mFlight||!mBlazes.safe||mHunt.pressed||mCast.digging||mCast.sent||mCast.gather>0||mCast.breaking||mCast.job||!mEatItem.empty()||!mEatTransfer.empty()||
       inDeepWater(player))return false; // The next moment will do.
    mTidyPoll=mTidying?0:40; // One stack after the other, without a step in between.
    if(disturbed(player))return false;
    std::string error;if(!refreshV13(player,error))return false;
    const int room=freeSlots(mV13Inventory);
    const auto kept=keptStock(true);const auto* before=kept?&*kept:nullptr;const int scaffold=mSupplySession.goal.empty()?0:24;
    // Seldom, and then all of it: until the next such place the bag has to do.
    if(!mTidying){
        const int freed=loads(mV13Inventory,v21::endBlockTarget,scaffold,before);
        if(freed<(mClearOut>0||room<=5?1:4))return false;
        mTidying=true;
    }
    const std::string wanted=mDump?mDump->wanted:std::string{};
    const auto c=choose(mV13Inventory,wanted,v21::endBlockTarget,scaffold,before);
    if(!mDump&&(c||(room>0&&stored(mV13Inventory,"",v21::endBlockTarget,scaffold,before)))){
        if(beginDump(player,waste,waste==Waste::Open?64:400))return true;
        if(waste!=Waste::Open){mTidying=false;mTidyPoll=100;return false;} // Further on, perhaps.
    }
    if(c){
        mExecutor.pause(player);core::attack::release();
        mV11Primed=false;mV11Warmup=mV11HeldTicks=0;mV12Selected=false;mHuntWeaponReady=false;
        if(!core::attack::selectSlot(c->slot+1)){mTidyPoll=600;return false;}
        mDiscard.reset();mDiscard.tidy=true;mDiscard.candidate=*c;mDiscard.phase=Discard::Phase::Selecting;
        log("Throwing away "+std::to_string(c->count)+" "+c->item);return true;
    }
    if(const auto c=stored(mV13Inventory,wanted,v21::endBlockTarget,scaffold,before);c&&room>0){
        mExecutor.pause(player);core::attack::release();
        mTidyItem=mInventoryRequired=c->item;mEquippingArmor=false;mV37HotbarPhase=0;return true;
    }
    // Not one slot, and the junk is in the rows below: a stack from the hotbar first, or none of it can be got at.
    if(Last last;room<=0&&!mDump&&waste==Waste::Open&&stored(mV13Inventory,wanted,v21::endBlockTarget,scaffold,before)&&pickDiscard(wanted,last)){
        mPressurePoll=0;if(tickInventoryPressure(player,wanted,false))return true;
    }
    if(room>=3)mClimbs=0;
    mTidying=false;mTidyPoll=2400;mClearOut=0;return false;
}
bool Bot::tickInventoryPressure(sdk::Player* player,const std::string& wanted,bool hotbarOnly){
    using namespace inventorypressure;
    using Phase=Discard::Phase;
    // While something is being made nobody else sees to the hole.
    if(mDump&&mDump->seen!=mTicks&&tickDump(player))return true;
    const auto pauseInputs=[&]{
        mExecutor.pause(player);core::attack::release();
        mV11Primed=false;mV11Warmup=mV11HeldTicks=0;
        mV12Selected=false;mHuntWeaponReady=false;
        mEatItem.clear();mEatHeld=false;mEatTicks=0;
    };
    auto manual=[&](const char* reason,bool retryWhenStoneMoves=false){
        pauseInputs();
        if(mDiscard.tidy){core::attack::keyUp();mDiscard.reset();mTidying=false;mTidyPoll=1200;return false;} // No need to stop for that.
mDiscard.waitManually();mDiscard.retryWhenStoneMoves=retryWhenStoneMoves;
        log(std::string("Inventory paused: ")+reason+"; free a slot to continue automatically");
        return true;
    };
    // Something was picked up meanwhile: look at the inventory anew a little later.
    // In a narrow hole everything lands at the player's feet and comes back.
    const auto comesBack=[&]{
        if(mDump)return false;
        if(const auto here=standingBlock(player);!mThrownAt||distSq(*mThrownAt,here)>36){mThrownAt=here;mThrownHere=0;}
        if(mDiscard.tidy||(mThrownHere+=mThrowCramped?10:1)<=200)return false;
        mThrownHere=0;mCrowded=1200;const bool own=!mSupplySession.goal.empty();
        stop();log("What is thrown away comes back here; "+std::string(own?"going where there is more room":"go where there is more room"));
        mSupplySession.waitingItem.clear();mRescue.tries=std::max(mRescue.tries,1);mRescue.still=180;return true;
    };
    // Whatever the reason: a few throws that free nothing are enough, and the task goes on with the bag as it is.
    const auto noMore=[&]{
        core::attack::keyUp();mVain=0;mNoThrow=6000;mDiscard.reset();
        if(mDump)leaveDump(player,6000);
        mTidying=false;mTidyPoll=2400;mClearOut=0;log("What is thrown away does not stay away; going on with the bag as it is");return false;
    };
    const auto again=[&](const char* reason){
        if(mDiscard.tidy&&++mVain>=4)return noMore();
        mThrownHere+=8; // A sign of it.
        if(comesBack())return true;
        const bool tired=++mDiscardSurprises>8;
        if(tired){log(std::string("Making room can wait: ")+reason);mDiscardSurprises=0;}
        mDiscard.reset();mPressurePoll=tired?200:20;return false;
    };
    if(!core::attack::gameplay()){
        if(mDiscard.phase==Phase::Held&&core::attack::keyUp()){mDiscard.phase=Phase::Verify;mDiscard.ticks=0;}
        if(mDiscard.phase!=Phase::Idle)mExecutor.pause(player);
        return mDiscard.phase!=Phase::Idle;
    }
    if(mDiscard.phase==Phase::Held){
        if(core::attack::keyUp()){mDiscard.phase=mDiscard.sent<mDiscard.burst?Phase::Again:Phase::Verify;mDiscard.ticks=0;}
        else if(++mDiscard.ticks==5)log("Waiting to release the drop key; no further drop requested");
        return true;
    }
    if(mDiscard.phase==Phase::Idle&&mPressurePoll>0){--mPressurePoll;return false;}
    if(mDiscard.phase==Phase::Manual&&!core::attack::keyUp()){mExecutor.pause(player);return true;}
    if(mDiscard.phase==Phase::Manual&&mDiscard.ticks>0){--mDiscard.ticks;mExecutor.pause(player);return true;}
    if(mDiscard.tidy&&mDiscard.phase==Phase::Selecting&&disturbed(player)){mDiscard.reset();mTidyPoll=200;return false;}
    if(mDiscard.phase==Phase::Selecting&&++mDiscard.ticks<3)return true;
    if(mDiscard.phase==Phase::Selecting&&mDiscard.turning<40&&core::actions.applyTurnDelta){
        // Down the longest free line, or it comes back at once.
        const auto eye=eyePosition(player->position());const auto rotation=player->rotation();
        if(!mDiscard.heading&&mDump&&mDump->stage==Dump::Stage::Ready){
            mDiscardAim.resetTarget();mDiscard.heading=mDump->place.aim.yaw;mDiscard.pitch=mDump->pitch;mThrowCramped=false;mDiscardHeading.reset();
        }
        if(!mDiscard.heading){
            // Behind the way ahead. After the last throw the eyes no longer look that way.
            float ahead=mDiscardHeading?*mDiscardHeading+180.f:rotation.y;
            if(const auto at=player->position();mGoal&&std::hypot(mGoal->x+.5f-at.x,mGoal->z+.5f-at.z)>2.f)
                ahead=AimController::angles(eye,{mGoal->x+.5f,eye.y,mGoal->z+.5f}).y;
            else if(mClearOut>0&&mRescue.mouth&&distSq(*mRescue.mouth,standingBlock(player))>0)
                ahead=AimController::angles(eye,{mRescue.mouth->x+.5f,eye.y,mRescue.mouth->z+.5f}).y;
            mDiscardAim.resetTarget();mDiscard.heading=ahead+180.f;
            mThrowCramped=true;
            // In the open it has to get past the blocks at the feet as well.
            const bool open=mDiscard.tidy||wasteHere(player,true)==Waste::Open;
            for(float reach=4.f;reach>=(open?3.f:2.f);--reach){
                bool found=false;
                for(const float turn:{180.f,135.f,-135.f,90.f,-90.f,45.f,-45.f,0.f}){ // Rather not in its own way.
                    const auto hit=v18::ray(eye,{0.f,ahead+turn},[](const BlockPos& p){return World::get().canWalkThrough(p);},reach);
                    if(hit.valid||hit.uncertain)continue;
                    if(open){
                        const auto low=v18::ray({eye.x,eye.y-1.2f,eye.z},{0.f,ahead+turn},[](const BlockPos& p){return World::get().canWalkThrough(p);},reach);
                        if(low.valid||low.uncertain)continue;
                    }
                    mDiscard.heading=ahead+turn;found=true;mThrowCramped=false;break;
                }
                if(found)break;
            }
            if(mDiscard.tidy&&mThrowCramped){mDiscard.reset();mTidyPoll=100;return false;} // It would only come back; there is time.
            mDiscardHeading=mDiscard.heading;
        }
        ++mDiscard.turning;
        const auto aim=mDiscardAim.tick(rotation,{mDiscard.pitch,*mDiscard.heading},mDump?2.f:4.f);
        if(aim.state==AimController::State::Turning){
            if(aim.delta.x||aim.delta.y)core::actions.applyTurnDelta(player,aim.delta);
            return true;
        }
        mDiscard.turning=40;
    }
    if(mDiscard.phase==Phase::Verify&&++mDiscard.ticks<4)return true;
    std::string error;
    if(mDiscard.phase==Phase::Again){ // Still the same slot with the same thing in it.
        const auto& slots=mV13Inventory.slots;
        if(refreshV13(player,error)&&mV13Inventory.selectedSlot==mDiscard.candidate.slot&&slots[mDiscard.candidate.slot].item==mDiscard.candidate.item&&
           slots[mDiscard.candidate.slot].count>0&&core::attack::keyDown('Q')){++mDiscard.sent;++mDiscard.attempts;mDiscard.phase=Phase::Held;}
        else{mDiscard.phase=Phase::Verify;mDiscard.ticks=0;}
        return true;
    }
    if(!refreshV13(player,error)){
        if(mDiscard.phase==Phase::Manual){mDiscard.ticks=19;return true;}
        return manual("inventory read unavailable");
    }
    const auto& bag=mV13Inventory;
    if(mDiscard.phase==Phase::Verify){
        const auto outcome=mDiscard.verify(bag);
        if(outcome==Discard::Outcome::Pending){
            if(mDiscard.ticks<12)return true;
            if(mDiscard.whole&&mStackDrops==0&&++mStackMisses>=2){mStackDrops=-1;log("Ctrl+Q throws nothing here; one at a time");}
            return again("Q did not drop the selected stone"); // Or another one was picked up in the same moment.
        }
        if(outcome==Discard::Outcome::Changed)return again("inventory changed while dropping stone");
        if(mDiscard.gone(bag)<(mDiscard.whole?mDiscard.candidate.count:mDiscard.sent)&&mDiscard.ticks<10)return true;
        if(mDiscard.whole){
            const int gone=mDiscard.gone(bag);
            if(gone>=mDiscard.candidate.count){if(mStackDrops==0)log("Ctrl+Q throws the whole stack");mStackDrops=1;mStackMisses=0;}
            else if(gone==1&&++mStackMisses>=2){mStackDrops=-1;log("Ctrl+Q throws only one; one at a time");}
            mDiscard.sent=std::max(1,gone);mDiscard.whole=false;
        }
        if(mDump&&!mDump->proven){
            if(mDiscard.ticks<26)return true; // It is still flying.
            if(dumpMissed(player)){
                if(!mDump){mDiscard.reset();mPressurePoll=20;return false;}
                mDiscard.heading.reset();mDiscard.turning=0;
            }
        }
        mDiscard.proven=(!mDump||mDump->proven)&&mDiscard.gone(bag)>=mDiscard.sent; // Otherwise one at a time again.
        mDiscardPlace=standingBlock(player);
        if(!mDump&&mDiscard.heading&&!mThrowCramped){
            const float yaw=*mDiscard.heading*3.14159265f/180.f;const auto& from=*mDiscardPlace;
            const BlockPos at{from.x-int(std::lround(std::sin(yaw)*3)),from.y,from.z+int(std::lround(std::cos(yaw)*3))};
            if(std::none_of(mHeaps.begin(),mHeaps.end(),[&](const auto& old){return distSq(old,at)<=2;})){if(mHeaps.size()>=16)mHeaps.erase(mHeaps.begin());mHeaps.push_back(at);}
        }
        if(thrownForNothing(player,mDiscard.sent)&&!(mDump&&mDump->pressing)){
            if(mDiscard.tidy)return noMore();
            mThrownHere=1000; // Somewhere else, then.
        }
        if(comesBack())return true;
        mDiscard.candidate.count=bag.slots[mDiscard.candidate.slot].count;
        mDiscard.phase=Phase::Selecting;
        mDiscard.ticks=3;
    }
    if(mDiscard.tidy&&bag.slots[mDiscard.candidate.slot].count<=0){mVain=0;mDiscard.reset();mDiscardSurprises=0;mTidyPoll=0;mExecutor.pause(player);return true;} // The next stack without a step in between.
    // Once a compatible stack or slot is available, no throw is necessary.
    const bool collected=!hotbarOnly&&mMode==Mode::Mine&&mPickup&&mPickupBaseline>=0&&
                          v12::quantity(bag.stock,wanted)>mPickupBaseline;
    if(!mDiscard.tidy&&(collected||(mV20Wait&&mV20Wait->action=="hunt"&&!hotbarOnly&&v12::quantity(bag.stock,wanted)>=mV20Expected)||
       (hotbarOnly&&v13::inventoryRoom(bag))||hasRoom(bag,wanted,hotbarOnly))){
        if(mDiscard.phase!=Phase::Idle)log("Inventory space verified; continuing the current task");
        if(mDump||(mDiscard.phase!=Phase::Idle&&!mDiscard.tidy&&wasteHere(player,true)==Waste::Open)){ // The rest of it, now that the bot stands here.
            if(mDump)mDump->pressing=false;
            else mClearOut=std::max(mClearOut,1200);
            mTidying=true;mTidyPoll=0;
        }
        mDiscard.reset();mDiscardSurprises=mThrownHere=0;mPressurePoll=15;return false;
    }
    // Use one verified storage transfer before spending any blocks. The transfer
    // tick owns the screen until it has confirmed the freed slot and item counts.
    if((mDiscard.phase==Phase::Idle || mDiscard.phase==Phase::Manual) &&
       !v13::mergeableHotbarStack(bag).empty()){
        mDiscard.reset();
        if(hotbarOnly)return false;
        pauseInputs();mPreparingPickupRoom=true;mInventoryRequired=wanted;
        mEquippingArmor=false;mV37HotbarPhase=0;
        log("Merging a hotbar stack to make room for "+wanted);
        return true;
    }
    const bool enabled=Settings::get().getBool("discardExcessStone",true);
    const int reserve=v21::endBlockTarget;
    const int scaffold=mSupplySession.goal.empty()?0:24;
    const auto owned=keptStock();const auto* kept=owned?&*owned:nullptr;
    if(mDiscard.phase==Phase::Manual){
        if(Last last;!mDiscard.retryWhenStoneMoves||!enabled||!pickDiscard(wanted,last)){
            mDiscard.ticks=19;mExecutor.pause(player);return true;
        }
        mDiscard.reset();
    }
    if(!enabled)return manual("automatic stone disposal is disabled");
    if(mDiscard.phase==Phase::Idle){
        Last last;const auto candidate=pickDiscard(wanted,last);
        if(!candidate)return manual("nothing on the hotbar can be thrown away safely",true);
        // Beside a table or a furnace only right here.
        if(!mDump){
            const auto waste=wasteHere(player,true);
            if(beginDump(player,waste,mCraftRecipeItem.empty()&&mV22Phase<=0?400:4)){mDump->wanted=wanted;mDump->hotbarOnly=hotbarOnly;mDump->pressing=true;return true;}
            if(waste!=Waste::Open&&climbOut(player))return true;
        }
        pauseInputs();
        if(!core::attack::selectSlot(candidate->slot+1))return manual("could not select the stone slot");
        mDiscard.candidate=*candidate;mDiscard.last=last;mDiscard.phase=Phase::Selecting;mDiscard.ticks=0;
        log("Inventory full; making room with excess "+candidate->item);
        return true;
    }
    if(mDiscard.attempts>=90||bag.selectedSlot!=mDiscard.candidate.slot||
       !permits(bag,mDiscard.candidate,mDiscard.tidy?std::string{}:wanted,reserve,scaffold,kept,mDiscard.last))
        return mDiscard.attempts>=90?manual("stone slot or reserve no longer matches"):again("stone slot or reserve no longer matches");
    mDiscard.before=bag.stock;
    // Q is the default Bedrock drop binding. Verify before every key-down and
    // again afterward. Do not assume a key-down created space.
    // Ctrl+Q throws the whole stack. Whether it does so here shows the first time.
    mDiscard.whole=(mDiscard.proven||(!mDump&&mStackDrops>0))&&mDiscard.candidate.count>1&&mStackDrops>=0&&Settings::get().getBool("dropStacks",true);
    if(mDiscard.whole&&!mDiscard.control){
        if(!core::attack::controlDown())return manual("drop key unavailable");
        mDiscard.control=true;return true;
    }
    mDiscard.control=false;
    beginDebrisWatch(player);
    if(!(mDiscard.whole?core::attack::keyWithControl('Q'):core::attack::keyDown('Q'))){
        if(mDiscard.whole){core::attack::keyUp();return again("the stack could not be thrown");}
        return manual("drop key unavailable");
    }
    ++mDiscard.attempts;mDiscard.phase=Phase::Held;
    mDiscard.sent=1;mDiscard.burst=mDiscard.proven&&!mDiscard.whole?std::clamp(mDiscard.candidate.count,1,mDump?64:12):1;
    return true;
}

bool Bot::tickEating(sdk::Player* player){
    if(!player||!core::attack::gameplay()||!mV13Live||mV21Combat||mV21Place||mV37HotbarPhase||(mBurrow&&mBurrow->stage!=Burrow::Stage::Rest)||(mRest<=0&&(mV21CraftPhase>0||mV22Phase>0))||(mV20Wait&&mV20Wait->action=="portal"&&!mPortalReturning&&mRest<=0)){
        if(!mEatItem.empty()){core::attack::releaseUse();mEatItem.clear();mEatTicks=0;mEatHeld=false;mEatCooldown=100;}
        return false;
    }
    if(mEatItem.empty()){
        if(mEatCooldown>0){--mEatCooldown;return false;}
        mEatCooldown=20;
        if(!sheltered(player)&&beset(player,6.f))return false; // First things first.
        const auto foodLevel=core::hunger(player);
        const int healing=mHealTicks>0?this->healing(player):v12::Unhurt; // After a fight without a scratch there is nothing to heal.
        if(!foodLevel || *foodLevel>(healing?17:14))return false;
        std::string error;if(!refreshV13(player,error))return false;
        // A meal is optional: only what is of no use on the hotbar gives way to it.
        const bool place=v13::hotbarRoom(mV13Inventory)||(v13::inventoryRoom(mV13Inventory)&&!v13::mealSpare(mV13Inventory).empty());
        const auto meal=v12::chooseMeal(mV13Inventory.stock,mV12Hotbar,*foodLevel,place,healing,starving(player));
        if(meal.item.empty())return false;
        if(!meal.slot){
            mEatTransfer=mInventoryRequired=meal.item;mEquippingArmor=false;mV37HotbarPhase=0;mEatCooldown=20;
            return true;
        }
        mEatItem=meal.item;
        mEatBefore=v12::quantity(mV13Inventory.stock,mEatItem);mEatTicks=0;mEatHeld=false;mEatAim.resetTarget();
        mExecutor.pause(player);core::attack::release();
        // A selected meal invalidates the cached tool/sword even if eating is interrupted.
        mV12Selected=false;mHuntWeaponReady=false;mBlazes.held=0;
        if(!core::attack::selectSlot(meal.slot)){mEatItem.clear();return false;}
        return true;
    }
    mExecutor.pause(player);
    if(++mEatTicks%5==0&&!sheltered(player)&&beset(player,3.5f)){
        core::attack::releaseUse();mEatItem.clear();mEatTicks=0;mEatHeld=false;mV12Selected=false;mHuntWeaponReady=false;mEatCooldown=20;return false;
    }
    if(!mEatHeld){
        if(mEatTicks<5)return true;
        const auto eye=eyePosition(player->position());const auto rotation=player->rotation();
        const auto ahead=[&](const sdk::Vec2& to){ // Of what the item in the hand would be used on.
            const auto& world=World::get();const auto start=feetBlock(eye);
            return v18::ray(eye,to,[&](const BlockPos& p){
                const auto c=world.classify(p);
                return c==World::Class::Air||(p==start&&c==World::Class::Passable)||letsFoodUseThrough(terrain14::name(world,p));
            });
        };
        const auto hit=ahead(rotation);
        const auto safeToEat=[&](const v18::Hit& target){
            return permitsFoodUse(target.valid,target.uncertain,target.valid?terrain14::name(World::get(),target.pos):std::string_view{});
        };
        if(!safeToEat(hit)){
            if(mEatTicks>60){mEatItem.clear();mEatCooldown=100;return true;}
            for(float yaw:{0.f,60.f,-60.f,120.f,-120.f,180.f}){
                sdk::Vec2 candidate{-15.f,rotation.y+yaw};const auto other=ahead(candidate);
                if(!safeToEat(other))continue;
                auto aim=mEatAim.tick(rotation,candidate);
                if(aim.state==AimController::State::Failed||!core::actions.applyTurnDelta){mEatItem.clear();return true;}
                if(aim.delta.x||aim.delta.y)core::actions.applyTurnDelta(player,aim.delta);return true;
            }
            return true;
        }
        const auto current=core::hunger(player);
        const int healing=mHealTicks>0?this->healing(player):v12::Unhurt;
        std::string error;
        if(!current || !(v12::usableCookedFood(mEatItem,*current,healing)||v12::rawMeal(mEatItem,*current,starving(player))||v12::foulMeal(mEatItem,*current,healing)) || !refreshV13(player,error) || !v13::holding(mV13Inventory,mEatItem)){
            mEatItem.clear();
            mV12Selected=false;
            mHuntWeaponReady=false;
            return false;
        }
        if(!core::attack::pressUse()){mEatItem.clear();return false;}
        mEatCooldown=60;mEatHeld=true;mEatTicks=0;return true;
    }
    if(mEatTicks<35)return true;
    core::attack::releaseUse();std::string error;
    if(refreshV13(player,error)&&v12::quantity(mV13Inventory.stock,mEatItem)<mEatBefore){
        const bool raw=v12::rawMeat(mEatItem);
        log(v12::cookedMeat(mEatItem)?"Cooked food consumption verified":raw?"Raw meat eaten; nothing better left":"Eaten: "+mEatItem);
        if(!raw)mEatCooldown=5; // One is seldom enough.
    }
    mEatItem.clear();mEatTicks=0;mEatHeld=false;mV12Selected=false;mHuntWeaponReady=false;return true;
}
// Whatever brought a preparation to a halt: the player would walk a little and use
// `resume`. Eight times without any gain in between, then it is for them to decide.
bool Bot::tickDeath(sdk::Player* player,int dimension){
    auto& f=mFall;const auto health=core::health(player);
    if(!f.dead){
        if(!health||*health>0.f){
            f.zero=0;
            if(mTicks%40==0&&mV13Live&&!f.fetching)mPrecious=inventorypressure::precious(mV13Inventory.stock)||std::any_of(mVerifiedArmor.begin(),mVerifiedArmor.end(),[](const auto& piece){return piece.second>0;});
            return false;
        }
        if((mHealthSeen<=0.f&&!f.zero)||++f.zero<3)return false; // It was alive a moment ago, and it is no slip of the reading.
        std::string task;
        if(mV20Wait&&mV20Wait->action=="dragon")task=mDragon.exit?"dragon exit":"dragon";
        else if(mV20Wait&&mV20Wait->action=="seek")task="stronghold";
        else if(mV20Wait&&mV20Wait->action=="portal"&&mPortalWantedDimension==2)task=mEndEnter?"enterend":"stronghold";
        else if(!mRescue.next.empty())task=mRescue.next;
        const bool busy=mMode!=Mode::Idle||mV20Wait||f.fetching||!task.empty()||(!mSupplySession.goal.empty()&&!mSupplySession.paused);
        const auto feet=standingBlock(player);auto& world=World::get();
        const bool burnt=feet.y<=-64||(dimension==2&&feet.y<20)||(world.refresh(player->dimension()->blockSource())&&terrain14::name(world,feet)=="lava");
        const auto old=f;const bool again=old.fetching&&old.place&&!old.errand;
        const bool cheap=again?old.cheap:!mPrecious;
        if(old.arming)mSupplySession=old.session;
        stop();f={};f.dead=true;f.cheap=cheap;mVerifiedArmor.clear();mWornSeen=false;mRescue={};mHealthSeen=0;
        if(busy&&Settings::get().getBool("carryOn",true)){
            f.next=again?old.next:task;f.tries=again?old.tries+1:0;f.dimension=again?old.dimension:dimension;
            // On the way back there is nothing new to lose.
            if(again)f.place=old.place;else if(!burnt)f.place=feet;
            if(f.tries>=2)f.place.reset();
            f.open=again?old.open:dimension==0&&world.refresh(player->dimension()->blockSource())&&openToSky(world,swim::surface(world,feet,24).value_or(feet));
            f.fetching=true;
        }
        log("You died at "+std::to_string(feet.x)+" "+std::to_string(feet.y)+" "+std::to_string(feet.z)+(!f.fetching?"":f.place?"; press Respawn and the bot goes back for your things":"; press Respawn and the bot starts over"));
    }
    core::attack::release();core::attack::releaseUse();mExecutor.pause(player);
    if(!health||*health<=0.f||!core::attack::gameplay())return true;
    f.dead=false;f.zero=0;mNoBurrow=0;mHealthSeen=*health;mLastTickPosition.reset();mTrail.clear();mDangers.clear();mNests.clear();
    return false;
}
// Whoever dies in a lake leaves everything drifting on it: no path leads there, but it can be swum to.
std::optional<sdk::Vec3> Bot::afloat(sdk::Player* player,const BlockPos& around)const{
    if(!sdk::nearbyAvailable())return {};
    const auto& world=World::get();const sdk::NearbyActors actors(player,{14.f,8.f,14.f},64);
    if(!actors.begin||actors.end<actors.begin||actors.end-actors.begin>256)return {};
    const auto me=player->position();std::optional<sdk::Vec3> best;float least=1e9f;
    for(auto it=actors.begin;it!=actors.end;++it){
        if(!it->mActor)continue;
        const auto at=static_cast<sdk::Actor*>(it->mActor)->position();
        if(!usablePlayerPosition(at)||thrownAway(it->mActor,at))continue;
        const auto cell=feetBlock(at);const auto top=swim::surface(world,cell);
        if(!top||std::hypot(float(cell.x-around.x),float(cell.z-around.z))>16.f||
           std::any_of(mFall.left.begin(),mFall.left.end(),[&](const auto& p){return distSq(p,cell)<=2;}))continue;
        if(const float d=std::hypot(at.x-me.x,at.z-me.z);d<least){least=d;best=at;}
    }
    return best;
}
// Back to where the player died, and pick up what lies there.
bool Bot::tickFall(sdk::Player* player){
    auto& f=mFall;
    if(!f.fetching)return false;
    if(f.arming){
        if(!mSupplySession.goal.empty()&&!mSupplySession.paused&&++f.armTicks<2400)return false;
        stop();f.arming=false;mSupplySession=f.session;mSupplySession.paused=true;
    }
    if(mMode!=Mode::Idle||mV20Wait||!mInventoryRequired.empty()){f.still=0;f.afloat.reset();return false;}
    if(!mV13Live||!core::attack::gameplay()||!player->dimension()||!World::get().refresh(player->dimension()->blockSource()))return true;
    if(f.afloat&&f.place){
        if(f.swum++%5==0){
            const auto old=*f.afloat;f.afloat=afloat(player,*f.place);
            if(f.afloat&&std::hypot(f.afloat->x-old.x,f.afloat->z-old.z)>1.5f)f.swum=1;
        }
        if(f.afloat&&f.swum>200){f.left.push_back(feetBlock(*f.afloat));f.swum=0;}
        if(f.afloat){mExecutor.steer(player,*f.afloat,true);f.still=0;return true;}
        mExecutor.pause(player);
    }
    if(++f.still<20)return true;
    f.still=0;
    const auto run=[&](const std::string& command){
        mV13CommandPlayer=player;
        try{for(const auto& line:executeCommand(command))log(line);}catch(const std::exception& e){stop();log(std::string("V11 command error: ")+e.what());}
        mV13CommandPlayer=nullptr;
    };
    const auto idle=[&]{return mMode==Mode::Idle&&!mV20Wait&&mSupplySession.goal.empty();};
    const auto done=[&](const std::string& what){
        auto next=f.next;const bool bare=!f.errand&&mV13Inventory.stock.size()<=2;f={};mRescue={};
        // With empty hands neither the stronghold nor the dragon makes sense: from the start, less what is done already.
        if(!next.empty()&&(bare||next=="dragon exit"||next=="dragon"))next=mBeat?"beatgame":"";
        if(next=="beatgame")mSupplySession.clear();
        const bool on=!next.empty()||!mSupplySession.goal.empty();
        log(on?what:what.substr(0,what.find("; going on")));
        run(!next.empty()?next:!mSupplySession.goal.empty()?"resume":mBeat?"beatgame":"stop"); // A stop would end the whole game, too.
        if(mBeat&&idle())run("beatgame"); // The eyes are gone, say: get them again.
        return true;
    };
    std::string error;if(!refreshV13(player,error))return true;
    if(!f.errand&&!f.last&&!f.armed&&f.tries==0&&mV13Inventory.stock.size()>2)return done("Your things are still with you; going on"); // keepInventory
    if(!f.place)return done("Nothing to go back for; going on from what there is");
    const int dimension=player->dimension()->id();
    const auto feet=standingBlock(player);const auto lake=swim::surface(World::get(),*f.place,24);const auto spot=lake?*lake:restingCell(*f.place);
    // Stone tools are made again in less time, and whoever won there is still about.
    if(!f.errand&&f.cheap&&(dimension!=f.dimension||distSq(feet,spot)>24*24))return done("Nothing of value was lost; going on from what there is");
    // At night the surface is full of archers, and without armor every second walk back ended like the one before.
    // What lies close by is fetched at once: there may be armor in it.
    const bool near=dimension==f.dimension&&distSq(feet,spot)<=32*32;
    if(!f.errand&&dimension==0&&mNight.dark()&&!near&&f.nights<3&&!armored(player)){
        if(!mNoBurrow&&f.hiding<10){ // Looked at once a second.
            if(!f.hiding++)log("Night, and no armor: waiting for the day before going back for your things");
            mHide=Until::Day;return false;
        }
        mHide=Until::No; // Nowhere to dig in: first the tools, which lead to another place.
    }else if(f.hiding){++f.nights;f.hiding=0;}
    // With bare hands every stone on the way takes eight seconds, and any monster is too much.
    if(!f.errand&&dimension==0&&f.armed<2&&(f.dimension!=0||spot.y<feet.y-10||std::hypot(spot.x-feet.x,spot.z-feet.z)>96)){
        const bool pick=f.armed++==0;
        if(v12::availableTier(mV12Hotbar,mV13Inventory.stock,pick?"pickaxe":"sword")<1){
            if(pick)log("A few tools first; then back for your things");
            f.session=mSupplySession;f.arming=true;f.armTicks=0;
            mSupplySession.start(pick?"stone_pickaxe":"stone_sword",1,64);return true;
        }
    }
    if(dimension!=f.dimension){
        if(f.dimension!=1||dimension!=0||!mPortalBookmarks[0]||++f.walks>4)return done("No way back to your things; going on without them");
        log("Going back through the portal for your things");f.last=*f.place;run("enternether");return true;
    }
    if(std::max({std::abs(feet.x-spot.x),std::abs(feet.y-spot.y),std::abs(feet.z-spot.z)})>(f.errand?2:6)){
        // Through the caves the way is full of monsters, and it ends below the place.
        const bool roof=!openToSky(World::get(),feet); // Or only in the pit that it dug for its stone.
        if(f.open&&dimension==0&&f.rises<2&&distSq(feet,spot)>32*32)if(const auto out=wayUp(World::get(),feet,roof?std::vector<BlockPos>{}:std::vector{feet});out&&out->y>feet.y+3){
            ++f.rises;log("Up to the surface first");f.last=*out;run("goto "+std::to_string(out->x)+" "+std::to_string(out->y)+" "+std::to_string(out->z));return true;
        }
        if(++f.walks>4)return done("Cannot get back to your things; going on without them");
        log((f.errand?"On the way to ":"Going back for your things at ")+std::to_string(spot.x)+" "+std::to_string(spot.y)+" "+std::to_string(spot.z));
        f.last=spot;run("goto "+std::to_string(spot.x)+" "+std::to_string(spot.y)+" "+std::to_string(spot.z));return true;
    }
    if(f.errand)return done("There");
    mLostDrops=f.left;
    if(f.left.size()<24)if(const auto drop=afloat(player,spot)){if(f.still==0&&!f.afloat)log("They drift on the water; swimming there");f.afloat=drop;f.swum=0;return true;}
    if(const auto drop=observedDrop(player,spot);drop&&f.left.size()<12){
        const auto cell=restingCell(feetBlock(*drop));
        if(f.last&&*f.last==cell)f.left.push_back(cell); // Been there: that one cannot be had.
        f.last=cell;beginMovementTask();mMode=Mode::Goto;mGoal=Goal{Goal::Type::Near,cell.x,cell.y-1,cell.z,1};
        return true;
    }
    return done(v12::quantity(mV13Inventory.stock,"cobblestone")||mV13Inventory.stock.size()>1?"Your things are back; going on":"Nothing left there; going on from what there is");
}
// Whatever the reason: a task that neither moves nor says anything for two minutes is taken up anew.
bool Bot::tickStandstill(sdk::Player* player){
    const bool busy=(!mSupplySession.goal.empty()&&!mSupplySession.paused)||(mBeat&&mV20Wait);
    const bool waits=(mHide!=Until::No&&mBurrow)||(mV20Wait&&(mV20Wait->action=="smelt"||mV20Wait->action=="obtain"||mV20Wait->action=="dragon"));
    const auto here=standingBlock(player);
    if(!busy||waits||!core::attack::gameplay()||!Settings::get().getBool("carryOn",true)||!mStillAt||distSq(here,*mStillAt)>36||mLogged!=mStillLogged){
        mStillAt=here;mStillLogged=mLogged;mStillTicks=0;return false;
    }
    if(++mStillTicks<(mFort||mBurrow?9600:2400))return false; // The shelter near the blazes has its own patience.
    mStillTicks=0;std::string next;
    if(mV20Wait&&mV20Wait->action=="seek")next="stronghold";
    else if(mV20Wait&&mV20Wait->action=="portal"&&mPortalWantedDimension==2)next=mEndEnter||mEndOpenAt?"enterend":"stronghold";
    const auto rescue=mRescue;stop();mRescue=rescue;mRescue.next=next;mRescue.walking=false;mRescue.still=180;
    mSupplySession.waitingItem.clear();log("Nothing has happened here for two minutes");return true;
}
bool Bot::tickRescue(sdk::Player* player){
    auto& r=mRescue;
    if(!mV13Live||!core::attack::gameplay()||!Settings::get().getBool("carryOn",true))return false;
    const auto run=[&](const std::string& command){
        mV13CommandPlayer=player;const auto owned=mOwnedBefore; // Still the same task: what was dug since is not the player's own.
        try{for(const auto& line:executeCommand(command))log(line);}catch(const std::exception& e){stop();log(std::string("V11 command error: ")+e.what());}
        mV13CommandPlayer=nullptr;if(owned)mOwnedBefore=owned;
    };
    const auto go=[&](const std::string& next){
        run(next.empty()?"resume":next);
        if(mBeat&&!next.empty()&&mMode==Mode::Idle&&!mV20Wait&&mSupplySession.goal.empty())run("beatgame"); // Something is missing for it now.
    };
    if(r.walking){
        if(mClearOut>0&&!r.mouth)if(const auto here=standingBlock(player);openToSky(World::get(),here))r.mouth=here;
        if(mMode!=Mode::Idle){
            if(++r.still<(mClearOut>0?6000:1200)||mV21Combat||mV12Fight||mV12Slot)return false;
            core::attack::release();resetV21Place();endHuntLeg(player); // Far enough. No task begins while another walk is under way.
        }
        // Came up to empty the bag: that first, and all of it.
        if(mMode==Mode::Idle&&mClearOut>0&&wasteHere(player,false)==Waste::Open&&r.clearing<1200){if(!r.clearing++)mTidyPoll=0;return false;}
        r.walking=false;r.still=r.clearing=0;r.mouth.reset();
        const auto next=std::exchange(r.next,{});go(next);return true;
    }
    if(r.off||mMode!=Mode::Idle||mV20Wait||!mInventoryRequired.empty()||(r.next.empty()&&(mSupplySession.goal.empty()||!mSupplySession.paused))){r.still=0;return false;}
    if(r.to){
        const auto to=*std::exchange(r.to,{});const auto next=r.next;
        run("goto "+std::to_string(to.x)+" "+std::to_string(to.y)+" "+std::to_string(to.z));
        r.next=next;r.walking=true;r.still=0;return true;
    }
    if(r.tries>=8||++r.still<200)return false;
    r.still=0;
    if(++r.tries==8){log("Cannot get on without help; put right what the last messages say and use resume");return false;}
    if(r.tries==1){log("Trying that again");const auto next=std::exchange(r.next,{});go(next);return true;}
    r.heading=(r.heading+3)&7;const auto here=standingBlock(player);const int far=kHeadings[r.heading][0]&&kHeadings[r.heading][1]?16:22;
    log("Trying that again in another place, "+std::to_string(r.tries)+" of 7");
    const auto next=r.next;
    // Where things lie about, whatever is thrown away is replaced at once, so no tool can be got out: back the way it came, which takes none.
    std::optional<BlockPos> back;
    if(mCrowded>0&&!mTrail.empty()){back=mTrail.back(2);if(!back)back=mTrail.origin();if(distSq(*back,here)<64)back.reset();}
    if(back)run("goto "+std::to_string(back->x)+" "+std::to_string(back->y)+" "+std::to_string(back->z));
    else run("goto "+std::to_string(here.x+kHeadings[r.heading][0]*far)+" "+std::to_string(here.z+kHeadings[r.heading][1]*far));
    r.next=next;r.walking=true;return true;
}
bool Bot::fallBackEndPearls(sdk::Player* player){
    if(!player||!player->dimension()||player->dimension()->id()!=1||mSupplySession.goal!="end_prep"||
       mSupplySession.endPearlsOverworld||!mV20Wait||mV20Wait->action!="hunt"||mV20Wait->item!="ender_pearl"||
       !mPortalBookmarks[1]||v21::endIngredients(mV13Inventory.stock).rodsNeeded>
             v12::quantity(mV13Inventory.stock,"blaze_rod"))return false;
    const int steps=mV19SupplyBatches;
    stop();mSupplySession.progress(steps);mSupplySession.endPearlsOverworld=true;
    log("End prep: Nether pearl search exhausted; returning through the recorded portal");
    return true;
}

// ----- Obsidian -----

static constexpr int kCastPatience=36000; // half an hour
// Water and lava seen in passing, for later.
void Bot::sampleLiquids(sdk::Player* player){
    if(!player||!player->dimension()||player->dimension()->id()!=0)return;
    const auto& world=World::get();const auto here=standingBlock(player);
    for(int left=mV20Wait&&mV20Wait->action=="cast"?1024:64;left>0;--left){ // While looking for some: every cell in sight.
        const auto r=mLookout();
        const BlockPos p{here.x+int(r%47)-23,here.y+int(r/47%21)-10,here.z+int(r/987%47)-23};
        if(const auto klass=world.classify(p);klass!=World::Class::Liquid&&klass!=World::Class::Dangerous)continue;
        const auto name=terrain14::name(world,p);const bool lava=name=="lava";
        if((!lava&&name!="water")||!foundry::surface(world,p,name))continue;
        auto& seen=lava?mLavaSeen:mWaterSeen;
        const auto near=[&](const auto& old){return distSq(old,p)<=12*12;};
        if(std::any_of(seen.begin(),seen.end(),near)||std::any_of(mCast.badPools.begin(),mCast.badPools.end(),near))continue;
        if(mSprings.flow(world,p))continue;
        auto cells=foundry::surfaces(world,p,name,4,0);
        std::erase_if(cells,[&](const auto& q){return mSprings.flow(world,q);});
        // Lava that only ran there is of no use, however much of the floor it covers.
        if(int(cells.size())<(lava?foundry::kLavaPool:foundry::kWaterPool)||(lava&&std::none_of(cells.begin(),cells.end(),[&](const auto& q){return mSprings.sure(world,q);})))continue;
        if(seen.size()>=32)seen.erase(seen.begin());
        seen.push_back(p);
    }
}
static bool about(const BlockPos& a,const BlockPos& b,int r){return std::max({std::abs(a.x-b.x),std::abs(a.y-b.y),std::abs(a.z-b.z)})<=r;}
static std::optional<BlockPos> closest(const std::vector<BlockPos>& list,const BlockPos& to,double within=1e6){
    std::optional<BlockPos> best;double least=within*within;
    for(const auto& p:list)if(const double d=distSq(p,to);d<=least){least=d;best=p;}
    return best;
}
bool Bot::pauseCast(const std::string& why){stop();log("Obsidian paused: "+why);return true;}
void Bot::beginCastLeg(sdk::Player* player,const Goal& goal,Cast::Leg leg){
    mCast.leg=leg;mCast.job.reset();mCast.dug.reset();mCast.filling.reset();mCast.digging=mCast.sent=mCast.breaking=false;mCast.ticks=mCast.wait=0;
    core::attack::releaseUse();beginHuntLeg(player,goal,Hunt::Leg::Search);
}
// On the way somewhere. True when the walk ended here.
bool Bot::tickCastLeg(sdk::Player* player){
    auto& c=mCast;auto& leg=mHunt;
    if(!mGoal){endHuntLeg(player);return true;}
    if(++c.clock>kCastPatience)return pauseCast("it takes too long; go near lava and use resume");
    const auto here=standingBlock(player);
    if(c.leg==Cast::Leg::Search&&closest(c.lava?mLavaSeen:mWaterSeen,here,40)){endHuntLeg(player);return true;}
    if(++leg.legTicks%10||mDirectBreakTarget||mV21Place||mV21Combat||mV26LandingWait>0)return false;
    const double left=mGoal->heuristic(here);
    if(leg.legTicks==10||left<leg.nearest-1){leg.nearest=left;leg.stall=0;}
    else if(++leg.stall>30)return recoverCastRoute(player,"not getting closer");
    return false;
}
bool Bot::recoverCastRoute(sdk::Player* player,const std::string& reason){
    if(!mHuntTravelling||!mV20Wait||mV20Wait->action!="cast"||!mGoal)return false;
    auto& c=mCast;const auto goal=*mGoal;const BlockPos at{goal.x,goal.y,goal.z};
    core::attack::release();resetV21Place();endHuntLeg(player);
    if(++c.failures>24)return pauseCast("no way to get anywhere from here; go near lava and use resume");
    const auto forget=[&](std::vector<BlockPos>& list){if(const auto p=closest(list,at)){c.badPools.push_back(*p);std::erase(list,*p);}};
    switch(c.leg){
    case Cast::Leg::Search:c.visited.push_back(at);break;
    case Cast::Leg::Water:forget(mWaterSeen);break;
    case Cast::Leg::Lava:forget(mLavaSeen);break;
    case Cast::Leg::Stand:c.badStands.insert(c.badStands.end(),goal.cells.begin(),goal.cells.end());break;
    case Cast::Leg::Shop:if(mForge)c.badSites.push_back(mForge->stand);mForge.reset();break;
    }
    log("Obsidian: trying something else, "+reason);return true;
}
// Lava lies deep down, water on the surface. Whatever comes into sight is noticed on the way.
void Bot::searchLiquid(sdk::Player* player,bool lava){
    auto& c=mCast;const auto& world=World::get();const auto here=standingBlock(player);c.lava=lava;
    if(c.look<30){++c.look;mExecutor.pause(player);return;} // First a look around from here.
    c.look=0;
    if(++c.searches>48){pauseCast(std::string("no ")+(lava?"lava":"water")+" found; go near some and use resume");return;}
    static constexpr int dirs[8][2]={{1,0},{0,1},{-1,0},{0,-1},{1,1},{-1,1},{-1,-1},{1,-1}};
    bool covered=false;
    for(int up=2;up<=48&&!covered;++up)covered=terrain14::natural(terrain14::name(world,{here.x,here.y+up,here.z}))&&!terrain14::leaves(terrain14::name(world,{here.x,here.y+up,here.z}));
    const bool down=lava&&here.y>-52,up=!lava&&covered&&here.y<60;
    const int reach=down||up?8:lava?24:40;
    BlockPos to=here;double best=-1;
    for(int i=0;i<8;++i){
        const auto& d=dirs[(c.searches+i)%8];const BlockPos p{here.x+d[0]*reach,here.y,here.z+d[1]*reach};
        double nearest=1e30;for(const auto& old:c.visited)nearest=std::min(nearest,std::hypot(double(p.x-old.x),double(p.z-old.z)));
        if(nearest>best){best=nearest;to=p;}
    }
    Goal goal{Goal::Type::XZ,to.x,0,to.z};
    if(down)goal={Goal::Type::Near,to.x,std::max(-53,here.y-8),to.z,2,{}};
    else if(up){
        to.y=here.y+8;
        while(to.y>here.y+2&&world.canWalkThrough(to)&&world.canWalkThrough({to.x,to.y-1,to.z}))--to.y;
        goal={Goal::Type::Near,to.x,to.y,to.z,2,{}};
    }
    if(c.visited.size()>=64)c.visited.erase(c.visited.begin());
    c.visited.push_back(here);
    if(c.searches%4==1)log(std::string("Obsidian: looking for ")+(lava?"lava":"water"));
    beginCastLeg(player,goal,Cast::Leg::Search);
}
int Bot::useBucket(sdk::Player* player,const std::string& item,const BlockPos& cell,bool fill){
    auto& c=mCast;const auto& world=World::get();
    mExecutor.pause(player);
    if(c.sent){
        core::attack::releaseUse(); // One short touch: a second one would pour it out again.
        ++c.wait;
        if(v12::quantity(mV13Inventory.stock,c.used)<c.count){c.sent=false;c.ticks=c.wait=c.failures=0;return 1;}
        if(c.wait<=40)return 0;
        c.sent=false;c.ticks=c.wait=0;return -2; // Touched, and nothing came of it.
    }
    if(++c.ticks>100||v12::quantity(mV13Inventory.stock,item)<1){c.ticks=0;return -1;}
    const auto slot=std::find(mV12Hotbar.begin(),mV12Hotbar.end(),item);
    if(slot==mV12Hotbar.end()){mInventoryRequired=item;mEquippingArmor=false;mV37HotbarPhase=0;return 0;}
    if(!holdBlaze(int(slot-mV12Hotbar.begin())+1))return 0;
    const auto eye=eyePosition(player->position());
    const auto aim=fill?std::optional(AimController::angles(eye,foundry::top(cell))):foundry::pour(world,eye,cell);
    if(!aim)return 0;
    const auto off=faceAngles(player,*aim);const auto hit=foundry::look(world,eye,player->rotation(),fill);
    const bool on=hit.valid&&(fill?hit.pos==cell:hit.face==1&&hit.pos==BlockPos{cell.x,cell.y-1,cell.z});
    if(!on||c.ticks<4||std::abs(off.x)>3.f||std::abs(off.y)>3.f)return 0;
    if(!v13::holding(mV13Inventory,item)){if(c.ticks%20==0)mBlazes.held=0;return 0;}
    c.count=v12::quantity(mV13Inventory.stock,c.used=item);
    if(!core::attack::pressUse())return -1;
    c.sent=true;c.wait=0;return 0;
}
void Bot::digForge(sdk::Player* player,const BlockPos& cell){
    if(digCell(player,cell))return;
    mCast.badSites.push_back(mForge->stand);mForge.reset();log("Obsidian: this place does not work, looking for another");
}
bool Bot::digCell(sdk::Player* player,const BlockPos& cell,bool bring){
    auto& c=mCast;const auto& world=World::get();
    const auto let=[&]{if(c.digging)core::attack::release();c.digging=false;};
    if(!c.dug||*c.dug!=cell){let();c.dug=cell;c.ticks=c.wait=0;}
    mExecutor.pause(player);
    if(++c.ticks>500||c.wait>60){let();c.dug.reset();return false;}
    auto need=v12::requirement(std::string(terrain14::name(world,cell)));if(need.kind.empty())need={"pickaxe",0};
    int slot=v12::choose(mV12Hotbar,need);
    if(slot<1){
        if(bring)for(const auto& [id,n]:mV13Inventory.stock)if(n>0&&v12::tier(id,need.kind)>=std::max(1,need.minimum)){
            let();mInventoryRequired=id;mEquippingArmor=false;mV37HotbarPhase=0;return true;
        }
        slot=std::max(1,v12::choose(mV12Hotbar,{"pickaxe",0}));
    }
    if(!holdBlaze(slot)){let();return true;}
    const auto eye=eyePosition(player->position());
    const auto aim=v19Aim(world,eye,cell);
    if(!aim){let();++c.wait;return true;}
    faceAngles(player,*aim);
    const auto hit=v19Ray(world,eye,player->rotation());
    if(!hit.valid||hit.pos!=cell)let();
    else if(!c.digging)c.digging=core::attack::press();
    return true;
}
bool Bot::tickCast(sdk::Player* player){
    if(!mV20Wait||mV20Wait->action!="cast")return false;
    auto& c=mCast;const auto& world=World::get();
    if(mTicks!=c.seen+1){ // A fight, a meal or a screen had the hands.
        if(c.digging)core::attack::release();
        if(c.sent)core::attack::releaseUse();
        c.digging=c.sent=false;c.ticks=c.wait=0;c.job.reset();c.dug.reset();c.filling.reset();mBlazes.held=0;
    }
    c.seen=mTicks;
    if(!core::attack::gameplay())return true;
    if(!player->dimension()||player->dimension()->id()!=0)return pauseCast("water only flows in the Overworld");
    if(++c.clock>kCastPatience)return pauseCast("it takes too long; go near lava and use resume");
    if(std::string error;(c.sent||c.clock%4==1)&&!refreshV13(player,error))return true;
    const auto& stock=mV13Inventory.stock;const int have=v12::quantity(stock,"obsidian");
    const auto here=standingBlock(player);const auto feet=feetPosition(player->position());
    const auto anew=[&]{if(c.digging||c.sent){core::attack::release();core::attack::releaseUse();}c.digging=c.sent=c.breaking=false;c.ticks=c.wait=0;c.job.reset();c.dug.reset();c.filling.reset();};
    if(c.breaking&&(!mForge||terrain14::name(world,mForge->mould)!="obsidian")){anew();c.gather=60;}
    if(c.gather>0){
        --c.gather;
        if(have>c.had){c.gather=0;c.clock=c.searches=c.failures=0;log("Obsidian: "+std::to_string(std::max(0,mV20Wait->count-mV20Expected+have))+" of "+std::to_string(mV20Wait->count));}
        else{
            auto at=sdk::blockCenter(here);
            if(mForge&&here==mForge->stand){at.x+=.2f*(mForge->mould.x-here.x);at.z+=.2f*(mForge->mould.z-here.z);}
            mExecutor.steer(player,at,false,false,true);return true;
        }
    }
    if(have>=mV20Expected){anew();completeSupplyCheckpoint(player);return true;}
    if(mForge&&distSq(mForge->stand,here)<24*24){
        if(const auto in=terrain14::name(world,mForge->spring);!in.empty()&&!c.sent)mForge->wet=in=="water"||in=="flowing_water"; // Just poured, it is called flowing.
        if(!foundry::tight(world,*mForge)){anew();c.badSites.push_back(mForge->stand);mForge.reset();}
    }
    const bool lavaIn=v12::quantity(stock,"lava_bucket")>0,waterIn=v12::quantity(stock,"water_bucket")>0,empty=v12::quantity(stock,"bucket")>0;
    // True once the player stands in the middle of the workshop's place.
    const auto atWork=[&]{
        if(here!=mForge->stand){
            const auto& s=mForge->stand;anew();beginCastLeg(player,{Goal::Type::Block,s.x,s.y,s.z},Cast::Leg::Shop);return false;
        }
        if(std::hypot(feet.x-here.x-.5f,feet.z-here.z-.5f)<=.12f||c.digging||c.sent)return true;
        mExecutor.steer(player,sdk::blockCenter(here),false,false,true);return false;
    };
    const auto failed=[&]{if(++c.failures>6){c.failures=0;anew();c.badSites.push_back(mForge->stand);mForge.reset();}};
    // One touch with the empty bucket. What comes of it shows a few ticks later; walking away before
    // that would turn the eyes from it, and the bucket stays empty.
    const auto take=[&](const BlockPos& cell){
        if(!c.sent)c.block=world.getBlock(cell);
        const std::string kind(terrain14::name(world,cell));const int done=useBucket(player,"bucket",cell,true);
        if(c.sent)c.filling=cell;else c.filling.reset();
        if(done>0){mSprings.took(c.block,v12::quantity(stock,"lava_bucket")>0?"lava":"water");c.refused=0;}
        else if(done==-2&&!mSprings.sure(world,cell))mSprings.refused(c.block);
        else if(done==-2){
            log("Obsidian: the bucket stayed empty at the "+kind+" at "+std::to_string(cell.x)+" "+std::to_string(cell.y)+" "+std::to_string(cell.z));
            if(++c.refused>=8)pauseCast("the game does not fill the bucket here; fill it by hand and use resume");
        }
        return done;
    };
    const auto takeJob=[&]{const auto cell=*c.job;const int done=take(cell);if(done<0)c.badCells.push_back(cell);if(done)c.job.reset();};
    const auto takeBack=[&]{if(const int done=take(mForge->spring)){anew();mForge.reset();if(done>0)log("Obsidian: moving on to other lava");}};
    if(c.filling){
        if(c.job)takeJob();else if(mForge)takeBack();else anew();
        return true;
    }
    // Fills the bucket at a known pool, or looks for one.
    const auto dip=[&](bool lava){
        auto& seen=lava?mLavaSeen:mWaterSeen;const char* kind=lava?"lava":"water";
        const auto pool=closest(seen,lava?mForge->stand:here,lava?48:1e6);
        if(!pool){
            if(lava){ // On with the water to where there is more of it.
                if(atWork())takeBack();
                return;
            }
            anew();searchLiquid(player,false);return;
        }
        if(!about(*pool,here,c.leg==Cast::Leg::Stand?16:10)){anew();beginCastLeg(player,{Goal::Type::Near,pool->x,pool->y,pool->z,9,{}},lava?Cast::Leg::Lava:Cast::Leg::Water);return;}
        if(!c.job){
            if(c.leg==Cast::Leg::Stand&&c.wait<30&&std::hypot(feet.x-here.x-.5f,feet.z-here.z-.5f)>.12f){
                ++c.wait;mExecutor.steer(player,sdk::blockCenter(here),false,false,true);return;
            }
            auto cells=foundry::surfaces(world,*pool,kind,10,3);
            std::erase_if(cells,[&](const auto& p){return std::find(c.badCells.begin(),c.badCells.end(),p)!=c.badCells.end()||mSprings.flow(world,p);});
            if(combat::standable(world,here))c.job=foundry::dip(world,eyePosition(player->position()),cells);
            if(!c.job){
                if(c.leg==Cast::Leg::Stand){c.badStands.push_back(here);c.leg=Cast::Leg::Search;}
                auto places=foundry::stands(world,here,cells,c.badStands);
                if(places.empty()){c.badPools.push_back(*pool);std::erase(seen,*pool);log(std::string("Obsidian: this ")+kind+" cannot be reached");return;}
                const auto first=places.front();
                beginCastLeg(player,Goal::any(first,std::move(places)),Cast::Leg::Stand);return;
            }
            c.ticks=c.wait=0;
        }
        takeJob();
    };
    if(mForge&&terrain14::name(world,mForge->mould)=="obsidian"){
        if(!atWork())return true;
        c.breaking=true;c.had=have;digForge(player,mForge->mould);
        if(!mForge)c.breaking=false;
        return true;
    }
    if(mForge&&mForge->wet){
        if(waterIn&&!lavaIn&&!empty){ // One bucket more than needed goes into the same hole.
            if(atWork()&&useBucket(player,"water_bucket",mForge->spring,false)<0)failed();
            return true;
        }
        if(lavaIn||c.sent){
            if(!atWork())return true;
            const auto in=terrain14::name(world,mForge->mould);
            if(!c.sent&&(in=="lava"||in=="flowing_lava")){if(++c.wait>100)failed();mExecutor.pause(player);return true;} // It has yet to harden.
            if(!c.sent&&world.isSolid(mForge->mould)){digForge(player,mForge->mould);return true;}
            if(c.dug)anew();
            if(useBucket(player,"lava_bucket",mForge->mould,false)<0)failed();
            return true;
        }
        if(empty){
            if(const auto in=terrain14::name(world,mForge->mould);(in=="lava"||in=="flowing_lava")&&here==mForge->stand&&++c.wait<=100){mExecutor.pause(player);return true;}
            dip(true);return true;
        }
        anew();completeSupplyCheckpoint(player);return true; // Plans for a new bucket.
    }
    if(waterIn||(c.sent&&mForge)){
        if(!mForge){
            const auto lava=closest(mLavaSeen,here);
            if(!lava){anew();searchLiquid(player,true);return true;}
            if(!about(*lava,here,11)){anew();beginCastLeg(player,{Goal::Type::Near,lava->x,lava->y,lava->z,10,{}},Cast::Leg::Lava);return true;}
            mForge=foundry::site(world,here,c.badSites);
            if(!mForge){c.badPools.push_back(*lava);std::erase(mLavaSeen,*lava);log("Obsidian: no firm ground beside this lava");return true;}
            log("Obsidian: two holes at "+std::to_string(mForge->mould.x)+" "+std::to_string(mForge->mould.y)+" "+std::to_string(mForge->mould.z)+", one for water and one for lava");
        }
        if(!atWork())return true;
        if(const auto dig=foundry::toDig(world,*mForge);!dig.empty()&&!c.sent){digForge(player,dig.front());return true;}
        if(c.dug)anew();
        const int done=useBucket(player,"water_bucket",mForge->spring,false);
        if(done>0)mForge->wet=true;else if(done<0)failed();
        return true;
    }
    if(empty){dip(false);return true;}
    anew();completeSupplyCheckpoint(player);return true;
}

// ----- Flint -----

// Right beside the feet, where nothing that falls out of it rolls away.
std::optional<BlockPos> Bot::siftCell(sdk::Player* player)const{
    const auto& world=World::get();const auto here=standingBlock(player);
    const auto solid=[&](const BlockPos& p){return world.classify(p)==World::Class::Solid;};
    if(!solid({here.x,here.y-1,here.z})||world.classify(here)!=World::Class::Air)return {};
    std::optional<BlockPos> best;int most=1;
    for(const auto& [dx,dz]:{std::pair{1,0},{-1,0},{0,1},{0,-1}}){
        const BlockPos p{here.x+dx,here.y,here.z+dz};
        if(world.classify(p)!=World::Class::Air||world.classify({p.x,p.y+1,p.z})!=World::Class::Air||!placementSupport(PlaceKind::Terrain,{p.x,p.y-1,p.z})||terrain14::fluidAdjacent(world,p))continue;
        int around=0;
        for(const auto& [ex,ez]:{std::pair{1,0},{-1,0},{0,1},{0,-1}})around+=solid({p.x+ex,p.y,p.z+ez})||solid({p.x+ex,p.y-1,p.z+ez});
        if(around>most){most=around;best=p;}
    }
    return best;
}
bool Bot::tickSift(sdk::Player* player){
    if(!mV20Wait||mV20Wait->action!="sift")return false;
    auto& c=mCast;auto& s=mSift;const auto& world=World::get();
    if(mTicks!=c.seen+1){ // A fight, a meal or a screen had the hands.
        if(c.digging)core::attack::release();
        c.digging=false;c.ticks=c.wait=0;c.dug.reset();mBlazes.held=0;resetV21Place();
    }
    c.seen=mTicks;
    if(!core::attack::gameplay())return true;
    const auto let=[&]{if(c.digging)core::attack::release();c.digging=false;c.dug.reset();};
    const auto leave=[&](const char* why){let();resetV21Place();mSiftAgain=++mSiftVain<3?mTicks+300:~std::uint64_t{0};log(why);replanSupply(player);return true;};
    if(++c.clock>8000)return leave("Flint: this takes too long; looking for more gravel");
    if(mV21Place){
        const int placed=tickV21Place(player);if(!placed)return true;
        mBlazes.held=0;s.wait=0;
        if(placed>0)s.failed=mSiftVain=0;else{s.cell.reset();if(++s.failed>4)return leave("Flint: gravel cannot be put down here");}
        return true;
    }
    if(std::string error;c.clock%4==1&&!refreshV13(player,error))return true;
    const auto& stock=mV13Inventory.stock;
    if(v12::quantity(stock,"flint")>=mV20Expected){let();completeSupplyCheckpoint(player);return true;}
    if(s.cell&&terrain14::name(world,*s.cell)=="gravel"){
        if(!digCell(player,*s.cell)){s.cell.reset();if(++s.failed>4)return leave("Flint: the gravel cannot be dug here");}
        return true;
    }
    let();
    if(v12::quantity(stock,"gravel")<1){ // The last piece still lies there.
        if(++s.wait>60)return leave("Flint: the gravel is used up");
        if(s.cell)mExecutor.steer(player,sdk::blockCenter(*s.cell),false,false,true);else mExecutor.pause(player);
        return true;
    }
    if(std::find(mV12Hotbar.begin(),mV12Hotbar.end(),"gravel")==mV12Hotbar.end()){
        mExecutor.pause(player);mInventoryRequired="gravel";mEquippingArmor=false;mV37HotbarPhase=0;return true;
    }
    if(!s.cell||world.classify(*s.cell)!=World::Class::Air||std::abs(s.cell->x-standingBlock(player).x)+std::abs(s.cell->z-standingBlock(player).z)!=1)s.cell=siftCell(player);
    if(!s.cell)return leave("Flint: no room for it here");
    // Nothing can be put where the body still reaches into.
    const auto here=standingBlock(player);const auto feet=feetPosition(player->position());
    if(std::abs(feet.x-here.x-.5f)>.17f||std::abs(feet.z-here.z-.5f)>.17f){
        if(++s.wait>60)return leave("Flint: no footing here");
        auto at=sdk::blockCenter(here);at.y=feet.y;mExecutor.steer(player,at,false,false,true);return true;
    }
    if(!beginV21Place(player,PlaceTask{*s.cell,{s.cell->x,s.cell->y-1,s.cell->z},1},"gravel",PlaceKind::Terrain,"")){
        mExecutor.pause(player);if(++s.failed>40)return leave("Flint: gravel cannot be put down here");
    }
    return true;
}

// ----- Stronghold -----

static constexpr int kSeekPatience=72000; // an hour
bool Bot::roaming()const{return mV20Wait&&(mV20Wait->action=="hunt"||mV20Wait->action=="cast"||mV20Wait->action=="sift"||mV20Wait->action=="seek"||mV20Wait->action=="dragon");}
bool Bot::pauseSeek(const std::string& why){
    stop();log("Stronghold paused: "+why);
    if(mBeat)mRescue.next=mRescue.tries>1?"beatgame":"stronghold"; // More eyes may be what is missing.
    return true;
}
void Bot::beginSeekLeg(sdk::Player* player,const Goal& goal,Seek::Leg leg){
    if(mCast.digging)core::attack::release();
    mCast.digging=false;mCast.dug.reset();mSeek.leg=leg;mSeek.wait=0;beginHuntLeg(player,goal,Hunt::Leg::Search);
}
bool Bot::tickSeekLeg(sdk::Player* player){
    auto& s=mSeek;auto& leg=mHunt;
    if(!mGoal){endHuntLeg(player);return true;}
    if(++s.clock>kSeekPatience)return pauseSeek("it takes too long; use stronghold to go on from here");
    if(++leg.legTicks%10||mDirectBreakTarget||mV21Place||mV21Combat||mV26LandingWait>0)return false;
    if(s.leg==Seek::Leg::Fetch){
        std::string error;
        if(leg.legTicks>400||(refreshV13(player,error)&&v12::quantity(mV13Inventory.stock,"ender_eye")>=s.eyes)){endHuntLeg(player);return true;}
    }
    const double left=mGoal->heuristic(standingBlock(player));
    if(leg.legTicks==10||left<leg.nearest-1){leg.nearest=left;leg.stall=0;}
    else if(++leg.stall>40)return recoverSeekRoute(player,"not getting closer");
    return false;
}
bool Bot::recoverSeekRoute(sdk::Player* player,const std::string& reason){
    if(mEndTravelling&&mMode==Mode::Goto){ // Pushed off the way to a frame: from the beginning.
        core::attack::release();mEndTravelling=false;mEndRaise=0;mMode=Mode::Idle;mGoal.reset();mExecutor.reset(player);mEndPhase=1;mEndTicks=0;
        log("End portal: another way to the frames, "+reason);return true;
    }
    if(!mHuntTravelling||!mV20Wait||mV20Wait->action!="seek"||!mGoal)return false;
    auto& s=mSeek;const auto here=standingBlock(player);const BlockPos to{mGoal->x,here.y,mGoal->z};
    core::attack::release();resetV21Place();endHuntLeg(player);
    if(s.leg==Seek::Leg::Fetch)return true;
    if(++s.failures>16)return pauseSeek("no way on from here, "+reason+"; walk on a little and use stronghold again");
    ++s.turn;s.side=-s.side;
    if(s.leg==Seek::Leg::Go&&mSurveyEndCenter&&endportal::apart(*mSurveyEndCenter,here)<72&&!s.direct)s.direct=true; // Under water perhaps: down from here, then.
    else if(s.leg==Seek::Leg::Go||s.leg==Seek::Leg::Room){ // Around whatever is in the way.
        const double dx=to.x-here.x,dz=to.z-here.z,far=std::max(1.,std::hypot(dx,dz));
        s.detour=BlockPos{here.x-int(s.side*dz/far*40),here.y,here.z+int(s.side*dx/far*40)};
    }
    log("Stronghold: another way, "+reason);return true;
}
// Holds an eye and throws it from open ground. tickEyeSurvey watches it fly.
void Bot::throwEye(sdk::Player* player,int eyes){
    auto& s=mSeek;const auto& world=World::get();const auto here=standingBlock(player);
    if(!canSpendSurveyEye(eyes,int(mEyesSet.size()))){pauseSeek("12 eyes are for the portal and "+std::to_string(eyes)+" are left; make more and use stronghold again");return;}
    if(!sdk::nearbyAvailable()){pauseSeek("the flight of an eye cannot be seen on this version of the game");return;}
    const auto open=[&](const BlockPos& p){return openToSky(world,p)&&terrain14::fullSupport26(world,{p.x,p.y-1,p.z});};
    if(!open(here)||s.cancelled>2){
        const bool again=s.cancelled>2;s.cancelled=0;
        const auto to=combat::nearest(world,here,3000,[&](const BlockPos& p){return open(p)&&(!again||distSq(p,here)>36);});
        if(to){beginSeekLeg(player,{Goal::Type::Block,to->end.x,to->end.y,to->end.z},Seek::Leg::Open);return;}
        if(inDeepWater(player)||swim::floats(world,here)){beginSeekLeg(player,{Goal::Type::Land,here.x,here.y,here.z},Seek::Leg::Open);return;}
        static constexpr int dirs[8][2]={{1,0},{0,1},{-1,0},{0,-1},{1,1},{-1,1},{-1,-1},{1,-1}}; // Up through the rock.
        const auto& d=dirs[s.turn%8];
        BlockPos up{here.x+d[0]*8,here.y+8,here.z+d[1]*8};
        while(up.y>here.y+2&&world.canWalkThrough(up)&&world.canWalkThrough({up.x,up.y-1,up.z}))--up.y;
        beginSeekLeg(player,{Goal::Type::Near,up.x,up.y,up.z,2,{}},Seek::Leg::Open);return;
    }
    mExecutor.pause(player);
    const auto slot=std::find(mV12Hotbar.begin(),mV12Hotbar.end(),"ender_eye");
    if(slot==mV12Hotbar.end()){mInventoryRequired="ender_eye";mEquippingArmor=false;mV37HotbarPhase=0;return;}
    if(!holdBlaze(int(slot-mV12Hotbar.begin())+1)||++s.wait<10)return;
    s.wait=0;s.eyes=eyes;s.thrown=true;mEyeFlight.reset();mEyeEnd.reset();
    mEyeThrowQueued=true;mEyeThrowAim=AimController{};mEyeThrowLook.reset();mEyeThrowStand.reset();
    mEyeThrowDeadline=std::chrono::steady_clock::now()+std::chrono::seconds(20);
}
bool Bot::tickSeek(sdk::Player* player){
    if(!mV20Wait||mV20Wait->action!="seek")return false;
    using Leg=Seek::Leg;
    auto& s=mSeek;const auto& world=World::get();
    if(mTicks!=s.seen+1){if(mCast.digging)core::attack::release();mCast.digging=false;mCast.dug.reset();mBlazes.held=0;s.wait=0;}
    s.seen=mTicks;
    if(!core::attack::gameplay())return true;
    if(!player->dimension()||player->dimension()->id()!=0)return pauseSeek("it lies in the Overworld; go there first");
    if(++s.clock>kSeekPatience)return pauseSeek("it takes too long; use stronghold to go on from here");
    if(std::string error;s.clock%4==1&&!refreshV13(player,error))return true;
    const int eyes=v12::quantity(mV13Inventory.stock,"ender_eye");
    const auto here=standingBlock(player);
    const auto looked=[&](const BlockPos& p,int r){return std::any_of(mLookedAt.begin(),mLookedAt.end(),[&](const auto& old){return endportal::apart(old,p)<=r;});};
    if(mEyeSurvey.active()||mEyeThrowQueued||mEyeThrowRelease){mExecutor.pause(player);return true;}
    if(s.thrown){
        s.thrown=false;
        if(!mEyeFlight){if(++s.failures>16)return pauseSeek("the eye cannot be thrown here; move to open ground and use stronghold again");++s.cancelled;return true;}
        s.cancelled=0;s.settle=60;
        if(s.refined&&!mSurveyEndCenter&&mEyeFlight->ray&&s.place){mEyeSurvey.rebase(*mEyeFlight->ray);s.place.reset();}
        return true;
    }
    if(s.settle>0){ // It falls down again, unless it broke.
        mExecutor.pause(player);
        if(--s.settle)return true;
        if(eyes<s.eyes&&mEyeEnd){
            const sdk::NearbyActors items(player,{28.f,28.f,28.f},64);
            std::optional<sdk::Vec3> best;float least=3.f;
            if(items.begin&&items.end-items.begin<=256)for(auto it=items.begin;it!=items.end;++it){
                if(!it->mActor)continue;
                const auto at=static_cast<sdk::Actor*>(it->mActor)->position();
                if(!usablePlayerPosition(at))continue;
                if(const float off=std::hypot(at.x-mEyeEnd->x,at.z-mEyeEnd->z);off<least){least=off;best=at;}
            }
            if(best){const auto cell=restingCell(feetBlock(*best));beginSeekLeg(player,{Goal::Type::Block,cell.x,cell.y,cell.z},Leg::Fetch);}
        }
        return true;
    }
    if(s.detour){const auto d=*s.detour;s.detour.reset();beginSeekLeg(player,{Goal::Type::NearXZ,d.x,0,d.z,6,{}},Leg::Side);return true;}
    if(mSurveyEndCenter){enterPortalRoom(player);return true;}
    if(s.scan){
        mExecutor.pause(player);
        if(const auto c=s.scan->run(world,12000,4)){
            mSurveyEndCenter=*c;s.scan.reset();s.failures=0;
            log("Stronghold: End portal found at "+std::to_string(c->x)+" "+std::to_string(c->y)+" "+std::to_string(c->z));return true;
        }
        if(!s.scan->done())return true;
        const auto hint=s.scan->hint();
        if(mLookedAt.size()>=64)mLookedAt.erase(mLookedAt.begin());
        mLookedAt.push_back(here);s.scan.reset();s.place.reset();
        if(hint&&endportal::apart(*hint,here)>16){s.place=*hint;log("Stronghold: part of a portal in sight; going closer");}
        return true;
    }
    if(s.place){
        if(endportal::apart(*s.place,here)>12){beginSeekLeg(player,{Goal::Type::NearXZ,s.place->x,0,s.place->z,10,{}},Leg::Go);return true;}
        log("Stronghold: looking through the ground around here");s.scan.emplace(here);return true;
    }
    if(const auto e=mEyeSurvey.estimate()){
        const BlockPos at{e->x,here.y,e->z};
        if(!looked(at,40)){s.place=at;log("Stronghold: about "+std::to_string(endportal::apart(at,here))+" blocks away, near X "+std::to_string(at.x)+" Z "+std::to_string(at.z));return true;}
        if(!s.refined&&canSpendSurveyEye(eyes,int(mEyesSet.size()))){ // The first bearings were taken from afar.
            throwEye(player,eyes);
            if(s.thrown){s.refined=true;s.place=at;}
            return true;
        }
        std::optional<BlockPos> next;double least=1e18;
        for(int x=-2;x<=2;++x)for(int z=-2;z<=2;++z){
            const BlockPos p{at.x+x*96,here.y,at.z+z*96};if(looked(p,60))continue;
            if(const double d=distSq(p,at)*4+distSq(p,here);d<least){least=d;next=p;}
        }
        if(!next){mEyeSurvey={};mLookedAt.clear();return pauseSeek("no portal in the ground around here; not every stronghold has one. Go a thousand blocks away and use stronghold again");}
        s.place=next;return true;
    }
    // Two eyes, thrown some way apart, show the place.
    if(const auto& first=mEyeSurvey.bearing();first&&std::hypot(here.x-first->x,here.z-first->z)<64){
        const auto p=endportal::aside(here,*first,s.side);
        beginSeekLeg(player,{Goal::Type::NearXZ,p.x,0,p.z,8,{}},Leg::Side);return true;
    }
    s.place.reset();throwEye(player,eyes);return true;
}
// Down through the rock, past the spawner, and on to filling the frames.
void Bot::enterPortalRoom(sdk::Player* player){
    using Leg=Seek::Leg;
    auto& s=mSeek;const auto& world=World::get();const auto here=standingBlock(player);const auto c=*mSurveyEndCenter;
    if(endportal::apart(c,here)>28&&!s.direct){beginSeekLeg(player,{Goal::Type::NearXZ,c.x,0,c.z,20,{}},Leg::Go);return;}
    if(!endportal::ring(world,c)){
        mExecutor.pause(player);
        if(++s.wait>200){s.wait=0;mSurveyEndCenter.reset();log("Stronghold: the portal is not where it was; looking again");}
        return;
    }
    if(mRoomDangers.empty())mRoomDangers=endportal::avoid(world,c);
    auto cells=endportal::floor(world,c);
    if(std::find(cells.begin(),cells.end(),here)==cells.end()){
        if(cells.empty())beginSeekLeg(player,{Goal::Type::Near,c.x,c.y,c.z,4,{}},Leg::Room);
        else{const auto first=cells.front();beginSeekLeg(player,Goal::any(first,std::move(cells)),Leg::Room);}
        return;
    }
    if(!s.leaveSpawner)if(const auto cage=endportal::spawner(world,c)){ // Silverfish for as long as it stands.
        const auto reach=[&](const BlockPos& p){const auto eye=combat::eyeIn(p),at=sdk::blockCenter(*cage);return std::hypot(eye.x-at.x,eye.y-at.y,eye.z-at.z)<3.6f&&v19Aim(world,eye,*cage);};
        if(mCast.dug==*cage||reach(here)){
            if(!digCell(player,*cage)){s.leaveSpawner=true;log("Stronghold: the spawner stays");}
            return;
        }
        std::erase_if(cells,[&](const auto& p){return !reach(p);});
        if(cells.empty()||++s.turn>12){s.leaveSpawner=true;return;}
        const auto first=cells.front();beginSeekLeg(player,Goal::any(first,std::move(cells)),Leg::Room);return;
    }
    if(mCast.digging)core::attack::release();
    mCast.digging=false;
    log("Stronghold: in the portal room; filling the frames");
    const auto keep=mSurveyEndCenter;resetV20Wait();mSurveyEndCenter=keep;
    mPortalWantedDimension=2;mPortalDeparture=0;mV20Wait=v12::Need{"portal","end_portal",1,"end_portal_frame"};
}

// ----- Hunting -----
// Walks like `goto`, looks around on the way, runs down what it finds and
// collects what that drops.

namespace { constexpr int kHuntPatience=12000; } // ticks without a gain; monsters may first have to wait for night

int Bot::huntPatience(const HuntTarget& profile)const{
    if(profile.hostile)return kHuntPatience*2;
    if(mV20Wait&&mV20Wait->item=="raw_food"&&!mSupplySession.goal.empty()){ // Where animals are rare, some food has to do.
        const int food=v12::quantity(mV13Inventory.stock,"cooked_food")+v12::quantity(mV13Inventory.stock,"raw_food");
        if(!mAfterFood.empty()&&food>0)return 600;
        if(!mSupplySession.frugal&&food>=4)return 3000;
    }
    return kHuntPatience;
}
HuntTarget Bot::huntProfile(sdk::Player* player)const{
    const auto& drop=mV20Wait->item;
    const int dimension=player&&player->dimension()?player->dimension()->id():-1;
    if(dimension==1&&(drop=="raw_food"||drop=="porkchop"))return {{4988},false,true}; // Hoglins.
    auto profile=huntTarget(drop);
    if(dimension!=0)profile.surface=false;
    return profile;
}
bool Bot::pauseHunt(sdk::Player* player,const std::string& why,bool searched){
    if(searched&&fallBackEndPearls(player))return true;
    if(searched&&!mAfterFood.empty()&&mV20Wait&&mV20Wait->item=="raw_food"){
        const bool some=v12::quantity(mV13Inventory.stock,"cooked_food")>0;const auto task=mAfterFood;const auto place=mWorkedAt;
        stop();mSupplySession.clear();mAfterFood=task;mWorkedAt=place;mLarderPause=some?2400:12000;
        log(some?"That has to do":"No food to be found around here; going on without");
        for(const auto& message:backToWork(player))log(message);
        return true;
    }
    if(searched&&mV20Wait&&mV20Wait->item=="raw_food"&&!mSupplySession.goal.empty()&&!mSupplySession.frugal&&
       v12::quantity(mV13Inventory.stock,"cooked_food")+v12::quantity(mV13Inventory.stock,"raw_food")>=4){
        const int steps=mV19SupplyBatches;
        stop();mSupplySession.progress(steps);mSupplySession.frugal=true;
        log("Hunt: no more animals around here; going on with the food there is");return true;
    }
    stop();log("Hunt paused: "+why);return true;
}
// The nearest one that may be worth the walk, keeping to the one already chased.
std::optional<Bot::Prey> Bot::findPrey(sdk::Player* player,const HuntTarget& profile){
    auto& world=World::get();const auto me=feetPosition(player->position());
    std::optional<Prey> best;float bestScore=1e9f;
    mHunt.alive=false;
    std::erase_if(mHunt.shunned,[&](const auto& old){return old.until<mHunt.clock;});
    const auto near=nests(player);
    const auto look=[&](const HuntTarget& profile,int type,float far,float high,float worth,bool side){
        const sdk::NearbyActors actors(player,{far,high,far},type);
        if(!actors.begin||actors.end<actors.begin||actors.end-actors.begin>256)return;
        for(auto it=actors.begin;it!=actors.end;++it){
            if(!it->mActor||it->mActor==player)continue;
            const bool same=it->mActor==mHunt.actor;
            if(same)mHunt.alive=true;
            const auto at=static_cast<sdk::Actor*>(it->mActor)->position();
            if(!usablePlayerPosition(at))continue;
            const float flat=std::hypot(at.x-me.x,at.z-me.z),way=(flat+2*std::abs(at.y-me.y))*worth,score=same?way*.5f-6.f:way; // Another one has to be much nearer to turn around for.
            if(flat>far||score>=bestScore)continue;
            const auto cell=feetBlock(at);
            if(terrain14::hazard(world,cell)||(profile.surface&&!openToSky(world,cell))||(profile.hostile&&combat::lavaBeside(world,cell))||(side&&!same&&profile.hostile&&(combat::lavaAround(world,cell)||combat::lavaAround(world,standingBlock(player))))||
               std::any_of(near.begin(),near.end(),[&](const auto& nest){return distSq(nest.at,cell)<=24*24;})||
               std::any_of(mHunt.shunned.begin(),mHunt.shunned.end(),[&](const auto& old){return old.actor==it->mActor||distSq(old.at,cell)<=9;}))continue;
            best=Prey{it->mActor,at,flat,side,profile.hostile};bestScore=score;
        }
    };
    const auto also=sideline(player);
    const bool plumage=std::any_of(also.begin(),also.end(),[](const auto& t){return t.types.front()==4874;});
    for(const int type:profile.types){
        const bool afar=!profile.hostile||(mV20Wait&&mV20Wait->item=="ender_pearl"); // They leave whoever comes alone.
        look(profile,type,afar?64.f:32.f,afar?24.f:12.f,type==4874&&plumage?.5f:1.f,false);
    }
    if(!best)for(const auto& other:also)look(other,other.types.front(),24.f,6.f,1.f,true);
    return best;
}
// What the same journey needs later on is not passed by when it stands right there.
std::vector<HuntTarget> Bot::sideline(sdk::Player* player)const{
    std::vector<HuntTarget> all;
    const auto& stock=mV13Inventory.stock;const auto* dimension=player->dimension();
    // One that was hit comes after the player: that is brought to an end first.
    const bool begun=mHunt.actor&&mHunt.hits>0&&mHunt.side&&healthLost(player)<12;
    if(mSupplySession.goal!="end_prep"||!dimension||dimension->id()>1||mFort||mBlazes.active||(!begun&&(!mHunt.fortress.empty()||mNoFort||healthLost(player)>(dimension->id()==0?5:3)))||
       !Settings::get().getBool("huntAside",true)||v12::choose(mV12Hotbar,{"sword",1})<1)return all;
    const auto add=[&](const char* item){auto t=huntTarget(item);if(dimension->id()!=0)t.surface=false;all.push_back(std::move(t));};
    const bool above=dimension->id()==0;
    if(above&&v21::feathersMissing(stock)>0)add("feather");
    int worn=0;for(const auto& [piece,n]:mVerifiedArmor)worn+=n>0;
    if(worn<3||v12::choose(mV12Hotbar,{"sword",3})<1)return all;
    if(v21::endIngredients(stock).pearlsMissing>0)add("ender_pearl");
    if(above&&v12::quantity(stock,"bow")<1&&v12::quantity(stock,"string")<3)add("string");
    return all;
}
void Bot::shunPrey(void* actor,const BlockPos& at){
    if(mHunt.shunned.size()>=64)mHunt.shunned.erase(mHunt.shunned.begin());
    mHunt.shunned.push_back({actor,at,mHunt.clock+2400});
    mHunt.actor=nullptr;mHunt.hits=0;mHunt.detour=false;
}
bool Bot::preyInReach(sdk::Player* player,const Prey& prey)const{
    const auto eye=eyePosition(player->position());
    if(prey.flat>7.f||std::abs(prey.at.y+1.62f-eye.y)>3.f)return false;
    for(const float height:{.5f,.25f,.9f})if(huntSight(World::get(),eye,{prey.at.x,prey.at.y+height,prey.at.z}))return true;
    return false;
}
std::vector<Pathfinder::Shun> Bot::nests(sdk::Player* player)const{
    std::vector<Pathfinder::Shun> all;
    const bool wanted=!mBlazes.done&&mV20Wait&&mV20Wait->action=="hunt"&&mV20Wait->item=="blaze_rod";
    if(player&&player->dimension()&&player->dimension()->id()==1&&!wanted)
        for(const auto& nest:mNests)all.push_back({nest.at,32});
    // Even who wants blazes had better not set the spawner off on the way there.
    else if(wanted&&(mFlight||(mHuntTravelling&&mHunt.leg==Hunt::Leg::Search)))
        for(const auto& spot:mHunt.fortress)if(spot.spawner)all.push_back({*spot.spawner,17,25});
    const auto here=player?standingBlock(player):BlockPos{};
    std::sort(all.begin(),all.end(),[&](const auto& a,const auto& b){return distSq(a.at,here)<distSq(b.at,here);});
    return all;
}
// Something on the ground close by; after a kill, most likely what it dropped.
std::optional<sdk::Vec3> Bot::huntDrop(sdk::Player* player){
    const sdk::NearbyActors actors(player,{10.f,5.f,10.f},64);
    if(!actors.begin||actors.end<actors.begin||actors.end-actors.begin>256)return {};
    const auto me=feetPosition(player->position());
    std::optional<sdk::Vec3> best;float bestScore=1e9f;
    for(auto it=actors.begin;it!=actors.end;++it){
        if(!it->mActor)continue;
        const auto at=static_cast<sdk::Actor*>(it->mActor)->position();
        if(!usablePlayerPosition(at))continue;
        const float score=std::hypot(at.x-me.x,at.z-me.z)+2*std::abs(at.y-me.y);
        if(score>=bestScore)continue;
        const auto cell=restingCell(feetBlock(at));
        if(terrain14::hazard(World::get(),cell)||me.y-cell.y>5.5f||thrownAway(it->mActor,at)|| // Over the edge and gone.
           std::find(mLostDrops.begin(),mLostDrops.end(),cell)!=mLostDrops.end())continue;
        best=at;bestScore=score;
    }
    return best;
}
// Blazes live in fortresses: looks out for one on the way.
void Bot::lookForFortress(sdk::Player* player){
    auto& hunt=mHunt;
    if(!mV20Wait||mV20Wait->item!="blaze_rod"||!player->dimension()||player->dimension()->id()!=1)return;
    if(hunt.center&&hunt.fortress.empty())hunt.idle=0; // This search takes as long as there is new ground to see.
    const auto here=standingBlock(player);
    // Every few steps anew: what lies ahead was not loaded the last time.
    if(!hunt.scan||std::max(std::abs(hunt.scan->origin().x-here.x),std::abs(hunt.scan->origin().z-here.z))>=(hunt.scan->done()?16:48))hunt.scan.emplace(here,10,&mNether);
    hunt.scan->run(World::get(),4096,2,[&](const FortressScan::Spot& spot){
        if(spot.spawner){
            std::erase_if(mNests,[&](const Danger& nest){return nest.at==*spot.spawner;});
            if(mNests.size()>=8)mNests.erase(mNests.begin());
            mNests.push_back({*spot.spawner,48000});
        }
        const auto known=std::find_if(hunt.fortress.begin(),hunt.fortress.end(),[&](const auto& old){return old.feet.x>>4==spot.feet.x>>4&&old.feet.z>>4==spot.feet.z>>4;});
        if(known!=hunt.fortress.end()){*known=spot;return;}
        if(hunt.fortress.empty()){
            log("Hunt: fortress in sight at "+std::to_string(spot.feet.x)+" "+std::to_string(spot.feet.y)+" "+std::to_string(spot.feet.z));
            if(mHuntTravelling&&hunt.leg==Hunt::Leg::Search)endHuntLeg(player);
        }
        hunt.fortress.push_back(spot);mNether.fortress(spot.feet);
    });
    if(const auto at=hunt.scan->newBastion())log("Hunt: a bastion at "+std::to_string(at->x)+" "+std::to_string(at->z)+", so no fortress in this part");
}
// Where to look next: at a spawner, otherwise at the nearest part not yet seen.
const FortressScan::Spot* Bot::nextFortressSpot(const BlockPos& here){
    auto& hunt=mHunt;const FortressScan::Spot* best=nullptr;double bestScore=1e9;
    const bool nest=std::any_of(hunt.fortress.begin(),hunt.fortress.end(),[](const auto& spot){return spot.spawner.has_value();});
    for(int round=0;round<(nest?2:1)&&!best;++round){
        for(const auto& spot:hunt.fortress){
            if(std::any_of(hunt.visited.begin(),hunt.visited.end(),[&](const BlockPos& old){return distSq(old,spot.feet)<=64;}))continue;
            const double score=std::sqrt(distSq(here,spot.feet))-(spot.spawner?64:0);
            if(score<bestScore){bestScore=score;best=&spot;}
        }
        if(!best&&nest)std::erase_if(hunt.visited,[&](const BlockPos& old){return distSq(old,here)>64;}); // Blazes come back.
    }
    if(!best&&!hunt.fortress.empty()&&!hunt.combed){ // No spawner in what has been seen of it: the rest lies farther on.
        hunt.combed=true;hunt.aim.reset();log("Hunt: no spawner in this part of the fortress; looking around it");
    }
    return best;
}
void Bot::beginHuntLeg(sdk::Player* player,const Goal& goal,Hunt::Leg leg){
    core::attack::release();mHunt.pressed=false;mExecutor.reset(player);
    mGoal=goal;mMode=Mode::Goto;mHuntTravelling=true;mHuntWeaponReady=false;
    mHunt.leg=leg;mHunt.legTicks=mHunt.stall=0;mHunt.climbing=false;
    mV36RouteGoal.reset();mV36BlockedEdges.clear();mRoutePlanner.clear();mRouteFailures=0;mV16PathDelay=0;
    mV14RouteBlocks=0;mV14EdgeDest.reset();
}
void Bot::endHuntLeg(sdk::Player* player){
    mHuntTravelling=false;mMode=Mode::Idle;mGoal.reset();mExecutor.reset(player);mRoutePlanner.clear();
    mRouteFailures=0;mV14EdgeDest.reset();mV14RouteDig=false;mDirectBreakTarget.reset();
}
bool Bot::recoverHuntRoute(sdk::Player* player,const std::string& reason){
    if(recoverCastRoute(player,reason)||recoverSeekRoute(player,reason)||recoverDragonRoute(player,reason))return true;
    if(!mHuntTravelling||!mV20Wait||mV20Wait->action!="hunt")return false;
    // Many a blaze hovers where nobody can walk to. That says nothing about the rest: on to the fortress.
    if(mHunt.leg==Hunt::Leg::Prey&&mV20Wait->item=="blaze_rod")mHunt.apart=mHunt.clock+600;
    else if(++mHunt.failures>24)return false;
    const auto remember=[](std::vector<BlockPos>& list,const BlockPos& p){if(list.size()>=64)list.erase(list.begin());list.push_back(p);};
    const auto leg=mHunt.leg;const BlockPos at=mGoal?BlockPos{mGoal->x,mGoal->y,mGoal->z}:standingBlock(player);
    core::attack::release();resetV21Place();endHuntLeg(player);
    if(leg==Hunt::Leg::Search){remember(mHunt.visited,at);remember(mHunt.track,at);}
    else if(leg==Hunt::Leg::Prey)shunPrey(mHunt.actor,at);
    else if(mHunt.drop)remember(mLostDrops,*mHunt.drop);
    log("Hunt: trying something else, "+reason);return true;
}
// On the way somewhere. True when the walk ended here.
bool Bot::tickHuntLeg(sdk::Player* player){
    if(mV20Wait&&mV20Wait->action=="cast")return tickCastLeg(player);
    if(mV20Wait&&mV20Wait->action=="seek")return tickSeekLeg(player);
    if(mV20Wait&&mV20Wait->action=="dragon")return tickDragonLeg(player);
    auto& hunt=mHunt;
    if(!mV20Wait||mV20Wait->action!="hunt"||!mGoal){endHuntLeg(player);return true;}
    const auto profile=huntProfile(player);
    if(++hunt.idle>huntPatience(profile))
        return pauseHunt(player,"nothing gained for a long time; move near what is wanted and use resume",true);
    ++hunt.clock;lookForFortress(player);
    if(!mHuntTravelling)return true;
    if(++hunt.legTicks%10||mDirectBreakTarget||mV21Place||mV21Combat||mV26LandingWait>0)return false;
    if(hunt.legTicks%20==0&&hunt.leg==Hunt::Leg::Search&&betterMeal(player))return true;
    const double left=mGoal->heuristic(standingBlock(player));
    if(hunt.legTicks==10||left<hunt.nearest-1){hunt.nearest=left;hunt.stall=0;}
    else if(++hunt.stall>30||(hunt.leg==Hunt::Leg::Prey&&hunt.legTicks>1200))
        return recoverHuntRoute(player,"not getting closer")||pauseHunt(player,"no way to get anywhere from here",true);
    if(inDeepWater(player))return false;
    if(hunt.leg==Hunt::Leg::Loot){
        const auto item=huntDrop(player);
        if(item&&hunt.drop&&restingCell(feetBlock(*item))==*hunt.drop)return false;
        endHuntLeg(player);return true;
    }
    if(hunt.climbing){
        if(!openToSky(World::get(),standingBlock(player)))return false;
        endHuntLeg(player);return true;
    }
    const auto prey=findPrey(player,profile);
    if(hunt.leg==Hunt::Leg::Search&&!mFort&&!mNoFort)for(const auto& spot:hunt.fortress)if(spot.spawner&&distSq(*spot.spawner,standingBlock(player))<=kFortSight*kFortSight&&std::abs(spot.spawner->y-standingBlock(player).y)<=5){endHuntLeg(player);return true;}
    if(hunt.leg==Hunt::Leg::Search){
        if(!prey||(hunt.clock<hunt.apart&&!preyInReach(player,*prey)))return false;
        endHuntLeg(player);return true;
    }
    if(!prey||prey->actor!=hunt.actor){endHuntLeg(player);return true;}
    if(hunt.detour?prey->flat<2.5f:preyInReach(player,*prey)){hunt.detour=false;endHuntLeg(player);return true;}
    if(const auto cell=feetBlock(prey->at);distSq(cell,{mGoal->x,mGoal->y,mGoal->z})>9){ // It walked on.
        mGoal->x=cell.x;mGoal->y=cell.y;mGoal->z=cell.z;
        mExecutor.reset(player);mRoutePlanner.clear();mV14EdgeDest.reset();hunt.nearest=mGoal->heuristic(standingBlock(player));
    }
    return false;
}
// Close enough to run after it: face it, keep up and strike.
bool Bot::chasePrey(sdk::Player* player,const Prey& prey,const HuntTarget& profile){
    auto& hunt=mHunt;auto& world=World::get();
    v12::Requirement weapon{"sword",huntSwordTier(profile)};
    int sword=v12::choose(mV12Hotbar,weapon);
    // It broke in the middle of a fight, and the other side does not stop: on with whatever is at hand.
    if(sword<1&&(hunt.hits>0||mStruck>0))for(const char* kind:{"sword","axe","pickaxe"})if(sword<1){weapon={kind,1};sword=v12::choose(mV12Hotbar,weapon);}
    if(sword!=mHuntSlot){mHuntSlot=sword;mHuntWeaponReady=false;mHuntEquipRetries=0;}
    if(sword<1){
        for(const auto& [id,count]:mV13Inventory.stock)if(count>0&&v12::tier(id,"sword")>=huntSwordTier(profile)){ // There is a spare one in the bag.
            core::attack::release();hunt.pressed=false;mExecutor.reset(player);
            mInventoryRequired=id;mEquippingArmor=false;mV37HotbarPhase=0;return true;
        }
        if(mSupplySession.goal=="end_prep"&&v12::availableTier(mV12Hotbar,mV13Inventory.stock,"sword")<weapon.minimum){
            const int steps=mV19SupplyBatches;
            stop();mSupplySession.progress(steps);
            log("End prep: hunting sword unavailable; replanning gear before combat");return true;
        }
        return pauseHunt(player,profile.hostile?"put an iron-or-better sword on the hotbar and use resume":"put a sword on the hotbar and use resume");
    }
    if(!mHuntWeaponReady){
        core::attack::release();hunt.pressed=false;
        if(!core::attack::selectSlot(sword))return pauseHunt(player,"sword selection failed");
        mHuntWeaponReady=true;mHuntEquipWait=4;
    }else if(mHuntEquipWait>0?--mHuntEquipWait==0:hunt.ticks%20==1){
        std::string error;if(!refreshV13(player,error))return pauseHunt(player,"inventory unavailable while verifying the selected sword");
        if(v13::suitableHeldTool(mV13Inventory,sword,weapon))mHuntEquipRetries=0;
        else{
            mHuntWeaponReady=false;
            if(++mHuntEquipRetries>=3)return pauseHunt(player,"suitable sword was not observed in the selected slot");
        }
    }
    const auto eye=eyePosition(player->position());
    sdk::Vec3 aim{prey.at.x,prey.at.y+.5f,prey.at.z};
    for(const float height:{.5f,.25f,.9f})if(const sdk::Vec3 p{prey.at.x,prey.at.y+height,prey.at.z};huntSight(world,eye,p)){aim=p;break;}
    const float range=std::sqrt((aim.x-eye.x)*(aim.x-eye.x)+(aim.y-eye.y)*(aim.y-eye.y)+(aim.z-eye.z)*(aim.z-eye.z));
    const auto rotation=player->rotation(),desired=AimController::angles(eye,aim);
    const auto turn=mV28HuntAim.tick(rotation,desired);
    if(turn.state==AimController::State::Failed)mV28HuntAim=AimController{}; // Knocked about: learn the controls anew.
    else if(turn.state==AimController::State::Aligned)mV28HuntAim.resetTarget(); // It moves on, and so does the time limit.
    if((turn.delta.x||turn.delta.y)&&core::actions.applyTurnDelta)core::actions.applyTurnDelta(player,turn.delta);
    if(hunt.pressed){core::attack::release();hunt.pressed=false;}
    if(hunt.wait>0)--hunt.wait;
    const auto off=AimController::error(desired,rotation);
    const float width=std::max(5.f,14.f/std::max(range,.5f)); // half a body, in degrees
    const bool careful=player->dimension()&&player->dimension()->id()==1; // Lava and long drops all over.
    if(careful&&!hunt.hits&&range<=combat::kReach&&(prey.side||mV20Wait->item=="ender_pearl")){ // An enderman is calm until the first blow, and strikes back hard: not where that throws the player down.
        const auto here=standingBlock(player);
        if(combat::exposed(world,here)){shunPrey(prey.actor,feetBlock(prey.at));return true;}
    }
    if(!hunt.wait&&mHuntWeaponReady&&!mHuntEquipWait&&range<=combat::kReach&&std::abs(off.x)<width&&std::abs(off.y)<width&&core::attack::press()){
        hunt.pressed=true;hunt.wait=combat::kSwing;++hunt.hits;hunt.chase=0;
    }
    std::optional<combat::Step> step;
    if(profile.hostile&&prey.flat<combat::kPersonal)step=combat::step(world,standingBlock(player),aim,true,careful);
    else if(range>2.3f)step=combat::step(world,standingBlock(player),aim,false,careful);
    if(step){hunt.stuck=0;mExecutor.steer(player,sdk::blockCenter(step->cell),step->jump,!step->jump&&prey.flat>3.f);return true;}
    mExecutor.pause(player);
    if(range>combat::kReach&&++hunt.stuck>10){hunt.stuck=0;hunt.detour=true;} // Around whatever is in the way.
    return true;
}
// The shield and blocks for a shelter have to be at hand before anything in the
// Nether is about. True once one of them is on its way to the hotbar.
bool Bot::gearUpForNether(sdk::Player* player){
    if(!player->dimension()||!mInventoryRequired.empty()||mFort||mBlazes.active)return false;
    const auto& bag=mV13Inventory;const bool nether=player->dimension()->id()==1;
    if(!v13::hotbarRoom(bag)&&(!v13::inventoryRoom(bag)||v13::mealSpare(bag).empty()))return false;
    const auto held=[&](const auto& wanted){return std::any_of(mV12Hotbar.begin(),mV12Hotbar.end(),wanted);};
    const auto block=[](const std::string& id){return v21::buildingBlock(id)&&!v12::woodPlanks(id);};
    std::string item;
    if(nether&&v12::quantity(bag.stock,"shield")>0&&!held([](const auto& id){return id=="shield";}))item="shield";
    else if(!nether||held(block)){
        if(mSpearVain<4&&!held(combat::isSpear)&&v13::hotbarRoom(bag))for(const auto& [id,count]:bag.stock)if(count>0&&combat::isSpear(id))item=id;
    }else{
        int most=15;
        for(const auto& [id,count]:bag.stock)if(count>most&&block(id)){most=count;item=id;}
    }
    if(item.empty()||!threats(player).empty())return false;
    mExecutor.reset(player);core::attack::release();mHuntWeaponReady=false;
    mInventoryRequired=item;mEquippingArmor=false;mV37HotbarPhase=0;return true;
}
bool Bot::tickV28Hunt(sdk::Player* player){
    if(!mV20Wait||mV20Wait->action!="hunt")return false;
    if(!core::attack::gameplay()){core::attack::release();mExecutor.reset(player);return true;}
    auto& hunt=mHunt;auto& world=World::get();
    const auto wanted=mV20Wait->item;const auto profile=huntProfile(player);
    if(profile.types.empty())return pauseHunt(player,"nothing here is known to drop "+wanted);
    if(!sdk::nearbyAvailable())return pauseHunt(player,"nearby actor query or native buffer deallocator unavailable");
    if(!world.refresh(player->dimension()?player->dimension()->blockSource():nullptr))return pauseHunt(player,"world unavailable");
    ++hunt.clock;lookForFortress(player);
    if(hunt.ticks++%10==0){
        std::string error;if(!refreshV13(player,error))return pauseHunt(player,"inventory unavailable");
        const int owned=v12::quantity(mV13Inventory.stock,wanted);
        if(owned>hunt.owned){
            if(hunt.owned>=0)log("Hunt: "+std::to_string(owned)+" of "+std::to_string(mV20Expected)+" "+wanted);
            hunt.idle=hunt.failures=0;mRescue.tries=0;
        }
        hunt.owned=owned;
        if(gearUpForNether(player)||betterMeal(player))return true;
    }
    if(v12::quantity(mV13Inventory.stock,wanted)>=mV20Expected){core::attack::release();mExecutor.reset(player);return false;}
    if(++hunt.idle>huntPatience(profile))
        return pauseHunt(player,"nothing gained for a long time; move near what is wanted and use resume",true);
    auto prey=findPrey(player,profile);
    // One that stands next to the bot in a pit is not left behind to look for others up there.
    const bool beside=prey&&prey->flat<14.f&&std::abs(prey->at.y-feetPosition(player->position()).y)<5.f;
    if(const auto here=standingBlock(player);profile.surface&&!hunt.hits&&!beside&&!openToSky(world,here))
        if(const auto roof=openGround(world,here.x,here.z);roof&&roof->y>here.y+5)if(const auto out=wayUp(world,here,hunt.visited)){
            beginHuntLeg(player,Goal{Goal::Type::Near,out->x,out->y,out->z,2,{}},Hunt::Leg::Search);hunt.climbing=true;
            log("Hunt: up to the surface first, at "+std::to_string(out->x)+" "+std::to_string(out->y)+" "+std::to_string(out->z));return true;
        }
    if(prey&&hunt.clock<hunt.apart&&!preyInReach(player,*prey))prey.reset();
    if(hunt.actor&&hunt.hits>0&&!hunt.alive){hunt.actor=nullptr;hunt.hits=0;hunt.settle=20;} // Killed.
    const auto me=feetPosition(player->position());const auto here=standingBlock(player);
    if(!(hunt.actor&&hunt.hits>0&&prey&&prey->actor==hunt.actor)){
        if(hunt.pressed){core::attack::release();hunt.pressed=false;}
        if(const auto item=huntDrop(player)){
            const auto cell=restingCell(feetBlock(*item));
            if(hunt.drop!=cell){hunt.drop=cell;hunt.dropTicks=0;}
            if(++hunt.dropTicks>80){mLostDrops.push_back(cell);return true;}
            const float flat=std::hypot(item->x-me.x,item->z-me.z);
            if(Pickup::within(me,*item)){mExecutor.pause(player);return true;} // The game takes half a second.
            const bool level=std::abs(cell.y-here.y)<=1,careful=player->dimension()&&player->dimension()->id()==1;
            if(level&&flat<6.f)if(const auto step=combat::step(world,here,*item,false,careful)){
                mExecutor.steer(player,sdk::blockCenter(step->cell),step->jump);return true;
            }
            if(level&&flat<2.5f&&combat::standable(world,cell)){mExecutor.steer(player,*item,false);return true;}
            beginHuntLeg(player,Goal{Goal::Type::Near,cell.x,cell.y-1,cell.z,1,{}},Hunt::Leg::Loot);return true;
        }
        if(hunt.settle>0){--hunt.settle;mExecutor.pause(player);return true;}
    }
    // At a spawner more of them keep coming: they are fought from a shelter there,
    // or, where none can be put up, awaited close enough to set it off.
    const auto camp=std::find_if(hunt.fortress.begin(),hunt.fortress.end(),[&](const auto& spot){
        return spot.spawner&&distSq(*spot.spawner,here)<=26*26&&std::abs(spot.spawner->y-here.y)<=6;});
    const FortressScan::Spot* nest=nullptr;
    if(wanted=="blaze_rod")for(const auto& spot:hunt.fortress)if(spot.spawner&&(!nest||distSq(*spot.spawner,here)<distSq(*nest->spawner,here)))nest=&spot;
    if(nest&&hunt.camp<900&&prepareFort(player,*nest->spawner))return true;
    if(prey){
        const auto cell=feetBlock(prey->at);
        if(prey->actor!=hunt.actor){
            hunt.actor=prey->actor;hunt.side=prey->side;hunt.hits=hunt.chase=hunt.stuck=0;hunt.detour=false;mV28HuntAim.resetTarget();
            log("Hunt: going after one at "+std::to_string(cell.x)+" "+std::to_string(cell.y)+" "+std::to_string(cell.z));
        }
        if(++hunt.chase>240||hunt.hits>24){shunPrey(prey->actor,cell);return true;}
        auto kind=profile;if(prey->side){kind.hostile=prey->hostile;kind.surface=false;}
        if(!hunt.detour&&preyInReach(player,*prey))return chasePrey(player,*prey,kind);
        Goal goal{Goal::Type::Near,cell.x,cell.y,cell.z,hunt.detour?1:2,{}};
        if(goal.isInGoal(here)){ // This close, and still something in between.
            hunt.detour=true;goal.radius=1;
            if(goal.isInGoal(here)){
                const auto eye=eyePosition(player->position());
                const auto wall=v19Ray(world,eye,AimController::angles(eye,{prey->at.x,prey->at.y+.5f,prey->at.z}));
                hunt.detour=false;
                if(!wall.valid||!beginTerrain14(player,wall.pos)){shunPrey(prey->actor,cell);return true;}
                const auto target=mDirectBreakTarget;const bool loose=mLooseAbove;
                beginHuntLeg(player,goal,Hunt::Leg::Prey);
                mDirectBreakTarget=target;mV14RouteDig=true;mLooseAbove=loose;return true;
            }
        }
        beginHuntLeg(player,goal,Hunt::Leg::Prey);return true;
    }
    hunt.actor=nullptr;
    if(wanted=="raw_food"&&!mFoodPause&&!mSupplySession.goal.empty()&&player->dimension()->id()==0)if(const auto at=knownFood(player,120.)){
        log("Hunt: no animals in sight; back to the food seen at "+std::to_string(at->x)+" "+std::to_string(at->y)+" "+std::to_string(at->z));
        beginHuntLeg(player,Goal{Goal::Type::Near,at->x,at->y,at->z,8,{}},Hunt::Leg::Search);
        if(++mFoodTrips>4){mFoodTrips=0;mFoodPause=6000;}
        return true;
    }
    if(wanted=="ender_pearl"&&player->dimension()&&player->dimension()->id()==0&&mNight.day(mTicks)&&Settings::get().getBool("waitForNight",true)&&!mNoBurrow){
        if(mHide==Until::No)log("Hunt: endermen come out at night; waiting for it");
        mHide=Until::Night;mExecutor.pause(player);return true;
    }
    if(hunt.heading<0)hunt.heading=int(std::lround(player->rotation().y/45.f))&7; // The way the player faces.
    if(hunt.visited.size()>=64)hunt.visited.erase(hunt.visited.begin());
    if(camp!=hunt.fortress.end()&&++hunt.camp<900){
        const auto right=[&](const BlockPos& cell){const auto d=distSq(*camp->spawner,cell);return d>=72&&d<=132;};
        if(!right(here)&&hunt.camp%20==1)if(const auto way=combat::nearest(world,here,900,right)){
            beginHuntLeg(player,Goal{Goal::Type::Block,way->end.x,way->end.y,way->end.z,0,{}},Hunt::Leg::Search);return true;
        }
        mExecutor.pause(player);return true;
    }
    hunt.camp=0;hunt.visited.push_back(here);
    if(const auto* spot=nextFortressSpot(here)){
        Goal goal{Goal::Type::Near,spot->feet.x,spot->feet.y,spot->feet.z,spot->spawner&&mNoFort?8:2,{}};
        if(goal.isInGoal(here))goal.radius=2; // Above or below it.
        beginHuntLeg(player,goal,Hunt::Leg::Search);
        log("Hunt: none in sight, looking in the fortress at "+std::to_string(spot->feet.x)+" "+std::to_string(spot->feet.y)+" "+std::to_string(spot->feet.z));
        return true;
    }
    if(hunt.failures%5==4)if(const auto back=mTrail.back(4)){ // Nothing leads on from here.
        ++hunt.failures;beginHuntLeg(player,Goal{Goal::Type::Near,back->x,back->y,back->z,3,{}},Hunt::Leg::Search);
        log("Hunt: going back a little to look elsewhere");return true;
    }
    if(wanted=="blaze_rod"&&player->dimension()&&player->dimension()->id()==1){ // To where a fortress is most likely to come into sight.
        if(!hunt.center)hunt.center=here;
        if(hunt.look<100&&(!hunt.scan||!hunt.scan->done())){if(!hunt.look++)log("Hunt: looking around for a fortress");mExecutor.pause(player);return true;}
        hunt.view=std::max(hunt.view,netherLoaded(world,here));const int view=std::max(64,hunt.view);
        if(hunt.aim){
            const int left=std::max(std::abs(hunt.aim->x-here.x),std::abs(hunt.aim->z-here.z));
            if(left<hunt.aimNear-8){hunt.aimNear=left;hunt.aimLegs=0;}else ++hunt.aimLegs;
            if(hunt.aimLegs>6||left<=24)hunt.refused.push_back(*hunt.aim); // Not there again, whatever could not be seen from it.
            if(hunt.aimLegs>6||left<=24||mNether.worth(*hunt.aim,view)<hunt.aimWorth*.4)hunt.aim.reset();
        }
        if(!hunt.aim){
            hunt.aim=mNether.next(here,*hunt.center,view,hunt.refused);
            if(!hunt.aim||std::hypot(double(hunt.aim->x-hunt.center->x),double(hunt.aim->z-hunt.center->z))>1600)
                return pauseHunt(player,"no fortress within 1600 blocks; go farther and use resume",true);
            hunt.track.clear();hunt.aimWorth=mNether.worth(*hunt.aim,view);hunt.aimLegs=0;hunt.aimNear=std::max(std::abs(hunt.aim->x-here.x),std::abs(hunt.aim->z-here.z));
            log("Hunt: fortress not seen in "+std::to_string(mNether.known())+" chunks; on to "+std::to_string(hunt.aim->x)+" "+std::to_string(hunt.aim->z));
        }
        hunt.heading=headingTo(here,*hunt.aim);hunt.track.push_back(here);
    }
    // On the way to a place only what was tried on this way counts, or its own old tracks would lead it in circles.
    const auto next=nextSearchStep(world,here,hunt.heading,hunt.aim?hunt.track:hunt.visited,profile.surface,nests(player));
    hunt.heading=next.heading;
    beginHuntLeg(player,next.goal,Hunt::Leg::Search);
    log("Hunt: none in sight, looking around "+std::to_string(next.goal.x)+" "+std::to_string(next.goal.z));
    return true;
}

void Bot::tickV20Wait(sdk::Player* player){
    if(!mV20Wait||!player)return;
    if(mV20Wait->action=="portal"){
        if(mV20Wait->item=="nether_portal")tickNetherPortal(player);
        else if(mV20Wait->item=="end_exit")tickEndExit(player);
        else tickEndPortal(player);
        return;
    }
    if(core::attack::gameplay()&&(mStationSeeking||mStationTravelling||mV21CraftPhase<0||mV22Phase<0)){
        std::string error;
        if(refreshV13(player,error)&&mV20Wait->action!="equip"&&v21::satisfied(mV13Inventory.stock,mV12Hotbar,mV20Wait->item,mV20Expected)){completeSupplyCheckpoint(player);return;}
        if(mV20Wait->action=="craft"&&mV20Wait->station=="crafting_table"&&mV21CraftPhase<0){
            const auto feet=standingBlock(player);
            for(int x=-3;x<=3;++x)for(int z=-3;z<=3;++z)for(int y=-1;y<=2;++y){
                BlockPos p{feet.x+x,feet.y+y,feet.z+z};
                if(terrain14::name(World::get(),p)=="crafting_table"&&(!mRecoveryStationSeen||*mRecoveryStationSeen!=p)&&directBreakInReach(player,p)){
                    mRecoveryStationSeen=p;resetStationRecovery();
                    mV21CraftPhase=mV21CraftTicks=0;core::v23::watch(true);
                    log("Observed supplied crafting table; retrying retained craft checkpoint");return;
                }
            }
        }
    }
    if((mV21CraftPhase<0||mV22Phase<0)&&mStationRetries>=2&&mStationPause>=200&&!mSupplySession.goal.empty()&&core::attack::gameplay()){
        const int steps=mV19SupplyBatches;stop();mSupplySession.waitingItem.clear();mSupplySession.steps=steps;return; // tickRescue goes on.
    }
    if((mV21CraftPhase<0||mV22Phase<0)&&++mStationPause>=100&&(mStationRetries<2||(!mSupplySession.goal.empty()&&mStationPause<400&&!core::attack::gameplay()))){
        // Try a failed step again from where things stand now, twice at most.
        if(core::attack::gameplay()){++mStationRetries;log("Trying that step again");replanSupply(player);return;}
        if(mStationPause%60==40&&core::attack::uiReady())core::attack::keyDown(27,true); // The screen is still open.
        else if(mStationPause%60==44)core::attack::keyUp();
    }
    if(mV20ClickPhase){
        ++mV20ClickTicks;
        if(mV20ClickPhase==3){core::attack::release();mV20ClickPhase=0;log("V20 click sent; verify recipe output and close inventory");return;}
        if(mV20ClickTicks>120){mV20ClickPhase=0;log("V20 click cancelled: screen not ready");return;}
        if(mV20ClickPhase==1){if(mV20ClickTicks<15||!core::attack::uiReady())return;
            if(!core::attack::uiPointer(mV20ClickX,mV20ClickY)){mV20ClickPhase=0;log("V20 pointer unavailable");return;}
            mV20ClickPhase=2;mV20ClickTicks=0;return;}
        if(!core::attack::uiReady()){mV20ClickPhase=0;log("V20 screen changed; click cancelled");return;}
        if(mV20ClickTicks>=6){if(!core::attack::uiPress()){mV20ClickPhase=0;log("V20 UI click failed");return;}mV20ClickPhase=3;}
        return;
    }
    if(mStationTravelling){
        if(!core::attack::gameplay()){mExecutor.reset(player);failStationRecovery(player,"gameplay lost while approaching support");return;}
        if(++mStationTravelTicks>400){failStationRecovery(player,"approach timed out");return;}
        if(mExecutor.hasPath())return;
        mStationTravelling=false;
        if(mStationApproachGoal&&standingBlock(player)==*mStationApproachGoal){
            mRejectedStationSites.clear();log("station: new support position reached");
        }
    }
    if(mStationSeeking){
        if(approachStation(player)<0)failStationRecovery(player,"no reachable support after walking and terrain search");
        return;
    }
    std::string requiredHotbar;
    if(mV20Wait->action=="equip")requiredHotbar=mV20Wait->item;
    else if(mV20Wait->action=="craft"&&mV21CraftPhase==0&&mV20Wait->station=="crafting_table"&&v12::quantity(mV13Inventory.stock,"crafting_table")>0)requiredHotbar="crafting_table";
    else if(mV20Wait->action=="smelt"&&mV22Phase==0&&v12::quantity(mV13Inventory.stock,"furnace")>0)requiredHotbar="furnace";
    else if(mV20Wait->action=="hunt"){
        const int minimum=huntSwordTier(huntProfile(player));
        if(v12::choose(mV12Hotbar,{"sword",minimum})<1){
            int best=minimum-1;
            for(const auto& [id,count]:mV13Inventory.stock)if(count>0&&v12::tier(id,"sword")>best){
                best=v12::tier(id,"sword");requiredHotbar=id;
            }
        }
    }
    if(mV37HotbarPhase!=0)requiredHotbar=mV37HotbarItem;
    if(!requiredHotbar.empty()){
        const int result=tickV37Hotbar(player,requiredHotbar);
        if(result<0){
            const auto failure=mV30LastUiFailure;
            if(++mStationRetries<=2){log("Planning that step again: "+failure);replanSupply(player);return;}
            stop();log("Supply paused: "+failure);return;
        }
        if(result!=1)return;
    }
    if(tickCast(player)||tickSift(player)||tickSeek(player)||tickDragon(player))return;
    if(tickV28Hunt(player))return;
    if(tickV22Smelt(player))return;
    if(mV20Wait&&mV20Wait->action=="smelt"&&mV22Phase<0)return;
    if(tickV21Craft(player))return;
    if(!core::attack::gameplay()||++mV20Poll<20)return;
    mV20Poll=0;std::string error;if(!refreshV13(player,error))return;
    const auto step=*mV20Wait;bool done=false;
    if(step.action=="equip"){
        done=v12::equipped(mV12Hotbar,step.item);
    }else if(step.action=="station")done=v12::quantity(mV13Inventory.stock,step.item)>0;
    else done=v12::quantity(mV13Inventory.stock,step.item)>=mV20Expected;
    if(!done)return;
    completeSupplyCheckpoint(player);
}
void Bot::completeSupplyCheckpoint(sdk::Player* player){
    if(!mV20Wait||!player)return;
    if(mV20Wait->action=="hunt")mWornSeen=false; // Something may have been broken in the fights.
    log("V20 checkpoint verified: "+mV20Wait->item);mStationRetries=0;mRescue.tries=0;
    replanSupply(player);
}
// Decides on the next step from what is owned now.
void Bot::replanSupply(sdk::Player* player){
    core::attack::release();mDirectBreakTarget.reset();mV14RouteDig=false;
    mExecutor.reset(player);mMode=Mode::Idle;mGoal.reset();
    auto item=mV19Supply;int n=mV19SupplyCount,batches=mV19SupplyBatches;
    mSupplySession.progress(batches);
    resetV20Wait();mV19Supply.clear();
    mV13CommandPlayer=player;for(auto& msg:advanceV19Supply(item,n,batches))log(msg);mV13CommandPlayer=nullptr;
}

// A connected block that can be mined from here. Drops wait on the ground, so
// this needs an item query that is known to work.
std::optional<BlockPos> Bot::nextInVein(sdk::Player* player,const BlockPos& from){
    if(mV10Finish||!mDropsVisible||mRecoveringPortableStation||mVeinMined>=7)return {};
    const auto& world=World::get();
    const auto feet=standingBlock(player);
    std::optional<BlockPos> best;double score=1e30;
    for(int dx=-1;dx<=1;++dx)for(int dy=-1;dy<=1;++dy)for(int dz=-1;dz<=1;++dz){
        const BlockPos p{from.x+dx,from.y+dy,from.z+dz};
        if(p==from||(p.x==feet.x&&p.z==feet.z&&p.y<feet.y)||!world.isBreakable(p)||barred(p))continue; // In reach is in reach, wherever it was skipped from.
        const auto* block=static_cast<const sdk::Block*>(world.getBlock(p));
        const auto* name=block?block->fullName():nullptr;
        if(!name||!World::nameMatches(*name,mMineTarget)||terrain14::fluidAdjacent(world,p)||!directBreakInReach(player,p))continue;
        if(const double d=distSq(p,feet);d<score){score=d;best=p;}
    }
    return best;
}
void Bot::finishPickup(sdk::Player* player,bool reached){
    int gained=0;std::string error;
    if(mV13Live&&!mV13Drop.empty()&&mPickupBaseline>=0&&refreshV13(player,error)){
        mStockThen=v12::quantity(mV13Inventory.stock,mV13Drop);
        gained=mStockThen-mPickupBaseline;
    }
    log(gained>0?"Pickup confirmed: +"+std::to_string(gained)+" "+mV13Drop:
        reached?"Drop area reached; pickup not confirmed":"Drop unreachable; pickup not confirmed");
    // Mining asks for items, so whatever fell out of reach is mined again.
    if(mPickupBaseline>=0&&mV13Live&&mV13Drop!="flint"&&!mRecoveringPortableStation&&(mV10Finish||mMineRemaining>0)){
        const int missing=mVeinMined-std::max(0,gained)/leastYield(mV13Drop);
        mEmptyPickups=gained>0?0:mEmptyPickups+1;
        if(missing>0&&mEmptyPickups<3){
            mMineRemaining+=missing;mV10Finish=false;
            mMadeUpFor+=missing;
            log(std::to_string(missing)+" lost; mining more to make up for it");
        }else if(const int found=std::min(mMadeUpFor,-missing);found>0){ // One given up earlier came along.
            mMadeUpFor-=found;mMineRemaining-=found;
            if(mMineRemaining<=0)mV10Finish=true;
        }
    }
    resetPickup();mGoal.reset();mExecutor.reset(player);mRouteFailures=0;
    if(mV10Finish){
        log("mined "+std::to_string(mMinedCount)+" "+mMineTarget);
        auto item=mV19Supply;int n=mV19SupplyCount,batches=mV19SupplyBatches;
        const bool optionalRecovery=mRecoveringPortableStation||(mV13Drop=="flint"&&batches>0);
        const bool progressed=mV13Live&&mV13ProbeOk&&!mV13Drop.empty()&&mV13DropBaseline>=0&&v12::quantity(mV13Inventory.stock,mV13Drop)>mV13DropBaseline;
        auto stations=mV36Stations;
        const auto waitingDrop=mV13Drop;const int waitingBaseline=mV13DropBaseline;
        stop();
        if(!item.empty()){
            if(!progressed&&!optionalRecovery){
                mSupplySession.awaitDrop(waitingDrop,waitingBaseline,batches);
                mV36Stations=std::move(stations);
                log("Supply awaiting inventory confirmation before resuming parent goal");return;
            }
            mSupplySession.progress(batches);mSupplySession.lost=0;
            mV36Stations=std::move(stations);
            mV13CommandPlayer=player;
            for(auto& msg:advanceV19Supply(item,n,batches))log(msg);
            mV13CommandPlayer=nullptr;
        }
    }
}
// A drop given up for lost may be collected in passing after all.
bool Bot::tickLostDrops(sdk::Player* player){
    std::string error;
    if(mMadeUpFor<=0||mPickup||++mLostPoll%10||!refreshV13(player,error))return false;
    const int owned=v12::quantity(mV13Inventory.stock,mV13Drop);
    const int found=std::min(mMadeUpFor,(owned-mStockThen)/leastYield(mV13Drop));
    if(found<=0)return false;
    mMadeUpFor-=found;mMineRemaining-=found;mStockThen=owned;
    if(mMineRemaining>0)return false;
    mPickupBaseline=owned-found*leastYield(mV13Drop);mV10Finish=true;
    finishPickup(player,true);return true;
}
void Bot::tickPickup(sdk::Player* player){
    if(!core::attack::gameplay()){mExecutor.pause(player);return;}
    auto& p=*mPickup;
    std::string error;
    if(p.inventoryDue()&&mV13Live&&!mV13Drop.empty()&&mPickupBaseline>=0&&refreshV13(player,error)&&
       v12::quantity(mV13Inventory.stock,mV13Drop)-mPickupBaseline>=mVeinMined*leastYield(mV13Drop)){
        finishPickup(player,true);return;
    }
    if(p.lookDue()){
        if(const auto drop=observedDrop(player,*mVeinOrigin))aimAtDrop(*drop);
        // Nothing left on the ground. Only trusted once a drop has been seen,
        // and not at once: the server announces a new item a little later.
        else if(p.seen||(mDropsVisible&&p.ticks>=12)){finishPickup(player,true);return;}
    }
    if(++p.ticks>Pickup::kLimit+100*mVeinMined){finishPickup(player,false);return;}
    const auto here=standingBlock(player);
    const auto item=p.seen.value_or(sdk::Vec3{p.cell.x+.5f,float(p.cell.y),p.cell.z+.5f});
    const auto at=standingPosition(World::get(),feetPosition(player->position()));
    const bool within=Pickup::within(at,item);
    if(within||mGoal->isInGoal(here)){
        // Lean towards it without leaving the block underneath.
        mExecutor.reset();
        if(within)mExecutor.pause(player);
        else mExecutor.steer(player,{std::clamp(item.x,here.x+.1f,here.x+.9f),at.y,std::clamp(item.z,here.z+.1f,here.z+.9f)},false);
        if(++p.waited<Pickup::kWait)return;
        if(p.exact){loseDrop(player,"not collected");return;}
        p.exact=true;p.waited=0;mGoal=Goal{Goal::Type::Block,p.cell.x,p.cell.y,p.cell.z,0};
    }
    if(!mExecutor.hasPath()){
        requestPath(player);
        if(!mPickup||mDirectBreakTarget||mV21Place)return;
    }
    if(auto blocked=mExecutor.tick(player))retryV16Route(player,"movement blocked or timed out",blocked);
}

void Bot::failV18Break(sdk::Player* player,const BlockPos& target,const std::string& why){
    core::attack::release();mExecutor.reset(player);
    if(mRecoveringPortableStation&&!mV14RouteDig){
        log("Portable station left in place: "+why);
        mV10Finish=true;finishPickup(player,false);return;
    }
    if(mMode==Mode::Build){
        if(mV14RouteDig&&mSite.walking){retryV16Route(player,why);return;}
        mV14RouteDig=false;mDirectBreakTarget.reset();
        if(std::erase(mScaffold,target)){log("scaffold left behind: "+why);return;}
        if(std::exchange(mSideJob.active,false)){mSideJob.failed.push_back(target);return;}
        deferBuildCell(why);return;
    }
    if(++mV18Failures>=8){stop();log("V18 repeated break failures: "+why);return;}
    if(mV14RouteDig){retryV16Route(player,why);return;}
    mV18FailedOres.push_back(target);mDirectBreakTarget.reset();mGoal.reset();mScanState.reset();mPendingScan.reset();mMineScanCooldown=5;
    log("V18 skipping failed ore; rescanning: "+why);
    if(mMode==Mode::Mine&&player&&mVeinMined>0)beginPickup(player,*mVeinOrigin); // Keep the drops already earned.
}

// Walking needs nothing from the launcher; breaking, placing and crafting do.
void Bot::stopWithoutInput(const char* what){
    stop();
    log(std::string("Stopped: ")+what,1200);
    log("Turn on Pojav Controls in LeviLauncher's mods, then repeat the command",1200);
    log(core::attack::uiStatus(),1200);
}

void Bot::resetV18Torch(){
    mTorchEquipping=false;
    core::attack::releaseUse();mV19TorchSupport.reset();mV18TorchPos.reset();mV18TorchPhase=0;mV18TorchTicks=0;mV18TorchSlot=0;
}
bool Bot::tickV18Torch(sdk::Player* player,const BlockPos& feet){
    if(!mV18TorchRequested&&!mV18TorchPos&&!mTorchEquipping)return false;
    auto& w=World::get();
    if(mV18LastFeet && *mV18LastFeet!=feet)mV18TorchSteps+=int(std::min(7.0,std::sqrt(distSq(*mV18LastFeet,feet))));
    mV18LastFeet=feet;
    if(mV18TorchCooldown>0)--mV18TorchCooldown;
    if(mTorchEquipping){
        const int result=tickV37Hotbar(player,"torch");
        if(result==0)return true;
        mTorchEquipping=false;
        if(result<0){resetV18Torch();mV18TorchRequested=false;mV18TorchCooldown=240;}
        return true;
    }
    if(mDirectBreakTarget||mPickup||mScanState||mPendingScan||mComputing.load()){if(mV18TorchPos){resetV18Torch();mV18TorchCooldown=240;}return false;}
    if(!mV18TorchPos&&!mV18TorchRequested&&mGoal&&mGoal->type==Goal::Type::Near&&directBreakInReach(player,{mGoal->x,mGoal->y,mGoal->z}))return false;
    if(!core::attack::gameplay()){
        if(mV18TorchPos){resetV18Torch();mV18TorchRequested=false;mV18TorchCooldown=240;}
        return mV18TorchRequested;
    }
    auto finish=[&](const std::string& msg){resetV18Torch();mV18TorchRequested=false;mV18TorchCooldown=240;mV12Selected=false;log(msg);};
    if(!mV18TorchPos){
        std::string error;if(!refreshV13(player,error)){finish("V18 torch inventory unavailable");return false;}
        int slot=0;for(int i=0;i<9;++i)if(mV13Inventory.hotbar[i]=="torch"){slot=i+1;break;}
        if(!slot){
            if(v12::quantity(mV13Inventory.stock,"torch")>0){
                mV37HotbarPhase=0;mTorchEquipping=true;mV18TorchRequested=true;
                log("Equipping owned torches through native inventory transfer");return true;
            }
            finish("V18 no torch; craftplan torch 16");return false;
        }
        const int dirs[4][2]={{1,0},{0,1},{-1,0},{0,-1}};
        const auto eye=eyePosition(player->position());
        // Wall first; leave floor clear for the pathfinder.
        for(int wall=1;wall>=0&&!mV18TorchPos;--wall)for(auto& d:dirs){
            if(mV18TorchPos)break;
            BlockPos p{feet.x+d[0],feet.y+wall,feet.z+d[1]};
            if(w.classify(p)!=World::Class::Air||terrain14::fluidAdjacent(w,p))continue;
            for(int k=0;k<(wall?4:1);++k){
                BlockPos support=wall?BlockPos{p.x+dirs[k][0],p.y,p.z+dirs[k][1]}:BlockPos{p.x,p.y-1,p.z};
                if(!terrain14::natural(terrain14::name(w,support))||!w.canWalkOn(support))continue;
                int dx=p.x-support.x,dy=p.y-support.y,dz=p.z-support.z;
                int face=dy==1?1:dx==1?5:dx==-1?4:dz==1?3:2;
                auto c=sdk::blockCenter(support);sdk::Vec3 aim{c.x+.46f*dx,c.y+.46f*dy,c.z+.46f*dz};
                auto hit=v19Ray(w,eye,AimController::angles(eye,aim));
                if(hit.valid&&hit.pos==support&&hit.face==face){mV18TorchPos=p;mV19TorchSupport=PlaceTask{p,support,static_cast<std::uint8_t>(face)};break;}
            }
        }
        if(!mV18TorchPos){finish("V18 no safe torch support");return false;}
        mExecutor.pause(player);core::attack::release();
        if(!core::attack::selectSlot(slot)){finish("V18 torch slot failed");return false;}
        mV18TorchSlot=slot;mV18TorchPhase=1;mV18TorchTicks=0;mV18TorchAim.resetTarget();return true;
    }
    if(!mV19TorchSupport){finish("V19 missing torch support");return true;}
    const auto p=*mV18TorchPos;const BlockPos support=mV19TorchSupport->click;const int face=mV19TorchSupport->face;auto n=terrain14::name(w,p);
    if(n=="torch"||n=="wall_torch"){mV18TorchSteps=0;mV20LastTorch=p;finish("V20 torch placed and verified");return true;}
    if(w.classify(p)!=World::Class::Air||!terrain14::natural(terrain14::name(w,support))||!w.canWalkOn(support)||terrain14::fluidAdjacent(w,p)||++mV18TorchTicks>100){finish("V18 torch cancelled or not verified");return true;}
    if(mV18TorchPhase==1){if(mV18TorchTicks<5)return true;mV18TorchPhase=2;}
    if(mV18TorchPhase==2){
        auto eye=eyePosition(player->position());auto rot=player->rotation();auto c=sdk::blockCenter(support);
        sdk::Vec3 aim{c.x+.46f*(p.x-support.x),c.y+.46f*(p.y-support.y),c.z+.46f*(p.z-support.z)};
        auto hit=v19Ray(w,eye,rot);
        if(hit.valid&&hit.pos==support&&hit.face==face){if(!core::attack::pressUse()){finish("V18 right click failed");return true;}mV18TorchPhase=3;mV18TorchTicks=0;return true;}
        if(!core::actions.applyTurnDelta){finish("V18 torch turn unavailable");return true;}
        auto step=mV18TorchAim.tick(rot,AimController::angles(eye,aim),.12f);
        if(step.state==AimController::State::Failed){finish("V18 torch aim failed");return true;}
        if(step.delta.x||step.delta.y)core::actions.applyTurnDelta(player,step.delta);return true;
    }
    if(mV18TorchPhase==3&&mV18TorchTicks>=2){core::attack::releaseUse();mV18TorchPhase=4;mV18TorchTicks=0;}
    if(mV18TorchPhase==4&&mV18TorchTicks>15)finish("V18 torch right click not verified");return true;
}

void Bot::onPathFinished(sdk::Player *player) {
    if(mV16Explore && mGoal && mGoal->isInGoal(routeBlock(player))){
        mV16Explore=false;mGoal.reset();mRouteFailures=0;mMineScanCooldown=0;
        mScanState.reset();mBlacklist.clear();log("V16 new region reached; rescanning "+mMineTarget);return;
    }
    if (mGoal && !mGoal->isInGoal(routeBlock(player))) {
        // A deliberately truncated V14 path is normal when its first edge was reached.
        if(mV14EdgeDest && *mV14EdgeDest==routeBlock(player)){mV14EdgeDest.reset();trackV36RouteProgress(routeBlock(player));return;}
        // Partial path or failed execution: never announce success prematurely.
        if(mMode==Mode::Goto||mMode==Mode::Mine)retryV16Route(player,"path execution incomplete");
        else if(mMode==Mode::Build){
            if(++mRouteFailures>=4)abandonSite("route incomplete");
        }
        else if(++mRouteFailures>=8){log("V3: route retry limit");stop();}
        return;
    }
    mRouteFailures = 0;
    if(mPortalReturning&&mMode==Mode::Goto){
        if(mGoal->type!=Goal::Type::Any&&nextWayBack(player))return;
        mPortalReturning=false;mMode=Mode::Idle;mGoal.reset();mExecutor.reset(player);mEndTicks=0;
        if(mEndPhase==2)mEndPhase=1; // Not lit yet: the flint and steel first.
        mPortalRested=false;
        log("Recorded portal approach reached; resuming dimension travel");return;
    }
    if(mEndTravelling&&mMode==Mode::Goto){
        mEndTravelling=false;mMode=Mode::Idle;mGoal.reset();mExecutor.reset(player);mEndPhase=1;mEndTicks=0;mEndAim.resetTarget();
        log("End frame approach reached");return;
    }
    if(mStationTerrainTravelling&&mMode==Mode::Goto){
        mStationTerrainTravelling=mStationTravelling=false;mMode=Mode::Idle;mGoal.reset();mExecutor.reset(player);
        mRejectedStationSites.clear();mStationFailures=0;
        log("station: support approach reached; resuming workstation task");return;
    }
    if(mHuntTravelling&&mMode==Mode::Goto){
        if(mHunt.leg==Hunt::Leg::Search&&mGoal){mHunt.visited.push_back({mGoal->x,mGoal->y,mGoal->z});mHunt.track.push_back(mHunt.visited.back());mHunt.failures=0;}
        endHuntLeg(player);
        // Right there, also if that is in the middle of a lake: the way to its shore must not begin it anew.
        if(auto& s=mSeek;mV20Wait&&mV20Wait->action=="seek"&&s.leg==Seek::Leg::Go&&s.place&&!mSurveyEndCenter&&!s.scan&&endportal::apart(*s.place,standingBlock(player))<=16){
            log("Stronghold: looking through the ground around here");s.scan.emplace(standingBlock(player));
        }
        return;
    }
    if (mMode == Mode::Goto) {
        log(mStrongholdTravelling?(mStrongholdLateral?"Second survey area reached; use strongeye again":
            "Estimated stronghold area reached; survey again before excavating"):"goal reached");
        stop();
        return;
    }
    if (mMode==Mode::Farm && mGoal) {
        const BlockPos p{mGoal->x,mGoal->y,mGoal->z};
        mGoal.reset();
        const auto* name=cropAt(p);
        if(name && Settings::get().getBool("allowBreak")){
            mFarmCrop=*name;beginDirectBreak(p);
        }else mBlacklist.push_back(p);
        return;
    }
    if (mMode == Mode::GotoBlock) {
        log("block reached");
        stop();
        return;
    }
    if (mMode == Mode::Build) {
        mGoal.reset(); // arrived at the current cell; tickBuild evaluates in reach
        (void)player;
        return;
    }
    if (mMode == Mode::Mine && mGoal) {
        const BlockPos target{mGoal->x, mGoal->y, mGoal->z};
        if(Settings::get().getBool("v14Dig",true)&&!directBreakInReach(player,target)){
            auto eye=eyePosition(player->position());auto c=sdk::blockCenter(target);
            for(int i=1;i<64;++i){float t=i/64.f;BlockPos p=feetBlock({eye.x+(c.x-eye.x)*t,eye.y+(c.y-eye.y)*t,eye.z+(c.z-eye.z)*t});
                if(p==target)break;
                if(!World::get().canWalkThrough(p)){if(beginTerrain14(player,p))return;break;}
            }
        }
        if (World::get().isSolid(target) && safeV26Mine(player,target) && directBreakInReach(player, target)) {
            beginDirectBreak(target);
        } else {
            if(!mV19Supply.empty()&&(mMineTarget=="crafting_table"||mMineTarget=="furnace")){
                retryV16Route(player,"portable station face blocked");return;
            }
            mBlacklist.push_back(target);
            mGoal.reset();
            mMineScanCooldown = 0;
        }
        (void)player;
    }
    if (mMode == Mode::Follow) {
        // Continuous follow: refresh the goal to the target's current position.
        mGoal.reset();
        mFollowRefreshCooldown = 0;
    }
    if (mMode == Mode::Explore) {
        mExploreFailures = 0;
        mGoal.reset(); // onTick picks the next direction
    }
}

std::vector<std::string> Bot::uiDiagnostics(){
    std::unique_lock lock(mV23TickMutex,std::try_to_lock);
    if(!lock)return {};
    return {"UI: "+mV24LastUi,"Last failure: "+mV30LastUiFailure};
}

void Bot::onTick(sdk::Player *player) {
    std::unique_lock lock(mV23TickMutex,std::try_to_lock);if(!lock)return;
    mV23LastTick=std::chrono::steady_clock::now();mV23TickThread=std::this_thread::get_id();
    // Catch only exceptions escaping our own update. Do not intercept the game's original tick.
    const bool active=mMode!=Mode::Idle;
    mUserStopped=false;
    try {
        tickImpl(player);
        // A task that ends in deep water must not let the player sink.
        if(active&&mMode==Mode::Idle&&!mUserStopped&&!mLiquidTicks&&player&&mLastTickPosition&&inDeepWater(player)){
            mLiquidTicks=1;mShoreDelay=0;log("In deep water; swimming to the nearest shore (!stop; to take over)");
        }
    }
    catch (const std::exception &e) {
        core::attack::release(); stop(); log(std::string("V11 bot exception: ")+e.what());
    } catch (...) {
        core::attack::release(); stop(); log("V11 unknown bot exception; stopped");
    }
}

void Bot::onClientUiTick(sdk::ClientInstance* client){
    using namespace std::chrono;
    std::unique_lock lock(mV23TickMutex,std::try_to_lock);if(!lock||!client||(!mV20Wait&&!mTorchEquipping&&mInventoryRequired.empty())||(mMode!=Mode::Idle&&!mTorchEquipping&&mInventoryRequired.empty()))return;
    const auto now=steady_clock::now();
    if(now-mV23LastTick<milliseconds(150)||now-mV23LastUi<milliseconds(50))return;
    if(!Settings::get().getBool("v23UiPulse",true))return;
    const bool craft=mV21CraftPhase>0,smelt=mV22Phase>0,station=mV37HotbarPhase>0;
    if(!craft&&!smelt&&!station&&!mV20ClickPhase)return;
    mV23LastUi=now;
    const bool sameThread=mV23TickThread==std::this_thread::get_id();
    try{
        // No dereference of player or world on the UI-only path.
        sdk::Player* player=nullptr;
        if(sameThread){player=client->localPlayer();if(!player||player->level()!=mLevel){core::attack::release();return;}}
        if(!mV23UiPulseLogged){log(std::string("V24 client UI pulse: ")+(sameThread?"same thread":"input only"));mV23UiPulseLogged=true;}
        if(station)tickV37Hotbar(player,mV37HotbarItem);
        else if(craft&&mV21CraftPhase!=20&&mV21CraftPhase!=21)tickV21Craft(player);
        else if(smelt&&mV22Phase!=1&&mV22Phase!=2)tickV22Smelt(player);
        else if(sameThread&&mV20ClickPhase)tickV20Wait(player);
    }catch(...){core::attack::release();mV24LastUi="UI update exception";mV30LastUiFailure=mV24LastUi;mV21CraftPhase=-1;mV22Phase=-1;log("V24 UI update stopped after exception");}
}
void Bot::tickV12Input(){
    if(!core::attack::gameplay()){
        core::attack::release();mV12FightHeld=false;
        if(++mV12UiWait>200){stop();log("V12 input cancelled (HUD unavailable)");}return;
    }
    mV12UiWait=0;
    if(mV12Slot){int slot=mV12Slot;mV12Slot=0;
        if(!core::attack::selectSlot(slot)){stop();log("V12 key bridge unavailable");return;}
        log("V15 slot key down: "+std::to_string(slot)+" (verify visually)");return;
    }
    if(mV12FightHeld){core::attack::release();mV12FightHeld=false;--mV12Fight;mV12FightDelay=12;return;}
    if(mV12FightDelay>0){--mV12FightDelay;
        if(mV12Fight>0){if(Settings::get().getBool("v21ShieldUse",false))core::attack::pressUse();else core::attack::keyDown(16);}return;}
    core::attack::release();
    if(mV12Fight>0){if(!core::attack::press()){stop();log("V12 attack unavailable");return;}mV12FightHeld=true;}
}
void Bot::tickEyeSurvey(sdk::Player* player,int dimension){
    if(mEyeThrowRelease){core::attack::releaseUse();mEyeThrowRelease=false;}
    if(mEyeThrowQueued&&std::chrono::steady_clock::now()>=mEyeThrowDeadline){
        mEyeThrowQueued=false;log("Eye throw request expired without using an eye");
    }
    if((!mEyeSurvey.active()&&!mEyeThrowQueued)||!player||!core::attack::gameplay())return;
    if(dimension!=0||mMode!=Mode::Idle||(mV20Wait&&mV20Wait->action!="seek")||!mSupplySession.goal.empty()){
        mEyeSurvey.cancel();mEyeThrowQueued=false;
        return;
    }
    if(mEyeThrowQueued){
        auto cancel=[&](const char* reason){mEyeThrowQueued=false;log(reason);};
        const auto feet=playerFeetBlock(player->position());
        auto& world=World::get();
        if(!feet||!world.refresh(player->dimension()->blockSource())||
           !openToSky(world,*feet)||!terrain14::fullSupport26(world,{feet->x,feet->y-1,feet->z})){
            cancel("Eye throw cancelled: stand on dry, supported ground with open sky");return;
        }
        if(!mEyeThrowStand)mEyeThrowStand=feet;
        if(*feet!=*mEyeThrowStand){cancel("Eye throw cancelled: player moved");return;}
        const auto eye=eyePosition(player->position());
        const auto rotation=player->rotation();
        auto clear=[&](sdk::Vec2 look){
            const auto hit=v19Ray(world,eye,look);
            return look.x<=-15.f&&!hit.valid&&!hit.uncertain;
        };
        if(!clear(rotation)){
            if(!core::actions.applyTurnDelta){cancel("Eye throw cancelled: aim up at clear sky manually");return;}
            if(mEyeThrowLook&&!clear(*mEyeThrowLook)){mEyeThrowLook.reset();mEyeThrowAim.resetTarget();}
            if(!mEyeThrowLook)for(const float offset:{0.f,45.f,-45.f,90.f,-90.f,180.f}){
                const sdk::Vec2 candidate{-60.f,AimController::wrap(rotation.y+offset)};
                if(clear(candidate)){mEyeThrowLook=candidate;break;}
            }
            if(const sdk::Vec2 up{-88.f,rotation.y};!mEyeThrowLook&&clear(up))mEyeThrowLook=up; // Down in a pit. It flies its own way anyhow.
            if(!mEyeThrowLook){cancel("Eye throw cancelled: no clear upward direction");return;}
            const auto aim=mEyeThrowAim.tick(rotation,*mEyeThrowLook,.8f);
            if(aim.state==AimController::State::Failed){cancel("Eye throw cancelled: couldn't align with clear sky");return;}
            if(aim.delta.x||aim.delta.y)core::actions.applyTurnDelta(player,aim.delta);
            return;
        }
        const sdk::NearbyActors previousEyes(player,{24.f,18.f,24.f},70);
        if(previousEyes.begin&&previousEyes.begin!=previousEyes.end){
            cancel("Eye throw cancelled: another eye is already nearby");return;
        }
        std::string error;
        if(!refreshV13(player,error)||!v13::holding(mV13Inventory,"ender_eye")||
           !canSpendSurveyEye(v12::quantity(mV13Inventory.stock,"ender_eye"))){
            cancel("Eye throw cancelled: hold an Eye of Ender and keep at least 13 total");return;
        }
        mEyeThrowQueued=false;
        if(!core::attack::pressUse()){log("Eye throw input unavailable");return;}
        mEyeThrowRelease=true;mEyeSurvey.arm();
        return;
    }
    // Bedrock 1.26.60 ActorType::EyeOfEnder = 70. Consume positions only.
    const sdk::NearbyActors eyes(player,{36.f,24.f,36.f},70);
    const auto anchor=mEyeSurvey.lastPosition().value_or(player->position());
    std::optional<sdk::Vec3> candidate;
    const bool tracking=mEyeSurvey.lastPosition().has_value();
    double best=tracking?16.0:25.0;
    if(eyes.begin)for(auto it=eyes.begin;it!=eyes.end;++it){
        if(!it->mActor)continue;
        const auto pos=static_cast<sdk::Actor*>(it->mActor)->position();
        if(!usablePlayerPosition(pos))continue;
        const double dx=double(pos.x)-anchor.x,dy=double(pos.y)-anchor.y,dz=double(pos.z)-anchor.z;
        const double distance=dx*dx+dy*dy+dz*dz;
        if(distance<best){best=distance;candidate=pos;}
    }
    if(candidate)mEyeEnd=candidate;
    if(const auto result=mEyeSurvey.tick(candidate)){
        mEyeFlight=*result;
        if(!result->ray){log("No usable Eye of Ender flight observed; try again from an open area");return;}
        if(result->estimate){
            log("Estimated stronghold X/Z: "+std::to_string(result->estimate->x)+" "+std::to_string(result->estimate->z)+
                " (approximate; confirm with another eye)");
        }else{
            const auto& ray=*result->ray;
            log("Eye bearing recorded: X "+std::to_string(ray.dx)+" Z "+std::to_string(ray.dz)+
                "; step at least 32 blocks to the side and use strongeye again");
        }
    }
}

void Bot::tickEndRingSurvey(sdk::Player* player,int dimension){
    if(!mRingSurvey.active()||!player||!core::attack::gameplay())return;
    const auto feet=playerFeetBlock(player->position());
    auto& world=World::get();
    if(!feet||dimension!=0||mMode!=Mode::Idle||mV20Wait||!mSupplySession.goal.empty()||
       distSq(*feet,mRingSurvey.origin())>9.||!world.refresh(player->dimension()->blockSource())){
        mRingSurvey.cancel();log("End ring survey cancelled: the player or world changed");return;
    }
    const auto state=mRingSurvey.tick(world);
    if(state==endportal::RingSurvey::State::Found){
        const auto center=*mRingSurvey.result();mSurveyEndCenter=center;
        log("Verified End portal ring at "+std::to_string(center.x)+" "+std::to_string(center.y)+" "+
            std::to_string(center.z)+"; approach its room before using enterend");
    }else if(state==endportal::RingSurvey::State::Exhausted){
        log("No complete End ring observed in the surveyed loaded blocks");
    }
}

// ----- The dragon -----
// First the crystals that heal it, shot from the ground; those in cages stay. Then
// arrows while it flies, and the sword from below whenever it sits on the portal.
static constexpr int kDragonPatience=72000; // an hour
bool Bot::awayFromDragon(sdk::Player* player)const{
    const auto me=feetPosition(player->position());
    if(inBreath(me,dragon::kBreath))return false;
    if(!mDragon.body)return true;
    const float far=dragon::apart(me,mDragon.body->x,mDragon.body->z);
    return mDragon.still>=8?far<4.f||far>9.5f:far>9.5f; // Neither its head nor its wings are down there.
}
bool Bot::pauseDragon(const std::string& why){stop();log("Dragon paused: "+why);if(mBeat)mRescue.next="dragon exit";return true;}
int Bot::inHand(const std::string& item){
    for(int i=0;i<9;++i)if(mV12Hotbar[std::size_t(i)]==item)return i+1;
    if(v12::quantity(mV13Inventory.stock,item)<1)return -1;
    mInventoryRequired=item;mEquippingArmor=false;mV37HotbarPhase=0;return 0;
}
void Bot::lowerBow(){
    if(mDragon.bow!=DragonHunt::Bow::Rest)core::attack::releaseUse();
    mDragon.bow=DragonHunt::Bow::Rest;mDragon.draw=0;
}
Bot::Volley Bot::shootAt(sdk::Player* player,sdk::Vec2 look,float within){
    auto& d=mDragon;using Bow=DragonHunt::Bow;
    const int slot=inHand("bow");
    if(slot<=0){lowerBow();return slot?Volley::Unable:Volley::Busy;}
    mExecutor.pause(player);
    if(d.bow==Bow::Rest){
        if(!holdBlaze(slot))return Volley::Busy;
        if(!core::attack::pressUse())return Volley::Unable;
        d.bow=Bow::Draw;d.draw=0;
    }
    const auto rotation=player->rotation();
    const auto off=AimController::error(look,rotation);
    if(d.draw>90)within=std::max(within,1.3f); // As close as this phone gets.
    if(++d.draw>=dragon::kDraw&&std::abs(off.x)<=within&&std::abs(off.y)<=within){lowerBow();return Volley::Shot;}
    if(d.draw>200){lowerBow();return Volley::Unable;}
    const auto step=mV21CombatAim.tick(rotation,look,within*.6f);
    if(step.state==AimController::State::Failed)mV21CombatAim=AimController{};
    else if(step.state==AimController::State::Aligned)mV21CombatAim.resetTarget();
    if((step.delta.x||step.delta.y)&&core::actions.applyTurnDelta)core::actions.applyTurnDelta(player,step.delta);
    return Volley::Busy;
}
void Bot::watchDragon(sdk::Player* player){
    auto& d=mDragon;const auto& world=World::get();const auto me=feetPosition(player->position());
    if(std::exchange(d.watched,mTicks)==mTicks)return;
    ++d.clock;if(d.unseen<1000000)++d.unseen;
    if(!sdk::nearbyAvailable())return;
    const auto each=[&](float range,int type,auto visit){
        const sdk::NearbyActors actors(player,{range,range,range},type);
        if(!actors.begin||actors.end<actors.begin||actors.end-actors.begin>256)return false;
        for(auto it=actors.begin;it!=actors.end;++it)if(it->mActor)if(const auto at=static_cast<sdk::Actor*>(it->mActor)->position();usablePlayerPosition(at))visit(at);
        return true;
    };
    std::optional<sdk::Vec3> body;
    each(110.f,dragon::kDragon,[&](const sdk::Vec3& at){if(!body)body=at;});
    if(body){
        if(d.body&&d.unseen<=2){
            const sdk::Vec3 v{body->x-d.body->x,body->y-d.body->y,body->z-d.body->z};
            d.speed={d.speed.x*.6f+v.x*.4f,d.speed.y*.6f+v.y*.4f,d.speed.z*.6f+v.z*.4f};
            d.still=std::hypot(v.x,v.y,v.z)<.08f?d.still+1:0;
        }else{d.speed={};d.still=0;}
        d.body=body;d.unseen=0;d.met=true;
    }else if(d.unseen>20){d.body.reset();d.still=0;}
    std::vector<sdk::Vec3> balls;
    each(48.f,dragon::kBall,[&](const sdk::Vec3& at){balls.push_back(at);});
    if(d.clock%20==0||!balls.empty())mBreath.clear();
    for(const auto& ball:balls){
        std::optional<sdk::Vec3> before;float least=2.5f;
        for(const auto& old:d.balls)if(const float far=std::hypot(old.x-ball.x,old.y-ball.y,old.z-ball.z);far<least){least=far;before=old;}
        mBreath.push_back(dragon::impact(ball,before,me));
    }
    d.balls=std::move(balls);
    if(d.body){
        const bool low=dragon::apart(*d.body,.5f,.5f)<24.f&&d.body->y<(d.top?float(*d.top):66.f)+12.f;
        const sdk::Vec3 to{me.x-d.body->x,me.y-d.body->y,me.z-d.body->z};const float far=std::hypot(to.x,to.y,to.z);
        const bool coming=far<60.f&&(to.x*d.speed.x+to.y*d.speed.y+to.z*d.speed.z)>.85f*far*std::hypot(d.speed.x,d.speed.y,d.speed.z)&&d.speed.y<-.2f;
        d.calm=low||coming?0:d.calm+1;
    }else d.calm=1000;
    if(d.clock%4==0){d.clouds.clear();each(26.f,dragon::kCloud,[&](const sdk::Vec3& at){d.clouds.push_back(at);});}
    if(d.clock%10==0){
        std::vector<sdk::Vec3> now;
        if(each(110.f,dragon::kCrystal,[&](const sdk::Vec3& at){now.push_back(at);})||d.unseen==0){
            const auto same=[](const sdk::Vec3& a,const sdk::Vec3& b){return dragon::apart(a,b.x,b.z)<2.f;};
            for(auto& p:d.pillars)if(!p.caged)p.caged=dragon::caged(world,p.at);
            const auto gone=std::erase_if(d.pillars,[&](const auto& p){return dragon::apart(me,p.at.x,p.at.z)<62.f&&std::none_of(now.begin(),now.end(),[&](const auto& at){return same(at,p.at);});});
            for(const auto& at:now)if(std::none_of(d.pillars.begin(),d.pillars.end(),[&](const auto& p){return same(at,p.at);}))d.pillars.push_back({at,0,0,dragon::caged(world,at),false});
            if(gone)log("Dragon: crystal destroyed, "+std::to_string(d.pillars.size())+" left");
        }
    }
    if(!d.top&&d.clock%20==0&&dragon::apart(me,0,0)<72.f)
        for(int y=100;y>40;--y)if(terrain14::name(world,{0,y,0})=="bedrock"&&terrain14::name(world,{0,y-1,0})=="bedrock"){d.top=y;break;}
}
bool Bot::inBreath(const sdk::Vec3& at,float reach)const{return dragon::breathed(mDragon.clouds,at,reach)||dragon::breathed(mBreath,at,reach);}
bool Bot::guardDragon(sdk::Player* player){
    if(!mV20Wait||mV20Wait->action!="dragon"||!player->dimension()||player->dimension()->id()!=2||!core::attack::gameplay()||
       !World::get().refresh(player->dimension()->blockSource()))return false;
    watchDragon(player);
    const auto me=feetPosition(player->position());
    const auto here=standingBlock(player);const auto& hole=mDragon.hole;
    if(!inBreath(me,mDragon.still>8?5.6f:dragon::kBreath)||(hole&&here.x==hole->x&&here.z==hole->z&&here.y<=hole->y+1)){mDragon.escape.reset();return false;}
    return leaveBreath(player);
}
// Out of its breath before anything else, and away from where a ball of it will land.
bool Bot::leaveBreath(sdk::Player* player){
    auto& d=mDragon;const auto me=feetPosition(player->position());
    if(!inBreath(me,d.still>8?5.6f:dragon::kBreath))return false;
    const auto& world=World::get();
    const auto here=standingBlock(player);std::optional<combat::Way> way;
    if(d.escape&&*d.escape!=here&&!inBreath(sdk::blockCenter(*d.escape),dragon::kBreath+.3f))way=combat::nearest(world,here,1500,[&](const BlockPos& p){return p==*d.escape;});
    if(!way)way=combat::nearest(world,here,1500,[&](const BlockPos& p){return !inBreath(sdk::blockCenter(p),dragon::kBreath+.6f);});
    if(!way)return healInHole(player); // In a pit, its own half-dug hole for one: out of reach downwards.
    d.escape=way->end;d.hole.reset();
    if(!mEatItem.empty()){core::attack::releaseUse();mEatItem.clear();mEatTicks=0;mEatHeld=false;mEatCooldown=20;mV12Selected=false;}
    if(mV21Place)resetV21Place();
    if(mHuntTravelling)endHuntLeg(player);
    if(mV21Combat)resetV21Combat();
    lowerBow();mExecutor.steer(player,sdk::blockCenter(way->first.cell),way->first.jump,!way->first.jump);return true;
}
void Bot::beginDragonLeg(sdk::Player* player,const Goal& goal,DragonHunt::Leg leg){lowerBow();mDragon.leg=leg;beginHuntLeg(player,goal,Hunt::Leg::Search);}
bool Bot::tickDragonLeg(sdk::Player* player){
    auto& d=mDragon;auto& leg=mHunt;using Leg=DragonHunt::Leg;
    if(!mGoal){endHuntLeg(player);return true;}
    if(d.clock>kDragonPatience)return pauseDragon("it takes too long; use dragon to go on");
    watchDragon(player);
    const bool sitting=d.still>=8&&d.body&&dragon::apart(*d.body,.5f,.5f)<4.f;
    if(d.leg!=Leg::Island&&(inBreath(feetPosition(player->position()),dragon::kBreath)||(sitting?d.leg!=Leg::Spot&&d.leg!=Leg::Under:d.leg==Leg::Under))){endHuntLeg(player);return true;}
    if(d.leg!=Leg::Exit&&!mDirectBreakTarget&&!mV21Place&&mayCharge(player)&&terrain14::name(World::get(),{standingBlock(player).x,standingBlock(player).y-1,standingBlock(player).z})=="end_stone"){endHuntLeg(player);return true;}
    if(++leg.legTicks%10||mDirectBreakTarget||mV21Place||mV21Combat||mV26LandingWait>0)return false;
    if(d.leg!=Leg::Exit&&healthLost(player)>=10&&!d.resting){endHuntLeg(player);return true;}
    const double left=mGoal->heuristic(standingBlock(player));
    if(leg.legTicks==10||left<leg.nearest-1){leg.nearest=left;leg.stall=0;}
    else if(++leg.stall>40)return recoverDragonRoute(player,"not getting closer");
    return false;
}
bool Bot::recoverDragonRoute(sdk::Player* player,const std::string& reason){
    if(!mHuntTravelling||!mV20Wait||mV20Wait->action!="dragon"||!mGoal)return false;
    auto& d=mDragon;core::attack::release();resetV21Place();endHuntLeg(player);
    if(d.leg==DragonHunt::Leg::Spot&&d.spot){d.bad.push_back(*d.spot);d.spot.reset();d.columns.clear();}
    if(++d.failures>30)return pauseDragon("no way on from here, "+reason+"; walk towards the middle of the island and use dragon again");
    log("Dragon: another way, "+reason);return true;
}
// From below, where its breath does not reach.
bool Bot::strikeDragon(sdk::Player* player){
    auto& d=mDragon;const auto& world=World::get();const auto here=standingBlock(player);const auto eye=eyePosition(player->position());
    lowerBow();
    // Close to the middle: its head and its breath reach whoever stands farther out. Best in the basin
    // of the portal, whose rim holds against the push of the wings.
    const auto basin=[&](const BlockPos& p){return p.y<=*d.top-3&&dragon::apart(sdk::blockCenter(p),.5f,.5f)<2.4f&&combat::standable(world,p)&&dragon::reaches(combat::eyeIn(p),*d.body);};
    bool deep=false;
    for(int x=-2;x<=2&&!deep;++x)for(int z=-2;z<=2&&!deep;++z)deep=basin({x,*d.top-3,z});
    const auto good=[&](const BlockPos& p){return (deep?basin(p):dragon::apart(sdk::blockCenter(p),d.body->x,d.body->z)<3.4f)&&dragon::reaches(combat::eyeIn(p),*d.body)&&!dragon::breathed(d.clouds,sdk::blockCenter(p),5.6f);};
    const auto look=AimController::angles(eye,dragon::belly(eye,*d.body));
    const bool reach=dragon::reaches(eye,*d.body);
    int sword=v12::choose(mV12Hotbar,{"sword",1});
    if(sword<1)for(const auto& [id,count]:mV13Inventory.stock)if(count>0&&v12::tier(id,"sword")>0){inHand(id);return true;}
    if(sword<1)sword=std::max(1,v12::choose(mV12Hotbar,{"axe",1}));
    const bool armed=holdBlaze(sword);const auto off=faceAngles(player,look);
    if(armed&&reach&&!d.stroke&&std::abs(off.x)<9.f&&std::abs(off.y)<9.f&&core::attack::press()){d.pressed=true;d.stroke=combat::kSwing;++d.swing;}
    if(good(here)){mExecutor.steer(player,sdk::blockCenter(here),false);return true;}
    if(const auto way=combat::nearest(world,here,2500,good,[&](const BlockPos& p){return dragon::breathed(d.clouds,sdk::blockCenter(p),5.4f);})){mExecutor.steer(player,sdk::blockCenter(way->first.cell),way->first.jump,!way->first.jump&&!reach);return true;}
    std::vector<BlockPos> under;
    for(int x=-4;x<=4;++x)for(int z=-4;z<=4;++z)for(int y=*d.top-4;y<=*d.top;++y)if(const BlockPos p{x,y,z};combat::standable(world,p)&&good(p))under.push_back(p);
    if(!under.empty()&&!reach){const auto first=under.front();beginDragonLeg(player,Goal::any(first,std::move(under)),DragonHunt::Leg::Under);return true;}
    mExecutor.pause(player);return reach;
}
// It charges at whoever stays away while it sits. Near the edge of the island that is the end.
bool Bot::mayCharge(sdk::Player* player)const{
    const auto& d=mDragon;const auto me=feetPosition(player->position());
    if(!d.body||dragon::apart(me,.5f,.5f)<56.f)return false;
    return d.calm<60;
}
// Its breath lies on the ground, and it cannot see into a hole three deep.
bool Bot::healInHole(sdk::Player* player){
    auto& d=mDragon;const auto& world=World::get();const auto here=standingBlock(player);const auto me=feetPosition(player->position());
    if(!d.hole){
        // From where the body would come to rest, and only as deep as is missing.
        BlockPos at=here;while(at.y>here.y-6&&world.canWalkThrough({at.x,at.y-1,at.z}))--at.y;
        const auto closed=[&](int y){
            for(const auto& [x,z]:{std::pair{1,0},{-1,0},{0,1},{0,-1}})if(world.canWalkThrough({at.x+x,y,at.z+z}))return false;
            return true;
        };
        int more=3;while(more>0&&closed(at.y+3-more))--more;
        for(int down=1;down<=more+2;++down)if(!terrain14::fullSupport26(world,{at.x,at.y-down,at.z})||(down<=more&&terrain14::name(world,{at.x,at.y-down,at.z})!="end_stone"))return false;
        lowerBow();d.hole=BlockPos{at.x,at.y-more,at.z};mCast.dug.reset();mCast.digging=false;
    }
    const auto& hole=*d.hole;
    const auto let=[&]{if(mCast.digging)core::attack::release();mCast.digging=false;};
    if(here.x!=hole.x||here.z!=hole.z||here.y>hole.y+7){let();d.hole.reset();return false;}
    if(here.y<=hole.y){let();mExecutor.pause(player);return true;}
    if(std::hypot(me.x-hole.x-.5f,me.z-hole.z-.5f)>.16f&&!mCast.digging){mExecutor.steer(player,sdk::blockCenter(hole),false);return true;}
    if(world.canWalkThrough({hole.x,here.y-1,hole.z})){let();mExecutor.pause(player);return true;}
    if(!digCell(player,{hole.x,here.y-1,hole.z})){d.hole.reset();return false;}
    return true;
}
bool Bot::shootCrystals(sdk::Player* player){
    auto& d=mDragon;const auto& world=World::get();const auto here=standingBlock(player);const auto me=feetPosition(player->position());
    const auto open=[](const auto& p){return !p.caged&&!p.given;};
    if(std::none_of(d.pillars.begin(),d.pillars.end(),open))return false;
    const auto& stock=mV13Inventory.stock;
    if(v12::quantity(stock,"bow")<1||v12::quantity(stock,"arrow")<1){
        if(!std::exchange(d.told,true))log("Dragon: no bow or no arrows left, so the crystals stay");
        return false;
    }
    auto target=d.pillars.end();
    if(d.target)target=std::find_if(d.pillars.begin(),d.pillars.end(),[&](const auto& p){return open(p)&&dragon::apart(p.at,d.target->x,d.target->z)<2.f;});
    if(target==d.pillars.end()){
        float least=1e9f;
        for(auto it=d.pillars.begin();it!=d.pillars.end();++it)if(open(*it))if(const float far=dragon::apart(me,it->at.x,it->at.z);far<least){least=far;target=it;}
        lowerBow();d.target=target->at;d.spot.reset();d.columns.clear();d.searched=false;d.wait=0;
    }
    auto& p=*target;
    if(d.wait>0){ // It is on its way.
        mExecutor.pause(player);
        if(--d.wait)return true;
        if(++p.misses%9==0&&d.spot){d.bad.push_back(*d.spot);d.spot.reset();d.columns.clear();d.searched=false;if(++p.spots>=3){p.given=true;log("Dragon: that crystal cannot be hit from here; leaving it");}}
        return true;
    }
    const auto shot=[&](const sdk::Vec3& eye)->std::optional<dragon::Shot>{
        for(const float up:{.0f,.6f}){
            auto to=dragon::heart(p.at);to.y+=up;
            if(const auto s=dragon::aim(eye,to);s&&dragon::clear(world,eye,to,*s,1.2))return s;
        }
        return {};
    };
    if(d.spot&&dragon::breathed(d.clouds,sdk::blockCenter(*d.spot)))d.spot.reset();
    if(!d.spot){
        mExecutor.pause(player);lowerBow();
        if(!d.searched){d.searched=true;d.columns=dragon::around(p.at,here);if(combat::standable(world,here))d.columns.insert(d.columns.begin(),here);std::reverse(d.columns.begin(),d.columns.end());}
        for(int n=0;n<8&&!d.columns.empty();++n){
            const auto c=d.columns.back();d.columns.pop_back();
            const auto cell=c==here?std::optional(here):dragon::ground(world,c.x,c.z,d.top?*d.top-3:here.y);
            if(!cell||dragon::apart(sdk::blockCenter(*cell),p.at.x,p.at.z)<16.f||combat::exposed(world,*cell)||dragon::breathed(d.clouds,sdk::blockCenter(*cell))||
               std::any_of(d.bad.begin(),d.bad.end(),[&](const auto& b){return distSq(b,*cell)<=36;}))continue;
            if(shot(combat::eyeIn(*cell))){d.spot=cell;d.searched=false;return true;}
        }
        if(d.columns.empty()){d.searched=false;p.given=true;log("Dragon: no place to shoot that crystal from; leaving it");}
        return true;
    }
    if(here!=*d.spot){beginDragonLeg(player,{Goal::Type::Block,d.spot->x,d.spot->y,d.spot->z},DragonHunt::Leg::Spot);return true;}
    const auto s=shot(eyePosition(player->position()));
    if(!s){d.bad.push_back(*d.spot);d.spot.reset();return true;}
    auto look=s->look;look.x-=dragon::correction(d.zero+p.misses);
    switch(shootAt(player,look,.45f)){
    case Volley::Shot:d.wait=dragon::kReload;break;
    case Volley::Unable:if(++d.failures>30)return pauseDragon("the bow does not work here");break;
    case Volley::Busy:break;
    }
    return true;
}
// Through the portal that opens when it is dead.
bool Bot::leaveEnd(sdk::Player* player){
    auto& d=mDragon;const auto& world=World::get();const auto here=standingBlock(player);
    if(endExitStep(world,here)){
        resetV20Wait();mV20Wait=v12::Need{"portal","end_exit",1,"end_portal"};mPortalDeparture=2;
        log("The dragon is dead; going home");return true;
    }
    std::vector<BlockPos> rim;
    for(int x=-4;x<=4;++x)for(int z=-4;z<=4;++z)for(int y=*d.top-4;y<=*d.top;++y)
        if(const BlockPos p{x,y,z};combat::standable(world,p)&&endExitStep(world,p))rim.push_back(p);
    if(rim.empty()){mExecutor.pause(player);if(++d.wait>400)return pauseDragon("the way home is blocked; clear the portal in the middle and step in");return true;}
    const auto first=rim.front();beginDragonLeg(player,Goal::any(first,std::move(rim)),DragonHunt::Leg::Exit);return true;
}
bool Bot::tickDragon(sdk::Player* player){
    if(!mV20Wait||mV20Wait->action!="dragon")return false;
    using Leg=DragonHunt::Leg;
    auto& d=mDragon;const auto& world=World::get();
    if(mTicks!=d.seen+1){lowerBow();mBlazes.held=0;d.stroke=0;}
    d.seen=mTicks;
    if(d.pressed){core::attack::release();d.pressed=false;}
    if(d.stroke>0)--d.stroke;
    if(!player->dimension()||player->dimension()->id()!=2)return pauseDragon("it lives in the End; enterend goes there");
    if(!core::attack::gameplay()){lowerBow();return true;}
    if(!sdk::nearbyAvailable())return pauseDragon("it cannot be seen on this version of the game");
    if(d.clock>kDragonPatience)return pauseDragon("it takes too long; use dragon to go on");
    if(std::string error;d.clock%4==1&&!refreshV13(player,error))return true;
    watchDragon(player);
    const auto me=feetPosition(player->position());const auto here=standingBlock(player);const float middle=dragon::apart(me,.5f,.5f);
    if(leaveBreath(player))return true;
    if(mayCharge(player)&&(d.hiding||d.hole||healInHole(player))){
        if(!std::exchange(d.hiding,true))log("Dragon: digging in until it flies again");
        if(healInHole(player))return true;
    }
    if(std::exchange(d.hiding,false))d.hole.reset();
    if(middle>74.f&&(!d.top||middle>86.f)){beginDragonLeg(player,{Goal::Type::NearXZ,0,0,0,68,{}},Leg::Island);return true;}
    if(!d.top){if(middle>40.f)beginDragonLeg(player,{Goal::Type::NearXZ,0,0,0,30,{}},Leg::Home);else if(d.clock>1200)return pauseDragon("no portal in the middle of the island");else mExecutor.pause(player);return true;}
    // Dead: the portal below it opens.
    if(d.unseen>=80){
        bool portal=false;
        for(int x=-2;x<=2;++x)for(int z=-2;z<=2;++z)for(int y=*d.top-4;y<=*d.top;++y)portal=portal||terrain14::name(world,{x,y,z})=="end_portal";
        if(portal){
            if(d.exit)return leaveEnd(player);
            const bool met=d.met;stop();
            log(met?"The dragon is dead! dragon exit takes you home and ends the game":"The dragon here is already dead; dragon exit takes you home");return true;
        }
    }
    const int lost=healthLost(player);
    if(lost)mHealTicks=std::max(mHealTicks,200);
    if(d.clock%40==0)d.starving=canHeal(player)?0:d.starving+1; // Without food waiting does not help.
    const bool hopeless=d.starving>=5;
    if(lost>=(d.still>=8||(d.body&&dragon::apart(*d.body,.5f,.5f)<16.f)?10:7)&&!d.resting&&!hopeless){d.resting=true;log("Dragon: hurt; keeping away until healed");}

    if((lost<=3||hopeless)&&std::exchange(d.resting,false)){d.hole.reset();log(lost<=3?"Dragon: healed; going on":"Dragon: nothing left to eat; finishing the fight as it is");}
    if(d.resting&&(d.hole||middle>14.f)&&healInHole(player))return true;
    const bool low=d.body&&dragon::apart(*d.body,.5f,.5f)<4.f&&std::abs(d.body->y-float(*d.top+1))<6.f;
    const bool sitting=low&&d.still>=8;
    if(sitting&&d.still==8){++d.landings;log("Dragon: it has landed");}
    const bool crystals=std::any_of(d.pillars.begin(),d.pillars.end(),[](const auto& p){return !p.caged&&!p.given;})&&v12::quantity(mV13Inventory.stock,"arrow")>0&&v12::quantity(mV13Inventory.stock,"bow")>0;
    if(sitting&&(!d.resting||middle<5.5f)&&(!crystals||middle<14.f)&&strikeDragon(player))return true; // Right below it nothing reaches the player.
    if(!d.resting&&shootCrystals(player))return true;
    const bool landing=!crystals&&d.body&&!sitting&&dragon::apart(*d.body,.5f,.5f)<16.f&&d.body->y<float(*d.top+12)&&d.speed.y<.05f;
    // Not under it when it lands, and near enough to be there soon.
    const auto waiting=[&](const BlockPos& p){const float r=dragon::apart(sdk::blockCenter(p),.5f,.5f);return r>=(d.resting?20.f:landing?5.3f:11.f)&&r<=(d.resting?32.f:landing?7.f:19.f)&&!dragon::breathed(d.clouds,sdk::blockCenter(p),dragon::kBreath+1);};
    if(middle>36.f){beginDragonLeg(player,{Goal::Type::NearXZ,0,0,0,d.resting?26:16,{}},Leg::Home);return true;}
    if(!waiting(here))if(const auto way=combat::nearest(world,here,2500,waiting)){lowerBow();mExecutor.steer(player,sdk::blockCenter(way->first.cell),way->first.jump,!way->first.jump);return true;}
    else if(d.clock%40==0){beginDragonLeg(player,{Goal::Type::NearXZ,0,0,0,d.resting?26:15,{}},Leg::Home);return true;}
    if(!d.resting&&d.body&&!low&&!landing&&d.speed.y>-2&&v12::quantity(mV13Inventory.stock,"arrow")>0&&v12::quantity(mV13Inventory.stock,"bow")>0){
        const auto eye=eyePosition(player->position());
        sdk::Vec3 to{d.body->x,d.body->y+2,d.body->z};std::optional<dragon::Shot> s;
        for(int i=0;i<3;++i){
            s=dragon::aim(eye,to);if(!s)break;
            const float t=float(s->ticks+1);to={d.body->x+d.speed.x*t,d.body->y+2+d.speed.y*t,d.body->z+d.speed.z*t};
        }
        if(s&&dragon::apart(eye,to.x,to.z)<56.f&&dragon::apart(eye,to.x,to.z)>6.f&&(d.bow==DragonHunt::Bow::Rest||d.draw<dragon::kDraw||dragon::clear(world,eye,to,*s,3))){shootAt(player,s->look,1.6f);return true;}
        if(d.bow!=DragonHunt::Bow::Rest&&++d.draw<160){mExecutor.pause(player);return true;}
    }
    lowerBow();mExecutor.pause(player);
    if(player->rotation().x<30.f)faceAngles(player,{45.f,player->rotation().y});
    return true;
}

bool Bot::tickCrystalAim(sdk::Player* player,int dimension){
    if(!mCrystalAimActive)return false;
    auto finish=[&](const char* reason){
        mCrystalAimActive=false;mCrystalAimAnchor.reset();mCrystalAimTarget.reset();log(reason);return true;
    };
    if(!player||dimension!=2||mMode!=Mode::Idle||mV20Wait||!mSupplySession.goal.empty()||
       !mInventoryRequired.empty()||mV12Fight||mV12Slot)return finish("Crystal aim cancelled by a task or dimension change");
    if(!core::attack::gameplay())return true;
    if(++mCrystalAimTicks>120)return finish("Crystal aim timed out");
    const auto origin=player->position();
    if(!mCrystalAimAnchor)mCrystalAimAnchor=origin;
    auto distanceSq=[](sdk::Vec3 a,sdk::Vec3 b){
        const double dx=double(a.x)-b.x,dy=double(a.y)-b.y,dz=double(a.z)-b.z;
        return dx*dx+dy*dy+dz*dz;
    };
    if(distanceSq(*mCrystalAimAnchor,origin)>4.)return finish("Crystal aim cancelled: player moved");
    auto& world=World::get();
    if(!world.refresh(player->dimension()->blockSource()))return finish("Crystal aim: world unavailable");
    const auto eye=eyePosition(origin);
    const sdk::NearbyActors crystals(player,{32.f,32.f,32.f},71);
    std::optional<sdk::Vec3> target;
    double nearest=901.;
    int seen=0;
    if(crystals.begin)for(auto it=crystals.begin;it!=crystals.end&&seen++<16;++it){
        if(!it->mActor)continue;
        const auto point=crystalAimPoint(world,eye,static_cast<sdk::Actor*>(it->mActor)->position());
        if(!point||(mCrystalAimTarget&&distanceSq(*mCrystalAimTarget,*point)>1.))continue;
        if(const auto d=distanceSq(eye,*point);d<nearest){target=point;nearest=d;}
    }
    if(!target)return finish("Crystal aim: no clear crystal at 8 to 30 blocks (no shot fired)");
    mCrystalAimTarget=target;
    auto desired=AimController::angles(eye,*target);
    if(mCrystalAimBow){
        const auto projected=crystalBowAim(world,eye,*target);
        if(!projected)return finish("Nominal bow arc is blocked or outside the modeled range; no shot fired");
        desired=*projected;
    }
    const auto aim=mCrystalAim.tick(player->rotation(),desired,.8f);
    if(aim.state==AimController::State::Aligned)return finish(mCrystalAimBow?
        "Approximate full-draw bow aim set; no shot fired":"Crystal centered; no shot fired. Bow trajectory is not verified");
    if(aim.state==AimController::State::Failed||!core::actions.applyTurnDelta)return finish("Crystal aim unavailable");
    if(aim.delta.x||aim.delta.y)core::actions.applyTurnDelta(player,aim.delta);
    return true;
}

// On the way there a full bag is no trouble.
bool Bot::atTheOre(sdk::Player* player){
    if(mPickup)return true;
    if(mV16Explore||!mGoal||mGoal->type!=Goal::Type::Near)return false;
    const BlockPos ore{mGoal->x,mGoal->y,mGoal->z};
    if(mDirectBreakTarget)return *mDirectBreakTarget==ore;
    return distSq(standingBlock(player),ore)<=36&&World::get().isSolid(ore)&&directBreakInReach(player,ore);
}
// The block wanted, if it can be broken from here.
bool Bot::mineInReach(sdk::Player* player){
    if(mMode!=Mode::Mine||mV16Explore||!mGoal||mGoal->type!=Goal::Type::Near||mDirectBreakTarget||mV16PathDelay>0)return false;
    const BlockPos target{mGoal->x,mGoal->y,mGoal->z};
    if(!World::get().isSolid(target)||!safeV26Mine(player,target)||!directBreakInReach(player,target))return false;
    // Running water carries the player off a little with every block: not from the very edge of its reach.
    if(World::get().classify(standingBlock(player))==World::Class::Liquid){
        auto back=eyePosition(player->position());
        const float dx=back.x-target.x-.5f,dz=back.z-target.z-.5f,n=std::max(.01f,std::hypot(dx,dz));
        back.x+=dx/n*.7f;back.z+=dz/n*.7f;
        if(!v19Aim(World::get(),back,target)&&mExecutor.hasPath())return false;
    }
    // It has to be in sight from where the run ends, too.
    auto rest=eyePosition(player->position());rest.x+=mTickStepX*1.2f;rest.z+=mTickStepZ*1.2f;
    if(mTickMoved>.1f&&!v19Aim(World::get(),rest,target))return false;
    mExecutor.reset(player);
    beginDirectBreak(target);
    log("V3: direct mining in reach");return true;
}
// On with the task in the same tick once something is out of the way.
void Bot::carryOn(sdk::Player* player){
    if(mMode==Mode::Build||mMode==Mode::Idle||mPickup||!mGoal||mDirectBreakTarget||mV21Place||mV26LandingWait>0||mV16PathDelay>0||
       !mInventoryRequired.empty()||mExecutor.hasPath())return;
    if(!mineInReach(player))requestPath(player);
    if(mDirectBreakTarget)tickDirectBreak(player);
    else if(mExecutor.hasPath()&&!mV21Place)mExecutor.tick(player);
}
// What the next few moves need out of the way, as far as the arm reaches from here.
bool Bot::digAhead(sdk::Player* player,const Path& path){
    if(mDigAheadPause>0)return false;
    const auto eye=eyePosition(player->position());
    for(std::size_t i=1;i<path.edges.size()&&i<5;++i){
        const auto& edge=path.edges[i];
        if(!edge.toPlace.empty()||edge.water!=PathEdge::Water::None)return false;
        if(edge.toBreak.empty())continue;
        for(const auto& p:edge.toBreak){
            const auto c=sdk::blockCenter(p);
            if(std::hypot(c.x-eye.x,c.y-eye.y,c.z-eye.z)>4.4f)continue;
            // Sand and gravel keep coming down: no end of digging from afar.
            if(terrain14::falling(terrain14::name(World::get(),p))||terrain14::looseAbove(World::get(),p)>0)return false;
            if(!beginTerrain14(player,p))continue;
            mDugAhead=true;return true;
        }
        return false;
    }
    return false;
}
// Breaks a block in reach without moving.
void Bot::tickDirectBreak(sdk::Player* player){
    const BlockPos target = *mDirectBreakTarget;
    const World &world = World::get();

    if (mMode == Mode::Farm && !cropAt(target)) { finishCrop(target); return; }
    if(mRecoveringPortableStation&&!mV14RouteDig&&world.classify(target)!=World::Class::Air&&
       (terrain14::name(world,target)!=mMineTarget||terrain14::fluidAdjacent(world,target))){
        failV18Break(player,target,"station no longer safe and intact");return;
    }
    if (world.classify(target) == World::Class::Unknown) {
        failV18Break(player,target,"target block not loaded");return;
    }
    if(mV14RouteDig && world.classify(target)==World::Class::Air){
        core::attack::release();mV14RouteDig=false;++mV14RouteBlocks;mV18Failures=0;
        mDirectBreakTarget.reset();mRouteFailures=0;mV36BlockedEdges.clear();
        if(mV26FloorBreak){mV26FloorBreak=false;mV26LandingWait=1;}
        const bool loose=std::exchange(mLooseAbove,false); // more of it comes down
        if(loose)mV16PathDelay=std::max(mV16PathDelay,terrain14::kSettleTicks);
        log("V14 obstacle cleared; replanning");
        if(!loose&&!goingInCircles(player,target))carryOn(player);
        return;
    }
    if(mV14RouteDig&&!terrain14::diggable(world,target)){retryV16Route(player,"obstacle unsafe or changed");return;}
    if(mMode==Mode::Mine&&world.isSolid(target)&&terrain14::fluidAdjacent(world,target)){
        failV18Break(player,target,"nearby liquid/hazard or unknown block");return;
    }
    if (mMode!=Mode::Farm&&!world.isSolid(target)&&!mV14RouteDig) {
        core::attack::release();
        if (mMode == Mode::Build) {
            if(!std::erase(mScaffold,target))++mBuildBroken; // Reevaluate this cell for replacement on the next tick.
            mSideJob.active=false;
            if(mV26FloorBreak){mV26FloorBreak=false;mV26LandingWait=1;}
            mDirectBreakTarget.reset();
            return;
        }
        if (mMode == Mode::Mine && world.classify(target) != World::Class::Air) {
            failV18Break(player,target,"target changed before the break was verified");return;
        }
        if (mMode != Mode::Mine) {
            log("V10 target changed, break not verified"); stop(); return;
        }
        ++mMinedCount;mLiquidEscapes=0;mExploreTries=0;mRouteFailures=0;mV18Failures=0;mSilentHolds=0;mV14RouteBlocks=0;mV16Visited.clear();
        const auto now=std::chrono::steady_clock::now();
        log("V10 block gone; mined=" + std::to_string(mMinedCount)+" after "+
            std::to_string(std::chrono::duration_cast<std::chrono::seconds>(now-mMineClock).count())+"s");
        mMineClock=now;
        mDirectBreakTarget.reset(); mGoal.reset(); mMineScanCooldown = 0;
        mV10Finish = mMineRemaining > 0 && --mMineRemaining == 0;
        if(!mVeinMined++)mVeinOrigin=target;
        if(mV26FloorBreak){mV26FloorBreak=false;mV26LandingWait=1;mV26PendingPickup=target;}
        else if(auto next=nextInVein(player,target)){
            Goal goal;goal.type=Goal::Type::Near;goal.x=next->x;goal.y=next->y;goal.z=next->z;goal.radius=1;
            mGoal=goal;beginDirectBreak(*next);tickDirectBreak(player);
        }
        else beginPickup(player,target);
        return;
    }

    // V10: do not inject attacks in menus. Await HUD before rotating/holding.
    if (!core::attack::gameplay()) {
        core::attack::releaseSlot();core::attack::release(); mV11Primed=false; mV11HeldTicks=0; mV12Selected=false;mV12ToolDelay=0;
        if (++mV6AimWaitTicks % 40 == 1) log("V10 waiting HUD or launcher input unavailable");
        if (mV6AimWaitTicks > 400) {log("V10 launcher HUD/input unavailable; stopped");stop();}
        return;
    }
    if(mV12AutoTool){
        if(mV12Selected&&mV13Live&&mV12ToolDelay==0&&++mToolWatchTicks>=10){
            mToolWatchTicks=0;
            const auto req=breakRequirement(target);
            std::string error;
            if(req.minimum>0&&!refreshV13(player,error)){
                core::attack::release();
                mV11Primed=false;mV11HeldTicks=0;mToolWatchTicks=9;
                if(++mToolSelectRetries>=3){stop();log("Mining paused: inventory unavailable while verifying the held tool");}
                return;
            }
            if(!v13::suitableHeldTool(mV13Inventory,mActiveToolSlot,req)){
                core::attack::release();
                mV11Primed=false;mV11HeldTicks=0;mV12Selected=false;
                if(++mToolSelectRetries>=3){stop();log("Mining paused: suitable tool not observed in the selected slot");return;}
            }else mToolSelectRetries=0;
        }
        if(!mV12Selected){
            if(mV13Live){std::string error;if(!refreshV13(player,error)){stop();log("V13 inventory read failed: "+error);return;}}
            const auto req=breakRequirement(target);const int slot=v12::choose(mV12Hotbar,req);
            if(req.minimum>0&&slot<0){
                core::attack::release();mExecutor.pause(player);
                for(const auto& [id,count]:mV13Inventory.stock){
                    if(count>0&&v12::tier(id,req.kind)>=req.minimum){
                        mInventoryRequired=id;mEquippingArmor=false;mV37HotbarPhase=0;
                        log("Equipping owned replacement tool: "+id);return;
                    }
                }
                const auto stations=mV36Stations;const int steps=mSupplySession.steps;
                mErrandTask=currentTask();
                stop();mV36Stations=stations;
                if(!mSupplySession.goal.empty()){mSupplySession.progress(steps);log("Tool missing or broken; replanning parent supply goal to replace it");}
                else if(!fetchTool(player,req.minimum))log("Mining paused: no suitable owned tool");
                return;
            }
            if(slot>0&&mV13Live&&mV13Inventory.selectedSlot==slot-1){mActiveToolSlot=slot;} // Already in hand.
            else if(slot>0){core::attack::release();if(!core::attack::selectSlot(slot)){log("V12 slot selection failed");stop();return;}
                log("V15 tool key down: "+mV12Hotbar[slot-1]+" slot "+std::to_string(slot));mV12ToolDelay=4;mActiveToolSlot=slot;mToolWatchTicks=9;}
            if(!mPickup&&!mVeinMined&&mV13Live&&!mV13Drop.empty())mPickupBaseline=v12::quantity(mV13Inventory.stock,mV13Drop);
            mV12Selected=true;
        }
        if(mV12ToolDelay>0){--mV12ToolDelay;return;}
    }
    const auto eye = eyePosition(player->position());
    mExecutor.reset();mExecutor.pause(player);
    if(!safeV26Mine(player,target)){failV18Break(player,target,"unsafe vertical cut");return;}
    const auto here=standingBlock(player);
    if(target.x==here.x&&target.z==here.z&&target.y==here.y-1)mV26FloorBreak=true;
    if(mV19Settle>0&&mTickMoved>.03f){--mV19Settle;return;}
    const int budget=v18::breakBudget(terrain14::name(world,target));
    if(++mV18Elapsed>2*budget+220){failV18Break(player,target,"total block timeout");return;}
    if(!core::actions.applyTurnDelta){stop();log("V19 native turn unavailable");return;}
    // The launcher's button has to be up for a moment before it goes down: while the camera turns.
    if(!mV11Primed){
        if(!core::attack::prime()){stopWithoutInput("the launcher's buttons did not start");return;}
        mV11Primed=true;mV11Warmup=3;mV11HeldTicks=0;mV11StartSeen=false;
    }
    if(mV11Warmup>0)--mV11Warmup;
    const auto current=player->rotation();
    auto hit=v19Ray(world,eye,current);
    const auto part=terrain14::partial(terrain14::name(world,target));
    const bool underfoot=part&&part->tolerance<.5f&&target.x==here.x&&target.z==here.z;
    bool misaligned=underfoot&&current.x<80.f; // Straight down every heading will do.
    if(part&&!underfoot)if(const auto aim=v19Aim(world,eye,target)){
        const auto error=AimController::error(*aim,current);
        misaligned=std::abs(error.x)>part->tolerance||(std::abs(error.y)>part->tolerance&&aim->x<80.f);
    }
    if(!hit.valid||hit.pos!=target||misaligned){
        if(mV11HeldTicks>0){core::attack::release();mV11Primed=false;mV11HeldTicks=0;mV7Aim.resetTarget();}
        auto desired=v19Aim(world,eye,target);
        if(!desired){
            if(mMode==Mode::Mine&&v12::woodLog(v12::normalize(mMineTarget))&&clearV36Cover(player,target))return;
            // Carried past the place from which it could be seen, or something moved: back to it by the route.
            if(mMode==Mode::Mine&&!mV14RouteDig&&!mRecoveringPortableStation&&mGoal){
                if(mOutOfSightOf!=target){mOutOfSightOf=target;mOutOfSight=0;}
                if(++mOutOfSight<=2){core::attack::release();mDirectBreakTarget.reset();mGoal->radius=std::max(1,mGoal->radius-1);return;}
            }
            failV18Break(player,target,"no visible safe face");return;
        }
        if(underfoot)desired=sdk::Vec2{89.5f,current.y};
        if(++mV19AimTicks>80){failV18Break(player,target,"aim correction timeout");return;}
        auto step=mV7Aim.tick(current,*desired,0.12f);
        if(step.state==AimController::State::Failed){mV7Aim=AimController{};if(++mV17AimFailures>2){failV18Break(player,target,"aim retry limit");return;}}
        else if(step.delta.x||step.delta.y)core::actions.applyTurnDelta(player,step.delta);
        if(mV19AimTicks%20==1){auto e=AimController::error(*desired,current);log("V19 aim P="+std::to_string(e.x)+" Y="+std::to_string(e.y));}return;
    }
    mV19AimTicks=0;
    // Actual camera ray intersects the requested cube: do not recalibrate or release the hold.
    if(mV11Warmup>0)return;
    if(!mV11HeldTicks){
        mV11StartBaseline=core::actions.v11NativeStarts.load(std::memory_order_relaxed);
        log("V18 aim locked; hold budget "+std::to_string(budget));
    }
    if(!core::attack::press()){stopWithoutInput("the launcher refused the bot's button");return;}
    ++mV11HeldTicks;
    if(!mV11StartSeen&&core::actions.v11NativeStarts.load(std::memory_order_relaxed)!=mV11StartBaseline){mV11StartSeen=true;mSilentHolds=0;log("V18 native break observed");}
    // The game reports a press on a block at once. Wait out a whole hold in silence only
    // while it is unknown whether it reports at all: it never has, nor was a hold in vain yet.
    const bool reports=core::actions.v11NativeStarts.load(std::memory_order_relaxed)>0||mSilentHolds>0;
    if(!mV11StartSeen&&mV11HeldTicks==60)log("Holding the button, but the game does not react yet");
    if(mV11HeldTicks>=(mV11StartSeen||!reports?budget:std::min(budget,40))){
        core::attack::release();mV11Primed=false;mV11HeldTicks=0;
        // Two blocks held twice without a reaction: the next one will not go better.
        if(!mV11StartSeen&&++mSilentHolds>=4){stopWithoutInput("the game does not receive the bot's button");return;}
        if(++mV11Retries>=2){failV18Break(player,target,mV11StartSeen?"block unchanged after two full holds":"no reaction to two full holds");return;}
        mV7Aim.resetTarget();mV12Selected=false;log("V18 full hold ended; retrying once");
    }
    return;
}

void Bot::tickImpl(sdk::Player *player) {
    ++mTicks;
    if(player)core::attack::tickSlot();else {core::attack::releaseSlot();core::attack::release();resetV21Combat();}
    if(player){const auto at=player->position();mSlideX=at.x-std::exchange(mWasX,at.x);mSlideZ=at.z-std::exchange(mWasZ,at.z);}
    // Age out HUD messages on every tick.
    {
        std::lock_guard lock(mMessageMutex);
        for (auto &message : mMessages) --message.ttlTicks;
        mMessages.erase(std::remove_if(mMessages.begin(), mMessages.end(),
                                       [](const Message &m) { return m.ttlTicks <= 0; }),
                        mMessages.end());
    }

    sdk::Vec3 currentPos{};
    if (player) {
        const void *level = player->level();
        if(mLevel&&level&&level!=mLevel){onWorldLeft();return;}
        if(level)mLevel=level;
        currentPos=player->position();
        if (!usablePlayerPosition(currentPos) || !AimController::finite(player->rotation())) {
            core::attack::releaseSlot();core::attack::release();
            core::attack::release();
            mExecutor.pause(player);
            return;
        }
        auto* playerDimension=player->dimension();
        const int dimension=playerDimension?playerDimension->id():-1;
        if(!level||dimension<0){
            core::attack::releaseSlot();core::attack::release();
            mExecutor.pause(player);return;
        }
        World::get().refresh(playerDimension->blockSource());
        if(tickDeath(player,dimension)){mLastTickPosition.reset();return;}
        if(netherportal::hasDimensionChanged(mLastDimensionId,dimension)){
            mExecutor.reset(player); // Never replay an old-world path in the new dimension.
            mLastTickPosition.reset();mDebris.clear();mDebrisWatch=0;mDiscardPlace.reset();mHeaps.clear();mBadDumps.clear();
            mV36Stations.clear();mOres.clear();mBerth.clear();mKilns.clear();mSprings.clear();
            core::attack::release();
            if(!mV20Wait||mV20Wait->action!="portal"||!mEndEntering){
                const bool resumeSupply=!mSupplySession.goal.empty()&&!mSupplySession.paused;
                const int steps=mV19Supply.empty()?mSupplySession.steps:mV19SupplyBatches;
                stop();if(resumeSupply)mSupplySession.progress(steps);
                log("Dimension changed: discarded old routes and stations");
            }
        }
        terrain14::throughFortress=dimension==1;
        mExecutor.look(dimension==2?35.f:0.f);
        // Through its walls while looking for the portal, on the way back to the open one, and out again for whatever is still missing.
        const bool backToPortal=mEndOpenAt&&player&&distSq(*mEndOpenAt,standingBlock(player))<48*48&&(mFall.errand||mBeat||!mSupplySession.goal.empty()||(mV20Wait&&mV20Wait->action=="portal"&&mPortalWantedDimension==2));
        terrain14::throughStronghold=dimension==0&&((mV20Wait&&mV20Wait->action=="seek")||backToPortal);
        trackTrail(player);sampleLiquids(player);
        if(dimension>=0)mLastDimensionId=dimension;
        std::vector<std::string> commands;
        { std::lock_guard lock(mCommandMutex); commands.swap(mCommands); }
        mV13CommandPlayer=player;
        for (const auto &cmd : commands) {
            try { for (auto &msg : executeCommand(cmd)) log(msg); if(cmd.starts_with("goto")&&mMode==Mode::Goto)mOwnWay=mGoal; }
            catch (const std::exception &e) { stop(); log(std::string("V11 command error: ")+e.what()); }
            catch (...) { stop(); log("V11 command failed"); }
        }
        if(!commands.empty()&&mBackToWork){mAfterFood.clear();mBackToWork=false;}
        if(!commands.empty()&&!mRescue.walking&&(mMode!=Mode::Idle||mV20Wait)){mRescue.next.clear();mRescue.off=mSupplySession.paused;if(!mFall.dead)mFall={};}
        mV13CommandPlayer=nullptr;
        tickEyeSurvey(player,dimension);
        if(mEyeThrowRelease)return; // Let the game observe the press before Idle releases it.
        tickEndRingSurvey(player,dimension);
        if(tickCrystalAim(player,dimension))return;
    }
    if(player&&tickStandstill(player))return;
    tickDebrisWatch(player);
    if(mHealTicks>0)--mHealTicks;
    if(mDigAheadPause>0)--mDigAheadPause;
    if(mNoFort>0)--mNoFort;
    if(mCrowded>0)--mCrowded;
    if(mFoodPause>0)--mFoodPause;
    if(mLarderPause>0)--mLarderPause;
    if(player){watchSky(player);watchLarder(player);if(tickLarder(player))return;}
    trackWounds(player);
    if(player&&leavesFire(player))return;
    if(player&&tickBuried(player))return;
    if(mCoverTicks>0)--mCoverTicks;
    for(auto* places:{&mDangers,&mNests})std::erase_if(*places,[](Danger& d){return --d.ticks<=0;});
    if(player&&tickFlight(player))return;
    // Under attack the bag and the meal have to wait.
    const bool attacked=underAttack(player);
    if(attacked&&mV37HotbarPhase<=0&&mEatItem.empty()&&!mLiquidTicks&&!mFort&&!mBurrow&&(!mInventoryRequired.empty()||mDiscard.phase!=inventorypressure::Discard::Phase::Idle)){
        if(mDiscard.phase!=inventorypressure::Discard::Phase::Idle){core::attack::keyUp();mDiscard.reset();mPressurePoll=0;mDiscardPlace.reset();}
        if(tickV21Combat(player))return;
    }
    if(player&&attacked&&mDump)leaveDump(player,200);
    if(player&&mV13Live&&!mPreparingPickupRoom&&!attacked){
        if(tickDump(player))return;
        if(tickTidy(player))return;
        if(mDump&&mDump->stage==Dump::Stage::Ready&&mInventoryRequired.empty()){
            const auto wanted=mDump->wanted;
            if(mDump->pressing||mDiscard.phase!=inventorypressure::Discard::Phase::Idle){if(tickInventoryPressure(player,wanted,mDump->hotbarOnly))return;}
            if(mDump){mExecutor.pause(player);return;} // One thing after the other, until nothing is left.
        }
        if(mDiscard.phase!=inventorypressure::Discard::Phase::Idle&&mDiscardPlace&&
           distSq(standingBlock(player),*mDiscardPlace)>2500.){
            core::attack::keyUp();mDiscard.reset();mPressurePoll=0;mDiscardPlace.reset();
        }
        const bool hunt=mV20Wait&&(mV20Wait->action=="hunt"||mV20Wait->action=="cast");
        const bool crafting=mV20Wait&&mV20Wait->action=="craft"&&!mCraftRecipeItem.empty();
        const bool genericLog=mV13Drop=="wood_log"||mV13Drop=="food_block";
        const bool mining=mMode==Mode::Mine&&!mV13Drop.empty()&&!mRecoveringPortableStation &&
                          (!genericLog || !mMiningLogDrop.empty());
        const bool transfer=!mInventoryRequired.empty()&&mV37HotbarPhase==0&&!mEquippingArmor&&mEatTransfer.empty();
        const bool transferPressure=transfer&&
            std::find(mV12Hotbar.begin(),mV12Hotbar.end(),mInventoryRequired)==mV12Hotbar.end()&&
            !v13::hotbarRoom(mV13Inventory)&&!v13::inventoryRoom(mV13Inventory);
        const bool managing=mDiscard.phase!=inventorypressure::Discard::Phase::Idle;
        if((mInventoryRequired.empty() && ((mining&&atTheOre(player))||hunt||managing)) ||
           (transfer && (transferPressure||managing))){
            const bool hotbarOnly=transfer;
            const auto& wanted=hotbarOnly?mInventoryRequired:hunt?mV20Wait->item:crafting?mCraftRecipeItem:
                genericLog?mMiningLogDrop:mV13Drop;
            if(tickInventoryPressure(player,wanted,hotbarOnly))return;
        }
    }
    const bool canEat = player && (mMode!=Mode::Idle || (roaming() && !mSeek.thrown) || mRest>0)
        && mBlazes.safe && !(mFort&&mFort->refuge&&!mFort->ready) && !mV26LandingWait && !mLiquidTicks && !mV12Slot && !mV12Fight && !mV12FightHeld
        && mInventoryRequired.empty() && (!mEndPhase||mRest>0) && !mV18TorchPos && !mTower.left && !inDeepWater(player);
    if(player&&guardDragon(player))return;
    if(canEat && tickEating(player))return;
    if(!canEat && !mEatItem.empty()){
        core::attack::releaseUse();mEatItem.clear();mEatHeld=false;mEatTicks=0;mEatCooldown=20;
    }
    if(player&&tickBurrow(player))return;
    if(player&&tickRefuge(player))return;
    if(player&&tickRest(player))return;
    if(player&&mStationTerrainTravelling&&mV20Wait&&core::attack::gameplay()){
        std::string error;
        if(refreshV13(player,error)&&v21::satisfied(mV13Inventory.stock,mV12Hotbar,mV20Wait->item,mV20Expected)){
            completeSupplyCheckpoint(player);return;
        }
    }
    if(player&&mMode==Mode::Mine&&mSiftWanted>0&&!mV19Supply.empty()&&mV13Drop=="flint"&&mTicks%10==0&&mTicks>=mSiftAgain&&!mDirectBreakTarget&&!mV14RouteDig&&core::attack::gameplay()){
        std::string error;
        if(refreshV13(player,error)&&v12::quantity(mV13Inventory.stock,"gravel")>=mSiftWanted&&siftCell(player)){
            log("Enough gravel to get the flint out of it");replanSupply(player);return;
        }
    }
    if(player&&mPortalReturning&&mGoal&&core::attack::gameplay()){ // However far it is, only no headway ends it.
        const auto here=standingBlock(player);const double left=std::hypot(here.x-mGoal->x,here.y-mGoal->y,here.z-mGoal->z);
        if(left<mPortalNearest-3){mPortalNearest=left;mEndTicks=0;}
        if(++mEndTicks>2400){stop();log("Recorded portal route timed out; parent goal retained");return;}
    }
    if(player&&mEndTravelling&&core::attack::gameplay()&&++mEndTicks>600){
        stop();log("End portal approach paused: route timeout");return;
    }
    if(player&&mStationTerrainTravelling&&core::attack::gameplay()&&++mStationTravelTicks>1200){
        failStationRecovery(player,"terrain approach timed out; goal retained");return;
    }
    if(player&&player->dimension()&&World::get().refresh(player->dimension()->blockSource())&&tickFire(player))return;
    if(player&&tickBlazes(player))return;
    if(player&&mHuntTravelling&&core::attack::gameplay()&&tickHuntLeg(player))return;
    if(player&&!mInventoryRequired.empty()){
        mExecutor.pause(player);
        const int result=tickV37Hotbar(player,mInventoryRequired);
        const bool optionalMeal=!mEatTransfer.empty()&&mEatTransfer==mInventoryRequired;
        const bool tidy=!mTidyItem.empty()&&mTidyItem==mInventoryRequired;
        if(result)mTidyItem.clear();
        if(result>0){
            mPreparingPickupRoom=false;mInventoryRequired.clear();mEatTransfer.clear();mEquippingArmor=false;
            mV12Selected=false;mHuntWeaponReady=false;
            if(tidy)mTidyPoll=0;
            else if(!optionalMeal)mSupplySession.progress(mSupplySession.steps);
        }else if(result<0){
            const auto failure=mV30LastUiFailure;
            if(optionalMeal){
                mInventoryRequired.clear();mEatTransfer.clear();mV37HotbarItem.clear();
                mV37HotbarPhase=mV37HotbarTicks=0;mEatCooldown=100;
                log("Optional meal skipped; task retained: "+failure);
            }else if(tidy){
                mInventoryRequired.clear();mV37HotbarItem.clear();mV37HotbarPhase=mV37HotbarTicks=0;mTidying=false;mTidyPoll=2400;
            }else if(mMode==Mode::Build&&mBuildCursor<mBuildCells.size()){
                mInventoryRequired.clear();mV37HotbarItem.clear();mV37HotbarPhase=mV37HotbarTicks=0;
                deferBuildCell("material transfer failed: "+failure);
            }else if(mMode==Mode::Farm&&mReplant){
                mInventoryRequired.clear();mV37HotbarItem.clear();mV37HotbarPhase=mV37HotbarTicks=0;
                mReplant.reset();log("replant skipped: "+failure);
            }else{stop();log("Inventory management paused: "+failure);}
        }
        return;
    }
    if(player&&tickFall(player))return;
    if(player&&tickRescue(player))return;
    if(player&&mMode==Mode::Idle&&!mV20Wait&&!mSupplySession.goal.empty()&&core::attack::gameplay()){
        mExecutor.pause(player);core::attack::release();
        if(!mSupplySession.pollDue())return;
        auto* dimension=player->dimension();
        if(!dimension||!World::get().refresh(dimension->blockSource()))return;
        std::string error;if(!refreshV13(player,error))return;
        if(!mSupplySession.waitingItem.empty()){
            if(mSupplySession.waitingBaseline<0){
                mSupplySession.paused=true;mSupplySession.waitingItem.clear();
                log("Supply paused: pickup inventory baseline unavailable; inspect inventory and use resume");return;
            }
            const auto item=mSupplySession.waitingItem;
            if(mSupplySession.observeWaiting(v12::quantity(mV13Inventory.stock,item)))
                log("Dependency completion verified; retained preparation will resume");
            else if(!mSupplySession.dropLost())return;
            else if(mSupplySession.paused){
                log("Supply paused: mined "+item+" three times without receiving any; use resume to try again");return;
            }else log("Drop lost; gathering "+item+" again");
        }
        if(mSupplySession.beginAttempt()){
            const auto goal=mSupplySession.goal;const int count=mSupplySession.count,steps=mSupplySession.steps;
            mV13CommandPlayer=player;log("Resuming parent supply goal: "+goal);
            for(auto& msg:advanceV19Supply(goal,count,steps))log(msg);
            mV13CommandPlayer=nullptr;
        }else if(mSupplySession.paused){
            log("Supply paused after repeated attempts; goal retained. Check the HUD and use resume.");
        }
        return;
    }
    if(player&&mMode==Mode::Idle&&mLiquidTicks>0){tickLiquidEscape(player,standingBlock(player));return;}
    if(player&&mMode==Mode::Idle&&mV20Wait){
        const bool gameplay=core::attack::gameplay();
        auto* dimension=player->dimension();
        if(mV20Wait->action=="portal"){
            // Whoever lives in the room of the End portal pushes the player into its lava.
            if(mPortalWantedDimension==2&&!mEndEntering&&gameplay&&dimension&&dimension->id()==0&&World::get().refresh(dimension->blockSource())&&tickV21Combat(player)){
                if(mEndPhase>1){core::attack::releaseUse();mEndPhase=1;}
                mEndTicks=0;return;
            }
            // Portal validation owns the inputs, not combat. No entry movement
            // is sent while the dimension is unobserved or already changed.
            if(gameplay&&dimension&&dimension->id()==mPortalDeparture&&
               World::get().refresh(dimension->blockSource()))mExecutor.tick(player);
            else mExecutor.pause(player);
        }else if(gameplay&&dimension&&World::get().refresh(dimension->blockSource())){
            if(inDeepWater(player)&&beginLiquidEscape(player))return;
            if(tickV21Combat(player))return;
            mExecutor.tick(player);
        }else mExecutor.pause(player);
        tickV20Wait(player);return;
    }
    if(player&&(mV12Slot||mV12Fight||mV12FightHeld)){tickV12Input();return;}
    if (mMode == Mode::Idle && !mDebugRequested && !mV18TorchRequested && !mV18TorchPos) {
        core::attack::release();
        mExecutor.tick(player);
        return;
    }

    if (!player) {
        core::attack::release();
        mExecutor.reset();
        return;
    }


    if(!core::attack::gameplay()){
        core::attack::releaseSlot();core::attack::release();
        mExecutor.pause(player);
        return;
    }
    if (!World::get().refresh(player->dimension() ? player->dimension()->blockSource() : nullptr)) {
        core::attack::releaseSlot();core::attack::release();mExecutor.reset(player);
        return;
    }

    // Teleport / respawn guard: a huge position jump invalidates the path.
    {
        if (mLastTickPosition) {
            const float dx=currentPos.x-mLastTickPosition->x;
            const float dy=currentPos.y-mLastTickPosition->y;
            const float dz=currentPos.z-mLastTickPosition->z;
            if (dx * dx + dy * dy + dz * dz > 50.0f * 50.0f) {
                resetV26Landing();log("position jumped, replanning");
                resetV18Torch();mV18TorchRequested=false;resetPickup();if(mV10Finish){stop();return;}
                mExecutor.reset(player);core::attack::release();mV14RouteDig=false;mV14EdgeDest.reset();
                mV16Explore=false;mV16AvoidStart.reset();mV16AvoidDest.reset();mV16PathDelay=0;
                if(mMode!=Mode::Goto)mGoal.reset();
                mDirectBreakTarget.reset();mScanState.reset();mMineScanCooldown = 0;
            }
        }
        mTickMoved=mLastTickPosition?std::hypot(currentPos.x-mLastTickPosition->x,currentPos.y-mLastTickPosition->y,currentPos.z-mLastTickPosition->z):1.f;
        mTickStepX=mLastTickPosition?currentPos.x-mLastTickPosition->x:0;mTickStepZ=mLastTickPosition?currentPos.z-mLastTickPosition->z:0;
        mLastTickPosition = currentPos;
    }

    adoptPendingPath();

    const BlockPos feet = standingBlock(player);
    if (mMode != Mode::Idle || mV20Wait || !mSupplySession.goal.empty()) mOres.look(World::get(), feet, oreRadius(), 2);
    if (mDebugRequested) {
        mDebugRequested = false;
        const auto raw = player->position();
        log("raw Y=" + std::to_string(raw.y) + " feet=" + std::to_string(feet.x) + " " + std::to_string(feet.y) + " " + std::to_string(feet.z));
        for (int dy=-1; dy<=2; ++dy) {
            const BlockPos p{feet.x, feet.y+dy, feet.z};
            const void *block = World::get().getBlock(p);
            const auto *name = block ? static_cast<const sdk::Block*>(block)->fullName() : nullptr;
            log("Y=" + std::to_string(p.y) + " " + (name ? *name : "unknown"));
        }
        if (mMode == Mode::Idle) return;
    }

    bool deep=false;
    if(mMode!=Mode::Idle||mV18TorchRequested||mV18TorchPos){
        auto wet=[](const BlockPos& p){auto c=World::get().classify(p);return c==World::Class::Liquid||c==World::Class::Dangerous;};
        const bool wetFeet=wet(feet);
        const bool safeShallow=wetFeet&&shallowWater(World::get(),feet);
        deep=(wetFeet&&!safeShallow)||wet({feet.x,feet.y+1,feet.z});
        if(deep&&!tickSwim(player,feet)){
            if(mMode==Mode::Idle||!beginLiquidEscape(player)){
                mExecutor.reset(player);stop();log("V14 liquid/hazard at player; manual escape required");return;
            }
        }
        if(mLiquidTicks>0){tickLiquidEscape(player,feet);return;}
    }
    if(mV26LandingWait>0){
        core::attack::release();
        if(!core::attack::gameplay()){mExecutor.pause(player);return;}
        const auto pos=standingPosition(World::get(),feetPosition(player->position()));
        const bool landed=std::abs(pos.y-std::round(pos.y))<0.08f&&
            World::get().canWalkOn({feet.x,feet.y-1,feet.z});
        if((landed&&mV26LandingWait>=4)||++mV26LandingWait>40){
            const auto pickup=mV26PendingPickup;
            resetV26Landing();mExecutor.reset(player);
            if(pickup)beginPickup(player,*pickup);
            log(landed?"V26 landing verified; resuming":"V26 still above the cut; replanning");
            if(landed&&!pickup)carryOn(player);
            return;
        }
        // The rim of a neighbouring block can hold the body above the hole.
        if(landed)mExecutor.pause(player);else mExecutor.steer(player,sdk::blockCenter(feet),false);
        return;
    }
    // Defending comes before placing, except for a block that is already on its way.
    if(mFight.covering&&tickV21Combat(player))return;
    if(((mV21Place&&!mPlaceProgress.requested())||mTower.left>0)&&tickV21Combat(player)){
        resetV21Place();mTower.left=0;mSideJob.active=false;return;
    }
    if(mV21Place&&(mMode==Mode::Build||mMode==Mode::Farm)){
        const auto target=mV21Place->target;
        const int p=tickV21Place(player);if(p==0)return;
        if(mMode==Mode::Build){
            const bool side=std::exchange(mSideJob.active,false);
            if(p>0){++mBuildPlaced;mBuildPasses.placed();}
            if(side&&p<0)mSideJob.failed.push_back(target);
            else if(!side){if(p<0)deferBuildCell(mLastPlaceFailure);else nextBuildCell();}
        }else{if(p<0)log("replant failed: "+mLastPlaceFailure);mMineScanCooldown=0;}
        return;
    }
    if(mV21Place){
        const auto target=mV21Place->target;
        const int p=tickV21Place(player);if(p==0)return;
        if(p<0){retryV16Route(player,("V21 place not verified: "+mLastPlaceFailure).c_str());return;}
        mV14EdgeDest.reset();log("V21 bridge block verified; replanning");
        goingInCircles(player,target);return;
    }
    if(mMode==Mode::Build&&tickTower(player))return;
    if(tickV21Combat(player))return;
    if(tickLean(player))return;
    if (mMode == Mode::Mine && mPickup && !mDirectBreakTarget) { tickPickup(player); return; }
    if (mMode == Mode::Mine && !mDirectBreakTarget && tickLostDrops(player)) return;
    if(mRecoveringPortableStation&&!mDirectBreakTarget&&!mV26LandingWait){
        // Do not let the generic mining scanner search for someone else's
        // station if the optional direct target was invalidated.
        mV10Finish=true;finishPickup(player,false);return;
    }
    if(tickV18Torch(player,feet)){mExecutor.pause(player);return;}
    if(mMode==Mode::Idle)return;
    if (mMode == Mode::Farm && tickReplant(player)) return;
    if (mMode == Mode::Mine || mMode == Mode::GotoBlock || mMode == Mode::Farm) {
        if (!mExecutor.hasPath() && !mDirectBreakTarget && !mComputing.load() && !mScanComputing.load()) {
            if (mMineScanCooldown > 0) {
                --mMineScanCooldown;
            } else if (!mGoal) {
                requestScan(feet);
            }
        }
        if (mPendingScan) adoptPendingScan(feet, player);
    }

    if (mMode == Mode::Explore) {
        if (!mExecutor.hasPath() && !mGoal && !mComputing.load()) {
            static constexpr int kDirs[8][2] = {{1, 0}, {0, 1}, {-1, 0}, {0, -1},
                                                {1, 1}, {-1, 1}, {-1, -1}, {1, -1}};
            const int dist = 128 + 64 * (mExploreTries % 4);
            const auto &[edx, edz] = kDirs[(mExploreTries + 1) % 8];
            Goal goal;
            goal.type = Goal::Type::XZ;
            goal.x = feet.x + edx * dist;
            goal.z = feet.z + edz * dist;
            mGoal = goal;
            ++mExploreTries;
        }
    }

    if (mMode == Mode::Follow) {
        if (mFollowRefreshCooldown > 0) {
            --mFollowRefreshCooldown;
        } else {
            mFollowRefreshCooldown=std::clamp(Settings::get().getInt("followUpdateInterval",10),1,200);
            updateFollowGoal(player);
        }
    }

    if (mMode == Mode::Build && !mDirectBreakTarget) {
        tickBuild(player);
        if (mV21Place || !mInventoryRequired.empty()) return;
        if (!mExecutor.hasPath() && mGoal && !mComputing.load()) requestPath(player);
        if (mExecutor.hasPath()) {
            mExecutor.tick(player);
            if (!mExecutor.hasPath()) onPathFinished(player);
        }
        return;
    }

    // Not while sand may still come down in front of it: that would look like a failure.
    if (mMode == Mode::Mine && mV16Explore && !mDirectBreakTarget && mTicks % 10 == 0 && OreMap::keeps(mMineTarget)) {
        if (const auto found = knownOres(feet); found && !found->empty()) { // Seen on the way.
            mV16Explore = false; mGoal.reset(); mExecutor.reset(player); mRoutePlanner.clear();
            requestScan(feet); adoptPendingScan(feet, player);
        }
    }
    if (!deep) mineInReach(player);
    keepAway(player);
    if (!mExecutor.hasPath() && !mDirectBreakTarget && mGoal && !mComputing.load()) {
        requestPath(player);
    }

    if (mDirectBreakTarget) { tickDirectBreak(player); return; }

    if (mExecutor.hasPath()) {
        const bool swimming=mExecutor.swimming();
        if (auto blocked = mExecutor.tick(player); blocked && mMode!=Mode::Build) {
            if(swimming)++mSwimTrouble;
            retryV16Route(player, "movement blocked or timed out", blocked);
            return;
        }
        if (!mExecutor.hasPath()) {
            if(const auto here=routeBlock(player);mV14EdgeDest && *mV14EdgeDest==here){
                trackV36RouteProgress(here);mV14EdgeDest.reset();mV16AvoidStart.reset();mV16AvoidDest.reset();
                if(mGoal && mGoal->isInGoal(here))onPathFinished(player);
                else if(mGoal){ // Straight on with the next stretch.
                    requestPath(player);
                    if(mExecutor.hasPath()&&!mV21Place&&!mDirectBreakTarget)mExecutor.tick(player);
                }
                return;
            }
            onPathFinished(player);
        }else if(const auto longer=mRoutePlanner.ahead(mExecutor.snapshot().edgeIndex,3)){
            const auto route=unobstructed(longer);
            mExecutor.extend(route);mV14EdgeDest=route->edges.back().dest;
        }
    }
}

}
