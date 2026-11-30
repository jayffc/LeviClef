#pragma once
// Native result ownership adapted from BedrockTools NearbyActors (MIT).
// Copyright (c) 2026 RadiantByte. See third_party/bedrocktools/LICENSE.
#include "Actors.hpp"
#include <cstdint>
namespace levibatone::sdk {
namespace detail {using ActorDelete=void(*)(void*);ActorDelete actorDelete();}
inline bool nearbyAvailable(){return fetchNearbyActors()&&detail::actorDelete();}
class NearbyActors {
 ActorVec owned{};detail::ActorDelete release=nullptr;
public:
 DistanceSortedActor* begin=nullptr;
 DistanceSortedActor* end=nullptr;
 NearbyActors(void* actor,const Vec3& extent,int type){
  auto query=fetchNearbyActors();release=detail::actorDelete();
  if(!actor||!query||!release)return;
  owned=query(actor,&extent,type);
  const auto b=reinterpret_cast<std::uintptr_t>(owned.begin),e=reinterpret_cast<std::uintptr_t>(owned.end),c=reinterpret_cast<std::uintptr_t>(owned.cap);
  if(!b||e<b||c<e||b%alignof(DistanceSortedActor)||(e-b)%sizeof(DistanceSortedActor)||(c-b)%sizeof(DistanceSortedActor)||(c-b)/sizeof(DistanceSortedActor)>4096)return;
  begin=owned.begin;end=owned.end;
 }
 ~NearbyActors(){if(owned.begin&&release)release(owned.begin);}
 NearbyActors(const NearbyActors&)=delete;
 NearbyActors& operator=(const NearbyActors&)=delete;
};
static_assert(sizeof(ActorVec)==3*sizeof(void*));
static_assert(sizeof(DistanceSortedActor)==16);
}
