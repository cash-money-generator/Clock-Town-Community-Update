#include "base.h"
#include "blood_textures.h"
#include "folk_faces.h"

// The people from Ocarina of Time were only meant to be seen from a distance: most of their clothes are 8 by 8 points of a
// single color. This gives every part of them two textures: a sharper version of its own one, and a very fine one on top
// of that with the threads of the cloth, the strands of the hair or the pores of the skin.
//
// The commands of their models are changed in place, so everything else in the mod that reads those models can still do so.

typedef enum {
    FOLK_CLOTH,
    FOLK_TWILL,
    FOLK_LEATHER,
    FOLK_LACE,
    FOLK_HAIR,
    FOLK_HAIR_ACROSS,
    FOLK_FRIZZ,
    FOLK_SKIN,
    FOLK_FACE,
    FOLK_KINDS,
} FolkKind;

typedef struct {
    u16 command; // Where it is loaded
    u16 texture; // 0 for the eyes, which are in another segment
    u16 palette;
    u8 kind;
    u8 fmt;
    u8 siz;
    u8 width;
    u8 height;
    u8 modeS;
    u8 modeT;
    u8 shiftS; // Of the fine texture
    u8 shiftT;
} FolkMaterial;

#include "folk_textures_data.h"

typedef struct {
    s16 objectId;
    FolkMaterial* materials;
    s16 materialCount;
    u16* lists;
    s16 listCount;
    u16 eyes[3]; // Those that have to be converted
} FolkModel;

static FolkModel sModels[] = {
    { OBJECT_CNE, sMaterials_cne, ARRAY_COUNT(sMaterials_cne), sLists_cne, ARRAY_COUNT(sLists_cne), { 0 } },
    { OBJECT_BOB, sMaterials_bob, ARRAY_COUNT(sMaterials_bob), sLists_bob, ARRAY_COUNT(sLists_bob), { 0 } },
    { OBJECT_AHG, sMaterials_ahg, ARRAY_COUNT(sMaterials_ahg), sLists_ahg, ARRAY_COUNT(sLists_ahg), { 0x480, 0x580, 0x680 } },
    { OBJECT_BOJ, sMaterials_boj, ARRAY_COUNT(sMaterials_boj), sLists_boj, ARRAY_COUNT(sLists_boj), { 0 } },
};

#define FINE_WIDTH 64
#define FINE_HEIGHT 32
#define FINE_TMEM 256 // The second half of the texture memory
#define MATERIAL_COMMANDS 16
#define MAX_MATERIALS 120
#define MAX_IMAGES 48
#define POOL_SIZE 0x17000
#define HALF_TMEM 2048

typedef struct {
    s16 model;
    u16 texture;
    void* painting; // NULL if it only is a larger version of the old one
    u8* pixels;
    u8 scale;
} Image;

static u8 sFine[FOLK_KINDS][FINE_WIDTH * FINE_HEIGHT] __attribute__((aligned(8)));
static u8 sPool[POOL_SIZE] __attribute__((aligned(8)));
static s32 sPoolUsed;
static Image sImages[MAX_IMAGES];
static s32 sImageCount;
static Gfx sCommands[MAX_MATERIALS][MATERIAL_COMMANDS];
static s32 sFirstCommands[ARRAY_COUNT(sModels)];
static u8 sIsReady[ARRAY_COUNT(sModels)];
static s32 sHasFine;

