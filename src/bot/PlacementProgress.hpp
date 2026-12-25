#pragma once
#include <string_view>
namespace levibatone::bot {
// Engine-independent placement state machine, shared by the bot and host tests.
// The adapter still performs all world reads and native input on the game thread.
class PlacementProgress {
public:
 enum class Action { Wait, Aim, Press, Release, Complete, Failed };
 struct Observation {
  bool placed=false, gameplay=true, targetEmpty=true, supportSafe=true;
  bool hazard=false, aligned=false;
 };
 // A tool change takes a few ticks to arrive; an item already in hand does not.
 void reset(bool inHand=false){stage=inHand?Stage::Aim:Stage::Warmup;ticks=total=0;failure={};}
 bool requested() const{return stage==Stage::Held||stage==Stage::Verify;}
 void abort(std::string_view reason){failure=reason;}
 std::string_view reason() const{return failure;}
 Action tick(const Observation& o){
  if(o.placed)return Action::Complete;
  if(!failure.empty())return Action::Failed;
  if(!o.gameplay)return fail("gameplay unavailable during placement");
  if(!o.targetEmpty)return fail("placement target became occupied");
  if(!o.supportSafe)return fail("placement support changed");
  if(o.hazard)return fail("placement hazard detected");
  if(++total>240)return fail("placement operation timed out");
  ++ticks;
  switch(stage){
   case Stage::Warmup:if(ticks<5)return Action::Wait;stage=Stage::Aim;ticks=0;return Action::Aim;
   case Stage::Aim:
    if(ticks>140)return fail("placement aim timed out");
    if(!o.aligned)return Action::Aim;
    stage=Stage::Held;ticks=0;return Action::Press;
   case Stage::Held:
    if(ticks<2)return Action::Wait;
    stage=Stage::Verify;ticks=0;return Action::Release;
   case Stage::Verify:
    if(ticks>60)return fail("placement not observed after use");
    return Action::Wait;
  }
  return fail("unknown placement state");
 }
private:
 enum class Stage { Warmup, Aim, Held, Verify };
 Stage stage=Stage::Warmup;
 int ticks=0,total=0;
 std::string_view failure;
 Action fail(std::string_view reason){failure=reason;return Action::Failed;}
};
}
