#include "modding.h"
#include "menu.h"
#include "chat.h"
#include "looks.h"
#include "recomputils.h"
#include "recompconfig.h"
#include "libu64/gfxprint.h"

// Hold L and press R for a menu to host a game or to join one. The game goes on behind it.

RECOMP_IMPORT(".", s32 coop_start(s32 role, u32* target, s32 port, u32* options));
RECOMP_IMPORT(".", s32 coop_load(const unsigned char* savePath, u32* target));
RECOMP_IMPORT(".", void coop_save(const unsigned char* savePath, u32* target));
RECOMP_IMPORT(".", s32 coop_paste(u32* target));
RECOMP_IMPORT(".", s32 coop_copy(void));
RECOMP_IMPORT(".", void coop_code(u32* info));
RECOMP_IMPORT(".", s32 coop_check(u32* letters, s32 isShort));
RECOMP_IMPORT(".", s32 coop_friend(u32* letters));

#define LEFT 46
#define TOP 30
#define RIGHT 274
#define BOTTOM 206
#define TEXT_SIZE 3000
#define DIGITS ((sTarget[TG_KIND] == TG_SHORT) ? SHORT_LETTERS : CODE_LETTERS) // An address has 12 too.
#define HAS_LETTERS ((sTarget[TG_KIND] == TG_CODE) || (sTarget[TG_KIND] == TG_SHORT))

typedef enum { ROW_NAME, ROW_HOST, ROW_WAY, ROW_CODE, ROW_COPY, ROW_JOIN, ROW_TARGET, ROW_PASTE, ROW_STOP, ROW_MAX } MenuRow;
typedef enum {
    NOTE_NONE,
    NOTE_NO_TARGET,
    NOTE_WRONG_CODE,
    NOTE_NOTHING_TO_PASTE,
    NOTE_NEEDS_CODE,
    NOTE_OWN_CODE,
    NOTE_PASTED,
    NOTE_FRIEND,
    NOTE_COPIED,
    NOTE_NOT_COPIED,
} MenuNote;

static u8 sIsOpen;
static u8 sIsSeen;    // The game would let the player pause, so the menu may stay open too.
static u8 sIsWaiting; // For all buttons to be let go
static u8 sIsEditing; // The address or code
static u8 sWantsCopy; // As soon as our own code is there
static u8 sIsLoaded;
static s16 sMapWasOff;
static u8 sNote;
static s8 sRow = ROW_HOST;
static u8 sIsNaming;
static void StopNaming(s32 isKept);
static char sName[NAME_MAX + 1];
static s8 sNameSize;
static s8 sDigit;
static s16 sRepeat;
s32 gRole = ROLE_OFF;
static s32 sPort;
static u32 sOptions[OPT_WORDS];
static u32 sTarget[TG_WORDS];
static u32 sCode[CI_WORDS];
static Gfx sText[2][TEXT_SIZE];

static s32 HasTarget(void) {
    return ((sTarget[TG_KIND] == TG_ADDRESS) && (sTarget[TG_PARTS] != 0)) ||
           (HAS_LETTERS && coop_check(&sTarget[TG_LETTERS], sTarget[TG_KIND] == TG_SHORT));
}

static s32 IsSwapping(void) {
    return (gRole == ROLE_HOST) && (sTarget[TG_WAY] == WAY_SWAP);
}

static void Start(s32 role) {
    char* servers = recomp_get_config_string("lookup_servers");
    char* relay = recomp_get_config_string("relay_server");
    s32 isStarted;

    gRole = role;
    sOptions[OPT_WAY] = sTarget[TG_WAY];
    sOptions[OPT_SERVERS] = (u32)servers;
    sOptions[OPT_RELAY] = (u32)relay;
    isStarted = coop_start(role, sTarget, sPort, sOptions);
    if (servers != NULL) {
        recomp_free_config_string(servers);
    }
    if (relay != NULL) {
        recomp_free_config_string(relay);
    }
    recomp_printf("Multiplayer: role %d, port %d, started %d\n", role, sPort, isStarted);
}

static void SaveTarget(void) {
    unsigned char* path = recomp_get_save_file_path();

    if (path != NULL) {
        coop_save(path, sTarget);
        recomp_free(path);
    }
}

s32 Menu_CanChat(PlayState* play) {
    return !sIsOpen && (gRole != ROLE_OFF) && (gSaveContext.gameMode == GAMEMODE_NORMAL) && !IS_PAUSED(&play->pauseCtx);
}