// How much darker a point gets, from 0 to 1
static f32 GetFine(s32 kind, s32 x, s32 y) {
    f32 fold = Texture_Noise(x / 8.0f, y / 16.0f, 8, 2, 1);
    f32 blotch = Texture_Noise(x / 8.0f, y / 8.0f, 8, 4, 2);
    f32 grain = Texture_Hash(x, y, 3);

    switch (kind) {
        case FOLK_CLOTH: {
            // Threads that go over and under each other
            s32 isOver = ((x >> 1) + (y >> 1)) & 1;
            f32 thread = isOver ? ((y & 1) ? 0.05f : 0.0f) : ((x & 1) ? 0.13f : 0.09f);

            return thread + (fold * 0.14f) + (blotch * 0.05f) + (grain * 0.04f);
        }
        case FOLK_TWILL: {
            s32 rib = (x + y) & 3;

            return ((rib == 0) ? 0.08f : (rib == 1) ? 0.04f : 0.0f) + (fold * 0.10f) + (blotch * 0.07f) + (grain * 0.04f);
        }
        case FOLK_LEATHER: {
            f32 crease = Texture_Noise(x / 4.0f, y / 4.0f, 16, 8, 4) - 0.5f;

            return (0.16f * (1.0f - MIN(fabsf(crease) * 5.0f, 1.0f))) + (blotch * 0.10f) + (grain * 0.05f);
        }
        case FOLK_LACE: {
            // Small round holes
            s32 dx = (x & 7) - 4;
            s32 dy = ((y + ((x & 8) ? 4 : 0)) & 7) - 4;
            s32 dist = (dx * dx) + (dy * dy);

            return ((dist < 5) ? 0.17f : (dist < 10) ? 0.07f : 0.0f) + (grain * 0.05f);
        }
        case FOLK_HAIR:
        case FOLK_HAIR_ACROSS: {
            f32 strand;
            f32 lock;

            if (kind == FOLK_HAIR_ACROSS) {
                strand = Texture_Noise(x / 16.0f, y, 4, FINE_HEIGHT, 5);
                lock = Texture_Noise(x / 32.0f, y / 4.0f, 2, 8, 6);
            } else {
                strand = Texture_Noise(x, y / 16.0f, FINE_WIDTH, 2, 5);
                lock = Texture_Noise(x / 4.0f, y / 16.0f, 16, 2, 6);
            }
            return (strand * 0.20f) + (lock * 0.16f);
        }
        case FOLK_FRIZZ: {
            f32 curl = Texture_Noise(x / 2.0f, y / 2.0f, 32, 16, 7) - 0.5f;

            return (0.13f * (1.0f - MIN(fabsf(curl) * 4.0f, 1.0f))) + (Texture_Noise(x / 8.0f, y / 8.0f, 8, 4, 8) * 0.10f);
        }
        case FOLK_SKIN:
            return (blotch * 0.06f) + (Texture_Noise(x / 2.0f, y / 2.0f, 32, 16, 9) * 0.035f) + (grain * 0.025f);
        default:
            return (blotch * 0.03f) + (grain * 0.02f);
    }
}

static void MakeFine(void) {
    s32 kind;
    s32 x;
    s32 y;

    for (kind = 0; kind < FOLK_KINDS; kind++) {
        for (y = 0; y < FINE_HEIGHT; y++) {
            for (x = 0; x < FINE_WIDTH; x++) {
                sFine[kind][(y * FINE_WIDTH) + x] = (u8)(CLAMP(GetFine(kind, x, y), 0.0f, 1.0f) * 255.0f);
            }
        }
    }
    sHasFine = true;
}

// What it takes away on average, so that nobody gets darker
static f32 sLift[FOLK_KINDS] = { 0.13f, 0.10f, 0.12f, 0.08f, 0.13f, 0.13f, 0.09f, 0.05f, 0.02f };

static s32 WrapPoint(s32 i, s32 size, s32 mode) {
    if (mode & 2) { // G_TX_CLAMP
        return CLAMP(i, 0, size - 1);
    }
    i = ((i % (size * 2)) + (size * 2)) % (size * 2);
    if (i >= size) {
        i = (mode & 1) ? ((size * 2) - 1 - i) : (i - size);
    }
    return i;
}

// Up to 32 by 32 points
static f32 sSource[32 * 32][3];
static f32 sAverage[3];

static void ReadSource(u8* object, FolkMaterial* material, u32 texture) {
    s32 i;

    for (i = 0; i < (material->width * material->height); i++) {
        u16 color;

        if (material->fmt == G_IM_FMT_I) {
            sSource[i][0] = sSource[i][1] = sSource[i][2] = object[texture + i] / 255.0f;
            continue;
        }
        if (material->fmt == G_IM_FMT_CI) {
            color = *(u16*)&object[material->palette + (object[texture + i] * 2)];
        } else {
            color = *(u16*)&object[texture + (i * 2)];
        }
        sSource[i][0] = (color >> 11) / 31.0f;
        sSource[i][1] = ((color >> 6) & 0x1F) / 31.0f;
        sSource[i][2] = ((color >> 1) & 0x1F) / 31.0f;
    }
    sAverage[0] = sAverage[1] = sAverage[2] = 0.0f;
    for (i = 0; i < (material->width * material->height); i++) {
        s32 c;

        for (c = 0; c < 3; c++) {
            sAverage[c] += sSource[i][c] / (material->width * material->height);
        }
    }
}

