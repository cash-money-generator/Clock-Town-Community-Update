#ifndef VEHICLE_MODELS_H
#define VEHICLE_MODELS_H

#include "global.h"

// Paint and metal mirror the sky: the primitive colour's alpha says how much.
#define VEHICLE_SHINY_MODE                                                                                   \
    gsSPSetGeometryMode(G_TEXTURE_GEN | G_LIGHTING), gsSPTexture(0x07C0, 0x07C0, 0, G_TX_RENDERTILE, G_ON),    \
        gsDPSetCombineLERP(TEXEL0, 0, PRIMITIVE_ALPHA, 0, 0, 0, 0, 1, PRIMITIVE, 0, SHADE, COMBINED, 0, 0, 0, 1)
#define VEHICLE_TEXTURED_MODE                                                                                 \
    gsSPClearGeometryMode(G_TEXTURE_GEN), gsSPTexture(0xFFFF, 0xFFFF, 0, G_TX_RENDERTILE, G_ON),               \
        gsDPSetCombineLERP(TEXEL0, 0, PRIMITIVE, 0, 0, 0, 0, 1, COMBINED, 0, SHADE, 0, 0, 0, 0, 1)
#define VEHICLE_UNLIT_MODE                                                                                    \
    gsSPClearGeometryMode(G_TEXTURE_GEN), gsSPTexture(0xFFFF, 0xFFFF, 0, G_TX_RENDERTILE, G_ON),               \
        gsDPSetCombineLERP(TEXEL0, 0, PRIMITIVE, 0, 0, 0, 0, 1, 0, 0, 0, COMBINED, 0, 0, 0, 1)
#define VEHICLE_PLAIN_MODE gsDPSetCombineLERP(0, 0, 0, PRIMITIVE, 0, 0, 0, 1, 0, 0, 0, COMBINED, 0, 0, 0, 1)
#define VEHICLE_END_MODE \
    gsSPClearGeometryMode(G_TEXTURE_GEN), gsSPTexture(0, 0, 0, G_TX_RENDERTILE, G_OFF)

extern Gfx body_bike_dl[];
extern Gfx body_bike_far_dl[];
extern Gfx body_bike_tiny_dl[];
extern Gfx body_car_dl[];
extern Gfx body_car_tiny_dl[];
extern Gfx brake_bike_dl[];
extern Gfx brake_car_dl[];
extern Gfx fork_bike_dl[];
extern Gfx fork_bike_far_dl[];
extern Gfx fork_bike_tiny_dl[];
extern Gfx glass_car_dl[];
extern Gfx glow_bike_dl[];
extern Gfx glow_car_dl[];
extern Gfx stand_bike_dl[];
extern Gfx wheelF_bike_dl[];
extern Gfx wheelF_bike_far_dl[];
extern Gfx wheelF_bike_tiny_dl[];
extern Gfx wheelR_bike_dl[];
extern Gfx wheelR_bike_far_dl[];
extern Gfx wheelR_bike_tiny_dl[];
extern Gfx wheel_car_dl[];
extern Gfx wheel_car_tiny_dl[];

#endif
