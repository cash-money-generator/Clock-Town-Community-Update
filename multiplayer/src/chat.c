#include "modding.h"
#include "global.h"
#include "recompconfig.h"
#include "chat.h"
#include "looks.h"
#include "share.h"
#include "rt64_extended_gbi.h"

// Messages between the players, at the left edge of the screen, above the rupees. T opens it.

RECOMP_IMPORT(".", s32 chat_take(void));
RECOMP_IMPORT(".", void chat_type(s32 isTyping));
RECOMP_IMPORT(".", s32 chat_blocks(void));

#define KEY_OPEN 1

// In units of the letters, which are 8 of them wide. They are drawn at three quarters of that.
#define SMALL(units) (((units) * 3) / 4)
#define LEFT 8
#define ROW 12
#define ROWS 10
#define TOP 111 // On the screen, from here on down to 212
#define LETTERS 34 // In a row
#define STAY 240   // Ticks that a message stays
#define FADE 20

typedef struct {
    char text[LETTERS + 1];
    u8 nameSize; // That many letters in the color of who said it
    u8 isNote;
    Color_RGBA8 color;
    s16 age;
} Line;

static Line sLines[ROWS]; // The last one is the newest
static char sText[CHAT_MAX + 1];
static s16 sSize;
static u8 sIsTyping;
static u16 sBlink;
static void (*sOnKey)(s32 key);
static Gfx sDraw[2][3200]; // 6 for each letter with its shadow

static Line* AddLine(void) {
    Line* line;
    s32 i;

    for (i = 0; i < (ROWS - 1); i++) {
        sLines[i] = sLines[i + 1];
    }
    line = &sLines[ROWS - 1];
    bzero(line, sizeof(*line));
    return line;
}

static void Say(const char* name, s32 color, const char* between, const char* text, s32 isNote) {
    Line* line = AddLine();
    s32 size = 0;

    line->isNote = isNote;
    line->color = Looks_GetTextColor(color);
    while (*name != 0) {
        line->text[size++] = *name++;
    }
    line->nameSize = size;
    while (*between != 0) {
        line->text[size++] = *between++;
    }
    while (*text != 0) {
        // A word that doesn't fit goes to the next row, unless it's longer than a row.
        s32 word = 0;

        while ((text[word] != 0) && (text[word] != ' ')) {
            word++;
        }
        if ((size >= LETTERS) || ((size > 2) && ((size + word) > LETTERS) && (word < (LETTERS - 2)))) {
            line = AddLine();
            line->isNote = isNote;
            line->text[0] = line->text[1] = ' ';
            size = 2;
            if (*text == ' ') {
                text++;
                continue;
            }
        }
        do {
            line->text[size++] = *text++;
        } while ((*text != 0) && (*text != ' ') && (size < LETTERS));
        if ((*text == ' ') && (size < LETTERS)) {
            line->text[size++] = *text++;
        }
    }
}

void Chat_Announce(s32 who, const char* what) {
    Say(gLooks[who].name, gLooks[who].color, " ", what, true);
}

static void SendText(s32 isConnected) {
    static u32 sWords[CHAT_WORDS];
    s32 i;

    while ((sSize > 0) && (sText[sSize - 1] == ' ')) {
        sSize--;
    }
    sText[sSize] = 0;
    if (sSize == 0) {
        return;
    }
    Say(gLooks[OWN_LOOK].name, gLooks[OWN_LOOK].color, ": ", sText, false);
    if (!isConnected) {
        Say("", 0, "", "Nobody else is here", true);
        return;
    }
    bzero(sWords, sizeof(sWords));
    for (i = 0; i < sSize; i++) {
        sWords[i / 4] |= (u32)(u8)sText[i] << (24 - ((i % 4) * 8));
    }
    Share_SendChat(sWords, (sSize + 3) / 4);
}