static s32 GetScale(FolkMaterial* material) {
    if (material->fmt == G_IM_FMT_I) {
        return (material->width <= 8) ? 4 : 2;
    }
    if ((material->width * material->height) <= 64) {
        return 4;
    }
    return ((material->width * material->height) <= 256) ? 2 : 1;
}

// Larger, with smooth curves instead of blocks but still with clear edges
static void Enlarge(FolkMaterial* material, s32 scale, u8* pixels) {
    s32 width = material->width * scale;
    s32 height = material->height * scale;
    f32 lift = sLift[material->kind];
    s32 x;
    s32 y;
    s32 c;

    for (y = 0; y < height; y++) {
        for (x = 0; x < width; x++) {
            f32 color[3];
            f32 fx = (f32)(x % scale) / scale;
            f32 fy = (f32)(y % scale) / scale;
            f32 weightX[4];
            f32 weightY[4];
            f32* near[4][4];
            s32 i;
            s32 j;

            for (i = 0; i < 2; i++) {
                f32 t = (i == 0) ? fx : fy;
                f32* weight = (i == 0) ? weightX : weightY;

                weight[0] = 0.5f * t * (-1.0f + (t * (2.0f - t)));
                weight[1] = 0.5f * (2.0f + (t * t * (-5.0f + (3.0f * t))));
                weight[2] = 0.5f * t * (1.0f + (t * (4.0f - (3.0f * t))));
                weight[3] = 0.5f * t * t * (t - 1.0f);
            }
            for (j = 0; j < 4; j++) {
                s32 row = WrapPoint((y / scale) + j - 1, material->height, material->modeT) * material->width;

                for (i = 0; i < 4; i++) {
                    near[j][i] = sSource[row + WrapPoint((x / scale) + i - 1, material->width, material->modeS)];
                }
            }
            for (c = 0; c < 3; c++) {
                f32 value = 0.0f;
                f32 low = 1.0f;
                f32 high = 0.0f;
                f32 middle;

                for (j = 0; j < 4; j++) {
                    for (i = 0; i < 4; i++) {
                        value += near[j][i][c] * weightX[i] * weightY[j];
                    }
                }
                for (j = 1; j < 3; j++) {
                    for (i = 1; i < 3; i++) {
                        low = MIN(low, near[j][i][c]);
                        high = MAX(high, near[j][i][c]);
                    }
                }
                middle = (low + high) * 0.5f;
                value = CLAMP(middle + ((value - middle) * 1.6f), low, high);
                if (material->kind == FOLK_FRIZZ) {
                    value += (sAverage[c] - value) * 0.55f; // It was a pattern of yellow and black.
                }
                // Dark things keep their color.
                value += lift * MIN(value * 2.5f, 1.0f);
                color[c] = CLAMP(value, 0.0f, 1.0f);
            }
            if (material->fmt == G_IM_FMT_I) {
                pixels[(y * width) + x] = (u8)(color[0] * 255.0f);
            } else {
                ((u16*)pixels)[(y * width) + x] = ((u16)((color[0] * 31.0f) + 0.5f) << 11) | ((u16)((color[1] * 31.0f) + 0.5f) << 6) |
                                                 ((u16)((color[2] * 31.0f) + 0.5f) << 1) | 1;
            }
        }
    }
}

// Those that are too small to be made larger
typedef struct {
    s16 objectId;
    u16 texture;
    u8 kind;
    u8 skinPoint; // The point of the old picture that has the color of the skin
    FaceColors colors; // The skin and the hair are those of the old picture.
    u16 commands[2]; // If only these parts get it, and not everything else with the same picture
} Painting;

