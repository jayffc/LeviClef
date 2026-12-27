#include "World.hpp"
#include "SurvivalTasks.hpp"
#include "Plants.hpp"

#include <algorithm>
#include <string_view>

namespace levibatone::bot {

namespace {

// Names are matched against the fullName string (without the "minecraft:"
// namespace when present).

bool isOneOf(std::string_view name, std::initializer_list<std::string_view> set) {
    return std::find(set.begin(), set.end(), name) != set.end();
}

bool hasSuffix(std::string_view name, std::initializer_list<std::string_view> suffixes) {
    return std::any_of(suffixes.begin(), suffixes.end(),
                       [name](std::string_view suffix) { return name.ends_with(suffix); });
}

bool hasAnyWord(std::string_view name, std::initializer_list<std::string_view> words) {
    return std::any_of(words.begin(), words.end(),
                       [name](std::string_view word) { return name.find(word) != std::string_view::npos; });
}

World::Class classifyName(std::string_view name) {
    if (name.empty()) return World::Class::Unknown;

    if (isOneOf(name, {"air", "cave_air", "void_air"})) return World::Class::Air;

    if (isOneOf(name, {"water", "flowing_water", "lava", "flowing_lava", "bubble_column"})) {
        return name.starts_with("lava") || name.starts_with("flowing_lava") ? World::Class::Dangerous : World::Class::Liquid;
    }

    if (isOneOf(name, {"bedrock", "barrier", "end_portal_frame", "command_block", "chain_command_block", "repeating_command_block",
                       "structure_block", "jigsaw", "moving_piston", "obsidian_e",
                       "reinforced_deepslate", "border_block", "deny", "allow"})) {
        return World::Class::Unbreakable;
    }

    // Portals transport the player: never footing, never an ordinary step.
    if (isOneOf(name, {"portal", "nether_portal", "end_portal", "end_gateway"})) return World::Class::Obstacle;

    // Invisible and without collision.
    if (name == "structure_void" || name == "light" || name.starts_with("light_block")) return World::Class::Passable;

    if (isOneOf(name, {"fire", "soul_fire", "cactus", "sweet_berry_bush", "wither_rose",
                       "pointed_dripstone", "sulfur_spike", "icicle", "magma", "powder_snow", "campfire", "soul_campfire"})) {
        return World::Class::Dangerous;
    }

    if (smallPlant(name)) return World::Class::Passable;

    // Collision shapes that are neither open nor a full landing surface. Webs
    // have no collision but hold the player for many seconds.
    if (isOneOf(name, {"web", "cobweb", "flower_pot", "cake", "turtle_egg", "sniffer_egg", "chain",
                       "iron_chain", "lightning_rod", "end_rod", "azalea", "flowering_azalea",
                       "bamboo", "reeds", "cocoa", "big_dripleaf", "lantern", "soul_lantern", "candle", "candle_cake",
                       "skull", "head", "brewing_stand", "bell", "grindstone", "conduit", "chorus_plant", "chorus_flower",
                       "dragon_egg", "decorated_pot", "heavy_core", "shelf_mushroom", "small_amethyst_bud", "medium_amethyst_bud",
                       "large_amethyst_bud"}) || name.starts_with("amethyst_cluster") ||
        hasSuffix(name, {"_door", "_skull", "_head", "copper_lantern", "copper_bars", "copper_chain", "copper_golem_statue",
                         "_lightning_rod", "_candle", "_candle_cake", "_shelf"})) {
        return World::Class::Obstacle;
    }

    if (isOneOf(name, {"iron_bars", "glass_pane", "fence", "fence_gate", "cobblestone_wall"}) ||
        hasSuffix(name, {"_fence", "_fence_gate", "_wall", "_glass_pane"})) {
        return World::Class::Obstacle;
    }

    if (isOneOf(name, {"ladder", "vine"})) return World::Class::Climbable;

    if (isOneOf(name, {"tall_grass", "short_grass", "grass", "fern", "large_fern", "dead_bush",
                       "seagrass", "tall_seagrass", "kelp", "kelp_plant", "glow_lichen",
                       "sugar_cane", "bamboo_sapling", "sapling", "spruce_sapling", "birch_sapling",
                       "jungle_sapling", "acacia_sapling", "dark_oak_sapling", "mangrove_propagule",
                       "cherry_sapling", "pale_oak_sapling", "red_mushroom", "brown_mushroom",
                       "dandelion", "poppy", "blue_orchid", "allium", "azure_bluet", "oxeye_daisy",
                       "cornflower", "lily_of_the_valley", "torchflower", "pink_petals",
                       "sunflower", "lilac", "rose_bush", "peony", "torch", "soul_torch",
                       "redstone_torch", "redstone_wire", "repeater", "comparator", "lever",
                       "tripwire", "tripwire_hook", "string", "snow_layer", "rail",
                       "powered_rail", "detector_rail", "activator_rail", "wheat", "carrots",
                       "potatoes", "beetroot", "beetroots", "nether_wart", "scaffolding", "sculk_vein",
                       "moss_carpet", "pale_moss_carpet", "small_dripleaf",
                       "hanging_roots", "spore_blossom", "lily_pad",
                       "pitcher_plant", "pitcher_crop", "torchflower_crop", "frogspawn", "frog_spawn",
                       "sea_pickle", "sign", "wall_sign", "banner", "wall_banner", "frame", "glow_frame",
                       "cave_vines", "cave_vines_plant", "glow_berries",
                       "waterlily", "trip_wire", "unpowered_repeater", "powered_repeater",
                       "unpowered_comparator", "powered_comparator", "golden_rail",
                       "unlit_redstone_torch", "cave_vines_body_with_berries",
                       "cave_vines_head_with_berries"})) {
        return World::Class::Passable;
    }

    if (hasSuffix(name, {"_torch", "_rail", "_sapling", "_coral_fan", "_coral_wall_fan", "_coral", "_sign",
                         "_banner", "_button", "_pressure_plate", "_carpet", "_doors", "_door",
                         "_trapdoor", "_fence_gate", "_bed",
                         "_stairs"}) || name.starts_with("colored_torch_")) {
        // Stairs, slabs, trapdoors, doors and fences all have partial collision;
        // they are solids for pathing purposes but harmless to break.
        if (hasSuffix(name, {"_stairs", "_slab", "_trapdoor", "_door", "_fence_gate", "_bed"})) {
            return World::Class::Solid;
        }
        return World::Class::Passable;
    }

    if (hasSuffix(name, {"_shulker_box"}) || hasAnyWord(name, {"chest"})) {
        return World::Class::Solid;
    }

    return World::Class::Solid;
}

// Baritone's blocksToAvoidBreaking default plus other valuable blocks.
bool isValuableName(std::string_view name) {
    return hasAnyWord(name, {"chest", "furnace", "crafting_table", "anvil", "beacon",
                             "enchanting_table", "jukebox", "note_block", "shulker_box",
                             "lodestone", "respawn_anchor", "hopper", "dropper", "dispenser",
                             "observer", "piston", "spawner", "bell", "cauldron", "loom",
                             "smoker", "blast_furnace", "cartography_table", "fletching_table",
                             "grindstone", "smithing_table", "stonecutter", "barrel", "lectern"}) ||
           hasSuffix(name, {"_sign", "_banner"});
}

} // namespace

World &World::get() {
    static World instance;
    return instance;
}

World::World() = default;

bool World::refresh(sdk::BlockSource *source) {
    if (mSource != source) { std::lock_guard lock(mCacheMutex); mCache.clear(); }
    mSource = source;
    return source != nullptr;
}

const void *World::getBlock(const BlockPos &pos) const {
    return mSource ? mSource->getBlock(pos) : nullptr;
}

World::Class World::classifyUncached(const sdk::Block &block) const {
    const std::string *name = block.fullName();
    if (!name) return World::Class::Unknown;
    std::string_view view(*name);
    const auto colon = view.rfind(':');
    if (colon != std::string_view::npos) view = view.substr(colon + 1);
    return classifyName(view);
}

World::Class World::classify(const void *block) const {
    if (!block) return World::Class::Unknown;
    {
        std::lock_guard lock(mCacheMutex);
        const auto it = mCache.find(block);
        if (it != mCache.end()) return it->second;
    }
    const Class klass = classifyUncached(*static_cast<const sdk::Block *>(block));
    std::lock_guard lock(mCacheMutex);
    mCache.emplace(block, klass);
    return klass;
}

World::Class World::classify(const BlockPos &pos) const {
    return classify(getBlock(pos));
}

bool World::canWalkOn(const BlockPos &pos) const {
    return isSupportClass(classify(pos));
}

bool World::canWalkThrough(const BlockPos &pos) const {
    return isPassableClass(classify(pos));
}

bool World::isSolid(const BlockPos &pos) const {
    const Class klass = classify(pos);
    return isSupportClass(klass) || klass == World::Class::Obstacle;
}

bool World::isBreakable(const BlockPos &pos) const {
    const Class klass = classify(pos);
    return klass == World::Class::Solid || klass == World::Class::Obstacle;
}

bool World::isCropName(const std::string &fullName) {
    std::string_view view(fullName);
    const auto colon = view.rfind(':');
    if (colon != std::string_view::npos) view = view.substr(colon + 1);
    return isOneOf(view, {"wheat", "carrots", "potatoes", "beetroot", "beetroots", "nether_wart",
                          "sugar_cane", "cocoa", "sweet_berry_bush"});
}

bool World::isValuable(const std::string &fullName) {
    std::string_view view(fullName);
    const auto colon = view.rfind(':');
    if (colon != std::string_view::npos) view = view.substr(colon + 1);
    return isValuableName(view);
}

bool World::nameMatches(const std::string &fullName, std::string_view query) {
    std::string_view view(fullName);
    const auto colon = view.rfind(':');
    if (colon != std::string_view::npos) view = view.substr(colon + 1);
    // Keep the previous substring matching for generic queries, but treat ore ids exactly.
    std::string_view wanted(query);
    if (wanted.starts_with("minecraft:")) wanted.remove_prefix(10);
    if (wanted=="wood_log") return v12::woodLog(view);
    if (wanted=="food_block") return v12::foodBlock(view);
    if (wanted!="log" && wanted!="log2" && v12::woodLog(wanted)) return view==wanted;
    if(wanted=="furnace")return view=="furnace"||view=="lit_furnace";
    if (wanted=="stone" || wanted=="cobblestone" || wanted=="oak_log" || wanted=="deepslate" ||
        wanted=="obsidian" || wanted=="ancient_debris" || wanted=="crafting_table") return view==wanted;
    if (wanted.ends_with("_ore")) {
        // Redstone ore changes identifier while it glows, including when struck.
        if (view.starts_with("lit_")) view.remove_prefix(4);
        if (view == wanted) return true;
        return !wanted.starts_with("deepslate_") && view.starts_with("deepslate_") && view.substr(10)==wanted;
    }
    return !wanted.empty() && view.find(wanted) != std::string_view::npos;
}

} // namespace
