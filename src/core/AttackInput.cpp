#include "AttackInput.hpp"
#include "Diagnostics.hpp"
#include <mutex>
namespace levibatone::core::attack {
namespace {
using Clock=std::chrono::steady_clock;
constexpr int kQuietTicks=30;                      // Ticks without a press that end the launcher's input.
constexpr auto kSilence=std::chrono::seconds(2);   // No tick and no press: the world was left or paused.
std::mutex lock;
JavaVM* vm=nullptr;
jclass controls=nullptr, screen=nullptr, overlay=nullptr;
jmethodID init=nullptr, send=nullptr, hud=nullptr, menu=nullptr, pause=nullptr, key=nullptr, pointer=nullptr;
jmethodID enable=nullptr, overlayInUse=nullptr;
bool held=false, useHeld=false, initialized=false, inputOn=false;
int heldKey=0,keyTicks=0,extraKey=0,quietTicks=0;
bool control=false;
int controlTicks=0;
constexpr int kControl=17; // As the launcher's KeyMapper::toBedrock has it.
Clock::time_point lastAlive{};
struct Env {
    JNIEnv* e=nullptr; JavaVM* owner=nullptr; bool attached=false;
    explicit Env(JavaVM* v):owner(v) {
        if (!v) return;
        auto status=v->GetEnv(reinterpret_cast<void**>(&e),JNI_VERSION_1_6);
        if (status==JNI_EDETACHED) {
#ifdef __ANDROID__
            attached=v->functions->AttachCurrentThread(v,&e,nullptr)==JNI_OK;
#else
            attached=v->functions->AttachCurrentThread(v,reinterpret_cast<void**>(&e),nullptr)==JNI_OK;
#endif
            if (!attached) e=nullptr;
        } else if (status!=JNI_OK) e=nullptr;
    }
    ~Env(){if(attached) owner->DetachCurrentThread();}
};
bool clear(JNIEnv* e){if(!e->ExceptionCheck())return false; e->ExceptionClear();return true;}
jclass globalClass(JNIEnv* e,const char* name){
    jclass c=e->FindClass(name); if(clear(e)||!c)return nullptr;
    auto g=static_cast<jclass>(e->NewGlobalRef(c)); e->DeleteLocalRef(c); return g;
}
jmethodID method(JNIEnv* e,jclass c,const char* name,const char* sig){
    if(!c)return nullptr; auto m=e->GetStaticMethodID(c,name,sig); return clear(e)?nullptr:m;
}
void releaseSlotLocked(JNIEnv* e){
    if(!heldKey||!e||!key||!controls)return;
    e->CallStaticVoidMethod(controls,key,jint(heldKey),jboolean(JNI_FALSE));
    if(!clear(e)){heldKey=0;keyTicks=0;}
}
bool extraUp(JNIEnv* e){
    if(!extraKey&&!control)return true;
    if(!e||!key||!controls)return false;
    if(extraKey){
        e->CallStaticVoidMethod(controls,key,jint(extraKey),jboolean(JNI_FALSE));
        if(clear(e))return false;
        extraKey=0;
    }
    if(control){
        e->CallStaticVoidMethod(controls,key,jint(kControl),jboolean(JNI_FALSE));
        if(clear(e))return false;
        control=false;
    }
    return true;
}
bool ready(){return vm&&controls&&screen&&init&&send&&hud&&menu&&pause;}
bool uiActive(JNIEnv* e){
    if(!ready()||!e)return false;
    // HUD can remain underneath a container; menu=true is expected in that case.
    auto a=e->CallStaticBooleanMethod(screen,hud);if(clear(e))return false;
    auto b=e->CallStaticBooleanMethod(screen,menu);if(clear(e))return false;
    auto c=e->CallStaticBooleanMethod(screen,pause);return !clear(e)&&!c&&(!a||b);
}
bool active(JNIEnv* e){
    if(!ready()||!e)return false;
    auto a=e->CallStaticBooleanMethod(screen,hud); if(clear(e)||!a)return false;
    auto b=e->CallStaticBooleanMethod(screen,menu); if(clear(e)||b)return false;
    auto c=e->CallStaticBooleanMethod(screen,pause); return !clear(e)&&!c;
}
void releaseUseLocked(JNIEnv* e){
    if(!useHeld||!e||!send||!controls)return;
    e->CallStaticVoidMethod(controls,send,jint(2),jboolean(JNI_FALSE));
    if(!clear(e))useHeld=false;
}
void releaseLocked(JNIEnv* e){
    if(!held||!e||!send||!controls)return;
    e->CallStaticVoidMethod(controls,send,jint(1),jboolean(JNI_FALSE));
    if(!clear(e))held=false;
}
bool anythingHeld(){return held||useHeld||heldKey||extraKey||control;}
// Everything the bot presses passes through here first. Since LeviLauncher 1.7.3
// buttons, keys and the pointer are silently dropped while its Pojav input is off,
// and the launcher itself turns that on only for a player who uses its Pojav Controls.
// Minecraft draws no touch controls while it is on, so closeInput() ends it again.
bool openInput(JNIEnv* e){
    if(!initialized){
        auto r=e->CallStaticBooleanMethod(controls,init);
        if(clear(e)||!r)return false;
        initialized=true;
    }
    quietTicks=0;lastAlive=Clock::now();
    if(enable){
        auto r=e->CallStaticBooleanMethod(controls,enable,jboolean(JNI_TRUE));
        // Launchers before 1.7.3 deliver presses either way, so a refusal is not the end.
        const bool on=!clear(e)&&r;
        if(on&&!inputOn)diagnosticEvent("input","launcher input on");
        inputOn=on;
    }
    return true;
}
void closeInput(JNIEnv* e){
    if(!inputOn||!e)return;
    if(overlayInUse){ // The player's own Pojav Controls still need it.
        auto used=e->CallStaticBooleanMethod(overlay,overlayInUse);
        if(!clear(e)&&used){inputOn=false;return;}
    }
    e->CallStaticBooleanMethod(controls,enable,jboolean(JNI_FALSE));
    if(clear(e))return;
    inputOn=held=useHeld=control=false;heldKey=keyTicks=extraKey=0; // The launcher lifts whatever was still down.
    diagnosticEvent("input","launcher input off");
}
void letGoLocked(JNIEnv* e){releaseLocked(e);releaseUseLocked(e);releaseSlotLocked(e);extraUp(e);closeInput(e);}
}
bool bind(JavaVM* v){
    std::lock_guard guard(lock); vm=v; Env env(vm); auto e=env.e; if(!e)return false;
    controls=globalClass(e,"org/levimc/launcher/core/mods/inbuilt/nativemod/PojavControlsMod");
    screen=globalClass(e,"org/levimc/launcher/preloader/PreloaderInput");
    init=method(e,controls,"initialize","()Z"); send=method(e,controls,"nativeSendMouseButton","(IZ)V");
    key=method(e,controls,"nativeSendKey","(IZ)V");
    pointer=method(e,controls,"nativeSendPointer","(FF)V");
    enable=method(e,controls,"setEnabled","(Z)Z");
    overlay=globalClass(e,"org/levimc/pojavcontrols/PojavControls");
    overlayInUse=method(e,overlay,"isEnabled","()Z");
    hud=method(e,screen,"nativeIsHudScreenOpen","()Z"); menu=method(e,screen,"nativeIsShowingMenu","()Z");
    pause=method(e,screen,"nativeIsPauseMenuOpen","()Z");
    return ready();
}
bool gameplay() try {std::lock_guard guard(lock); Env env(vm); return active(env.e);} catch (...) {return false;}
bool prime() try {
    std::lock_guard guard(lock); Env env(vm); auto e=env.e;
    if(!active(e)||!openInput(e)) return false;
    // Explicit UP even if the local held flag is false, to reset launcher input.
    e->CallStaticVoidMethod(controls,send,jint(1),jboolean(JNI_FALSE));
    if(clear(e))return false;
    held=false;
    return true;
} catch (...) {return false;}
bool press() try {
    std::lock_guard guard(lock); Env env(vm); auto e=env.e;
    if(!active(e)){releaseLocked(e);return false;}
    if(held)return true;
    if(!openInput(e))return false;
    e->CallStaticVoidMethod(controls,send,jint(1),jboolean(JNI_TRUE));
    if(clear(e))return false;held=true;return true;
} catch (...) {return false;}
bool uiReady() try {std::lock_guard guard(lock);Env env(vm);return uiActive(env.e);}catch(...){return false;}
std::string uiStatus() try {
    std::lock_guard guard(lock);Env env(vm);auto e=env.e;if(!ready()||!e)return "JNI unavailable";
    auto a=e->CallStaticBooleanMethod(screen,hud);if(clear(e))return "HUD flag error";
    auto b=e->CallStaticBooleanMethod(screen,menu);if(clear(e))return "menu flag error";
    auto c=e->CallStaticBooleanMethod(screen,pause);if(clear(e))return "pause flag error";
    return std::string("hud=")+std::to_string(int(a))+" menu="+std::to_string(int(b))+" pause="+std::to_string(int(c))+" pointer="+std::to_string(pointer!=nullptr)+" key="+std::to_string(key!=nullptr)+
        " started="+std::to_string(initialized)+" input="+(!enable?"always":inputOn?"on":"off");
}catch(...){return "JNI status exception";}
bool uiPointer(int x,int y) try {
    std::lock_guard guard(lock);Env env(vm);auto e=env.e;
    if(!pointer||!uiActive(e)||!openInput(e))return false;
    releaseLocked(e);releaseUseLocked(e);
    if(held||useHeld)return false;
    e->CallStaticVoidMethod(controls,pointer,jfloat(x),jfloat(y));return !clear(e);
}catch(...){return false;}
bool uiPress() try {
    std::lock_guard guard(lock);Env env(vm);auto e=env.e;
    if(!initialized||!uiActive(e)||held||!openInput(e))return false;
    e->CallStaticVoidMethod(controls,send,jint(1),jboolean(JNI_TRUE));if(clear(e))return false;held=true;return true;
}catch(...){return false;}
bool keyDown(int code,bool inUi) try {
    std::lock_guard guard(lock);Env env(vm);auto e=env.e;
    if(!key||!(inUi?uiActive(e):active(e)))return false;
    if(extraKey==code)return true;
    if(!openInput(e)||!extraUp(e))return false;
    e->CallStaticVoidMethod(controls,key,jint(code),jboolean(JNI_TRUE));if(clear(e))return false;extraKey=code;return true;
}catch(...){return false;}
bool controlDown() try {
    std::lock_guard guard(lock);Env env(vm);auto e=env.e;
    if(!key||!active(e))return false;
    if(control)return true;
    if(!openInput(e)||!extraUp(e))return false;
    e->CallStaticVoidMethod(controls,key,jint(kControl),jboolean(JNI_TRUE));if(clear(e))return false;control=true;controlTicks=0;return true;
}catch(...){return false;}
bool keyWithControl(int code) try {
    std::lock_guard guard(lock);Env env(vm);auto e=env.e;
    if(!key||!control||!active(e)||extraKey||!openInput(e))return false;
    e->CallStaticVoidMethod(controls,key,jint(code),jboolean(JNI_TRUE));if(clear(e))return false;extraKey=code;return true;
}catch(...){return false;}
bool keyUp() try {std::lock_guard guard(lock);Env env(vm);return extraUp(env.e);}catch(...){return false;}
bool pressUse() try {
    std::lock_guard guard(lock); Env env(vm); auto e=env.e;
    if(!active(e)){releaseUseLocked(e);return false;}
    releaseLocked(e);
    if(held)return false;
    if(useHeld)return true;
    if(!openInput(e))return false;
    e->CallStaticVoidMethod(controls,send,jint(2),jboolean(JNI_TRUE));
    if(clear(e))return false;useHeld=true;return true;
} catch (...) {return false;}
void releaseUse() try {std::lock_guard guard(lock);Env env(vm);releaseUseLocked(env.e);} catch (...) {}
bool selectSlot(int slot) try {
    std::lock_guard guard(lock); Env env(vm); auto e=env.e;
    if(slot<1||slot>9||!key||!active(e)||!openInput(e))return false;
    releaseLocked(e);
    if(held)return false;
    // Pojav uses Bedrock key codes, not Android KeyEvent constants.
    releaseSlotLocked(e);if(heldKey)return false;
    const jint code=static_cast<jint>('0'+slot);
    e->CallStaticVoidMethod(controls,key,code,jboolean(JNI_TRUE));
    if(clear(e))return false;
    heldKey=code;keyTicks=2;return true;
} catch (...) {return false;}
void tickSlot() try {
    std::lock_guard guard(lock);lastAlive=Clock::now();
    if(heldKey){Env env(vm);if(!active(env.e)||--keyTicks<=0)releaseSlotLocked(env.e);}
    if(control&&++controlTicks>6){Env env(vm);extraUp(env.e);} // Whoever pressed it was interrupted.
    if(!inputOn)return;
    if(anythingHeld())quietTicks=0;
    else if(++quietTicks>=kQuietTicks){Env env(vm);closeInput(env.e);}
} catch (...) {}
void watch(Clock::time_point now) try {
    std::lock_guard guard(lock);
    if((!inputOn&&!anythingHeld())||now-lastAlive<kSilence)return;
    Env env(vm);letGoLocked(env.e);
} catch (...) {}
void letGo() try {std::lock_guard guard(lock);Env env(vm);letGoLocked(env.e);} catch (...) {}
void releaseSlot() try {std::lock_guard guard(lock);Env env(vm);releaseSlotLocked(env.e);} catch (...) {}
void release() try {std::lock_guard guard(lock);Env env(vm);releaseLocked(env.e);releaseUseLocked(env.e);extraUp(env.e);} catch (...) {}
void unbind(){std::lock_guard guard(lock);Env env(vm);auto e=env.e;letGoLocked(e);
    if(e)for(auto c:{controls,screen,overlay})if(c)e->DeleteGlobalRef(c);
    controls=screen=overlay=nullptr;init=send=hud=menu=pause=key=pointer=enable=overlayInUse=nullptr;
    initialized=held=useHeld=inputOn=control=false;heldKey=keyTicks=extraKey=quietTicks=0;vm=nullptr;
}
}
