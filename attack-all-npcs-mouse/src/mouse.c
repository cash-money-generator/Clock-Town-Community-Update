#include "modding.h"
#include "global.h"

// Passes on to Attack All NPCs what the game can't read itself: the mouse buttons for the guns, and how far the triggers
// are pressed for driving.

RECOMP_IMPORT(".", u32 mouse_buttons_get(void));
RECOMP_IMPORT(".", u32 triggers_get(void));
RECOMP_IMPORT("mm_recomp_attack_all_npcs", void AttackNpcs_SetMouseButtons(u32 buttons));
RECOMP_IMPORT("mm_recomp_attack_all_npcs", void AttackNpcs_SetTriggers(u32 triggers));

RECOMP_HOOK("Play_Update") void Mouse_BeforePlayUpdate(PlayState* play) {
    AttackNpcs_SetMouseButtons(mouse_buttons_get());
    AttackNpcs_SetTriggers(triggers_get());
}