static Painting sPaintings[] = {
    { OBJECT_CNE, 0x3FC, PAINT_FACE, 126, { .shine = { 0.62f, 0.42f, 0.24f }, .brow = { 0.17f, 0.10f, 0.07f }, .smile = 0.42f } },
    { OBJECT_CNE, 0x3BC, PAINT_HAIRLINE, 56, { .shine = { 0.62f, 0.42f, 0.24f } } },
    { OBJECT_CNE, 0x33C, PAINT_HAIR, 0, { .shine = { 0.62f, 0.42f, 0.24f } } },
    { OBJECT_CNE, 0x23D0, PAINT_FACE, 126, { .shine = { 1.0f, 0.90f, 0.50f }, .brow = { 0.36f, 0.17f, 0.07f }, .smile = 0.05f } },
    { OBJECT_CNE, 0x24D0, PAINT_HAIRLINE, 56, { .shine = { 1.0f, 0.90f, 0.50f } } },
    { OBJECT_CNE, 0x37C, PAINT_HAND, 0, { .shine = { 0.80f, 0.20f, 0.20f } }, { 0x1920, 0x1660 } },
    { OBJECT_BOB, 0x1FC8, PAINT_HAND, 0, { .shine = { 0.72f, 0.10f, 0.16f } }, { 0x4398, 0x3FF0 } },
    { OBJECT_AHG, 0x780, PAINT_HAND, 48, { .shine = { 1.0f, 0.88f, 0.76f } }, { 0x3860, 0x3488 } },
    { OBJECT_BOJ, 0x65B0, PAINT_HAND, 8, { .shine = { 1.0f, 0.90f, 0.72f } }, { 0x8B58, 0x8800 } },
};

static Painting* FindPainting(s16 objectId, u32 texture, u32 command) {
    s32 i;

    for (i = 0; i < ARRAY_COUNT(sPaintings); i++) {
        if ((sPaintings[i].objectId == objectId) && (sPaintings[i].texture == texture) &&
            ((sPaintings[i].commands[0] == 0) || (sPaintings[i].commands[0] == command) || (sPaintings[i].commands[1] == command))) {
            return &sPaintings[i];
        }
    }
    return NULL;
}

static void Paint(Painting* painting, FolkMaterial* material, s32 scale, u16* pixels) {
    s32 width = material->width * scale;
    s32 height = material->height * scale;
    // The fine texture on top of it takes this away again.
    f32 lift = ((width * height * 2) > HALF_TMEM) ? 0.0f : sLift[material->kind];
    f32 points = (painting->kind == PAINT_FACE) ? scale : (width / 8.0f);
    f32* skin = sSource[painting->skinPoint];
    f32* hair = (painting->kind == PAINT_HAIR) ? sAverage : sSource[7];
    f32 light = (hair[0] < 0.5f) ? 1.55f : 1.0f; // The strands are darker than that, but it was almost black already.
    s32 x;
    s32 y;
    s32 c;

    for (c = 0; c < 3; c++) {
        painting->colors.skin[c] = skin[c];
        painting->colors.hair[c] = hair[c] * light;
    }
    for (y = 0; y < height; y++) {
        for (x = 0; x < width; x++) {
            f32 color[3];
            s32 rgb[3];

            FolkFaces_Paint(painting->kind, &painting->colors, (x + 0.5f) / points, (y + 0.5f) / points, color);
            for (c = 0; c < 3; c++) {
                color[c] += lift * MIN(color[c] * 2.5f, 1.0f);
                rgb[c] = (s32)((CLAMP(color[c], 0.0f, 1.0f) * 31.0f) + 0.5f);
            }
            // The last line of the largest ones is kept black, see MakeCommands.
            pixels[(y * width) + x] =
                (((width * height * 2) > HALF_TMEM) && (y == (height - 1))) ? 0 : ((rgb[0] << 11) | (rgb[1] << 6) | (rgb[2] << 1) | 1);
        }
    }
}

// The ears of one of them showed a part of her mouth.
static void FixEars(u8* object) {
    s32 i;

    for (i = 0; i < 6; i++) {
        s16* vertex = (s16*)&object[0x2550 + (i * 0x10)];

        vertex[4] = (s16)(6.5f * 32.0f);
        vertex[5] = (s16)(14.5f * 32.0f);
    }
}

static Image* GetImage(s32 model, u8* object, FolkMaterial* material, u32 texture) {
    s32 size;
    s32 i;
    Image* image;
    Painting* painting = FindPainting(sModels[model].objectId, texture, material->command);

    for (i = 0; i < sImageCount; i++) {
        if ((sImages[i].model == model) && (sImages[i].texture == texture) && (sImages[i].painting == painting)) {
            return &sImages[i];
        }
    }
    if (sImageCount >= MAX_IMAGES) {
        return NULL;
    }
    image = &sImages[sImageCount];
    image->scale = (painting != NULL) ? (32 / material->width) : GetScale(material);
    size = material->width * material->height * image->scale * image->scale * ((material->fmt == G_IM_FMT_I) ? 1 : 2);
    if ((sPoolUsed + size) > POOL_SIZE) {
        return NULL;
    }
    image->model = model;
    image->texture = texture;
    image->painting = painting;
    image->pixels = &sPool[sPoolUsed];
    sPoolUsed += (size + 7) & ~7;
    sImageCount++;
    ReadSource(object, material, texture);
    if (painting != NULL) {
        Paint(painting, material, image->scale, (u16*)image->pixels);
    } else {
        Enlarge(material, image->scale, image->pixels);
    }
    return image;
}

