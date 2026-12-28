#include "core/AttackInput.hpp"
#include "core/Diagnostics.hpp"

#include <chrono>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <set>
#include <utility>
#include <vector>

using namespace levibatone::core::attack;
static int switchEvents=0;
void levibatone::core::diagnosticEvent(std::string_view,std::string_view,std::uint64_t,std::uint64_t) noexcept {++switchEvents;}
namespace {
enum Method { Init=1, Send, Hud, Menu, Pause, Key, Pointer, Enable, InUse };
bool exception=false, failUp=false, inMenu=false, atMainMenu=false;
// LeviLauncher 1.7.3 and later drop whatever is sent while its input is off.
bool dropsWhileOff=false, hasSwitch=true, inputOn=false, overlayInUse=false, failSwitch=false;
int dropped=0;
std::vector<std::pair<int,bool>> keys,buttons;
std::set<int> keysDown,buttonsDown;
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
 if(!hasSwitch&&(std::strcmp(name,"setEnabled")==0||std::strcmp(name,"isEnabled")==0)){exception=true;return nullptr;}
 for(auto [text,id]:std::initializer_list<std::pair<const char*,Method>>{
       {"initialize",Init},{"nativeSendMouseButton",Send},{"nativeIsHudScreenOpen",Hud},
       {"nativeIsShowingMenu",Menu},{"nativeIsPauseMenuOpen",Pause},{"nativeSendKey",Key},{"nativeSendPointer",Pointer},
       {"setEnabled",Enable},{"isEnabled",InUse}})
  if(std::strcmp(name,text)==0)return reinterpret_cast<jmethodID>(static_cast<std::uintptr_t>(id));
 return nullptr;
}
jboolean callBool(JNIEnv*,jclass,jmethodID method,std::va_list args){
 const int id=methodValue(method);
 if(id==Enable){
  const bool on=va_arg(args,int)!=0;
  if(failSwitch){exception=true;return false;}
  if(!on){keysDown.clear();buttonsDown.clear();} // The launcher lifts whatever is down.
  inputOn=on;return true;
 }
 if(id==InUse)return overlayInUse;
 return id==Init||(id==Hud&&!atMainMenu)||(id==Menu&&inMenu);
}
void callVoid(JNIEnv*,jclass,jmethodID method,std::va_list args){
 const int id=methodValue(method);
 const bool lost=dropsWhileOff&&!inputOn;
 if(id==Pointer){if(lost)++dropped;else ++pointerMoves;return;}
 const int code=va_arg(args,int);
 const bool down=va_arg(args,int)!=0;
 if(!down&&failUp){exception=true;return;}
 if(lost){if(down)++dropped;return;}
 (id==Key?keys:buttons).emplace_back(code,down);
 auto& pressed=id==Key?keysDown:buttonsDown;
 if(down)pressed.insert(code);else pressed.erase(code);
}
jint getEnv(JavaVM*,void** env,jint){*env=&environment;return JNI_OK;}
}
#define CHECK(...) do { if(!(__VA_ARGS__)){std::fprintf(stderr,"%s at line %d\n",#__VA_ARGS__,__LINE__);return 1;} } while(false)

namespace {
void ticks(int n){while(n--)tickSlot();}
// The launcher only passes presses on while its input is on, which hides the touch controls.
int switchedLauncher(JavaVM* vm){
 using namespace std::chrono_literals;
 dropsWhileOff=true;inMenu=false;keys.clear();buttons.clear();keysDown.clear();buttonsDown.clear();pointerMoves=dropped=0;
 CHECK(bind(vm)&&!inputOn);
 ticks(100);CHECK(!inputOn); // An idle bot leaves the touch controls alone.

 // A held button keeps it on however long the block takes; a quiet stretch ends it.
 switchEvents=0;
 CHECK(prime()&&press()&&buttonsDown.contains(1));
 for(int i=0;i<400;++i){tickSlot();CHECK(press()&&inputOn&&buttonsDown.contains(1));}
 release();CHECK(buttonsDown.empty()&&inputOn);
 ticks(20);CHECK(inputOn&&press()&&buttonsDown.contains(1)); // The next block follows soon.
 release();ticks(29);CHECK(inputOn);
 ticks(1);CHECK(!inputOn&&switchEvents==2); // The log names each change once, not each press.

 // Every other kind of press arrives as well.
 CHECK(pressUse()&&buttonsDown.contains(2));releaseUse();ticks(40);CHECK(!inputOn);
 CHECK(selectSlot(3)&&keysDown.contains('3'));ticks(2);CHECK(keysDown.empty());ticks(40);CHECK(!inputOn);
 CHECK(keyDown('E')&&keysDown.contains('E')&&keyUp()&&keysDown.empty());ticks(40);CHECK(!inputOn);
 // Ctrl+Q: Ctrl first, both lifted together, and never left down when nobody follows up.
 CHECK(!keyWithControl('Q')&&keysDown.empty());
 CHECK(controlDown()&&keysDown.contains(17)&&keyWithControl('Q')&&keysDown.contains('Q')&&keysDown.contains(17));
 CHECK(keyUp()&&keysDown.empty());ticks(40);CHECK(!inputOn);
 CHECK(controlDown());ticks(8);CHECK(keysDown.empty());ticks(40);CHECK(!inputOn);
 CHECK(controlDown()&&keyDown('E')&&!keysDown.contains(17)&&keyUp()&&keysDown.empty());ticks(40);CHECK(!inputOn);
 inMenu=true;
 CHECK(uiPointer(12,34)&&pointerMoves==1);ticks(40);CHECK(!inputOn);
 CHECK(uiPress()&&buttonsDown.contains(1));release();ticks(40);CHECK(!inputOn);
 CHECK(keyDown(27,true)&&keysDown.contains(27)&&keyUp());ticks(40);CHECK(!inputOn);
 inMenu=false;

 // Leaving the world ends the ticks with the button down; the client frames go on.
 CHECK(press());auto now=std::chrono::steady_clock::now();
 watch(now+1s);CHECK(inputOn&&buttonsDown.contains(1));
 atMainMenu=true;watch(now+3s);CHECK(!inputOn&&buttonsDown.empty());atMainMenu=false;
 CHECK(press()&&buttonsDown.contains(1)); // And the next world starts clean.
 letGo();CHECK(!inputOn&&buttonsDown.empty());

 // The player's own Pojav Controls are not turned off by the bot.
 overlayInUse=true;CHECK(press());release();ticks(100);CHECK(inputOn&&buttonsDown.empty());
 letGo();CHECK(inputOn);overlayInUse=false;inputOn=false;

 CHECK(press());unbind();CHECK(!inputOn&&buttonsDown.empty()&&dropped==0);

 // A failing switch is no reason to give up: older launchers deliver presses anyway.
 dropsWhileOff=false;failSwitch=true;
 CHECK(bind(vm)&&press()&&buttonsDown.contains(1));release();ticks(40);unbind();failSwitch=false;
 hasSwitch=false;
 CHECK(bind(vm)&&press()&&buttonsDown.contains(1));release();CHECK(buttonsDown.empty());unbind();hasSwitch=true;
 return 0;
}
}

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
 if(const int failed=switchedLauncher(&vm))return failed;
 std::puts("JNI input ownership, failed key-up recovery and the launcher's input switch: passed");
}
