#include "levibatone/sdk/world/NearbyActors.hpp"
#include <cassert>
#include <new>
#include <cstdint>
#include <iostream>
#include <array>
#include <cstring>
#include "levibatone/sdk/world/Dimension.hpp"
using namespace levibatone::sdk;
int queries=0,releases=0;bool bad=false,available=true;
ActorVec query(void*,const Vec3*,int){
 ++queries;auto* p=static_cast<DistanceSortedActor*>(::operator new(4*sizeof(DistanceSortedActor)));
 for(int i=0;i<4;++i)p[i]={reinterpret_cast<void*>(static_cast<uintptr_t>(i+1)),float(i),0};
 return {p,bad?reinterpret_cast<DistanceSortedActor*>(reinterpret_cast<uintptr_t>(p)-16):p+4,p+4};
}
void release(void* p){++releases;::operator delete(p);}
namespace levibatone::memory {uintptr_t resolve(SignatureId id){return id==SignatureId::ActorFetchNearbyActorsSorted?reinterpret_cast<uintptr_t>(query):0;}}
namespace levibatone::sdk::detail {ActorDelete actorDelete(){return available?release:nullptr;}}
void earlyReturn(){NearbyActors actors(reinterpret_cast<void*>(1),{},256);assert(actors.begin&&actors.end-actors.begin==4);}
int main(){
 alignas(16) std::array<std::byte,0x180> dimensionBytes{};
 for(int id:{0,1,2,42}){std::memcpy(dimensionBytes.data()+levibatone::sdk::offsets::Dimension::mId,&id,sizeof(id));
  auto* dimension=reinterpret_cast<const Dimension*>(dimensionBytes.data());assert(dimension->id()==(id<=2?id:-1));}

 earlyReturn();assert(queries==1&&releases==1);
 bad=true;{NearbyActors actors(reinterpret_cast<void*>(1),{},256);assert(!actors.begin&&!actors.end);}assert(releases==2);
 available=false;{NearbyActors actors(reinterpret_cast<void*>(1),{},256);assert(!actors.begin);}assert(queries==2&&releases==2);
 available=true;bad=false;
 for(int i=0;i<1000;++i)earlyReturn();assert(queries==releases);
 std::cout<<"native actor query ownership: passed\n";
}
