#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>
#include <vector>

// Ailments and their buildup kept in Dark Souls II, Dark Souls III, Sekiro and Elden Ring saves.
namespace fssm::parse {
    // Entry of the PlayerGameData list of active SpEffects that survive quitting. An
    // effect's index in the list is the saveCategory of its SpEffectParam row.
    struct SavedSpEffect {
        int32_t spEffectId;     // -1 when the slot is empty
        float remaining;        // part of the duration left, 1.0 when it has none
        uint64_t unk_08;
    };
    static_assert(sizeof(SavedSpEffect) == 0x10);

    enum class StatusAilment : uint8_t {
        Unknown,        // not an ailment
        Poison,
        Bleed,
        Toxic,
        ScarletRot,
        Curse,
        Frostbite,
        DeathBlight,
        Sleep,
        Madness,
        Burn,
        Terror,
        Enfeebled,
    };

    struct SavedAilment {
        StatusAilment ailment;
        int32_t spEffectId;
        float remaining;        // part of the duration left, 0 to 1
    };

    // Partly filled gauge of an ailment that takes hold when it is full.
    struct AilmentBuildup {
        StatusAilment ailment;
        float progress;         // 0 to 1
    };

    // Adds a gauge kept as what is left of `maximum`, unless it's full.
    void add_buildup(std::vector<AilmentBuildup>& buildups, StatusAilment ailment, uint32_t left, uint32_t maximum);
    // Adds two gauges with the same maximum, which the save doesn't hold: the fuller one
    // stands in for it. Too low when both are building up.
    void add_paired_buildup(std::vector<AilmentBuildup>& buildups, StatusAilment first, uint32_t firstLeft,
                            StatusAilment second, uint32_t secondLeft);

    // "Poisoned", "Toxic", ...; empty for Unknown.
    std::string_view status_ailment_name(StatusAilment ailment);
    // "Poison", "Bleed", ... for a gauge; the same as the ailment's name where that fits.
    std::string_view status_buildup_name(StatusAilment ailment);

    // 0 to 1; values that aren't a part of a duration count as a full one.
    float clamp_remaining(float remaining);

    // The ailments in a save's list; `slotAilments` says which one each index (saveCategory) holds.
    template <size_t N>
    std::vector<SavedAilment> saved_ailments(const std::array<SavedSpEffect, N>& effects,
                                             const std::array<StatusAilment, N>& slotAilments) {
        std::vector<SavedAilment> ailments;
        for (size_t i = 0; i < N; ++i) {
            if (effects[i].spEffectId <= 0 || slotAilments[i] == StatusAilment::Unknown) continue;
            ailments.push_back({slotAilments[i], effects[i].spEffectId, clamp_remaining(effects[i].remaining)});
        }
        return ailments;
    }
}
