#pragma once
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
void releaseUse();
bool selectSlot(int slot);
void tickSlot();
void releaseSlot();
void release();
void unbind();
}
