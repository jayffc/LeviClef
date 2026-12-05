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
    if (!layers || layers->empty() || layers->size()>2 || !palette || palette->empty()) return false;
    const auto blockCount=static_cast<std::size_t>(sx)*sy*sz;
    const auto paletteName=[&](std::size_t i)->const std::string* {
        const auto* tag=(*palette)[i].child("name");
        return tag ? tag->asString() : nullptr;
    };
    // Validate every index before calling the emitter, including the optional
    // secondary layer, so an invalid file cannot start a partial build.
    for (const auto& tag : *layers) {
        const auto* layer=tag.asList();
        if (!layer || layer->size()!=blockCount) return false;
        for(const auto& value : *layer) {
            if (!value.isInt()) return false;
            const auto index=value.asInt();
            if (index==-1) continue; // Bedrock uses -1 for a cell with no block.
            if (index<0 || static_cast<std::size_t>(index)>=palette->size()) return false;
            const auto* name=paletteName(static_cast<std::size_t>(index));
            if (!name || name->empty()) return false;
        }
    }
    const auto& layer0=*layers->front().asList();
    for (std::size_t i = 0; i < layer0.size(); ++i) {
        const auto index=layer0[i].asInt();
        if (index==-1) continue;
        const auto* name=paletteName(static_cast<std::size_t>(index));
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
