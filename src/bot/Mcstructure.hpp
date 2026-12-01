#pragma once
#include "Nbt.hpp"

namespace levibatone::bot::nbt {
inline bool decodeStructure(const Value& root, auto emit) {
    const auto* sizeTag=root.child("size");
    const auto* size=sizeTag ? sizeTag->asList() : nullptr;
    if (!size || size->size()!=3) {
        return false;
    }
    const int sx = (*size)[0].asInt(), sy = (*size)[1].asInt(), sz = (*size)[2].asInt();
    if (sx <= 0 || sy <= 0 || sz <= 0 || sx > 100000 / sy / sz) {
        return false;
    }

    const auto* structure=root.child("structure");
    const auto* indices=structure ? structure->child("block_indices") : nullptr;
    const bool standard=indices && indices->isList();
    const auto* data=standard ? indices : (indices ? indices->child("data") : nullptr);
    const auto* layers=data ? data->asList() : nullptr;
    const auto* palettes=structure ? structure->child("palette") : nullptr;
    const auto* defaults=palettes ? palettes->child("default") : nullptr;
    const auto* blocks=defaults ? defaults->child("block_palette") : nullptr;
    const auto* palette=blocks ? blocks->asList() : nullptr;
    if (!layers || layers->empty() || !palette) {
        return false;
    }
    const nbt::List *layer0 = (*layers)[0].asList();
    if (!layer0 || layer0->size()!=static_cast<std::size_t>(sx)*sy*sz) {
        return false;
    }


    for (std::size_t i = 0; i < layer0->size(); ++i) {
        const std::int32_t index = (*layer0)[i].asInt(-1);
        if (index < 0 || index >= static_cast<std::int32_t>(palette->size())) continue;
        const auto* nameTag=(*palette)[index].child("name");
        const auto* name=nameTag ? nameTag->asString() : nullptr;
        if (!name || name->empty()) continue;
        // Bedrock's list advances Z, then Y, then X. The wrapped data form
        // retains the historical ordering used by LeviBatone exports.
        const int x=standard ? int(i/(sy*sz)) : int(i%sx);
        const int y=standard ? int((i/sz)%sy) : int(i/(sx*sz));
        const int z=standard ? int(i%sz) : int((i/sx)%sz);
        emit(x,y,z,*name);
    }
    return true;
}
}
