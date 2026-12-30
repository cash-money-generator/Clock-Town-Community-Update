#include "modding.h"
#include "global.h"
#include "recompconfig.h"
#include "recomputils.h"
#include "segment_symbols.h"
#include "looks.h"
#include "share.h"
#include "chat.h"

extern f32 sNESFontWidths[];

RECOMP_IMPORT(".", s32 coop_keep(const unsigned char* savePath, u32* words, s32 size, s32 isWriting));

// The colors of the clothes, and the names over their heads.

typedef struct {
    u8 cloth[3]; // Instead of the green of the tunic
    u8 text[3];
} ColorSet;

// In the order of the setting
static const ColorSet sColors[] = {
    { { 30, 105, 27 }, { 110, 235, 100 } },   // Green
    { { 25, 60, 175 }, { 120, 170, 255 } },   // Blue
    { { 165, 22, 22 }, { 255, 105, 90 } },    // Red
    { { 95, 35, 155 }, { 195, 130, 255 } },   // Purple
    { { 180, 145, 20 }, { 255, 230, 90 } },   // Yellow
    { { 185, 80, 15 }, { 255, 165, 65 } },    // Orange
    { { 195, 75, 125 }, { 255, 160, 205 } },  // Pink
    { { 45, 145, 180 }, { 125, 225, 255 } },  // Light blue
    { { 195, 195, 190 }, { 255, 255, 255 } }, // White
    { { 28, 28, 33 }, { 165, 165, 178 } },    // Black
};

const s32 gColorCount = ARRAY_COUNT(sColors);

typedef struct {
    s8 form;
    u16 count; // Pixels, or 0 for every plain green
    u32 offset;
} GreenPart;

static const GreenPart sParts[] = {
    { PLAYER_FORM_HUMAN, 0, 0 },         { PLAYER_FORM_HUMAN, 68, 0xDA80 }, { PLAYER_FORM_HUMAN, 128, 0x5400 },
    { PLAYER_FORM_GORON, 64, 0x2700 },   { PLAYER_FORM_GORON, 128, 0x2780 }, { PLAYER_FORM_GORON, 128, 0xCEB8 },
    { PLAYER_FORM_DEKU, 64, 0x9068 },       { PLAYER_FORM_DEKU, 256, 0x3EB0 }, { PLAYER_FORM_ZORA, 256, 0x5000 },
    { PLAYER_FORM_ZORA, 256, 0xC578 },
};

#define GREEN 105 // How bright the tunic is
#define TUNIC_COLOR 0x1E691BFF
#define OBJECT_WORDS (0x1E400 / 4)

typedef struct {
    u32 words[OBJECT_WORDS];
    s8 form;
    u8 color;
    u8 isLoaded;
} Clothes;

static Clothes sClothes[MAX_PLAYERS + 1] __attribute__((aligned(16)));

Look gLooks[MAX_PLAYERS + 1];

static u32 Mix(u32 color, s32 part, s32 green, s32 max) {
    s32 value = (sColors[color].cloth[part] * green) / GREEN;

    return MIN(value, max);
}

static void Dye(Clothes* clothes, const GreenPart* part, s32 size) {
    s32 color = clothes->color;
    s32 i;

    if (part->count == 0) {
        for (i = 0; i < (size / 4) - 1; i += 2) {
            if (((clothes->words[i] >> 24) == G_SETPRIMCOLOR) && (clothes->words[i + 1] == TUNIC_COLOR)) {
                clothes->words[i + 1] = (Mix(color, 0, GREEN, 255) << 24) | (Mix(color, 1, GREEN, 255) << 16) |
                                        (Mix(color, 2, GREEN, 255) << 8) | 0xFF;
            }
        }
        return;
    }
    for (i = 0; i < part->count; i++) {
        u16* pixel = (u16*)((u8*)clothes->words + part->offset) + i;
        s32 r = (*pixel >> 11) & 31;
        s32 g = (*pixel >> 6) & 31;
        s32 b = (*pixel >> 1) & 31;

        if ((g * 2) > (MAX(r, b) * 3)) { // Skin and leaves are never that green.
            *pixel = (Mix(color, 0, g * 8, 255) >> 3 << 11) | (Mix(color, 1, g * 8, 255) >> 3 << 6) |
                     (Mix(color, 2, g * 8, 255) >> 3 << 1) | (*pixel & 1);
        }
    }
}

static void DyeAll(Clothes* clothes, s32 size) {
    s32 i;

    for (i = 0; (i < ARRAY_COUNT(sParts)) && (clothes->color != 0); i++) {
        if (sParts[i].form == clothes->form) {
            Dye(clothes, &sParts[i], size);
        }
    }
}

