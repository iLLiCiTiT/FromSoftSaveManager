#pragma once
#include <array>
#include <cstdint>
#include <string_view>

namespace fssm::parse::er {
    struct FlagBlock {
        uint32_t blockId;               // flag id / 1000
        uint32_t rank;                  // position in the event flag region, in 125 byte blocks
    };

    struct Grace {
        uint32_t flagId;                // set when the grace is discovered
        uint8_t area;                   // index into GRACE_AREAS
        std::string_view name;
    };

    struct Boss {
        uint32_t flagId;                // set when defeated
        uint8_t area;                   // index into BOSS_AREAS
        std::string_view name;
    };

    constexpr size_t FLAG_BLOCK_SIZE = 125;
    // Known flag blocks, sorted by blockId.
    extern const std::array<FlagBlock, 1201> FLAG_BLOCKS;

    extern const std::array<std::string_view, 36> GRACE_AREAS;
    // Sites of Grace of the base game, by area.
    extern const std::array<Grace, 314> GRACES;
    extern const std::array<std::string_view, 23> BOSS_AREAS;
    // Bosses of the base game, by area.
    extern const std::array<Boss, 157> BOSSES;
}
