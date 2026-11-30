#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
namespace levibatone::core::v23::abi {
// These declarations describe the verified arm64 entry points. The Android
// build must compile their libc++ layout assertions with the real NDK.
using ScreenFn = void*(*)(void*,void*,void*,void*,void*,void*,void*,void*);
using FurnaceTickFn = std::uint32_t(*)(void*);
using StackFn = void*(*)(void*,const std::string&,int);
using AutoFn = void(*)(void*,int,const std::string&,int);
struct NativeSlotData { std::string collection; int index=0; };
using RecipeSlotFn = NativeSlotData(*)(const void*,const NativeSlotData&);
using CraftFn = std::uint32_t(*)(void*,const std::string&,int,int);
struct NativeSlotInfo { const std::string collection; int index; };
struct SelectedInfo { const NativeSlotInfo* slot; int amount; };
using SelectedFn = SelectedInfo(*)(const void*);
#ifdef __ANDROID__
static_assert(sizeof(void*)==8, "This bridge supports arm64 only");
static_assert(sizeof(std::string)==24, "Unexpected Android libc++ string ABI");
static_assert(offsetof(NativeSlotData,index)==24);
static_assert(sizeof(NativeSlotData)==32);
static_assert(sizeof(SelectedInfo)==16);
#endif
}
