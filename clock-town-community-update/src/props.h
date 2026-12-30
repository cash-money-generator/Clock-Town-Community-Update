#ifndef PROPS_H
#define PROPS_H

#include "global.h"

#define PROP_ICON_SIZE (32 * 32 * 4)
#define PROP_NAME_SIZE (128 * 16 / 2)

extern Gfx vest_dynamite_dl[];
extern Gfx light_vest_dynamite_dl[]; // The lamp, without a color
extern Gfx vest_plastic_dl[];
extern Gfx light_vest_plastic_dl[];
extern Gfx glow_vest_plastic_dl[]; // The display of the timer
extern const u8 gVestIcon[PROP_ICON_SIZE];
extern const u8 gVestPlasticIcon[PROP_ICON_SIZE];
extern const u8 gVestName[PROP_NAME_SIZE];

extern Gfx sahur_mask_dl[];
extern Gfx sahur_bat_dl[];
extern const u8 gSahurIcon[PROP_ICON_SIZE];
extern const u8 gBatIcon[PROP_ICON_SIZE];
extern const u8 gSahurName[PROP_NAME_SIZE];

extern Gfx sneaker_left_dl[];
extern Gfx sneaker_right_dl[];
extern Gfx sneakersock_left_dl[];
extern Gfx sneakersock_right_dl[];
extern const u8 gSneakersIcon[PROP_ICON_SIZE];
extern const u8 gSneakersName[PROP_NAME_SIZE];

extern Gfx light_hatman_body_dl[]; // Without colors, like the lamp
extern Gfx light_hatman_skirt_dl[];
extern Gfx light_hatman_head_dl[];
extern Gfx light_hatman_arm_dl[];
extern Gfx light_hatman_forearm_dl[];
extern Gfx light_hatman_leg_dl[];

extern const u8 gBloodIcon[PROP_ICON_SIZE];
extern const u8 gBloodName[PROP_NAME_SIZE];

#endif