// Every tick. The port and the tests are in the mod's settings.
void Menu_Update(void) {
    static s32 sWait;
    s32 port;
    u32 pretend[3];
    s32 i;

    if (!sIsSeen) {
        StopNaming(false);
        sIsOpen = sIsEditing = false; // Someone talks, or something else happens.
    }
    sIsSeen = false;
    if (!sIsLoaded) {
        unsigned char* path = recomp_get_save_file_path();

        sIsLoaded = true;
        if (path != NULL) {
            coop_load(path, sTarget);
            recomp_free(path);
        }
    }
    if (gRole != ROLE_OFF) {
        coop_code(sCode);
        if (sWantsCopy && ((sCode[CI_STATE] == CS_READY) || (sCode[CI_STATE] == CS_STRICT))) {
            sWantsCopy = false;
            sNote = coop_copy() ? NOTE_COPIED : NOTE_NOT_COPIED;
        }
    }
    if (sWait-- > 0) {
        return;
    }
    sWait = 40;
    port = (s32)recomp_get_config_double("port");
    pretend[0] = (u32)recomp_get_config_double("test_ping");
    pretend[1] = (u32)recomp_get_config_double("test_jitter");
    pretend[2] = (u32)recomp_get_config_double("test_loss");
    if ((port == sPort) && (pretend[0] == sOptions[OPT_PING]) && (pretend[1] == sOptions[OPT_JITTER]) &&
        (pretend[2] == sOptions[OPT_LOSS])) {
        return;
    }
    sPort = port;
    for (i = 0; i < 3; i++) {
        sOptions[OPT_PING + i] = pretend[i];
    }
    if (gRole != ROLE_OFF) {
        Start(gRole);
    }
}

// ---- Buttons ----

static u32 GetPlace(s32 digit) {
    return ((digit % 3) == 0) ? 100 : (((digit % 3) == 1) ? 10 : 1);
}

static void ChangeDigit(s32 change) {
    u32* part = &sTarget[TG_PARTS + (sDigit / 3)];
    u32 place = GetPlace(sDigit);
    s32 most = (place == 100) ? 3 : 10;
    s32 digit = (*part / place) % 10;

    if (HAS_LETTERS) {
        sTarget[TG_LETTERS + sDigit] = (sTarget[TG_LETTERS + sDigit] + change) & 31;
        return;
    }
    *part = *part - (digit * place) + (((digit + change + most) % most) * place);
}

static void StopEditing(void) {
    s32 i;

    for (i = TG_PARTS; i < (TG_PARTS + 4); i++) {
        if (sTarget[i] > 255) {
            sTarget[i] = 255;
        }
    }
    sIsEditing = false;
    if (!HasTarget()) {
        sNote = HAS_LETTERS ? NOTE_WRONG_CODE : NOTE_NO_TARGET;
    }
    SaveTarget();
}

// The name comes from the keyboard, or from the stick: up and down for another letter, right for the next one.
static void StopNaming(s32 isKept) {
    if (!sIsNaming) {
        return;
    }
    sIsNaming = false;
    Chat_TypeInto(NULL);
    if (isKept) {
        Looks_Choose(gLooks[OWN_LOOK].color, sName);
    }
}

static void OnNameKey(s32 key) {
    if ((key == KEY_ENTER) || (key == KEY_ESCAPE)) {
        StopNaming(key == KEY_ENTER);
        Audio_PlaySfx((key == KEY_ENTER) ? NA_SE_SY_DECIDE : NA_SE_SY_CANCEL);
    } else if (key == KEY_BACKSPACE) {
        sNameSize = MAX(sNameSize - 1, 0);
    } else if ((sNameSize < NAME_MAX) && ((key != ' ') || (sNameSize > 0))) {
        sName[sNameSize++] = key;
    }
    sName[sNameSize] = 0;
}

static void StartNaming(void) {
    for (sNameSize = 0; gLooks[OWN_LOOK].name[sNameSize] != 0; sNameSize++) {
        sName[sNameSize] = gLooks[OWN_LOOK].name[sNameSize];
    }
    sName[sNameSize] = 0;
    sIsNaming = true;
    Chat_TypeInto(OnNameKey);
}

