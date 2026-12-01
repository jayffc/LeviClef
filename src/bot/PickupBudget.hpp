#pragma once
namespace levibatone::bot {
// Limits belong to the original pickup, not to an individual route rebuild.
struct PickupBudget {
 int attempts=0,cuts=0,reanchors=0;
 bool canReanchor()const{return attempts<12&&reanchors<3;}
 bool reanchor(){if(!canReanchor())return false;++reanchors;return true;}
};
}
