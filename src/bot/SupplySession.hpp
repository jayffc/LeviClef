#pragma once
#include <string>
namespace levibatone::bot {
struct SupplySession {
 std::string goal,waitingItem;int waitingBaseline=-1;int count=0,steps=0,retries=0,delay=0;bool paused=false,endPearlsOverworld=false;
 void clear(){*this={};}
 void start(std::string id,int n,int budget){clear();goal=std::move(id);count=n;steps=budget;}
 void progress(int remaining){waitingItem.clear();waitingBaseline=-1;steps=remaining;retries=0;delay=10;paused=false;}
 bool observeWaiting(int owned){if(goal.empty()||waitingItem.empty()||waitingBaseline<0||owned<=waitingBaseline)return false;progress(steps);return true;}
 // Polling a missing prerequisite is not an attempted task execution.
 bool pollDue(){if(goal.empty()||(paused&&waitingItem.empty()))return false;if(delay>0){--delay;return false;}delay=20;return true;}
 bool beginAttempt(){if(goal.empty()||paused)return false;if(++retries>3){paused=true;return false;}return true;}
 bool retry(){return pollDue()&&beginAttempt();}
};
}
