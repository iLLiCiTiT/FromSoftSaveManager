#include "StatusEffects.h"

namespace fssm::parse {
    std::string_view status_ailment_name(StatusAilment ailment) {
        switch (ailment) {
            case StatusAilment::Poison: return "Poisoned";
            case StatusAilment::Bleed: return "Bleeding";
            case StatusAilment::Toxic: return "Toxic";
            case StatusAilment::ScarletRot: return "Scarlet rot";
            case StatusAilment::Curse: return "Cursed";
            case StatusAilment::Frostbite: return "Frostbite";
            case StatusAilment::DeathBlight: return "Death blight";
            case StatusAilment::Sleep: return "Asleep";
            case StatusAilment::Madness: return "Madness";
            case StatusAilment::Burn: return "Burning";
            case StatusAilment::Terror: return "Terror";
            case StatusAilment::Enfeebled: return "Enfeebled";
            case StatusAilment::Unknown: break;
        }
        return {};
    }

    std::string_view status_buildup_name(StatusAilment ailment) {
        switch (ailment) {
            case StatusAilment::Poison: return "Poison";
            case StatusAilment::Bleed: return "Bleed";
            default: return status_ailment_name(ailment);
        }
    }

    float clamp_remaining(float remaining) {
        return remaining >= 0.0f && remaining <= 1.0f ? remaining : 1.0f;     // NaN fails both
    }
}
