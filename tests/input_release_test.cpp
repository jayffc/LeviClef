#include "core/AttackInput.hpp"

#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <utility>
#include <vector>

using namespace levibatone::core::attack;
namespace {
enum Method { Init=1, Send, Hud, Menu, Pause, Key, Pointer };
bool exception=false, failUp=false, inMenu=false;
std::vector<std::pair<int,bool>> keys,buttons;
int pointerMoves=0;
JNIEnv_ environment{};
JNIInvokeInterface_ vmFunctions{};
JNINativeInterface_ envFunctions{};

int methodValue(jmethodID id){return static_cast<int>(reinterpret_cast<std::uintptr_t>(id));}
jclass findClass(JNIEnv*,const char*){static _jclass cls;return &cls;}
jobject globalRef(JNIEnv*,jobject obj){return obj;}
void deleteRef(JNIEnv*,jobject){}
jboolean exceptionCheck(JNIEnv*){return exception;}
void exceptionClear(JNIEnv*){exception=false;}
jmethodID methodId(JNIEnv*,jclass,const char* name,const char*){
 for(auto [text,id]:std::initializer_list<std::pair<const char*,Method>>{
       {"initialize",Init},{"nativeSendMouseButton",Send},{"nativeIsHudScreenOpen",Hud},
       {"nativeIsShowingMenu",Menu},{"nativeIsPauseMenuOpen",Pause},{"nativeSendKey",Key},{"nativeSendPointer",Pointer}})
  if(std::strcmp(name,text)==0)return reinterpret_cast<jmethodID>(static_cast<std::uintptr_t>(id));
 return nullptr;
}
jboolean callBool(JNIEnv*,jclass,jmethodID method,std::va_list){
 const int id=methodValue(method);
 return id==Init||id==Hud||(id==Menu&&inMenu);
}
void callVoid(JNIEnv*,jclass,jmethodID method,std::va_list args){
 const int id=methodValue(method);
 if(id==Pointer){++pointerMoves;return;}
 const int code=va_arg(args,int);
 const bool down=va_arg(args,int)!=0;
 if(!down&&failUp){exception=true;return;}
 (id==Key?keys:buttons).emplace_back(code,down);
}
jint getEnv(JavaVM*,void** env,jint){*env=&environment;return JNI_OK;}
}
#define CHECK(...) do { if(!(__VA_ARGS__)){std::fprintf(stderr,"%s at line %d\n",#__VA_ARGS__,__LINE__);return 1;} } while(false)

int main(){
 envFunctions.FindClass=findClass;envFunctions.NewGlobalRef=globalRef;
 envFunctions.DeleteLocalRef=envFunctions.DeleteGlobalRef=deleteRef;
 envFunctions.ExceptionCheck=exceptionCheck;envFunctions.ExceptionClear=exceptionClear;
 envFunctions.GetStaticMethodID=methodId;envFunctions.CallStaticBooleanMethodV=callBool;
 envFunctions.CallStaticVoidMethodV=callVoid;environment.functions=&envFunctions;
 vmFunctions.GetEnv=getEnv;JavaVM_ vm{&vmFunctions};
 CHECK(bind(&vm));

 CHECK(keyDown(16));failUp=true;
 CHECK(!keyDown(27)&&keys.size()==1);
 failUp=false;
 CHECK(keyDown(27)&&keys.size()==3&&keys[1]==std::pair(16,false)&&keys[2]==std::pair(27,true));
 keyUp();
 CHECK(keys.back()==std::pair(27,false));

 CHECK(keyDown('Q'));failUp=true;
 CHECK(!keyUp()&&keys.back()==std::pair(int('Q'),true));
 failUp=false;
 CHECK(keyUp()&&keys.back()==std::pair(int('Q'),false));

 CHECK(press()); failUp=true;
 CHECK(!pressUse()&&buttons.size()==1);
 CHECK(!selectSlot(1));
 inMenu=true;CHECK(!uiPointer(12,34)&&pointerMoves==0);
 failUp=false;
 CHECK(uiPointer(12,34)&&pointerMoves==1&&buttons.back()==std::pair(1,false));

 unbind();
 std::puts("JNI input ownership and failed key-up recovery: passed");
}