static void PressNaming(u16 press, s32 x, s32 y) {
    static const char sOrder[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789 -_.!?";
    const s32 count = sizeof(sOrder) - 1;
    s32 i;

    if (press & (BTN_A | BTN_START)) {
        StopNaming(true);
        Audio_PlaySfx(NA_SE_SY_DECIDE);
        return;
    }
    if (press & BTN_B) {
        StopNaming(false);
        Audio_PlaySfx(NA_SE_SY_CANCEL);
        return;
    }
    if (x > 0) {
        OnNameKey((sNameSize == 0) ? 'A' : 'a');
    } else if (x < 0) {
        OnNameKey(KEY_BACKSPACE);
    } else if ((y != 0) && (sNameSize > 0)) {
        for (i = 0; (i < (count - 1)) && (sOrder[i] != sName[sNameSize - 1]); i++) {}
        sName[sNameSize - 1] = sOrder[(i + y + count) % count];
    } else {
        return;
    }
    Audio_PlaySfx(NA_SE_SY_CURSOR);
}

static s32 HasCode(void) {
    return (gRole != ROLE_OFF) && ((sCode[CI_STATE] == CS_READY) || (sCode[CI_STATE] == CS_STRICT)) &&
           ((gRole == ROLE_HOST) || (sCode[CI_KIND] != CODE_SHORT));
}

static void Paste(void) {
    u32 pasted[TG_WORDS];
    s32 i;

    for (i = 0; i < TG_WORDS; i++) {
        pasted[i] = sTarget[i];
    }
    if (!coop_paste(pasted)) {
        sNote = NOTE_NOTHING_TO_PASTE;
        return;
    }
    if (pasted[TG_KIND] != TG_ADDRESS) {
        s32 isShort = pasted[TG_KIND] == TG_SHORT;
        s32 isOwn = HasCode() && ((sCode[CI_KIND] == CODE_SHORT) == isShort);

        for (i = 0; i < (isShort ? SHORT_LETTERS : CODE_LETTERS); i++) {
            isOwn = isOwn && (pasted[TG_LETTERS + i] == sCode[CI_LETTERS + i]);
        }
        if (isOwn) {
            sNote = NOTE_OWN_CODE;
            return;
        }
    }
    if (IsSwapping()) {
        // The host lets this one in.
        if ((pasted[TG_KIND] == TG_CODE) && coop_friend(&pasted[TG_LETTERS])) {
            sNote = NOTE_FRIEND;
        } else {
            sNote = NOTE_NEEDS_CODE;
        }
        return;
    }
    for (i = 0; i < TG_WORDS; i++) {
        sTarget[i] = pasted[i];
    }
    sNote = NOTE_PASTED;
    SaveTarget();
}

static s32 IsBadNote(void) {
    return ((sNote >= NOTE_NO_TARGET) && (sNote <= NOTE_OWN_CODE)) || (sNote == NOTE_NOT_COPIED);
}

static void ChangeWay(s32 change) {
    sTarget[TG_WAY] = (sTarget[TG_WAY] + change + WAY_MAX) % WAY_MAX;
    SaveTarget();
    if (gRole == ROLE_HOST) {
        sWantsCopy = sTarget[TG_WAY] != WAY_ADDRESS;
        Start(ROLE_HOST);
    }
}

static void Press(u16 press, s32 x, s32 y) {
    if (sIsNaming) {
        PressNaming(press, x, y);
        return;
    }
    if (sIsEditing) {
        if (press & (BTN_A | BTN_B | BTN_START)) {
            StopEditing();
            Audio_PlaySfx(IsBadNote() ? NA_SE_SY_ERROR : NA_SE_SY_DECIDE);
        } else if (x != 0) {
            sDigit = (sDigit + x + DIGITS) % DIGITS;
            Audio_PlaySfx(NA_SE_SY_CURSOR);
        } else if (y != 0) {
            ChangeDigit(-y);
            Audio_PlaySfx(NA_SE_SY_CURSOR);
        }
        return;
    }
    if (press & (BTN_B | BTN_START)) {
        sIsOpen = false;
        Audio_PlaySfx(NA_SE_SY_CANCEL);
        return;
    }
    if (y != 0) {
        sRow = (sRow + y + ROW_MAX) % ROW_MAX;
        sNote = NOTE_NONE;
        Audio_PlaySfx(NA_SE_SY_CURSOR);
        return;
    }
    if (x != 0) {
        if (sRow == ROW_NAME) {
            Looks_Choose((gLooks[OWN_LOOK].color + x + gColorCount) % gColorCount, NULL);
            Audio_PlaySfx(NA_SE_SY_CURSOR);
        } else if (sRow == ROW_WAY) {
            sNote = NOTE_NONE;
            ChangeWay(x);
            Audio_PlaySfx(NA_SE_SY_CURSOR);
        } else if (sRow == ROW_TARGET) {
            sNote = NOTE_NONE;
            sTarget[TG_KIND] = TG_ADDRESS + ((sTarget[TG_KIND] + 3 - TG_ADDRESS + x) % 3);
            Audio_PlaySfx(NA_SE_SY_CURSOR);
        }
        return;
    }
    if (!(press & BTN_A)) {
        return;
    }
    sNote = NOTE_NONE;
    switch (sRow) {
        case ROW_NAME:
            StartNaming();
            break;
        case ROW_HOST:
            sWantsCopy = sTarget[TG_WAY] != WAY_ADDRESS;
            Start(ROLE_HOST);
            break;
        case ROW_WAY:
            ChangeWay(1);
            break;
        case ROW_CODE: // The same, for whoever tries it there
        case ROW_COPY:
            sNote = coop_copy() ? NOTE_COPIED : NOTE_NOT_COPIED;
            break;
        case ROW_JOIN:
            if (!HasTarget()) {
                sNote = HAS_LETTERS ? NOTE_WRONG_CODE : NOTE_NO_TARGET;
                break;
            }
            // Without an open port, the host needs our code as well.
            sWantsCopy = (sTarget[TG_KIND] == TG_CODE) && (coop_check(&sTarget[TG_LETTERS], false) == (CODE_SWAP + 1));
            Start(ROLE_JOIN);
            break;
        case ROW_TARGET:
            if (sTarget[TG_KIND] == TG_NONE) {
                sTarget[TG_KIND] = TG_SHORT;
            }
            sIsEditing = true;
            sDigit = 0;
            break;
        case ROW_PASTE:
            Paste();
            break;
        default:
            Start(ROLE_OFF);
            break;
    }
    Audio_PlaySfx(IsBadNote() ? NA_SE_SY_ERROR : NA_SE_SY_DECIDE);
}

// This comes before the pause menu and everything else that looks at the buttons.
RECOMP_HOOK("KaleidoSetup_Update") void Menu_OnPauseCheck(PlayState* play) {
    Input* input = CONTROLLER1(&play->state);
    s32 x = 0;
    s32 y = 0;

    if ((GET_PLAYER(play) == NULL) || (gSaveContext.gameMode != GAMEMODE_NORMAL) || IS_PAUSED(&play->pauseCtx) ||
        (play->gameOverCtx.state != GAMEOVER_INACTIVE) || (play->transitionTrigger != TRANS_TRIGGER_OFF) ||
        (play->transitionMode != TRANS_MODE_OFF)) {
        return;
    }
    if (Chat_IsTyping()) {
        // The keys are for the message.
    } else if (!sIsOpen) {
        if (CHECK_BTN_ALL(input->press.button, BTN_L)) {
            sMapWasOff = R_MINIMAP_DISABLED; // L alone turns the map on and off.
        }
        if (CHECK_BTN_ALL(input->cur.button, BTN_L) && (input->press.button & BTN_R)) {
            R_MINIMAP_DISABLED = sMapWasOff;
            sIsOpen = sIsWaiting = true;
            sIsEditing = false;
            sNote = NOTE_NONE;
            sRepeat = 0;
            Audio_PlaySfx(NA_SE_SY_DECIDE);
        }
    } else {
        if ((input->cur.stick_x > 35) || (input->cur.button & BTN_DRIGHT)) {
            x = 1;
        } else if ((input->cur.stick_x < -35) || (input->cur.button & BTN_DLEFT)) {
            x = -1;
        } else if ((input->cur.stick_y < -35) || (input->cur.button & BTN_DDOWN)) {
            y = 1;
        } else if ((input->cur.stick_y > 35) || (input->cur.button & BTN_DUP)) {
            y = -1;
        }
        if ((x == 0) && (y == 0)) {
            sRepeat = 0;
        } else if ((++sRepeat != 1) && ((sRepeat < 10) || ((sRepeat % 3) != 0))) {
            x = y = 0; // Held: goes on after half a second
        }
        Press(input->press.button, x, y);
    }
    sIsSeen = true;
    if (sIsOpen || sIsWaiting || Chat_IsTyping()) {
        if (!sIsOpen && (input->cur.button == 0)) {
            sIsWaiting = false;
        }
        // Nobody else gets to see any of it.
        input->press.button = input->cur.button = 0;
        input->cur.stick_x = input->cur.stick_y = input->rel.stick_x = input->rel.stick_y = 0;
    }
}

// ---- Looks ----

#define ROW_TOP(row) (TOP + 22 + ((row) * 13))

static void PrintRow(GfxPrint* printer, s32 row, const char* name, s32 isDim) {
    if (isDim) {
        GfxPrint_SetColor(printer, 110, 110, 125, 255);
    } else if (row == sRow) {
        GfxPrint_SetColor(printer, 255, 220, 90, 255);
    } else {
        GfxPrint_SetColor(printer, 205, 205, 215, 255);
    }
    GfxPrint_SetPosPx(printer, LEFT + 10, ROW_TOP(row) + 2);
    GfxPrint_Printf(printer, "%s", name);
}

static void PrintState(GfxPrint* printer, s32 row) {
    const char* state;

    switch (gInfo[INFO_LINK]) {
        case LINK_CONNECTED:
            switch (gInfo[INFO_MASK]) {
                case 1 << 0:
                case 1 << 1:
                case 1 << 2:
                case 1 << 3:
                    state = "connected";
                    break;
                case 0xF & ~(1 << 0):
                case 0xF & ~(1 << 1):
                case 0xF & ~(1 << 2):
                case 0xF & ~(1 << 3):
                    state = "4 players";
                    break;
                default:
                    state = "3 players";
                    break;
            }
            GfxPrint_SetColor(printer, 120, 255, 140, 255);
            break;
        case LINK_WAITING:
            state = "waiting";
            GfxPrint_SetColor(printer, 255, 255, 255, 255);
            break;
        case LINK_FULL:
            state = "full";
            GfxPrint_SetColor(printer, 255, 110, 90, 255);
            break;
        default:
            state = "failed";
            GfxPrint_SetColor(printer, 255, 110, 90, 255);
            break;
    }
    GfxPrint_SetPosPx(printer, RIGHT - 10 - (9 * 8), ROW_TOP(row) + 2);
    GfxPrint_Printf(printer, "%s", state);
}

static void PrintValue(GfxPrint* printer, s32 row, s32 size) {
    GfxPrint_SetColor(printer, 205, 205, 215, 255);
    GfxPrint_SetPosPx(printer, RIGHT - 10 - (size * 8), ROW_TOP(row) + 2);
}

static void PrintLetter(GfxPrint* printer, u32 letter) {
    static const char sLetters[] = "0123456789ABCDEFGHJKMNPQRSTVWXYZ"; // The same as in the library

    GfxPrint_Printf(printer, "%c", sLetters[letter & 31]);
}

static void PrintTarget(GfxPrint* printer) {
    s32 isCode = HAS_LETTERS;
    s32 group = isCode ? 4 : 3;
    s32 i;

    PrintValue(printer, ROW_TARGET, (sTarget[TG_KIND] == TG_SHORT) ? 9 : (isCode ? 14 : 15));
    for (i = 0; i < DIGITS; i++) {
        if ((i != 0) && ((i % group) == 0)) {
            GfxPrint_SetColor(printer, 205, 205, 215, 255);
            GfxPrint_Printf(printer, isCode ? "-" : ".");
        }
        if (sIsEditing && (i == sDigit)) {
            GfxPrint_SetColor(printer, 120, 255, 140, 255);
        } else {
            GfxPrint_SetColor(printer, 205, 205, 215, 255);
        }
        if (isCode) {
            PrintLetter(printer, sTarget[TG_LETTERS + i]);
        } else {
            GfxPrint_Printf(printer, "%d", (sTarget[TG_PARTS + (i / 3)] / GetPlace(i)) % 10);
        }
    }
}

static void PrintCode(GfxPrint* printer) {
    s32 count = (sCode[CI_KIND] == CODE_SHORT) ? SHORT_LETTERS : CODE_LETTERS;
    s32 i;

    if (!HasCode()) {
        return;
    }
    PrintValue(printer, ROW_CODE, count + (count / 4) - 1);
    GfxPrint_SetColor(printer, 120, 255, 140, 255);
    for (i = 0; i < count; i++) {
        if ((i != 0) && ((i % 4) == 0)) {
            GfxPrint_Printf(printer, "-");
        }
        PrintLetter(printer, sCode[CI_LETTERS + i]);
    }
}

// What to do now
static const char* GetHint(void) {
    s32 isConnected = gInfo[INFO_LINK] == LINK_CONNECTED;

    if ((gRole != ROLE_OFF) && (sCode[CI_KIND] == CODE_SHORT)) {
        if (sCode[CI_VIA] != VIA_NOTHING) {
            return (sCode[CI_VIA] == VIA_DIRECT) ? "Playing directly" : "Playing through the server";
        }
        if (sCode[CI_STATE] == CS_FAILED) {
            return "Can't reach the server";
        }
        if (sCode[CI_STATE] == CS_LOOKING) {
            return "Calling the server...";
        }
        return (gRole == ROLE_HOST) ? "Send your code to friends" : "Looking for the host...";
    }
    if ((gRole == ROLE_OFF) || (sCode[CI_STATE] == CS_NONE) || (isConnected && (gRole == ROLE_JOIN))) {
        return NULL;
    }
    if (sCode[CI_STATE] == CS_LOOKING) {
        return "Looking up your address...";
    }
    if (sCode[CI_STATE] == CS_FAILED) {
        return "Can't look up your address";
    }
    if (gRole == ROLE_JOIN) {
        return "Send your code to the host";
    }
    if (sTarget[TG_WAY] == WAY_PORT) {
        return isConnected ? NULL : "Send your code to friends";
    }
    if (isConnected) {
        return NULL;
    }
    if (sCode[CI_FRIENDS] != 0) {
        return "Waiting for your friend";
    }
    return "Send it, paste theirs here";
}

#define SQUARE_LEFT (RIGHT - 10 - 28)

static void PrintName(GfxPrint* printer) {
    static u16 sBlink;
    const char* name = sIsNaming ? sName : gLooks[OWN_LOOK].name;
    Color_RGBA8 color = Looks_GetTextColor(gLooks[OWN_LOOK].color);
    s32 size = 0;

    sBlink++;
    while (name[size] != 0) {
        size++;
    }
    GfxPrint_SetColor(printer, color.r, color.g, color.b, 255);
    GfxPrint_SetPosPx(printer, RIGHT - 10 - ((size + 7) * 8), ROW_TOP(ROW_NAME) + 2);
    GfxPrint_Printf(printer, "%s%s", name, (sIsNaming && ((sBlink % 20) < 12)) ? "_" : "");
    if (!sIsNaming) {
        PrintValue(printer, ROW_NAME, 5);
        GfxPrint_Printf(printer, "<   >");
    }
}

static void PrintNote(GfxPrint* printer) {
    static const char* sNotes[] = {
        NULL,
        "Fill in the address",
        "That code isn't right",
        "Copy a code first",
        "Paste a friend's code",
        "That's your own code",
        "Pasted, now choose Join",
        "Friend's code added",
        "Your code is copied",
        "There's no code to copy",
    };
    const char* hint = GetHint();

    GfxPrint_SetPosPx(printer, LEFT + 10, BOTTOM - 29);
    if (sNote != NOTE_NONE) {
        if (IsBadNote()) {
            GfxPrint_SetColor(printer, 255, 110, 90, 255);
        } else {
            GfxPrint_SetColor(printer, 120, 255, 140, 255);
        }
        GfxPrint_Printf(printer, "%s", sNotes[sNote]);
    } else if ((gRole != ROLE_OFF) && (sCode[CI_STATE] == CS_STRICT) && (gInfo[INFO_LINK] != LINK_CONNECTED)) {
        GfxPrint_SetColor(printer, 255, 200, 90, 255);
        GfxPrint_Printf(printer, "Strict router: may fail");
    }
    GfxPrint_SetPosPx(printer, LEFT + 10, BOTTOM - 16);
    GfxPrint_SetColor(printer, 150, 150, 165, 255);
    if (sIsNaming) {
        hint = "Type/stick, then Enter/A";
    } else if (sRow == ROW_NAME) {
        GfxPrint_Printf(printer, "A: name  Color: ");
        hint = Looks_GetColorName(gLooks[OWN_LOOK].color);
    } else if (sIsEditing) {
        hint = "Stick: change  A: done";
    } else if (hint == NULL) {
        hint = "A: choose    B: close";
    }
    GfxPrint_Printf(printer, "%s", hint);
}

void Menu_Draw(PlayState* play) {
    GraphicsContext* gfxCtx = play->state.gfxCtx;
    Gfx* text = sText[gfxCtx->gfxPoolIdx & 1];
    GfxPrint printer;
    static const char* sWays[] = { "swap codes", " own port ", "  address ", "automatic " };

    if (!sIsOpen) {
        return;
    }
    GfxPrint_Init(&printer);
    GfxPrint_Open(&printer, text);
    GfxPrint_SetColor(&printer, 255, 255, 255, 255);
    GfxPrint_SetPosPx(&printer, LEFT + 70, TOP + 7);
    GfxPrint_Printf(&printer, "MULTIPLAYER");
    PrintRow(&printer, ROW_NAME, "Name", false);
    PrintName(&printer);
    PrintRow(&printer, ROW_HOST, "Host", false);
    PrintRow(&printer, ROW_WAY, "Host with", false);
    PrintValue(&printer, ROW_WAY, 14);
    GfxPrint_Printf(&printer, "< %s >", sWays[sTarget[TG_WAY] % WAY_MAX]);
    PrintRow(&printer, ROW_CODE, "Your code", !HasCode());
    PrintCode(&printer);
    PrintRow(&printer, ROW_COPY, "Copy code", !HasCode());
    PrintRow(&printer, ROW_JOIN, "Join", false);
    PrintRow(&printer, ROW_TARGET, "Join at", false);
    PrintTarget(&printer);
    PrintRow(&printer, ROW_PASTE, IsSwapping() ? "Paste a friend's code" : "Paste code or address", false);
    PrintRow(&printer, ROW_STOP, "Disconnect", gRole == ROLE_OFF);
    if (gRole != ROLE_OFF) {
        PrintState(&printer, (gRole == ROLE_HOST) ? ROW_HOST : ROW_JOIN);
    }
    PrintNote(&printer);
    text = GfxPrint_Close(&printer);
    GfxPrint_Destroy(&printer);
    gSPEndDisplayList(text++);

    OPEN_DISPS(gfxCtx);
    Gfx_SetupDL39_Overlay(gfxCtx);
    gDPSetCombineMode(OVERLAY_DISP++, G_CC_PRIMITIVE, G_CC_PRIMITIVE);
    gDPSetPrimColor(OVERLAY_DISP++, 0, 0, 150, 130, 70, 255);
    gDPFillRectangle(OVERLAY_DISP++, LEFT - 1, TOP - 1, RIGHT + 1, BOTTOM + 1);
    gDPPipeSync(OVERLAY_DISP++);
    gDPSetPrimColor(OVERLAY_DISP++, 0, 0, 14, 14, 24, 255);
    gDPFillRectangle(OVERLAY_DISP++, LEFT, TOP, RIGHT, BOTTOM);
    gDPPipeSync(OVERLAY_DISP++);
    gDPSetPrimColor(OVERLAY_DISP++, 0, 0, 45, 42, 60, 255);
    gDPFillRectangle(OVERLAY_DISP++, LEFT + 5, ROW_TOP(sRow), RIGHT - 5, ROW_TOP(sRow) + 12);
    gDPPipeSync(OVERLAY_DISP++);
    if (!sIsNaming) {
        Color_RGBA8 cloth = Looks_GetClothColor(gLooks[OWN_LOOK].color);

        gDPSetPrimColor(OVERLAY_DISP++, 0, 0, 205, 205, 215, 255);
        gDPFillRectangle(OVERLAY_DISP++, SQUARE_LEFT + 3, ROW_TOP(ROW_NAME) + 1, SQUARE_LEFT + 13, ROW_TOP(ROW_NAME) + 11);
        gDPPipeSync(OVERLAY_DISP++);
        gDPSetPrimColor(OVERLAY_DISP++, 0, 0, cloth.r, cloth.g, cloth.b, 255);
        gDPFillRectangle(OVERLAY_DISP++, SQUARE_LEFT + 4, ROW_TOP(ROW_NAME) + 2, SQUARE_LEFT + 12, ROW_TOP(ROW_NAME) + 10);
        gDPPipeSync(OVERLAY_DISP++);
    }
    gSPDisplayList(OVERLAY_DISP++, sText[gfxCtx->gfxPoolIdx & 1]);
    gDPPipeSync(OVERLAY_DISP++);
    CLOSE_DISPS(gfxCtx);
}