// The other one doesn't need the game's own place for models, which is full in some areas.
s32 Looks_WearBody(PlayState* play, s32 who, s32 form) {
    Clothes* clothes = &sClothes[who];
    s16 id = gPlayerFormObjectIds[form];
    s32 size = gObjectTable[id].vromEnd - gObjectTable[id].vromStart;

    if (size > (OBJECT_WORDS * 4)) {
        return false;
    }
    if (!clothes->isLoaded || (clothes->form != form) || (clothes->color != gLooks[who].color)) {
        clothes->isLoaded = true;
        clothes->form = form;
        clothes->color = gLooks[who].color;
        DmaMgr_RequestSync(clothes->words, gObjectTable[id].vromStart, size);
        DyeAll(clothes, size);
    }
    OPEN_DISPS(play->state.gfxCtx);
    gSegments[0x06] = OS_K0_TO_PHYSICAL(clothes->words);
    gSPSegment(POLY_OPA_DISP++, 0x06, clothes->words);
    gSPSegment(POLY_XLU_DISP++, 0x06, clothes->words);
    CLOSE_DISPS(play->state.gfxCtx);
    return true;
}

static void Dress(PlayState* play, Actor* actor) {
    const s32 who = OWN_LOOK;
    Clothes* clothes = &sClothes[who];
    s32 form = ((Player*)actor)->transformation;
    s32 slot = actor->objectSlot;
    s16 id;
    s32 size;
    s32 i;
    u32* from;

    if ((gLooks[who].color == 0) || (gLooks[who].color >= ARRAY_COUNT(sColors)) || (form < 0) || (form >= PLAYER_FORM_MAX) ||
        (slot <= OBJECT_SLOT_NONE) || (slot >= play->objectCtx.numEntries)) {
        return;
    }
    for (i = 0; (i < ARRAY_COUNT(sParts)) && (sParts[i].form != form); i++) {}
    id = gPlayerFormObjectIds[form];
    size = gObjectTable[id].vromEnd - gObjectTable[id].vromStart;
    if ((i == ARRAY_COUNT(sParts)) || (play->objectCtx.slots[slot].id != id) || (size > (OBJECT_WORDS * 4)) ||
        !Object_IsLoaded(&play->objectCtx, slot)) {
        return;
    }
    if (!clothes->isLoaded || (clothes->form != form) || (clothes->color != gLooks[who].color)) {
        clothes->isLoaded = true;
        clothes->form = form;
        clothes->color = gLooks[who].color;
        from = play->objectCtx.slots[slot].segment;
        for (i = 0; i < (size / 4); i++) {
            clothes->words[i] = from[i];
        }
        DyeAll(clothes, size);
    }
    OPEN_DISPS(play->state.gfxCtx);
    gSegments[0x06] = OS_K0_TO_PHYSICAL(clothes->words);
    gSPSegment(POLY_OPA_DISP++, 0x06, clothes->words);
    gSPSegment(POLY_XLU_DISP++, 0x06, clothes->words);
    CLOSE_DISPS(play->state.gfxCtx);
}

RECOMP_HOOK("Player_Draw") void Looks_BeforePlayerDraw(Actor* thisx, PlayState* play) {
    if (thisx == &GET_PLAYER(play)->actor) {
        Dress(play, thisx);
    }
}

// ---- Names ----

#define GLYPH_SIZE 128 // 16 by 16, 4 bits each

static u8 sGlyphs[96][GLYPH_SIZE] __attribute__((aligned(16)));
static u8 sHasGlyph[96];

static void DrawText(PlayState* play, const char* text, f32 left, f32 offset, Color_RGBA8 color) {
    GraphicsContext* gfxCtx = play->state.gfxCtx;
    s32 i;

    OPEN_DISPS(gfxCtx);
    gDPPipeSync(POLY_XLU_DISP++);
    gDPSetPrimColor(POLY_XLU_DISP++, 0, 0, color.r, color.g, color.b, color.a);
    for (i = 0; text[i] != 0; i++) {
        s32 letter = text[i] - ' ';
        s16 x = left + offset;
        s16 y = 16.0f - offset;
        Vtx* vtx;

        if (!sHasGlyph[letter]) {
            sHasGlyph[letter] = true;
            DmaMgr_RequestSync(sGlyphs[letter], SEGMENT_ROM_START(nes_font_static) + (letter * GLYPH_SIZE), GLYPH_SIZE);
        }
        vtx = GRAPH_ALLOC(gfxCtx, 4 * sizeof(Vtx));
        vtx[0] = (Vtx)VTX(x, y, 0, 0, 0, 255, 255, 255, 255);
        vtx[1] = (Vtx)VTX(x + 16, y, 0, 16 << 5, 0, 255, 255, 255, 255);
        vtx[2] = (Vtx)VTX(x, y - 16, 0, 0, 16 << 5, 255, 255, 255, 255);
        vtx[3] = (Vtx)VTX(x + 16, y - 16, 0, 16 << 5, 16 << 5, 255, 255, 255, 255);
        gDPLoadTextureBlock_4b(POLY_XLU_DISP++, sGlyphs[letter], G_IM_FMT_I, 16, 16, 0, G_TX_NOMIRROR | G_TX_CLAMP,
                               G_TX_NOMIRROR | G_TX_CLAMP, G_TX_NOMASK, G_TX_NOMASK, G_TX_NOLOD, G_TX_NOLOD);
        gSPVertex(POLY_XLU_DISP++, vtx, 4, 0);
        gSP2Triangles(POLY_XLU_DISP++, 0, 2, 1, 0, 1, 2, 3, 0);
        left += sNESFontWidths[letter];
    }
    CLOSE_DISPS(gfxCtx);
}

