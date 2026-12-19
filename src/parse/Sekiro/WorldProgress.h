#pragma once
#include <array>
#include <cstdint>
#include <string_view>

namespace fssm::parse::sekiro {
    struct Idol {
        uint32_t flagId;                // set when the idol is found
        uint8_t area;                   // index into AREAS
        std::string_view name;
    };

    struct Boss {
        // Event flags set when defeated (any of them); 0 when unused.
        std::array<uint32_t, 2> flagIds;
        uint8_t area;                   // index into AREAS
        std::string_view name;
    };

    // An NPC's block of 20 event flags (docs/sekiro-npc-stages.md): firstFlag .. + 14 are
    // questline stages (one set at a time). Dead or gone when a dead flag is set, else
    // hostile when a hostile flag is set; 0 when unused.
    struct Npc {
        uint32_t firstFlag;
        std::string_view name;
        std::array<uint32_t, 2> deadFlags;
        std::array<uint32_t, 2> hostileFlags;
        // First of the 5 Dragonrot flags (sick while any is set), 0 when it can't sicken.
        uint32_t dragonrotFlag;
    };

    struct NpcStage {
        uint32_t flagId;
        std::string_view text;
    };

    // A progress step of an NPC: done when any of flags is set. Unused entries are 0.
    struct NpcStep {
        uint32_t npcFlag;               // firstFlag of the NPCS entry
        std::array<uint32_t, 6> flags;
        std::string_view text;
    };

    // A prosthetic tool: found when the inventory holds weapon weaponId .. weaponId + 999
    // (the tool and its upgrades).
    struct ProstheticTool {
        uint32_t weaponId;
        std::string_view name;
    };

    // How a pickup is obtained.
    enum class PickupSource : uint8_t {
        Ground,
        Chest,
        BirdNest,
        Underwater,
        BossDrop,
        EnemyDrop,                      // an enemy that doesn't come back
        NpcDrop,
        NpcGiftOrDrop,                  // given in conversation, or dropped when the NPC is killed
    };

    struct PickupItem {
        std::string_view name;
        uint16_t amount;
    };

    // A one-time world pickup: an ItemLotParam lot (with the lots chained to it) that a map
    // or a script places, or a kill drops.
    struct Pickup {
        uint32_t flagId;                // set once picked up
        uint8_t area;                   // index into PICKUP_AREAS
        PickupSource source;
        uint32_t dropperId;             // same for all pickups of one kill, 0 when not a drop
        std::string_view dropper;       // the enemy or NPC
        std::string_view note;          // when it is there or where exactly, if there is more to say
        uint16_t firstItem;             // index into PICKUP_ITEMS
        uint8_t itemCount;
    };

    // Areas of the idol travel menu, in menu order.
    extern const std::array<std::string_view, 9> AREAS;
    // Sculptor's Idols in travel menu order.
    extern const std::array<Idol, 55> IDOLS;
    // Bosses by area.
    extern const std::array<Boss, 16> BOSSES;
    // NPCs with a flag block, by flag.
    extern const std::array<Npc, 25> NPCS;
    // Questline stage of the flags the scripts set in the NPC blocks, by flag.
    extern const std::array<NpcStage, 89> NPC_STAGES;
    // Progress steps of the NPCs, in NPCS order, then in the order they happen.
    extern const std::array<NpcStep, 38> NPC_STEPS;
    // The ten prosthetic tools, in menu order.
    extern const std::array<ProstheticTool, 10> PROSTHETIC_TOOLS;
    // Areas of the pickups in travel menu order, then "NPC drops".
    extern const std::array<std::string_view, 12> PICKUP_AREAS;
    // Items of the pickups.
    extern const std::array<PickupItem, 677> PICKUP_ITEMS;
    // One-time pickups by area: placed ones, then drops (pickups of one kill in a row).
    // Generated from ItemLotParam, NpcParam, the maps (MSB) and their scripts (EMEVD). Not
    // in: gifts from conversations only, story rewards, random drops and what New Game+
    // gives in place of items the character already has.
    extern const std::array<Pickup, 662> PICKUPS;
}
