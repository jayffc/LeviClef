#include "Hunger.hpp"
#include "AttributeSearch.hpp"
#include "Peek.hpp"
#include "PlayerAttributes.hpp"
#include "levibatone/sdk/input/MoveInput.hpp"

#include <array>
#include <cmath>
#include <cstring>
#include <link.h>
#include <string>
#include <string_view>
#include <vector>

// The game finds a component by the name of its type, so this one has to be called
// exactly like that, and out here.
struct alignas(8) AttributesComponent { unsigned char list[levibatone::core::PlayerAttributes::kSize]; };
static_assert(entt::type_hash<AttributesComponent>::value() == 0xfd3b0613);
static_assert(entt::component_traits<AttributesComponent>::page_size == ENTT_PACKED_PAGE);

namespace levibatone::core {

// The 1.26.60.04_RC3 HUD gets the local player from client vtable slot 31,
// looks up player.hunger, then reads the current attribute value.
std::uintptr_t supportedMinecraftBase() {
    static const uintptr_t base = [] {
        uintptr_t result = 0;
        dl_iterate_phdr([](dl_phdr_info *info, size_t, void *out) {
            if (!info->dlpi_name || !std::string_view(info->dlpi_name).ends_with("/libminecraftpe.so")) return 0;
            constexpr std::array<unsigned char,20> id = {0xeb,0x29,0x1b,0x88,0x3d,0xfd,0xfa,0xff,0x70,0xc4,0x99,0x9c,0x2e,0xab,0xd6,0x18,0x85,0xae,0x3e,0x15};
            for (int i=0; i<info->dlpi_phnum; ++i) {
                const auto &p = info->dlpi_phdr[i];
                if (p.p_type != PT_NOTE || p.p_vaddr != 0x14320000 || p.p_memsz < 0xbc) continue;
                const auto *note = reinterpret_cast<const unsigned char*>(info->dlpi_addr+p.p_vaddr+0x98);
                if (std::memcmp(note+12,"GNU",4)==0 && std::memcmp(note+16,id.data(),id.size())==0)
                    *static_cast<uintptr_t*>(out) = info->dlpi_addr;
            }
            return 1;
        }, &result);
        return result;
    }();
    return base;
}

namespace {
constexpr std::uintptr_t kFindAttribute = 0xfdabbfc, kHunger = 0x141d9e30, kCurrentValue = 0x101a9ad0;
constexpr Peek peek;
const void *hungerInstance(std::uintptr_t base, sdk::Player *player) {
    using Lookup = const void *(*)(sdk::Player*, const void*);
    return reinterpret_cast<Lookup>(base+kFindAttribute)(player,reinterpret_cast<const void*>(base+kHunger));
}
float currentValue(std::uintptr_t base, const void *instance) {
    return reinterpret_cast<float(*)(const void*)>(base+kCurrentValue)(instance);
}

// The attributes of the player, reached the way on which its movement is steered.
PlayerAttributes attributes;
const char *missing = nullptr; // why there are none
bool attach(sdk::Player *player, std::uintptr_t own) {
    auto *context = static_cast<sdk::EntityContext*>(player->entityContext());
    const auto &registry = context->registry();
    const auto *storage = registry.storage<AttributesComponent>();
    if (!storage) { missing = "none in the game"; return false; }
    if (!storage->contains(context->mEntity)) { missing = "none of the player"; return false; }
    const auto index = static_cast<std::size_t>(storage->index(context->mEntity));
    const auto page = reinterpret_cast<std::uintptr_t>(storage->raw()[index/ENTT_PACKED_PAGE]);
    missing = nullptr;
    return attributes.attach(peek,page,index%ENTT_PACKED_PAGE,own);
}
}

std::optional<int> hunger(sdk::Player *player) {
    if (!player) return {};
    float value = -1;
    if (const auto base = supportedMinecraftBase()) {
        if (const auto instance = hungerInstance(base,player)) value = currentValue(base,instance);
    } else if (attach(player,0)) {
        if (const auto read = attributes.read(peek,PlayerAttributes::kHunger)) value = read->value;
    }
    if (!std::isfinite(value) || value<0 || value>20 || value!=std::floor(value)) return {};
    return static_cast<int>(value);
}

namespace {
struct Library { std::vector<AttributeSearch::Range> writable; AttributeSearch::Range whole; };
const Library &library() {
    static const Library found = [] {
        struct Search { std::uintptr_t base; Library result; } search{supportedMinecraftBase(), {}};
        if (search.base) dl_iterate_phdr([](dl_phdr_info *info, size_t, void *out) {
            auto &s = *static_cast<Search*>(out);
            if (info->dlpi_addr != s.base) return 0;
            for (int i=0; i<info->dlpi_phnum; ++i) {
                const auto &p = info->dlpi_phdr[i];
                if (p.p_type != PT_LOAD) continue;
                const std::uintptr_t from = (s.base+p.p_vaddr+7)/8*8, to = s.base+p.p_vaddr+p.p_memsz;
                if (!s.result.whole.to || from < s.result.whole.from) s.result.whole.from = from;
                if (to > s.result.whole.to) s.result.whole.to = to;
                if (p.p_flags & PF_W) s.result.writable.push_back({from,to});
            }
            return 1;
        }, &search);
        return search.result;
    }();
    return found;
}
AttributeSearch healthSearch;
std::uintptr_t healthAttribute = 0; // once the game has answered for it
const char *healthWay = nullptr;
int healthRefused = 0;
bool plausible(float value) { return std::isfinite(value) && value>=0 && value<=1024; }
}

namespace {
// Without the list: the attribute is one of the fixed objects of the library, found
// there by its name, and the game itself is asked for the player's value of it.
std::optional<float> askForHealth(std::uintptr_t base, sdk::Player *player, std::uintptr_t known) {
    static const sdk::Player *failed = nullptr;
    static int retry = 0;
    const auto ask = [&](std::uintptr_t attribute) -> std::optional<float> {
        using Lookup = const void *(*)(sdk::Player*, const void*);
        const auto instance = reinterpret_cast<Lookup>(base+kFindAttribute)(player,reinterpret_cast<const void*>(attribute));
        if (!AttributeSearch::belongs(peek,reinterpret_cast<std::uintptr_t>(instance),attribute,known,base+kHunger,library().whole)) return {};
        const float value = currentValue(base,instance);
        return plausible(value) ? std::optional(value) : std::nullopt;
    };
    if (healthAttribute) return ask(healthAttribute);
    if (player!=failed || --retry<=0) {
        failed = player; retry = 200; healthRefused = 0;
        for (const auto attribute : healthSearch.found()) {
            if (const auto value = ask(attribute)) { healthAttribute = attribute; return value; }
            ++healthRefused;
        }
    }
    if (!healthSearch.done() && healthSearch.step(peek,base+kHunger,PlayerAttributes::kHunger,PlayerAttributes::kHealth,library().writable)) retry = 0;
    return {};
}
}

// Out of the player's own list of attributes. The other two ways are for a game
// that keeps the list elsewhere: beside the hunger, which the game itself finds,
// and by the name of the attribute.
std::optional<float> health(sdk::Player *player) {
    healthWay = nullptr;
    if (!player) return {};
    const auto base = supportedMinecraftBase();
    const auto known = base ? reinterpret_cast<std::uintptr_t>(hungerInstance(base,player)) : 0;
    if (attach(player,known)) if (const auto read = attributes.read(peek,PlayerAttributes::kHealth)) { healthWay = "list"; return read->value; }
    if (!known) return {};
    if (const auto read = attributes.beside(peek,known,PlayerAttributes::kHealth)) { healthWay = "beside the hunger"; return read->value; }
    if (const auto value = askForHealth(base,player,known)) { healthWay = "name"; return value; }
    return {};
}

std::string healthSource() {
    if (healthWay) return healthWay;
    std::string text = std::string("list: ")+(missing ? missing : attributes.state().c_str());
    text += supportedMinecraftBase() ? "; name: "+healthSearch.state()+", refused "+std::to_string(healthRefused) : std::string("; other game build");
    return text+(Peek::works() ? "" : "; slow reading");
}
}