void Looks_DrawName(PlayState* play, Vec3f* head, s32 who) {
    const char* name = gLooks[who].name;
    Color_RGBA8 shadow = { 0, 0, 0, 190 };
    f32 width = 0.0f;
    f32 scale;
    s32 i;

    if ((recomp_get_config_u32("show_names") != 0) || (name[0] == 0)) {
        return;
    }
    for (i = 0; name[i] != 0; i++) {
        width += sNESFontWidths[name[i] - ' '];
    }
    // A bit bigger from far away, so that it can still be read.
    scale = Math_Vec3f_DistXYZ(head, &GET_ACTIVE_CAM(play)->eye) / 480.0f;
    scale = CLAMP(scale, 0.45f, 2.2f);

    OPEN_DISPS(play->state.gfxCtx);
    Gfx_SetupDL25_Xlu(play->state.gfxCtx);
    Matrix_Translate(head->x, head->y, head->z, MTXMODE_NEW);
    Matrix_ReplaceRotation(&play->billboardMtxF);
    Matrix_Scale(scale, scale, scale, MTXMODE_APPLY);
    gSPMatrix(POLY_XLU_DISP++, Matrix_Finalize(play->state.gfxCtx), G_MTX_NOPUSH | G_MTX_LOAD | G_MTX_MODELVIEW);
    gSPClearGeometryMode(POLY_XLU_DISP++, G_LIGHTING | G_CULL_BOTH | G_FOG | G_TEXTURE_GEN);
    gSPTexture(POLY_XLU_DISP++, 0xFFFF, 0xFFFF, 0, G_TX_RENDERTILE, G_ON);
    gDPSetCombineLERP(POLY_XLU_DISP++, 0, 0, 0, PRIMITIVE, TEXEL0, 0, PRIMITIVE, 0, 0, 0, 0, COMBINED, 0, 0, 0,
                      COMBINED);
    gDPSetRenderMode(POLY_XLU_DISP++, G_RM_PASS, G_RM_AA_ZB_XLU_SURF2);
    CLOSE_DISPS(play->state.gfxCtx);
    DrawText(play, name, width * -0.5f, 1.0f, shadow);
    DrawText(play, name, width * -0.5f, 0.0f, Looks_GetTextColor(gLooks[who].color));
}

Color_RGBA8 Looks_GetTextColor(s32 color) {
    const u8* text = sColors[(color < (s32)ARRAY_COUNT(sColors)) ? color : 0].text;
    Color_RGBA8 result = { text[0], text[1], text[2], 255 };

    return result;
}

Color_RGBA8 Looks_GetClothColor(s32 color) {
    const u8* cloth = sColors[(color < (s32)ARRAY_COUNT(sColors)) ? color : 0].cloth;
    Color_RGBA8 result = { cloth[0], cloth[1], cloth[2], 255 };

    return result;
}

const char* Looks_GetColorName(s32 color) {
    static const char* sNames[] = { "Green", "Blue", "Red", "Purple", "Yellow", "Orange", "Pink", "Light blue", "White",
                                    "Black" };

    return sNames[(color < (s32)ARRAY_COUNT(sNames)) ? color : 0];
}

// ---- Telling the other one ----

static void SetName(Look* look, const char* name) {
    s32 size = 0;

    while ((*name != 0) && (size < NAME_MAX)) {
        char letter = *name++;

        if ((letter > ' ') && (letter < 127)) {
            look->name[size++] = letter;
        } else if ((letter == ' ') && (size > 0)) {
            look->name[size++] = letter;
        }
    }
    while ((size > 0) && (look->name[size - 1] == ' ')) {
        size--;
    }
    look->name[size] = 0;
}

