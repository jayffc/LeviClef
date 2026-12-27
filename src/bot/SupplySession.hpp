#pragma once
#include <string>
#include <utility>
namespace levibatone::bot {
struct SupplySession {
 std::string goal,waitingItem;int waitingBaseline=-1;int count=0,steps=0,retries=0,delay=0,patience=0,lost=0;bool paused=false,endPearlsOverworld=false,frugal=false,endOpen=false; // frugal: no more animals to be found; endOpen: no eyes needed any more
 void clear(){*this={};}
 void start(std::string id,int n,int budget){clear();goal=std::move(id);count=n;steps=budget;}
 void progress(int remaining){waitingItem.clear();waitingBaseline=-1;steps=remaining;retries=patience=0;delay=10;paused=false;}
 bool observeWaiting(int owned){if(goal.empty()||waitingItem.empty()||waitingBaseline<0||owned<=waitingBaseline)return false;lost=0;progress(steps);return true;}
 // Gathering ended without a gain. The drop may still arrive for a few polls.
 void awaitDrop(std::string item,int baseline,int remaining){progress(remaining);waitingItem=std::move(item);waitingBaseline=baseline;patience=4;}
 // Call once per poll while it is missing. True: it is gone, so plan again;
 // three losses in a row pause the goal.
 bool dropLost(){if(patience<=0||--patience>0)return false;progress(steps);paused=++lost>=3;return true;}
 // Polling a missing prerequisite is not an attempted task execution.
 bool pollDue(){if(goal.empty()||(paused&&waitingItem.empty()))return false;if(delay>0){--delay;return false;}delay=20;return true;}
 bool beginAttempt(){if(goal.empty()||paused)return false;if(++retries>3){paused=true;return false;}return true;}
 bool retry(){return pollDue()&&beginAttempt();}
};
}
