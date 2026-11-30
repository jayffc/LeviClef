#pragma once
// Test adapter for the external preloader ABI. No game/preloader code is copied.
namespace pl::memory {
using FuncPtr = void*;
enum class HookPriority : int { Highest=0, High=100, Normal=200, Low=300, Lowest=400 };
int hook(FuncPtr target, FuncPtr detour, FuncPtr* original, HookPriority priority=HookPriority::Normal);
bool unhook(FuncPtr target, FuncPtr detour);
}