static s32 GetMask(s32 size) {
    s32 mask = 0;

    while ((1 << mask) < size) {
        mask++;
    }
    return mask;
}

// Both textures of a part
static s32 MakeCommands(Gfx* gfx, s32 model, u8* object, FolkMaterial* material) {
    s32 fmt = (material->fmt == G_IM_FMT_I) ? G_IM_FMT_I : G_IM_FMT_RGBA;
    s32 bytes = (material->fmt == G_IM_FMT_I) ? 1 : 2;
    s32 scale;
    s32 width;
    s32 height;
    s32 line;
    s32 shift;
    s32 lastS;
    s32 lastT;
    void* pixels;

    if (material->texture == 0) {
        // The eyes, which are converted already
        scale = (material->siz == G_IM_SIZ_16b) ? 1 : 2;
        pixels = (void*)0x0A000000;
    } else {
        Image* image = GetImage(model, object, material, material->texture);

        if (image == NULL) {
            return false;
        }
        scale = image->scale;
        pixels = image->pixels;
    }
    width = material->width * scale;
    height = material->height * scale;
    line = (width * bytes) / 8;
    shift = (scale == 1) ? 0 : (scale == 2) ? 15 : 14;
    // The last point that existed before
    lastS = (material->modeS & 2) ? ((material->width - 1) * scale) : (width - 1);
    lastT = (material->modeT & 2) ? ((material->height - 1) * scale) : (height - 1);

    gDPSetTextureImage(gfx++, fmt, G_IM_SIZ_16b, 1, pixels);
    gDPSetTile(gfx++, fmt, G_IM_SIZ_16b, 0, 0, G_TX_LOADTILE, 0, 0, 0, 0, 0, 0, 0);
    gDPLoadSync(gfx++);
    gDPLoadBlock(gfx++, G_TX_LOADTILE, 0, 0, ((width * height * bytes) / 2) - 1, (2048 + line - 1) / line);
    gDPPipeSync(gfx++);
    gDPSetTile(gfx++, fmt, (bytes == 1) ? G_IM_SIZ_8b : G_IM_SIZ_16b, line, 0, G_TX_RENDERTILE, 0, material->modeT, GetMask(height),
               shift, material->modeS, GetMask(width), shift);
    if ((width * height * bytes) > HALF_TMEM) {
        // There is no room for a fine one, so the second texture is a single black point from the last line, which isn't shown.
        gDPSetTileSize(gfx++, G_TX_RENDERTILE, 0, 0, lastS << 2, (height - 2) << 2);
        gDPSetTile(gfx++, G_IM_FMT_I, G_IM_SIZ_8b, line, (height - 1) * line, 1, 0, G_TX_CLAMP, 0, 0, G_TX_CLAMP, 0, 0);
        gDPSetTileSize(gfx++, 1, 0, 0, 0, 0);
        gSPEndDisplayList(gfx++);
        return true;
    }
    gDPSetTileSize(gfx++, G_TX_RENDERTILE, 0, 0, lastS << 2, lastT << 2);

    gDPSetTextureImage(gfx++, G_IM_FMT_I, G_IM_SIZ_16b, 1, sFine[material->kind]);
    gDPSetTile(gfx++, G_IM_FMT_I, G_IM_SIZ_16b, 0, FINE_TMEM, G_TX_LOADTILE, 0, 0, 0, 0, 0, 0, 0);
    gDPLoadSync(gfx++);
    gDPLoadBlock(gfx++, G_TX_LOADTILE, 0, 0, ((FINE_WIDTH * FINE_HEIGHT) / 2) - 1, 2048 / (FINE_WIDTH / 8));
    gDPPipeSync(gfx++);
    gDPSetTile(gfx++, G_IM_FMT_I, G_IM_SIZ_8b, FINE_WIDTH / 8, FINE_TMEM, 1, 0, G_TX_WRAP, GetMask(FINE_HEIGHT), material->shiftT,
               G_TX_WRAP, GetMask(FINE_WIDTH), material->shiftS);
    gDPSetTileSize(gfx++, 1, 0, 0, (FINE_WIDTH - 1) << 2, (FINE_HEIGHT - 1) << 2);
    gSPEndDisplayList(gfx++);
    return true;
}

