#include "StatusEffects.h"

#include <algorithm>
#include <array>

namespace fssm::parse::dsr {
    namespace {
        // SpEffectParam rows with a saveCategory (other than 255), by stateInfo.
        constexpr std::array<int32_t, 31> POISON = {
            1200, 1230, 3110, 3191, 4012, 4021, 5016, 5021, 5026, 5027, 5028, 5029, 5030, 5060, 5250, 5251,
            5252, 5253, 5254, 5255, 5520, 5560, 5561, 6500, 6501, 6502, 6503, 6504, 6505, 6630, 6760,
        };
        constexpr std::array<int32_t, 20> BLEED = {
            5024, 5025, 5270, 5271, 5272, 5273, 5274, 5275, 5279, 5530,
            6400, 6401, 6402, 6403, 6404, 6405, 6410, 6420, 6610, 6980,
        };
        constexpr std::array<int32_t, 20> TOXIC = {
            1210, 3120, 3121, 4013, 5020, 5231, 5260, 5261, 5262, 5263,
            5264, 5265, 5269, 6600, 6601, 6602, 6603, 6604, 6605, 6620,
        };

        template <size_t N>
        bool contains(const std::array<int32_t, N>& ids, int32_t id) {
            return std::find(ids.begin(), ids.end(), id) != ids.end();
        }
    }

    StatusAilment status_ailment(int32_t spEffectId) {
        if (contains(POISON, spEffectId)) return StatusAilment::Poison;
        if (contains(BLEED, spEffectId)) return StatusAilment::Bleed;
        if (contains(TOXIC, spEffectId)) return StatusAilment::Toxic;
        if (spEffectId >= 5210 && spEffectId <= 5212) return StatusAilment::ParasiteEggs;
        if (spEffectId == 5213 || spEffectId == 5214) return StatusAilment::EggHead;
        if (spEffectId >= 71 && spEffectId <= 74) return StatusAilment::Curse;
        return StatusAilment::Unknown;
    }

    float status_ailment_progress(int32_t spEffectId, float remaining) {
        // Also catches NaN
        if (!(remaining >= 0.0f && remaining <= 1.0f)) remaining = 1.0f;
        // Eggs grow through 5210 and 5211 (SpEffectParam effectEndurance, in seconds) to
        // 5212, which has no duration.
        constexpr float STAGE_1 = 120.0f;
        constexpr float STAGE_2 = 200.0f;
        switch (spEffectId) {
            case 5210: return (1.0f - remaining) * STAGE_1 / (STAGE_1 + STAGE_2);
            case 5211: return (STAGE_1 + (1.0f - remaining) * STAGE_2) / (STAGE_1 + STAGE_2);
            case 5212: return 1.0f;
            default: return remaining;
        }
    }

    std::string_view status_ailment_name(StatusAilment ailment) {
        switch (ailment) {
            case StatusAilment::Poison: return "Poisoned";
            case StatusAilment::Bleed: return "Bleeding";
            case StatusAilment::Toxic: return "Toxic";
            case StatusAilment::ParasiteEggs: return "Parasite eggs";
            case StatusAilment::EggHead: return "Egg-head";
            case StatusAilment::Curse: return "Cursed";
            case StatusAilment::Unknown: break;
        }
        return {};
    }
}
