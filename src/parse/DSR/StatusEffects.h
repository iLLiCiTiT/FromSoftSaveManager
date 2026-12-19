#pragma once
#include <cstdint>
#include <string_view>

namespace fssm::parse::dsr {
    // What a saved SpEffect (PlayerGameData::savedSpEffects) does to the character, from
    // the SpEffectParam row's stateInfo.
    enum class StatusAilment : uint8_t {
        Unknown,        // saved effect of another kind (saveCategory 4, 5, 7 and some of 0)
        Poison,         // stateInfo 2, saveCategory 0
        Bleed,          // stateInfo 6, saveCategory 1
        Toxic,          // stateInfo 5, saveCategory 2
        ParasiteEggs,   // stateInfo 111-113, saveCategory 3: eggs growing (5210-5212)
        EggHead,        // stateInfo 114, 192, saveCategory 3: souls halved (5213, 5214)
        Curse,          // stateInfo 179-182, saveCategory 6: max HP halved (71-74)
    };

    StatusAilment status_ailment(int32_t spEffectId);
    // "Poisoned", "Toxic", "Egg-head", ...; empty for Unknown.
    std::string_view status_ailment_name(StatusAilment ailment);
    // How far the ailment is, 0 to 1: the part of its duration left (1 for ailments that
    // don't wear off), but how far grown parasite eggs are, 1 when ready to hatch.
    // `remaining` is SavedSpEffect::remaining.
    float status_ailment_progress(int32_t spEffectId, float remaining);
}
