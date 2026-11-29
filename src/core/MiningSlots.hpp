#pragma once
#include <cstddef>
#include <cstdint>
namespace levibatone::core {
// Reference GameMode order: start, destroy, continue, stop. Require both
// resolved anchor addresses, a unique match, and distinct intermediary slots.
inline std::uintptr_t v8MiningSlot(const std::uintptr_t *slots, std::size_t n,
                                   std::uintptr_t base, std::uintptr_t survival, std::uintptr_t stop) {
    if (!slots || !stop || (!base && !survival)) return 0;
    std::uintptr_t found=0;
    for (std::size_t i=0;i+3<n;++i) {
        const auto start=slots[i];
        if (!start || (start!=base && start!=survival) || slots[i+3]!=stop) continue;
        const auto destroy=slots[i+1], next=slots[i+2];
        if (!destroy || !next || destroy==next || next==start || next==stop ||
            destroy==start || destroy==stop || found) return 0;
        found=next;
    }
    return found;
}
}
