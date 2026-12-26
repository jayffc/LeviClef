#include "GameHooks.hpp"
#include "GameMemory.hpp"

#include <array>
#include <atomic>
#include <cstddef>
#include <mutex>
#include <link.h>
#include "MiningSlots.hpp"
#include <string_view>
#include <chrono>
#include <thread>
#include <limits>
#include "NativeSlots23.hpp"

#include <pl/memory/Hook.hpp>

#include "../bot/Bot.hpp"
#include "AttackInput.hpp"
#include "GameActions.hpp"
#include "levibatone/sdk/Signatures.hpp"
#include "levibatone/sdk/client/ClientInstance.hpp"
#include "levibatone/sdk/world/Actor.hpp"
#include "../bot/Hud.hpp"

namespace levibatone::core {

GameActions actions;

namespace {

using NormalTickFn = void (*)(void *);
using ClientInstanceUpdateFn = void *(*)(void *, bool);
using DestroyFn = bool (*)(void *, const void *, std::uint8_t, bool *);
using StopDestroyFn = void (*)(void *, const void *);
using BuildFn = void (*)(void *, const void *, std::uint8_t, std::uint32_t);
using UseItemFn = bool (*)(void *, void *, std::uint32_t);
using UseItemOnFn = std::uint8_t (*)(void *, void *, const void *, std::uint8_t, const void *,
                                     std::uint32_t, const void *, bool);
using AttackFn = bool (*)(void *, void *, bool, const void *);
using InteractFn = bool (*)(void *, void *, const void *, std::uint32_t);
using TurnDeltaFn = void (*)(sdk::Actor *, const sdk::Vec2 &);

// Function pointer type erased for GameActions storage.
NormalTickFn tickOriginal = nullptr;
ClientInstanceUpdateFn clientUpdateOriginal = nullptr;
DestroyFn gameModeStartDestroyOriginal = nullptr;
DestroyFn survivalModeStartDestroyOriginal = nullptr;
StopDestroyFn gameModeStopDestroyOriginal = nullptr;
BuildFn gameModeStartBuildOriginal = nullptr;
BuildFn survivalModeStartBuildOriginal = nullptr;
UseItemFn gameModeUseItemOriginal = nullptr;
UseItemFn survivalModeUseItemOriginal = nullptr;
UseItemOnFn gameModeUseItemOnOriginal = nullptr;
UseItemOnFn survivalModeUseItemOnOriginal = nullptr;
AttackFn gameModeAttackOriginal = nullptr;
InteractFn gameModeInteractOriginal = nullptr;
InteractFn survivalModeInteractOriginal = nullptr;

// Signature ids paired with each hook, in the same order as kHookTargets.
constexpr memory::SignatureId kHookTargets[] = {
    memory::SignatureId::LocalPlayerApplyTurnDelta,
    memory::SignatureId::NormalTick,
    memory::SignatureId::ClientInstanceUpdate,
    memory::SignatureId::GameModeStartDestroyBlock,
    memory::SignatureId::SurvivalModeStartDestroyBlock,
    memory::SignatureId::GameModeStopDestroyBlock,
    memory::SignatureId::GameModeStartBuildBlock,
    memory::SignatureId::SurvivalModeStartBuildBlock,
    memory::SignatureId::GameModeUseItem,
    memory::SignatureId::SurvivalModeUseItem,
    memory::SignatureId::GameModeUseItemOn,
    memory::SignatureId::SurvivalModeUseItemOn,
    memory::SignatureId::GameModeAttackInternal,
    memory::SignatureId::GameModeInteract,
    memory::SignatureId::SurvivalModeInteract,
};

std::atomic<void *> sClientInstance{nullptr};

void tickDetour(void *actor) {
    levibatone::bot::Bot::get().onTick(reinterpret_cast<sdk::Player *>(actor));
    if (tickOriginal) tickOriginal(actor);
    levibatone::bot::Hud::tick(reinterpret_cast<sdk::Player *>(actor));
}

void *clientUpdateDetour(void *clientInstance, bool value) {
    const void *result = clientUpdateOriginal ? clientUpdateOriginal(clientInstance, value) : nullptr;
    // Fallback tick: when NormalTick could not be hooked, drive the bot from
    // the client update using the local player fetched through the client.
    if (tickOriginal && clientInstance) {
        bot::Bot::get().onClientUiTick(reinterpret_cast<sdk::ClientInstance*>(clientInstance));
    }
    if (!tickOriginal && clientInstance) {
        auto *client = reinterpret_cast<sdk::ClientInstance *>(clientInstance);
        if (sdk::Player *player = client->localPlayer()) {
            levibatone::bot::Bot::get().onTick(player);
        }
    }
    attack::watch();
    bot::Hud::renderUiStatus();
    return const_cast<void *>(result);
}

// V8: locate continuation only between two independently resolved anchors.
// Inspect a live GameMode during a genuine manual start; never guess a slot.
struct V8Segment { std::uintptr_t address; std::size_t bytes; unsigned flags; const char *image = nullptr; };
int v8SegmentCallback(dl_phdr_info *info, std::size_t, void *arg) {
    auto &query = *static_cast<V8Segment *>(arg);
    for (int i = 0; i < info->dlpi_phnum; ++i) {
        const auto &p = info->dlpi_phdr[i];
        if (p.p_type != PT_LOAD || (p.p_flags & query.flags) != query.flags) continue;
        const auto base = static_cast<std::uintptr_t>(info->dlpi_addr) + p.p_vaddr;
        if (query.address >= base && query.address-base < p.p_memsz &&
            query.bytes <= p.p_memsz-(query.address-base)) {
            query.image = info->dlpi_name;
            return 1;
        }
    }
    return 0;
}
bool isGameSegment(std::uintptr_t addr, std::size_t size, unsigned flags) {
    if (!addr) return false;
    V8Segment q{addr,size,flags};
    dl_iterate_phdr(v8SegmentCallback,&q);
    return q.image && std::string_view(q.image).find("libminecraftpe.so") != std::string_view::npos;
}
void v8CaptureMining(void *mode) {
    if (mode == actions.miningMode.load(std::memory_order_acquire) &&
        actions.continueDestroy.load(std::memory_order_acquire)) return;
    actions.miningMode.store(nullptr,std::memory_order_release);
    actions.continueDestroy.store(nullptr,std::memory_order_release);
    if (!mode) return;
    const auto *vt = *reinterpret_cast<const std::uintptr_t *const *>(mode);
    constexpr std::size_t slots = 8;
    if (!v8GameSegment(reinterpret_cast<std::uintptr_t>(vt),slots*sizeof(*vt),PF_R)) return;
    const auto baseStart = memory::resolve(memory::SignatureId::GameModeStartDestroyBlock);
    const auto survivalStart = memory::resolve(memory::SignatureId::SurvivalModeStartDestroyBlock);
    const auto stop = memory::resolve(memory::SignatureId::GameModeStopDestroyBlock);
    const auto candidate = v8MiningSlot(vt,slots,baseStart,survivalStart,stop);
    if (!v8GameSegment(candidate,4,PF_R|PF_X)) return;
    if (!gameModeStopDestroyOriginal) return;
    actions.stopDestroy.store(gameModeStopDestroyOriginal,std::memory_order_release);
    actions.continueDestroy.store(reinterpret_cast<GameActions::ContinueDestroyFn>(candidate),std::memory_order_release);
    actions.miningMode.store(mode,std::memory_order_release);
    bot::Bot::get().log("V8: continue candidate found");
}

// Interaction detours only capture the GameMode instance and the matching
// original function; behaviour is otherwise pass-through.
bool gameModeStartDestroyDetour(void *gameMode, const void *pos, std::uint8_t face, bool *destroyed) {
    actions.gameMode.store(gameMode, std::memory_order_release);
    actions.startDestroy.store(gameModeStartDestroyOriginal, std::memory_order_release);
    const bool result = gameModeStartDestroyOriginal(gameMode, pos, face, destroyed);
    actions.gameMode.store(gameMode, std::memory_order_release);
    actions.startDestroy.store(gameModeStartDestroyOriginal, std::memory_order_release);
    actions.v11NativeStarts.fetch_add(1,std::memory_order_relaxed);
    return result;
}

bool survivalModeStartDestroyDetour(void *gameMode, const void *pos, std::uint8_t face, bool *destroyed) {
    actions.gameMode.store(gameMode, std::memory_order_release);
    actions.startDestroy.store(survivalModeStartDestroyOriginal, std::memory_order_release);
    const bool result = survivalModeStartDestroyOriginal(gameMode, pos, face, destroyed);
    actions.gameMode.store(gameMode, std::memory_order_release);
    actions.startDestroy.store(survivalModeStartDestroyOriginal, std::memory_order_release);
    actions.v11NativeStarts.fetch_add(1,std::memory_order_relaxed);
    return result;
}

void gameModeStopDestroyDetour(void *gameMode, const void *pos) {
    actions.gameMode.store(gameMode, std::memory_order_release);
    actions.stopDestroy.store(gameModeStopDestroyOriginal, std::memory_order_release);
    if (gameMode == actions.miningMode.load(std::memory_order_acquire))
        actions.v9NativeStops.fetch_add(1, std::memory_order_relaxed);
    gameModeStopDestroyOriginal(gameMode, pos);
}

void gameModeStartBuildDetour(void *gameMode, const void *pos, std::uint8_t face, std::uint32_t mode) {
    actions.gameMode.store(gameMode, std::memory_order_release);
    actions.startBuild.store(gameModeStartBuildOriginal, std::memory_order_release);
    gameModeStartBuildOriginal(gameMode, pos, face, mode);
}

void survivalModeStartBuildDetour(void *gameMode, const void *pos, std::uint8_t face, std::uint32_t mode) {
    actions.gameMode.store(gameMode, std::memory_order_release);
    actions.startBuild.store(survivalModeStartBuildOriginal, std::memory_order_release);
    survivalModeStartBuildOriginal(gameMode, pos, face, mode);
}

bool gameModeUseItemDetour(void *gameMode, void *item, std::uint32_t mode) {
    actions.gameMode.store(gameMode, std::memory_order_release);
    return gameModeUseItemOriginal(gameMode, item, mode);
}

bool survivalModeUseItemDetour(void *gameMode, void *item, std::uint32_t mode) {
    actions.gameMode.store(gameMode, std::memory_order_release);
    return survivalModeUseItemOriginal(gameMode, item, mode);
}

std::uint8_t gameModeUseItemOnDetour(void *gameMode, void *item, const void *pos, std::uint8_t face,
                                     const void *hit, std::uint32_t mode, const void *block,
                                     bool firstEvent) {
    actions.gameMode.store(gameMode, std::memory_order_release);
    return gameModeUseItemOnOriginal(gameMode, item, pos, face, hit, mode, block, firstEvent);
}

std::uint8_t survivalModeUseItemOnDetour(void *gameMode, void *item, const void *pos, std::uint8_t face,
                                         const void *hit, std::uint32_t mode, const void *block,
                                         bool firstEvent) {
    actions.gameMode.store(gameMode, std::memory_order_release);
    return survivalModeUseItemOnOriginal(gameMode, item, pos, face, hit, mode, block, firstEvent);
}

bool gameModeAttackDetour(void *gameMode, void *target, bool predictive, const void *hitPosition) {
    actions.gameMode.store(gameMode, std::memory_order_release);
    return gameModeAttackOriginal(gameMode, target, predictive, hitPosition);
}

bool gameModeInteractDetour(void *gameMode, void *target, const void *pos, std::uint32_t mode) {
    actions.gameMode.store(gameMode, std::memory_order_release);
    return gameModeInteractOriginal(gameMode, target, pos, mode);
}

bool survivalModeInteractDetour(void *gameMode, void *target, const void *pos, std::uint32_t mode) {
    actions.gameMode.store(gameMode, std::memory_order_release);
    return survivalModeInteractOriginal(gameMode, target, pos, mode);
}

TurnDeltaFn turnDeltaOriginal = nullptr;
std::mutex gTurnMutex;
TurnObservation gTurnObservation;

void turnDeltaDetour(sdk::Actor *actor, const sdk::Vec2 &arg) {
    if (actor) {
        const sdk::Vec2 before = actor->rotation();
        if (turnDeltaOriginal) turnDeltaOriginal(actor, arg);
        const sdk::Vec2 after = actor->rotation();
        std::lock_guard lock(gTurnMutex);
        gTurnObservation.valid = true;
        gTurnObservation.arg = arg;
        gTurnObservation.diff = {after.x - before.x, after.y - before.y};
        return;
    }
    if (turnDeltaOriginal) turnDeltaOriginal(actor, arg);
}

void *detourFor(const std::size_t index) {
    switch (index) {
    case 0: return reinterpret_cast<void *>(&turnDeltaDetour);
    case 1: return reinterpret_cast<void *>(&tickDetour);
    case 2: return reinterpret_cast<void *>(&clientUpdateDetour);
    case 3: return reinterpret_cast<void *>(&gameModeStartDestroyDetour);
    case 4: return reinterpret_cast<void *>(&survivalModeStartDestroyDetour);
    case 5: return reinterpret_cast<void *>(&gameModeStopDestroyDetour);
    case 6: return reinterpret_cast<void *>(&gameModeStartBuildDetour);
    case 7: return reinterpret_cast<void *>(&survivalModeStartBuildDetour);
    case 8: return reinterpret_cast<void *>(&gameModeUseItemDetour);
    case 9: return reinterpret_cast<void *>(&survivalModeUseItemDetour);
    case 10: return reinterpret_cast<void *>(&gameModeUseItemOnDetour);
    case 11: return reinterpret_cast<void *>(&survivalModeUseItemOnDetour);
    case 12: return reinterpret_cast<void *>(&gameModeAttackDetour);
    case 13: return reinterpret_cast<void *>(&gameModeInteractDetour);
    case 14: return reinterpret_cast<void *>(&survivalModeInteractDetour);
    }
    return nullptr;
}

void **originalFor(const std::size_t index) {
    switch (index) {
    case 0: return reinterpret_cast<void **>(&turnDeltaOriginal);
    case 1: return reinterpret_cast<void **>(&tickOriginal);
    case 2: return reinterpret_cast<void **>(&clientUpdateOriginal);
    case 3: return reinterpret_cast<void **>(&gameModeStartDestroyOriginal);
    case 4: return reinterpret_cast<void **>(&survivalModeStartDestroyOriginal);
    case 5: return reinterpret_cast<void **>(&gameModeStopDestroyOriginal);
    case 6: return reinterpret_cast<void **>(&gameModeStartBuildOriginal);
    case 7: return reinterpret_cast<void **>(&survivalModeStartBuildOriginal);
    case 8: return reinterpret_cast<void **>(&gameModeUseItemOriginal);
    case 9: return reinterpret_cast<void **>(&survivalModeUseItemOriginal);
    case 10: return reinterpret_cast<void **>(&gameModeUseItemOnOriginal);
    case 11: return reinterpret_cast<void **>(&survivalModeUseItemOnOriginal);
    case 12: return reinterpret_cast<void **>(&gameModeAttackOriginal);
    case 13: return reinterpret_cast<void **>(&gameModeInteractOriginal);
    case 14: return reinterpret_cast<void **>(&survivalModeInteractOriginal);
    }
    return nullptr;
}

constexpr std::size_t kHookCount = std::size(kHookTargets);
std::array<void *, kHookCount> kHookHandles{};
std::mutex gInstallMutex;
bool gInstalled = false;

} // namespace


bool v8GameSegment(std::uintptr_t address, std::size_t bytes, unsigned flags) {
    return isGameSegment(address, bytes, flags);
}

bool installHooks() {
    std::lock_guard lock(gInstallMutex);
    if (gInstalled) return true;

    bool tickHooked = false;
    bool clientHooked = false;
    for (std::size_t i = 0; i < kHookCount; ++i) {
        // LeviClef V2: isolate build/use/interact hooks.
        if (i >= 6) continue;
        const auto address = memory::resolve(kHookTargets[i]);
        if (!address) continue;
        void *detour = detourFor(i);
        void **original = originalFor(i);
        if (!detour || !original) continue;
        if (pl::memory::hook(reinterpret_cast<void *>(address), detour, original) != 0) continue;
        kHookHandles[i] = detour;
        if (i == 1) tickHooked = true;
        if (i == 2) clientHooked = true;
    }

    // The tick hook is mandatory; interaction hooks are best-effort (they only
    // supply the GameMode instance for block breaking/placing).
    gInstalled = tickHooked;
    return gInstalled;
}

TurnObservation lastTurnObservation() {
    std::lock_guard lock(gTurnMutex);
    return gTurnObservation;
}

void uninstallHooks() {
    std::lock_guard lock(gInstallMutex);
    v23::uninstall();
    if (!gInstalled) return;
    for (std::size_t i = 0; i < kHookCount; ++i) {
        if (!kHookHandles[i]) continue;
        const auto address = memory::resolve(kHookTargets[i]);
        if (address) {
            pl::memory::unhook(reinterpret_cast<void *>(address), kHookHandles[i]);
        }
        kHookHandles[i] = nullptr;
    }
    gInstalled = false;
}

}
