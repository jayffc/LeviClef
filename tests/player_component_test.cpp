// The whole way from the player to its health, through the registry of components
// with the library that the mod is built with.
#include "core/Hunger.hpp"
#include "levibatone/sdk/input/MoveInput.hpp"
#include "native_attributes.hpp"
#include <iostream>
#include <stdexcept>
struct AttributesComponent { native::BaseAttributeMap attributes; };
namespace {
using namespace levibatone;
void check(bool ok,int line){if(!ok)throw std::runtime_error("player component line "+std::to_string(line));}
#define CHECK(x) check((x),__LINE__)
struct Body { void* table=nullptr;void* registry;entt::basic_registry<sdk::BedrockEntityId>* components;sdk::BedrockEntityId id;
 sdk::Player* player(){return reinterpret_cast<sdk::Player*>(this);} };
}
int main(){try{
 entt::basic_registry<sdk::BedrockEntityId> game;Body me{nullptr,&game,&game,game.create()};
 CHECK(!core::health(nullptr)&&!core::hunger(nullptr));
 CHECK(!core::health(me.player())&&core::healthSource().find("none in the game")!=std::string::npos);
 std::vector<sdk::BedrockEntityId> mobs;for(int i=0;i<700;++i){mobs.push_back(game.create());game.emplace<AttributesComponent>(mobs.back(),native::actor(float(i%20+1)));}
 CHECK(!core::health(me.player())&&core::healthSource().find("none of the player")!=std::string::npos);
 game.emplace<AttributesComponent>(me.id,native::actor(20,18)); // On the sixth page.
 CHECK(core::health(me.player())==20.f&&core::hunger(me.player())==18&&core::healthSource()=="list");
 for(int i=0;i<700;i+=3)game.destroy(mobs[std::size_t(i)]); // Those that are left move up.
 auto& mine=game.get<AttributesComponent>(me.id).attributes;
 for(const float v:{17.f,11.5f,0.f,20.f}){native::current(mine,"minecraft:health")=v;CHECK(core::health(me.player())==v);}
 native::current(mine,"minecraft:player.hunger")=6;CHECK(core::hunger(me.player())==6);
 game.erase<AttributesComponent>(me.id);CHECK(!core::health(me.player())&&!core::hunger(me.player()));
 game.emplace<AttributesComponent>(me.id,native::actor(3,1));CHECK(core::health(me.player())==3.f&&core::hunger(me.player())==1);
 std::cout<<"health and hunger through the registry: passed\n";
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