// ---- Ours ----
// Both the menu and the mod's settings can change it, and whatever was changed last counts. The mod can't change its own
// settings, so what is chosen in the menu is kept apart, together with what the settings were at that moment.

static struct {
    u32 color;
    u32 seenColor;
    u32 seenName;
    char name[NAME_MAX + 4];
} sKept;

static void Keep(s32 isWriting) {
    unsigned char* path = recomp_get_save_file_path();

    if (path != NULL) {
        if (!coop_keep(path, (u32*)&sKept, sizeof(sKept) / 4, isWriting) && !isWriting) {
            bzero(&sKept, sizeof(sKept));
        }
        recomp_free(path);
    }
}

void Looks_Choose(s32 color, const char* name) {
    Look* look = &gLooks[OWN_LOOK];
    s32 i;

    look->color = color;
    if (name != NULL) {
        Look other;

        SetName(&other, name);
        if (other.name[0] != 0) {
            SetName(look, other.name);
        }
    }
    sKept.color = look->color;
    for (i = 0; i <= NAME_MAX; i++) {
        sKept.name[i] = look->name[i];
    }
    Keep(true);
}

static void ReadSettings(Look* look) {
    static Look sSet;
    static u8 sIsLoaded;
    char* name = recomp_get_config_string("player_name");
    u32 color = recomp_get_config_u32("clothes");
    u32 hash = 1;
    s32 i;

    if (!sIsLoaded) {
        sIsLoaded = true;
        Keep(false);
    }
    SetName(&sSet, (name != NULL) ? name : "");
    if (name != NULL) {
        recomp_free_config_string(name);
    }
    if (sSet.name[0] == 0) {
        SetName(&sSet, "Player");
    }
    for (i = 0; sSet.name[i] != 0; i++) {
        hash = (hash * 31) + (u8)sSet.name[i];
    }
    look->color = sKept.color;
    SetName(look, sKept.name);
    if ((hash != sKept.seenName) || (color != sKept.seenColor)) {
        s32 isNewColor = (color != sKept.seenColor) || (sKept.seenName == 0);
        s32 isNewName = hash != sKept.seenName;

        sKept.seenName = hash;
        sKept.seenColor = color;
        Looks_Choose(isNewColor ? color : sKept.color, isNewName ? sSet.name : NULL);
    }
}

void Looks_Update(void) {
    static u32 sTime;
    static u32 sToldSessions[MAX_PLAYERS];
    static Look sAllTold[MAX_PLAYERS];
    static u32 sWords[LOOK_WORDS];
    static u8 sAreThere[MAX_PLAYERS];
    Look* look = &gLooks[OWN_LOOK];
    s32 who;

    if ((sTime++ % 20) == 0) {
        ReadSettings(look);
    }
    for (who = 0; who < MAX_PLAYERS; who++) {
        Look* told = &sAllTold[who];
        u32 session = gPeerInfo[who][INFO_SESSION];
        s32 isSame;
        s32 i;

        if (!IS_THERE(who)) {
            if (sAreThere[who]) {
                Chat_Announce(who, "left");
                sAreThere[who] = false;
                gLooks[who].name[0] = 0;
            }
            sToldSessions[who] = 0;
            continue;
        }
        sAreThere[who] = sAreThere[who] || (gLooks[who].name[0] != 0);
        isSame = (sToldSessions[who] == session) && (told->color == look->color);
        for (i = 0; i <= NAME_MAX; i++) {
            isSame = isSame && (told->name[i] == look->name[i]);
            if (look->name[i] == 0) {
                break;
            }
        }
        if (isSame) {
            continue;
        }
        *told = *look;
        sToldSessions[who] = session;
        bzero(sWords, sizeof(sWords));
        sWords[0] = look->color;
        for (i = 0; look->name[i] != 0; i++) {
            sWords[1 + (i / 4)] |= (u32)(u8)look->name[i] << (24 - ((i % 4) * 8));
        }
        gSendTo = 1u << who;
        Share_SendLook(sWords);
        gSendTo = TO_ALL;
    }
}

void Looks_OnEvent(u32* words, s32 who) {
    static char sName[NAME_MAX + 4];
    s32 isNew = gLooks[who].name[0] == 0;
    s32 i;

    for (i = 0; i < NAME_MAX; i++) {
        sName[i] = words[1 + (i / 4)] >> (24 - ((i % 4) * 8));
    }
    sName[NAME_MAX] = 0;
    gLooks[who].color = (words[0] < ARRAY_COUNT(sColors)) ? words[0] : 0;
    SetName(&gLooks[who], sName);
    if (gLooks[who].name[0] == 0) {
        SetName(&gLooks[who], "Player");
    }
    if (isNew) {
        Chat_Announce(who, "joined");
    }
}
