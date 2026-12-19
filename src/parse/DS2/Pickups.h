#pragma once
#include <array>
#include <cstdint>
#include <string_view>

namespace fssm::parse::ds2 {
    // How a pickup is obtained.
    enum class PickupSource : uint8_t {
        Corpse,         // treasure on a corpse or on the ground
        Chest,
        BossDrop,       // given when the boss is beaten
    };

    struct PickupItem {
        std::string_view name;
        uint16_t amount;
    };

    struct Pickup {
        // Treasure: MapObjectInstanceParam id, which is also its ItemLotParam2_Other row.
        // BossDrop: the boss' event flag (see Boss).
        uint32_t id;
        uint8_t area;                   // index into PICKUP_AREAS
        PickupSource source;
        std::string_view dropper;       // the boss of a BossDrop
        std::string_view note;          // what makes it appear, if it is not there from the start
        uint16_t firstItem;             // index into PICKUP_ITEMS
        uint8_t itemCount;
        uint16_t firstAltItem;          // items of the lot id + 1, which can replace it (NG+)
        uint8_t altItemCount;           // 0 when there is no such lot
    };

    extern const std::array<std::string_view, 24> PICKUP_AREAS;
    extern const std::array<PickupItem, 1337> PICKUP_ITEMS;
    // Grouped by area, boss drops last in each.
    extern const std::array<Pickup, 987> PICKUPS;
}
