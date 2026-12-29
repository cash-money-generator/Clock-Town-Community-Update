#ifndef TEXTURE_NOISE_H
#define TEXTURE_NOISE_H

// From 0 to 1, always the same for the same place
static inline f32 Texture_Hash(s32 x, s32 y, s32 seed) {
    u32 n = (u32)(x * 374761393) + (u32)(y * 668265263) + (u32)(seed * 1274126177);

    n = (n ^ (n >> 13)) * 1274126177;
    return ((n ^ (n >> 16)) & 0xFFFF) / 65535.0f;
}

// Repeats after so many cells in each direction
static inline f32 Texture_Noise(f32 x, f32 y, s32 cellsX, s32 cellsY, s32 seed) {
    s32 ix = (s32)x;
    s32 iy = (s32)y;
    f32 fx = x - ix;
    f32 fy = y - iy;
    s32 nextX = (ix + 1) % cellsX;
    s32 nextY = (iy + 1) % cellsY;
    f32 top;
    f32 bottom;

    ix %= cellsX;
    iy %= cellsY;
    fx = fx * fx * (3.0f - (2.0f * fx));
    fy = fy * fy * (3.0f - (2.0f * fy));
    top = LERPIMP(Texture_Hash(ix, iy, seed), Texture_Hash(nextX, iy, seed), fx);
    bottom = LERPIMP(Texture_Hash(ix, nextY, seed), Texture_Hash(nextX, nextY, seed), fx);
    return LERPIMP(top, bottom, fy);
}

#endif