static void Build(s32 index, u8* object) {
    FolkModel* model = &sModels[index];
    s32 first = 0;
    s32 i;

    if (!sHasFine) {
        MakeFine();
    }
    for (i = 0; i < index; i++) {
        first += sModels[i].materialCount;
    }
    sFirstCommands[index] = first;
    if ((first + model->materialCount) > MAX_MATERIALS) {
        return;
    }
    for (i = 0; i < ARRAY_COUNT(model->eyes); i++) {
        s32 j;

        for (j = 0; (model->eyes[i] != 0) && (j < model->materialCount); j++) {
            if (model->materials[j].texture == 0) {
                if (GetImage(index, object, &model->materials[j], model->eyes[i]) == NULL) {
                    return;
                }
                break;
            }
        }
    }
    for (i = 0; i < model->materialCount; i++) {
        if (!MakeCommands(sCommands[first + i], index, object, &model->materials[i])) {
            return;
        }
    }
    sIsReady[index] = true;
}

// Has to be called before every drawing, since the area may have loaded the model again. Usually there is nothing to do.
void FolkTextures_Apply(s16 objectId, u8* object) {
    s32 index;
    s32 i;
    FolkModel* model;

    for (index = 0; index < ARRAY_COUNT(sModels); index++) {
        if (sModels[index].objectId == objectId) {
            break;
        }
    }
    if (index >= ARRAY_COUNT(sModels)) {
        return;
    }
    model = &sModels[index];
    if (((Gfx*)&object[model->materials[0].command])->words.w0 != 0xFD000000U + (model->materials[0].fmt << 21) + (2 << 19)) {
        return; // Done already
    }
    if (!sIsReady[index]) {
        Build(index, object);
        if (!sIsReady[index]) {
            return;
        }
    }
    if (objectId == OBJECT_CNE) {
        FixEars(object);
    }
    FolkHands_Apply(objectId, object, ((objectId == OBJECT_BOB) || (objectId == OBJECT_AHG)) ? 2.0f : 1.0f);
    for (i = 0; i < model->materialCount; i++) {
        Gfx* gfx = (Gfx*)&object[model->materials[i].command];
        s32 j;

        gSPDisplayList(&gfx[0], sCommands[sFirstCommands[index] + i]);
        for (j = 1; j < 8; j++) {
            // The size is often set twice.
            if ((j < 7) || ((gfx[j].words.w0 >> 24) == G_SETTILESIZE)) {
                gDPPipeSync(&gfx[j]);
            }
        }
    }
    for (i = 0; i < model->listCount; i++) {
        Gfx* gfx = (Gfx*)&object[model->lists[i]];

        for (; (gfx->words.w0 >> 24) != G_ENDDL; gfx++) {
            switch (gfx->words.w0 >> 24) {
                case G_SETCOMBINE:
                    // The first step was texture * light, and becomes (texture - fine texture) * light.
                    if ((gfx->words.w1 >> 28) == 0xF) {
                        gfx->words.w1 = (gfx->words.w1 & 0x0FFFFFFF) | ((u32)G_CCMUX_TEXEL1 << 28);
                    }
                    break;
                case G_SETOTHERMODE_H:
                    if ((gfx->words.w0 & 0xFFFFFF) == 0x001001) {
                        gfx->words.w1 = G_TT_NONE;
                    }
                    break;
                case G_LOADTLUT:
                    gDPPipeSync(gfx); // Would overwrite the second texture
                    break;
            }
        }
    }
}

// The eyes in the format that the changed model expects. NULL if they are still the original ones.
void* FolkTextures_GetEyes(s16 objectId, u16 offset) {
    s32 i;

    for (i = 0; i < sImageCount; i++) {
        Image* image = &sImages[i];

        if ((image->texture == offset) && (sModels[image->model].objectId == objectId) && sIsReady[image->model]) {
            return image->pixels;
        }
    }
    return NULL;
}
