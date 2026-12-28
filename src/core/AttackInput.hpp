#pragma once
#include <chrono>
#include <jni.h>
#include <string>
namespace levibatone::core::attack {
bool bind(JavaVM* vm);
bool gameplay();
bool prime();
bool press();
bool pressUse();
bool uiReady();
std::string uiStatus();
bool uiPointer(int x,int y);
bool uiPress();
bool keyDown(int code,bool inUi=false);
bool keyUp();
// Ctrl first, and the key itself no sooner than with the next call; keyUp() lifts both.
bool controlDown();
bool keyWithControl(int code);
void releaseUse();
bool selectSlot(int slot);
// Once per player tick: ends a slot key and, after a quiet stretch, the launcher's input.
void tickSlot();
void releaseSlot();
void release();
// Once per client frame, which goes on in menus and after leaving the world: lets go of
// everything once neither a tick nor a press has come for two seconds.
void watch(std::chrono::steady_clock::time_point now=std::chrono::steady_clock::now());
// Releases everything and gives the touch controls back at once.
void letGo();
void unbind();
}
