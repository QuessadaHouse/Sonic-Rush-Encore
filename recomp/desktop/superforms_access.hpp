#pragma once
#include <cstdint>

namespace encore_super_poc {
// USA revision 0. Native Extra completion flag is written by the game's
// own final-clear handler; Encore only reads this state, never edits saves.
constexpr uint32_t ExtraClearFlag = 0x1000u;
constexpr bool stageAccess(bool gameplay, uint16_t zoneAct, uint32_t gameMode,
                           uint32_t nativeSaveFlags, unsigned character,
                           bool privateQaOverride = false) noexcept {
    return gameplay && (zoneAct & 0xffu) < 7 && (zoneAct >> 8) < 2 &&
           gameMode == 0 && character <= 1 &&
           (privateQaOverride || (nativeSaveFlags & ExtraClearFlag) != 0);
}
// Take ownership only of a deliberate, accepted physical press. Never mask
// locked/invalid inputs or hold a key across a scene/actor transition.
class InputOwnership {
    uint32_t owner=0;
    uint16_t stage=0;
public:
    bool update(bool held, bool eligible, uint32_t actor, uint16_t zoneAct,
                bool accepted) noexcept {
        if (!held || !eligible || !actor || (owner && (owner!=actor || stage!=zoneAct))) owner=0;
        if (held && eligible && actor && accepted) { owner=actor; stage=zoneAct; }
        return held && eligible && owner!=0;
    }
};
}