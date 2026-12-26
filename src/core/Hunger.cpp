#include "Hunger.hpp"
#include "AttributeWalk.hpp"

#include <array>
#include <cmath>
#include <cstring>
#include <link.h>
#include <string_view>
#include <sys/uio.h>
#include <unistd.h>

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
const void *hungerInstance(std::uintptr_t base, sdk::Player *player) {
    using Lookup = const void *(*)(sdk::Player*, const void*);
    return reinterpret_cast<Lookup>(base+kFindAttribute)(player,reinterpret_cast<const void*>(base+kHunger));
}
float currentValue(std::uintptr_t base, const void *instance) {
    return reinterpret_cast<float(*)(const void*)>(base+kCurrentValue)(instance);
}
// Through the kernel, which reports a bad address instead of crashing.
bool peek(std::uintptr_t at, void *out, std::size_t bytes) {
    iovec local{out,bytes}, remote{reinterpret_cast<void*>(at),bytes};
    return process_vm_readv(getpid(),&local,1,&remote,1,0)==static_cast<ssize_t>(bytes);
}
}

std::optional<int> hunger(sdk::Player *player) {
    const auto base = supportedMinecraftBase();
    if (!base || !player) return {};
    const auto attr = hungerInstance(base,player);
    if (!attr) return {};
    const float value = currentValue(base,attr);
    if (!std::isfinite(value) || value<0 || value>20 || value!=std::floor(value)) return {};
    return static_cast<int>(value);
}

// The address of the health attribute is not known for this build, so it is
// found by its name among the player's attributes, next to the hunger.
std::optional<float> health(sdk::Player *player) {
    static const sdk::Player *failed = nullptr;
    static int retry = 0;
    const auto base = supportedMinecraftBase();
    if (!base || !player || (player==failed && --retry>0)) return {};
    if (const auto attr = hungerInstance(base,player)) {
        const auto found = findAttribute(peek,reinterpret_cast<std::uintptr_t>(attr),base+kHunger,"minecraft:player.hunger","minecraft:health");
        if (found) {
            const float value = currentValue(base,reinterpret_cast<const void*>(*found));
            if (std::isfinite(value) && value>=0 && value<=1024) return value;
        }
    }
    failed = player; retry = 200;
    return {};
}
}
