#include "AttackInput.hpp"
#include <mutex>
namespace levibatone::core::attack {
namespace {
std::mutex lock;
JavaVM* vm=nullptr;
jclass controls=nullptr, screen=nullptr;
jmethodID init=nullptr, send=nullptr, hud=nullptr, menu=nullptr, pause=nullptr, key=nullptr, pointer=nullptr;
bool held=false, useHeld=false, initialized=false;
int heldKey=0,keyTicks=0,extraKey=0;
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
    if(!extraKey)return true;
    if(!e||!key||!controls)return false;
    e->CallStaticVoidMethod(controls,key,jint(extraKey),jboolean(JNI_FALSE));
    if(clear(e))return false;
    extraKey=0;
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
}
bool bind(JavaVM* v){
    std::lock_guard guard(lock); vm=v; Env env(vm); auto e=env.e; if(!e)return false;
    controls=globalClass(e,"org/levimc/launcher/core/mods/inbuilt/nativemod/PojavControlsMod");
    screen=globalClass(e,"org/levimc/launcher/preloader/PreloaderInput");
    init=method(e,controls,"initialize","()Z"); send=method(e,controls,"nativeSendMouseButton","(IZ)V");
    key=method(e,controls,"nativeSendKey","(IZ)V");
    pointer=method(e,controls,"nativeSendPointer","(FF)V");
    hud=method(e,screen,"nativeIsHudScreenOpen","()Z"); menu=method(e,screen,"nativeIsShowingMenu","()Z");
    pause=method(e,screen,"nativeIsPauseMenuOpen","()Z");
    return ready();
}
bool gameplay() try {std::lock_guard guard(lock); Env env(vm); return active(env.e);} catch (...) {return false;}
bool prime() try {
    std::lock_guard guard(lock); Env env(vm); auto e=env.e;
    if(!active(e)) return false;
    if(!initialized){auto r=e->CallStaticBooleanMethod(controls,init); if(clear(e)||!r)return false;initialized=true;}
    // Explicit UP even if the local held flag is false, to reset launcher input.
    e->CallStaticVoidMethod(controls,send,jint(1),jboolean(JNI_FALSE));
    if(clear(e))return false;
    held=false;
    return true;
} catch (...) {return false;}
bool press() try {
    std::lock_guard guard(lock); Env env(vm); auto e=env.e;
    if(!active(e)){releaseLocked(e);return false;}
    if(!initialized){auto r=e->CallStaticBooleanMethod(controls,init); if(clear(e)||!r)return false;initialized=true;}
    if(held)return true;
    e->CallStaticVoidMethod(controls,send,jint(1),jboolean(JNI_TRUE));
    if(clear(e))return false;held=true;return true;
} catch (...) {return false;}
bool uiReady() try {std::lock_guard guard(lock);Env env(vm);return uiActive(env.e);}catch(...){return false;}
std::string uiStatus() try {
    std::lock_guard guard(lock);Env env(vm);auto e=env.e;if(!ready()||!e)return "JNI unavailable";
    auto a=e->CallStaticBooleanMethod(screen,hud);if(clear(e))return "HUD flag error";
    auto b=e->CallStaticBooleanMethod(screen,menu);if(clear(e))return "menu flag error";
    auto c=e->CallStaticBooleanMethod(screen,pause);if(clear(e))return "pause flag error";
    return std::string("hud=")+std::to_string(int(a))+" menu="+std::to_string(int(b))+" pause="+std::to_string(int(c))+" pointer="+std::to_string(pointer!=nullptr)+" key="+std::to_string(key!=nullptr);
}catch(...){return "JNI status exception";}
bool uiPointer(int x,int y) try {
    std::lock_guard guard(lock);Env env(vm);auto e=env.e;
    if(!pointer||!uiActive(e))return false;
    if(!initialized){auto r=e->CallStaticBooleanMethod(controls,init);if(clear(e)||!r)return false;initialized=true;}
    releaseLocked(e);releaseUseLocked(e);
    if(held||useHeld)return false;
    e->CallStaticVoidMethod(controls,pointer,jfloat(x),jfloat(y));return !clear(e);
}catch(...){return false;}
bool uiPress() try {
    std::lock_guard guard(lock);Env env(vm);auto e=env.e;
    if(!initialized||!uiActive(e)||held)return false;
    e->CallStaticVoidMethod(controls,send,jint(1),jboolean(JNI_TRUE));if(clear(e))return false;held=true;return true;
}catch(...){return false;}
bool keyDown(int code,bool inUi) try {
    std::lock_guard guard(lock);Env env(vm);auto e=env.e;
    if(!key||!(inUi?uiActive(e):active(e)))return false;
    if(!initialized){auto r=e->CallStaticBooleanMethod(controls,init);if(clear(e)||!r)return false;initialized=true;}
    if(extraKey==code)return true;
    if(!extraUp(e))return false;
    e->CallStaticVoidMethod(controls,key,jint(code),jboolean(JNI_TRUE));if(clear(e))return false;extraKey=code;return true;
}catch(...){return false;}
bool keyUp() try {std::lock_guard guard(lock);Env env(vm);return extraUp(env.e);}catch(...){return false;}
bool pressUse() try {
    std::lock_guard guard(lock); Env env(vm); auto e=env.e;
    if(!active(e)){releaseUseLocked(e);return false;}
    if(!initialized){auto r=e->CallStaticBooleanMethod(controls,init);if(clear(e)||!r)return false;initialized=true;}
    releaseLocked(e);
    if(held)return false;
    if(useHeld)return true;
    e->CallStaticVoidMethod(controls,send,jint(2),jboolean(JNI_TRUE));
    if(clear(e))return false;useHeld=true;return true;
} catch (...) {return false;}
void releaseUse() try {std::lock_guard guard(lock);Env env(vm);releaseUseLocked(env.e);} catch (...) {}
bool selectSlot(int slot) try {
    std::lock_guard guard(lock); Env env(vm); auto e=env.e;
    if(slot<1||slot>9||!key||!active(e))return false;
    if(!initialized){auto r=e->CallStaticBooleanMethod(controls,init);if(clear(e)||!r)return false;initialized=true;}
    releaseLocked(e);
    if(held)return false;
    // Pojav uses Bedrock key codes, not Android KeyEvent constants.
    releaseSlotLocked(e);if(heldKey)return false;
    const jint code=static_cast<jint>('0'+slot);
    e->CallStaticVoidMethod(controls,key,code,jboolean(JNI_TRUE));
    if(clear(e))return false;
    heldKey=code;keyTicks=2;return true;
} catch (...) {return false;}
void tickSlot() try {std::lock_guard guard(lock);if(!heldKey)return;Env env(vm);
    if(!active(env.e)||--keyTicks<=0)releaseSlotLocked(env.e);
} catch (...) {}
void releaseSlot() try {std::lock_guard guard(lock);Env env(vm);releaseSlotLocked(env.e);} catch (...) {}
void release() try {std::lock_guard guard(lock);Env env(vm);releaseLocked(env.e);releaseUseLocked(env.e);extraUp(env.e);} catch (...) {}
void unbind(){std::lock_guard guard(lock);Env env(vm);auto e=env.e;releaseLocked(e);releaseUseLocked(e);releaseSlotLocked(e);extraUp(e);
    if(e){if(controls)e->DeleteGlobalRef(controls);if(screen)e->DeleteGlobalRef(screen);}
    controls=screen=nullptr;init=send=hud=menu=pause=key=pointer=nullptr;initialized=held=useHeld=false;heldKey=keyTicks=extraKey=0;vm=nullptr;
}
}
