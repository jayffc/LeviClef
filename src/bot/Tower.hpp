#pragma once
#include <cmath>
#include <string_view>

namespace levibatone::bot {

// Gets one block higher the way a player does: look straight down, jump, put a
// block into the cell just left and land on it. Independent of the game.
class TowerStep {
public:
    enum class Action { Aim, Jump, Press, Release, Wait, Raised, Failed };
    struct Observation {
        bool gameplay = true;
        bool clear = true;   // the footing, the cell and the head room are as expected
        bool ready = false;  // standing over the footing and looking straight down
        bool aimed = false;  // the camera still points at the top of the footing
        bool placed = false; // the cell holds a block
        float height = 0;    // of the feet above the floor of the cell
    };

    void reset() { *this = {}; }
    std::string_view reason() const { return mReason; }

    Action tick(const Observation& now) {
        if (!mReason.empty()) return Action::Failed;
        if (!now.gameplay) return fail("gameplay unavailable");
        if (!now.clear) return fail("something is in the way");
        ++mTicks;
        if (now.placed && mStage != Stage::Land) { enter(Stage::Land); return Action::Release; }
        switch (mStage) {
        case Stage::Ready:
            if (!now.ready) return mTicks > 140 ? fail("cannot look straight down") : Action::Aim;
            enter(Stage::Rise);
            return Action::Jump;
        case Stage::Rise:
            if (now.height >= pressHeight() && now.aimed) { enter(Stage::Place); return Action::Press; }
            if (mTicks > 20) return again("cannot jump here");
            return now.height < .4f ? Action::Jump : Action::Wait;
        case Stage::Place:
            if (now.height >= pressHeight() && now.aimed && mTicks < 12) return Action::Wait;
            enter(Stage::Fall);
            return Action::Release;
        case Stage::Fall:
            if (std::abs(now.height) < .1f) return again("the block was not placed");
            return mTicks > 60 ? fail("did not come down again") : Action::Wait;
        case Stage::Land:
            mStill = std::abs(now.height - 1.f) < .1f ? mStill + 1 : 0;
            if (mStill >= 2) return Action::Raised;
            return mTicks > 60 ? fail("did not land on the block") : Action::Wait;
        }
        return fail("unknown state");
    }

private:
    enum class Stage { Ready, Rise, Place, Fall, Land };
    // The block only fits while the feet are above its top. When that did not
    // work, the button may take some time to arrive, so press on the way up.
    float pressHeight() const { return mTries < 2 ? 1.f : mTries == 2 ? .7f : .4f; }
    void enter(Stage stage) { mStage = stage; mTicks = 0; }
    Action again(std::string_view why) {
        if (++mTries >= 4) return fail(why);
        enter(Stage::Ready);
        return Action::Aim;
    }
    Action fail(std::string_view why) { mReason = why; return Action::Failed; }

    Stage mStage = Stage::Ready;
    int mTicks = 0, mTries = 0, mStill = 0;
    std::string_view mReason;
};

}
