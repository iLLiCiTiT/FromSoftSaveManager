#pragma once
#include <array>
#include <cstdint>
#include <string_view>

namespace fssm::parse::er {
    // How a pickup is obtained.
    enum class PickupSource : uint8_t {
        Corpse,         // treasure on a corpse
        Ground,         // lying in the open, on a table, ...
        Chest,
        Coffin,
        MapStele,
        Basin,          // stone basin: the Minor Erdtrees' tears, the physick
        Breakable,      // inside an object to break
        Painting,       // a painting on an easel
        Later,          // not there from the start, text tells when it appears
        Drop,           // dropped once by text (an enemy, boss or NPC) when killed
        Gift,           // given by text (an NPC)
        Event,          // received directly, text tells when
    };

    struct PickupItem {
        uint32_t itemId;                // save item id, see findBaseItem; weapons with their level
        uint16_t amount;
    };

    // A one-time world pickup: the ItemLotParam rows of a treasure, drop or script award
    // that share flagId (getItemFlagId), which is set once it is picked up.
    struct Pickup {
        uint32_t flagId;
        uint8_t area;                   // index into PICKUP_AREAS
        PickupSource source;
        bool continues;                 // belongs to the previous pickup (same treasure or kill)
        std::string_view text;          // depends on the source, empty when unknown
        uint16_t firstItem;             // index into PICKUP_ITEMS
        uint8_t itemCount;
    };

    // Regions and dungeons, the base game's in the order they are usually reached, then
    // the DLC's.
    extern const std::array<std::string_view, 120> PICKUP_AREAS;
    // Items of the pickups, the same ones stored once.
    extern const std::array<PickupItem, 2259> PICKUP_ITEMS;
    // Pickups by area, then flag, with those of one treasure or kill together. Generated
    // from the regulation's ItemLotParam_map and _enemy rows with a flag that map treasures
    // (MSB), NpcParam drops, event scripts (EMEVD) or talk scripts (ESD) award. Left out:
    // merchants' stock, the tutorial notes ("About ..."), items handed over
    // automatically, like the flasks, and leftover placeholder corpses.
    extern const std::array<Pickup, 4110> PICKUPS;
}
