#pragma once
#include <array>
#include <cstdint>
#include <string_view>

namespace fssm::parse::ds3 {
    struct Bonfire {
        // Event flags set when the bonfire is lit (any of them); 0 when unused.
        std::array<uint32_t, 4> flagIds;
        uint8_t area;                   // index into AREAS
        std::string_view name;
    };

    struct Boss {
        uint32_t flagId;                // set when defeated
        uint8_t area;                   // index into AREAS
        std::string_view name;
    };

    // Status flags of an NPC, exactly one set once its map has loaded:
    // statusFlag friendly, + 1 or + 2 hostile, + 3 dead (or gone for good).
    struct Npc {
        uint32_t statusFlag;
        std::string_view name;
    };

    // A questline stage: the one set flag of statusFlag - 15 .. statusFlag - 1
    // (docs/ds3-npc-stages.md).
    struct NpcStage {
        uint32_t flag;
        std::string_view text;
    };

    // A progress step of an NPC: a quest milestone, or an item given or received. Done
    // when any of its flags is set; 0 when unused (docs/ds3-npc-stages.md).
    struct NpcStep {
        uint32_t statusFlag;            // the NPC's (Npc::statusFlag)
        std::array<uint32_t, 12> flags;
        std::string_view text;
    };

    // How a pickup is obtained.
    enum class PickupSource : uint8_t {
        Corpse,
        Chest,
        HangingCorpse,                  // falls when hit
        Ground,
        Event,                          // placed later by a script, see Pickup::note
        BossDrop,
        EnemyDrop,                      // an enemy that doesn't come back
        NpcDrop,
        NpcGiftOrDrop,                  // given in a questline, or dropped when the NPC is killed
    };

    struct PickupItem {
        std::string_view name;
        uint16_t amount;
    };

    // A one-time world pickup: an ItemLotParam lot (with the lots chained to it) that a map
    // or a script places, or a kill drops.
    struct Pickup {
        uint32_t flagId;                // set once picked up (some crystal lizards: once killed)
        uint32_t altFlagId;             // set instead when obtained the other way; 0 when unused
        uint8_t area;                   // index into PICKUP_AREAS
        PickupSource source;
        uint32_t dropperId;             // same for all pickups of one kill, 0 when not a drop
        std::string_view dropper;       // name of the enemy or NPC
        std::string_view note;          // how an Event pickup comes to be there
        uint16_t firstItem;             // index into PICKUP_ITEMS
        uint8_t itemCount;
    };

    // Areas of the bonfire travel menu, in menu order.
    extern const std::array<std::string_view, 14> AREAS;
    // Bonfires in travel menu order.
    extern const std::array<Bonfire, 78> BONFIRES;
    // Bosses in the order they are usually met.
    extern const std::array<Boss, 25> BOSSES;
    // NPCs with a status flag block, by flag.
    extern const std::array<Npc, 30> NPCS;
    // Questline stage of the flags the scripts set in the NPC blocks, by flag.
    extern const std::array<NpcStage, 156> NPC_STAGES;
    // Progress steps, by NPC in NPCS order, then in the order they usually happen.
    extern const std::array<NpcStep, 113> NPC_STEPS;
    // Areas of the pickups in the order they are usually reached, then "NPC drops".
    extern const std::array<std::string_view, 23> PICKUP_AREAS;
    // Items of the pickups.
    extern const std::array<PickupItem, 1266> PICKUP_ITEMS;
    // One-time pickups by area: placed ones, then drops (pickups of one kill in a row).
    // Generated from ItemLotParam, NpcParam, the maps (MSB) and their scripts (EMEVD). Not
    // in: gifts from conversations only, covenant rewards, Pickle Pee trades, random drops and
    // items an NPC drops after the player gave them.
    extern const std::array<Pickup, 1100> PICKUPS;
}
