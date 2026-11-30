#include <array>
#include <string>
#include <vector>

#include <pl/memory/Signature.hpp>
#include <pl/memory/Vtable.hpp>

#include "levibatone/sdk/Signatures.hpp"
#include "levibatone/sdk/world/BlockSource.hpp"

namespace levibatone::sdk {

BlockSourceGetBlockFn blockSourceGetBlock = nullptr;

}

namespace levibatone::memory {
namespace {
std::array<std::uintptr_t, SignatureCount> addresses{};
const std::array<SignatureDefinition, SignatureCount> definitions{{
    SignatureDefinition{SignatureId::NormalTick, "? ? ? FC ? ? ? A9 ? ? ? A9 ? ? ? A9 ? ? ? A9 ? ? ? A9 ? ? ? A9 ? ? ? 91 ? ? ? D1 54 D0 3B D5 F3 03 00 AA ? ? ? F9 ? ? ? F8 ? ? ? 39"},
    SignatureDefinition{SignatureId::ClientInstanceUpdate, "? ? ? FC ? ? ? A9 ? ? ? A9 ? ? ? A9 ? ? ? A9 ? ? ? A9 ? ? ? 91 ? ? ? D1 59 D0 3B D5 ? ? ? 52 F5 03 02 2A"},
    SignatureDefinition{SignatureId::ClientInstanceGetLocalPlayer, "? ? ? D1 ? ? ? A9 ? ? ? F9 ? ? ? 91 53 D0 3B D5 E8 03 00 AA ? ? ? 91 ? ? ? F9 ? ? ? 91 ? ? ? F8 ? ? ? ? ? ? ? 91 ? ? ? ? ? ? ? 36 ? ? ? 91 ? ? ? 52 ? ? ? ? ? ? ? ? E0 03 1F AA ? ? ? F9 ? ? ? F8 1F 01 09 EB ? ? ? 54 ? ? ? A9 ? ? ? F9 ? ? ? 91 C0 03 5F D6 ? ? ? ? C0 03 5F D6"},
    SignatureDefinition{SignatureId::GameModeStartDestroyBlock, "? ? ? D1 ? ? ? A9 ? ? ? F9 ? ? ? A9 ? ? ? A9 ? ? ? A9 ? ? ? 91 59 D0 3B D5 F4 03 00 AA F5 03 03 AA ? ? ? F9 F6 03 02 2A"},
    SignatureDefinition{SignatureId::SurvivalModeStartDestroyBlock, "? ? ? 39 ? ? ? 34 ? ? ? ? ? ? ? 39 ? ? ? 34 ? ? ? A9 FD 03 00 91 E1 03 1F 2A ? ? ? ? E0 03 1F 2A ? ? ? A8 C0 03 5F D6 ? ? ? ? ? ? ? D1"},
    SignatureDefinition{SignatureId::GameModeStopDestroyBlock, "? ? ? A9 ? ? ? F9 FD 03 00 91 F3 03 00 AA ? ? ? F9 ? ? ? BD ? ? ? F9 ? ? ? F9"},
    SignatureDefinition{SignatureId::GameModeStartBuildBlock, "? ? ? F9 ? ? ? B9 E4 03 1F 2A ? ? ? F9 A0 00 1F D6 ? ? ? D1 ? ? ? A9 ? ? ? F9"},
    SignatureDefinition{SignatureId::SurvivalModeStartBuildBlock, "? ? ? 39 ? ? ? 34 ? ? ? ? ? ? ? 39 ? ? ? 34 E1 03 1F 2A ? ? ? ? ? ? ? F9"},
    SignatureDefinition{SignatureId::GameModeUseItem, "? ? ? A9 ? ? ? A9 ? ? ? A9 ? ? ? A9 FD 03 00 91 ? ? ? D1 57 D0 3B D5 F4 03 00 AA E0 03 00 91"},
    SignatureDefinition{SignatureId::SurvivalModeUseItem, "? ? ? 39 ? ? ? 34 ? ? ? ? ? ? ? 39 ? ? ? 34 ? ? ? A9 FD 03 00 91 E1 03 1F 2A ? ? ? ? E0 03 1F 2A ? ? ? A8 C0 03 5F D6 ? ? ? ? ? ? ? 39"},
    SignatureDefinition{SignatureId::GameModeUseItemOn, "? ? ? A9 ? ? ? A9 ? ? ? A9 ? ? ? A9 ? ? ? A9 FD 03 00 91 ? ? ? D1 ? ? ? B9 F4 03 00 AA"},
    SignatureDefinition{SignatureId::SurvivalModeUseItemOn, "? ? ? 39 ? ? ? 34 ? ? ? ? ? ? ? 39 ? ? ? 34 ? ? ? A9 FD 03 00 91 E1 03 1F 2A ? ? ? ? E0 03 1F 2A ? ? ? A8 C0 03 5F D6 ? ? ? 12"},
    SignatureDefinition{SignatureId::GameModeAttackInternal, "? ? ? D1 ? ? ? A9 ? ? ? F9 ? ? ? A9 ? ? ? A9 ? ? ? A9 ? ? ? 91 58 D0 3B D5 F3 03 00 AA F4 03 03 AA ? ? ? F9 F5 03 02 2A"},
    SignatureDefinition{SignatureId::GameModeInteract, "? ? ? A9 ? ? ? F9 ? ? ? A9 ? ? ? A9 ? ? ? A9 FD 03 00 91 ? ? ? D1 58 D0 3B D5 F3 03 00 AA ? ? ? 52"},
    SignatureDefinition{SignatureId::SurvivalModeInteract, "? ? ? 39 ? ? ? 34 ? ? ? ? ? ? ? 39 ? ? ? 34 E0 03 1F 2A C0 03 5F D6 ? ? ? ? ? ? ? 39 ? ? ? 34 ? ? ? ? ? ? ? 39 ? ? ? 34 E0 03 1F 2A"},
    SignatureDefinition{SignatureId::ActorIsPlayer, "? ? ? F9 ? ? ? 52 ? ? ? 72 ? ? ? A9 08 01 0B CB ? ? ? D3 ? ? ? 51 0C 01 0A 8A ? ? ? B9 6B 0D 0C 8B ? ? ? F9 ? ? ? F9 ? ? ? B1 ? ? ? 54 8B 15 0B 8B ? ? ? B9 BF 01 0A 6B ? ? ? 54 ? ? ? F9 7F 01 09 EB ? ? ? 54 ? ? ? F9 ? ? ? B4 ? ? ? A9 ? ? ? D3 6B 01 09 CB 5F 0D 8B EB ? ? ? 54 ? ? ? F8 ? ? ? B4 ? ? ? 92 ? ? ? 12 ? ? ? 92 ? ? ? B8 28 01 08 4A ? ? ? 12 1F 01 09 6B E0 27 9F 1A C0 03 5F D6 E0 03 1F 2A C0 03 5F D6 ? ? ? D1 ? ? ? FD"},
    SignatureDefinition{SignatureId::ActorFetchNearbyActorsSorted, "? ? ? D1 ? ? ? A9 ? ? ? A9 ? ? ? A9 ? ? ? A9 ? ? ? A9 ? ? ? A9 ? ? ? 91 5B D0 3B D5 F3 03 08 AA F5 03 02 2A"},
    SignatureDefinition{SignatureId::BlockSourceGetBlock, "? ? ? D1 ? ? ? A9 ? ? ? A9 ? ? ? A9 ? ? ? 91 56 D0 3B D5 ? ? ? F9 ? ? ? F9 ? ? ? B9 ? ? ? 79 1F 01 09 6B ? ? ? 54 ? ? ? 79 F3 03 00 AA 1F 01 09 6B ? ? ? 54 E0 03 00 91"},
    SignatureDefinition{SignatureId::LocalPlayerApplyTurnDelta, "? ? ? D1 ? ? ? FD ? ? ? A9 ? ? ? A9 ? ? ? A9 ? ? ? A9 ? ? ? 91 56 D0 3B D5 F3 03 00 AA F4 03 01 AA ? ? ? F9 ? ? ? F8 ? ? ? F9 ? ? ? F9"},
    SignatureDefinition{SignatureId::V13ItemStackRawName, "? ? ? A9 ? ? ? A9 FD 03 00 91 F3 03 08 AA ? ? ? F9 ? ? ? A9 ? ? ? F9 ? ? ? B4 ? ? ? F9"},
    SignatureDefinition{SignatureId::V23ContainerOpen, "? ? ? A9 ? ? ? F9 FD 03 00 91 F3 03 00 AA ? ? ? ? ? ? ? F9 E1 03 1F 2A ? ? ? ? ? ? ? F9 ? ? ? F9"},
    SignatureDefinition{SignatureId::V23ContainerDtor, "? ? ? D1 ? ? ? A9 ? ? ? A9 ? ? ? A9 ? ? ? A9 ? ? ? A9 ? ? ? 91 56 D0 3B D5 F3 03 00 AA ? ? ? F9 ? ? ? F9 ? ? ? ? ? ? ? 91 ? ? ? F9 ? ? ? F9 ? ? ? 91 ? ? ? F9 ? ? ? ? ? ? ? F9"},
    SignatureDefinition{SignatureId::V23GetStack, "FF 03 02 D1 FD 7B 05 A9 F5 33 00 F9 F4 4F 07 A9 FD 43 01 91 55 D0 3B D5 F3 03 00 AA E0 23 00 91 A8 16 40 F9 A8 83 1F F8 ? ? ? ? 68 02 40 F9 09 F1 40 F9 E8 A3 00 91 E1 23 00 91 E0 03 13 AA 20 01 3F D6 E8 23 40 39 68 00 00 36 E0 0F 40 F9 ? ? ? ? E8 A3 40 39 E9 1B 40 F9 ? ? ? ? 94 42 07 91 0A FD 41 D3 08 01 00 72 49 01 89 9A 89 01 00 B4 E9 43 40 B9 3F 05 00 31 ? ? ? ? 60 42 47 F9 08 00 40 F9 08 25 40 F9 E1 A3 00 91 00 01 3F D6 E8 A3 40 39 F4 03 00 AA 08 01 00 12"},
    // V33 verified against user-supplied arm64 image (SHA256 6c7b409d832e182537c0b1dbb8cc3c92f60b7795db7ea5e9f626fb6d6cb8c77f).
    SignatureDefinition{SignatureId::V33VisualStack, "FF 03 02 D1 FD 7B 05 A9 F5 33 00 F9 F4 4F 07 A9 FD 43 01 91 55 D0 3B D5 F3 03 00 AA E0 23 00 91 A8 16 40 F9 A8 83 1F F8 ? ? ? ? 68 02 40 F9 09 F1 40 F9 E8 A3 00 91 E1 23 00 91 E0 03 13 AA 20 01 3F D6 E8 23 40 39 68 00 00 36 E0 0F 40 F9 ? ? ? ? E8 A3 40 39 E9 1B 40 F9 ? ? ? ? 94 42 07 91 0A FD 41 D3 08 01 00 72 49 01 89 9A 89 01 00 B4 E2 43 40 B9 5F 04 00 31 ? ? ? ? 68 02 40 F9 08 21 41 F9 E1 A3 00 91 E0 03 13 AA 00 01 3F D6 E8 A3 40 39 F4 03 00 AA 08 01 00 12"},
    // Native recipe_tertiary/secondary callbacks tail-call this entry; One is 1.
    // SlotData-to-SlotData mapping used by the native crafting UI (sret ABI).
    // Furnace primary vtable 0x1376f6c0 + 0x18; verified self-only uint32 DirtyFlag tick.
    SignatureDefinition{SignatureId::FurnaceScreenTick, "FD 7B BE A9 F4 4F 01 A9 FD 03 00 91 F3 03 00 AA 00 80 28 91 ? ? ? ? 1F B8 00 71 ? ? ? ? 68 52 79 39 ? ? ? ? 7F 52 39 39 ? ? ? ? 60 A6 0E B9 ? ? ? ? ? ? ? ? 69 A6 8E B9 68 F2 44 F9 14 00 09 CB E0 03 08 AA ? ? ? ? 9F C2 20 EB ? ? ? ? 62 9A 4D B9 61 02 36 91 E0 03 13 AA ? ? ? ? 08 88 40 39 1F 09 00 71 ? ? ? ? 64 72 4E B9 60 82 28 91 63 62 39 91 41 02 80 52 02 00 80 12 ? ? ? ? 28 00 80 52 68 AA 35 39 68 A6 7A 39 ? ? ? ? 68 42 7B 39"},
    SignatureDefinition{SignatureId::V35RecipeSlot, "FF 83 01 D1 FD 7B 02 A9 F8 5F 03 A9 F6 57 04 A9 F4 4F 05 A9 FD 83 00 91 56 D0 3B D5 F3 03 08 AA F4 03 01 AA C8 16 40 F9 F5 03 00 AA ? ? ? ? 21 48 0B 91 E0 03 00 91 62 01 80 52 A8 83 1F F8 F8 03 00 91 ? ? ? ? 88 02 40 39 F7 03 40 39 82 06 40 F9 EA 07 40 F9 09 FD 41 D3 1F 01 00 72 EB FE 41 D3 2C 01 82 9A FF 02 00 72 6A 01 8A 9A 9F 01 0A EB ? ? ? ? EA 0B 40 F9 FF 02 00 72 41 15 98 9A ? ? ? ? 1F 09 00 71 ? ? ? ? 38 00 80 52 ? ? ? ? F8 03 1F 2A ? ? ? ?"},
    SignatureDefinition{SignatureId::V34AutoCraft, "FF 83 07 D1 FD 7B 18 A9 FC 6F 19 A9 FA 67 1A A9 F8 5F 1B A9 F6 57 1C A9 F4 4F 1D A9 FD 03 06 91 5C D0 3B D5 F4 03 00 AA 88 17 40 F9 A8 03 1F F8 00 50 47 F9 ? ? ? ? 88 4A 7B 39 F6 03 03 2A F3 03 02 2A F5 03 01 AA ? ? ? ? E1 03 15 AA E2 03 13 2A ? ? ? ? ? ? ? ? ? ? ? ? E0 43 02 91 E1 03 15 AA E2 03 13 2A ? ? ? ? 88 02 40 F9 09 F1 40 F9 A8 C3 01 D1 E1 43 02 91"},
    SignatureDefinition{SignatureId::V33RecipeSelect, "FF 03 05 D1 FD 7B 0E A9 FC 6F 0F A9 FA 67 10 A9 F8 5F 11 A9 F6 57 12 A9 F4 4F 13 A9 FD 83 03 91 59 D0 3B D5 F3 03 00 AA F6 03 03 2A 28 17 40 F9 F4 03 02 2A F5 03 01 AA A8 83 1F F8 00 50 47 F9 FF FF 04 A9 FF 2F 00 F9 FF 7F 03 A9 FF 23 00 F9 E1 23 01 91 ? ? ? ? 77 52 47 F9 A8 01 80 52 E9 A3 01 91 E8 A3 01 39 A9 03 1A F8 ? ? ? ? 00 A0 3E 91 ? ? ? ? 42 00 3B 91 E1 A3 01 91 A3 83 01 D1 E4 C3 01 91 ? ? ? ? 01 60 00 91 A1 03 1A F8 ? ? ? ? 42 00 3B 91 60 02 35 91"},
    SignatureDefinition{SignatureId::V29SelectSlot, "FD 7B BD A9 F6 57 01 A9 F4 4F 02 A9 FD 03 00 91 F3 03 00 AA 00 E0 31 91 F5 03 02 2A F6 03 01 AA ? ? ? ? 28 00 80 52 69 02 40 F9 E0 03 13 AA 68 AA 35 39 28 ED 40 F9 00 01 3F D6 02 18 40 B9 E1 03 00 AA E0 03 13 AA ? ? ? ? 08 00 40 F9 F4 03 00 AA 08 19 40 F9 00 01 3F D6 ? ? ? ?"},
    SignatureDefinition{SignatureId::V29SelectedInfo, "FD 7B BD A9 F5 0B 00 F9 F4 4F 02 A9 FD 03 00 91 ? ? ? ? ? ? ? ? F4 03 00 AA 22 18 40 B9 ? ? ? ? 93 E2 31 91 F5 03 00 AA E0 03 13 AA ? ? ? ? ? ? ? ? E0 03 15 AA ? ? ? ? ? ? ? ? 88 A2 6F 39 89 FA 45 F9 01 00 80 12 0A FD 41 D3 1F 01 00 72 48 01 89 9A ? ? ? ? 88 02 4C B9 1F 05 00 31"},
    SignatureDefinition{SignatureId::V23AutoPlace, "? ? ? D1 ? ? ? A9 ? ? ? F9 ? ? ? A9 ? ? ? A9 ? ? ? A9 ? ? ? A9 ? ? ? 91 58 D0 3B D5 F3 03 03 2A"},
}};
}

bool resolveAll(std::string_view libraryName) {
    const std::string library(libraryName);
    std::vector<std::string> patterns;
    patterns.reserve(definitions.size());
    for (const auto &definition : definitions) {
        if (!definition.pattern.empty()) patterns.emplace_back(definition.pattern);
    }
    const auto resolved = pl::memory::resolveSignatures(patterns, library);
    addresses.fill(0);
    bool any = false;
    for (const auto &definition : definitions) {
        std::uintptr_t address = 0;
        if (!definition.rtti.empty()) {
            address = pl::memory::resolveVtableFunction(std::string(definition.rtti), definition.vtableSlot, library);
        } else if (!definition.pattern.empty()) {
            const auto it = resolved.find(std::string(definition.pattern));
            if (it != resolved.end()) address = it->second;
        }
        addresses[static_cast<std::size_t>(definition.id)] = address;
        any = any || address != 0;
    }
    return any;
}

std::uintptr_t resolve(SignatureId id) {
    const auto index = static_cast<std::size_t>(id);
    return index < addresses.size() ? addresses[index] : 0;
}

void clear() {
    addresses.fill(0);
}

}