void Chat_OnEvent(u32* words, s32 size, s32 who) {
    static char sOther[CHAT_MAX + 1];
    s32 i;

    for (i = 0; (i < (size * 4)) && (i < CHAT_MAX); i++) {
        sOther[i] = words[i / 4] >> (24 - ((i % 4) * 8));
        if (sOther[i] == 0) {
            break;
        }
        if ((sOther[i] < ' ') || (sOther[i] >= 127)) {
            sOther[i] = '?';
        }
    }
    sOther[i] = 0;
    if (recomp_get_config_u32("chat") == 0) {
        Say(gLooks[who].name, gLooks[who].color, ": ", sOther, false);
        Audio_PlaySfx(NA_SE_SY_CURSOR);
    }
}

static void SetTyping(s32 isTyping) {
    sIsTyping = isTyping;
    sSize = 0;
    sBlink = 0;
    chat_type(isTyping);
}

void Chat_TypeInto(void (*onKey)(s32 key)) {
    sOnKey = onKey;
    chat_type((onKey != NULL) ? 2 : 0);
}

void Chat_Update(PlayState* play, s32 canOpen, s32 isConnected) {
    s32 key;
    s32 i;

    for (i = 0; i < ROWS; i++) {
        if (sLines[i].age <= STAY) {
            sLines[i].age++;
        }
    }
    sBlink++;
    while ((key = chat_take()) != 0) {
        if (sOnKey != NULL) {
            void (*onKey)(s32 key) = sOnKey;

            if ((key == KEY_ENTER) || (key == KEY_ESCAPE)) {
                sOnKey = NULL;
            }
            if (key != KEY_OPEN) {
                onKey(key);
            }
        } else if (key == KEY_OPEN) {
            if (!sIsTyping && canOpen && (recomp_get_config_u32("chat") == 0)) {
                SetTyping(true);
            }
        } else if (!sIsTyping) {
            // Too late
        } else if (key == KEY_ENTER) {
            SendText(isConnected);
            SetTyping(false);
        } else if (key == KEY_ESCAPE) {
            SetTyping(false);
        } else if (key == KEY_BACKSPACE) {
            sSize = MAX(sSize - 1, 0);
        } else if ((sSize < CHAT_MAX) && ((key != ' ') || (sSize > 0))) {
            sText[sSize++] = key;
        }
    }
}

// Where a message can't keep its keys away from the game, everything is let go of here, before anything looks at it.
static GameState* sInputOf;

RECOMP_HOOK("GameState_GetInput") void Chat_BeforeInput(GameState* gameState) {
    sInputOf = gameState;
}

RECOMP_HOOK_RETURN("GameState_GetInput") void Chat_AfterInput(void) {
    if (chat_blocks()) {
        bzero(&sInputOf->input[0].cur, sizeof(sInputOf->input[0].cur));
        bzero(&sInputOf->input[0].press, sizeof(sInputOf->input[0].press));
        bzero(&sInputOf->input[0].rel, sizeof(sInputOf->input[0].rel));
    }
}

s32 Chat_IsTyping(void) {
    return sIsTyping;
}

static s32 IsShown(Line* line) {
    return (line->text[0] != 0) && (sIsTyping || (line->age < STAY));
}

static u32 ToSmall(u32 at) {
    return (SMALL(at) + 2) & ~3; // Whole dots, or else parts of the letters end up in the wrong place
}

// The letters always come in one size, so this makes them smaller and puts them in their place.
static void Shrink(Gfx* gfx, Gfx* end) {
    for (; gfx < end; gfx++) {
        if ((gfx->words.w0 >> 24) == G_TEXRECT) {
            u32 to = gfx->words.w0;
            u32 from = gfx->words.w1;

            gfx->words.w0 = (to & 0xFF000000) | (ToSmall((to >> 12) & 0xFFF) << 12) | (ToSmall(to & 0xFFF) + (TOP * 4));
            gfx->words.w1 = (from & 0xFF000000) | (ToSmall((from >> 12) & 0xFFF) << 12) | (ToSmall(from & 0xFFF) + (TOP * 4));
            gfx[2].words.w1 = 0x05550555; // A third more of the picture for each dot
            gfx += 2;
        }
    }
}

