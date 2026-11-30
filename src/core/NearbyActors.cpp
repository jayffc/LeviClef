#include "levibatone/sdk/world/NearbyActors.hpp"
#include <dlfcn.h>
namespace levibatone::sdk::detail {
ActorDelete actorDelete(){
 static ActorDelete release=[]()->ActorDelete{
  auto* library=dlopen("libminecraftpe.so",RTLD_NOW|RTLD_NOLOAD);
  if(!library)return nullptr;
  auto result=reinterpret_cast<ActorDelete>(dlsym(library,"_ZdlPv"));
  dlclose(library);return result;
 }();
 return release;
}
}