void Chat_Draw(PlayState* play) {
    GraphicsContext* gfxCtx = play->state.gfxCtx;
    Gfx* text = sDraw[gfxCtx->gfxPoolIdx & 1];
    GfxPrint printer;
    s32 hasAny = sIsTyping;
    s32 row = 0;
    s32 i;

    for (i = 0; i < ROWS; i++) {
        hasAny |= IsShown(&sLines[i]);
        row += !IsShown(&sLines[i]); // The newest one is always at the bottom.
    }
    if (!hasAny) {
        return;
    }
    GfxPrint_Init(&printer);
    GfxPrint_Open(&printer, text);
    for (i = 0; i < ROWS; i++) {
        Line* line = &sLines[i];
        s32 alpha = sIsTyping ? 255 : (CLAMP(STAY - line->age, 0, FADE) * 255) / FADE;
        s32 letter;

        if (!IsShown(line)) {
            continue;
        }
        GfxPrint_SetPosPx(&printer, LEFT, row++ * ROW);
        GfxPrint_SetColor(&printer, line->color.r, line->color.g, line->color.b, alpha);
        for (letter = 0; line->text[letter] != 0; letter++) {
            if (letter == line->nameSize) {
                s32 bright = line->isNote ? 170 : 255;

                GfxPrint_SetColor(&printer, bright, bright, bright, alpha);
            }
            GfxPrint_Printf(&printer, "%c", line->text[letter]);
        }
    }
    if (sIsTyping) {
        s32 from = MAX(sSize - (LETTERS - 3), 0); // The end of a long one stays in view.

        sText[sSize] = 0;
        GfxPrint_SetPosPx(&printer, LEFT, (ROWS * ROW) + 4);
        GfxPrint_SetColor(&printer, 255, 220, 90, 255);
        GfxPrint_Printf(&printer, "> ");
        GfxPrint_SetColor(&printer, 255, 255, 255, 255);
        GfxPrint_Printf(&printer, "%s%s", &sText[from], ((sBlink % 20) < 12) ? "_" : "");
    }
    text = GfxPrint_Close(&printer);
    GfxPrint_Destroy(&printer);
    Shrink(sDraw[gfxCtx->gfxPoolIdx & 1], text);
    gSPEndDisplayList(text++);

    OPEN_DISPS(gfxCtx);
    Gfx_SetupDL39_Overlay(gfxCtx);
    // From the real edge, also on a wide screen
    gEXPushScissor(OVERLAY_DISP++);
    gEXSetScissorAlign(OVERLAY_DISP++, G_EX_ORIGIN_LEFT, G_EX_ORIGIN_RIGHT, 0, 0, -SCREEN_WIDTH, 0, 0, 0, SCREEN_WIDTH,
                       SCREEN_HEIGHT);
    gDPSetScissor(OVERLAY_DISP++, G_SC_NON_INTERLACE, 0, 0, SCREEN_WIDTH, SCREEN_HEIGHT);
    gEXSetRectAlign(OVERLAY_DISP++, G_EX_ORIGIN_LEFT, G_EX_ORIGIN_LEFT, 0, 0, 0, 0);
    if (sIsTyping) {
        gDPSetCombineMode(OVERLAY_DISP++, G_CC_PRIMITIVE, G_CC_PRIMITIVE);
        gDPSetPrimColor(OVERLAY_DISP++, 0, 0, 14, 14, 24, 170);
        gDPFillRectangle(OVERLAY_DISP++, 2, TOP + SMALL(ROWS * ROW), 210, TOP + SMALL((ROWS * ROW) + 14));
        gDPPipeSync(OVERLAY_DISP++);
    }
    gSPDisplayList(OVERLAY_DISP++, sDraw[gfxCtx->gfxPoolIdx & 1]);
    gDPPipeSync(OVERLAY_DISP++);
    gEXSetRectAlign(OVERLAY_DISP++, G_EX_ORIGIN_NONE, G_EX_ORIGIN_NONE, 0, 0, 0, 0);
    gEXSetScissorAlign(OVERLAY_DISP++, G_EX_ORIGIN_NONE, G_EX_ORIGIN_NONE, 0, 0, 0, 0, 0, 0, SCREEN_WIDTH, SCREEN_HEIGHT);
    gEXPopScissor(OVERLAY_DISP++);
    CLOSE_DISPS(gfxCtx);
}
