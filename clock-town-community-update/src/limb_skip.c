#include "base.h"
#include "rt64_extended_gbi.h"

// Someone in pieces is drawn once for every piece, with everything that isn't part of it shrunk to a point (dismember.c).
// Nobody can see those parts, but the renderer still had to work through them: a body in six pieces cost as much as six
// people. Here they are taken out of what was sent.
//
// A part stays if it reaches a visible one, because that closes the wound, or if a visible part after it still uses a
// texture, color, setting or corner that it left behind. What someone holds is often drawn with the matrix of the hand, so
// that goes along with the hand, or makes it stay.

#define MAX_MARKS 80
#define MAX_ENTRIES 160
#define MAX_KNOWN 512 // Power of two
#define KNOWN_UPDATES 32
#define SYNC_COMMAND 0xE7000000

enum {
    HAS_COMBINE = 1 << 0,
    HAS_TEXTURE = 1 << 1,
    HAS_TILE = 1 << 2,
    HAS_IMAGE = 1 << 3,
    HAS_PALETTE = 1 << 4,
    HAS_PRIM = 1 << 5,
    HAS_ENV = 1 << 6,
    HAS_FOG = 1 << 7,
    HAS_BLEND = 1 << 8,
    HAS_MTX = 1 << 9,
    HAS_ALL = 0x3FF,
};

typedef enum {
    LEFT_OTHER,
    LEFT_MODE_H,
    LEFT_MODE_L,
    LEFT_GEOMETRY,
    LEFT_CORNERS,
    LEFT_MAX,
} Left;

typedef struct {
    u32 list;
    u32 sets[LEFT_MAX];  // What it leaves behind
    u32 needs[LEFT_MAX]; // What it uses without setting it first
    u32 joints[2];       // Of a stretching skeleton, which other limbs it reaches
    u8 isUnclear;
} Summary;

typedef struct {
    Gfx* gfx;
    s32 limb;
} Mark;

typedef struct {
    Gfx* gfx;
    Gfx* mtx;
    Summary* summary; // NULL for a setting in between
    u32 sets[LEFT_MAX];
    s32 owner; // Which one brought the matrix that it's drawn with. -1 if that isn't one that can be taken out.
    u8 isHidden;
    u8 isSkipped;
} Entry;

static Mark sMarks[MAX_MARKS];
static s32 sMarkCount;
static Summary sKnown[MAX_KNOWN];
static u32 sKnownFrame;
static s32 sKnownScene = -1;
static Entry sEntries[MAX_ENTRIES];
static u32 sSegment[16];
static s32 sCommandsLeft;

void LimbSkip_Begin(void) {
    sMarkCount = 0;
}

// Right after the matrix of this limb was made. What comes next is its shape. -1 for anything that isn't a limb.
void LimbSkip_Mark(Gfx* gfx, s32 limb) {
    if (sMarkCount < MAX_MARKS) {
        sMarks[sMarkCount].gfx = gfx;
        sMarks[sMarkCount].limb = limb;
    }
    sMarkCount++;
}

static Gfx* ToList(u32 address) {
    u32 segment;

    if (address >= 0x80000000U) {
        return (Gfx*)address;
    }
    segment = address >> 24;
    if ((segment == 0) || (segment > 15) || (sSegment[segment] == 0)) {
        return NULL;
    }
    return (Gfx*)(sSegment[segment] + (address & 0xFFFFFF));
}

static void KeepSegment(u32 segment, u32 address) {
    if (segment < 16) {
        sSegment[segment] = (address == 0) ? 0 : ((address < 0x80000000U) ? (address + 0x80000000U) : address);
    }
}

static s32 GetExtraPlaces(u32 w0) {
    switch (w0 & 0xFFFFFF) {
        case G_EX_SETVIEWPORT_V1:
        case G_EX_SETSCISSOR_V1:
        case G_EX_SETRECTALIGN_V1:
        case G_EX_SETVIEWPORTALIGN_V1:
        case G_EX_MATRIXGROUP_V1:
        case G_EX_EDITGROUPBYADDRESS_V1:
        case G_EX_VERTEX_V1:
            return 1;
        case G_EX_TEXRECT_V1:
        case G_EX_SETSCISSORALIGN_V1:
            return 2;
        default:
            return 0;
    }
}

static u32 GetModeBits(u32 w0) {
    s32 length = (w0 & 0xFF) + 1;
    s32 shift = 32 - ((w0 >> 8) & 0xFF) - length;

    return (shift < 0) ? 0xFFFFFFFF : (((length >= 32) ? 0xFFFFFFFF : ((1U << length) - 1)) << shift);
}

// Returns false if it isn't a setting.
static s32 ReadSetting(u32 w0, u32 w1, u32* sets) {
    switch (w0 >> 24) {
        case G_SETCOMBINE:
            sets[LEFT_OTHER] |= HAS_COMBINE;
            return true;
        case G_TEXTURE:
            sets[LEFT_OTHER] |= HAS_TEXTURE;
            return true;
        case G_SETTILE:
        case G_SETTILESIZE:
            sets[LEFT_OTHER] |= HAS_TILE;
            return true;
        case G_LOADBLOCK:
        case G_LOADTILE:
            sets[LEFT_OTHER] |= HAS_IMAGE;
            return true;
        case G_LOADTLUT:
            sets[LEFT_OTHER] |= HAS_PALETTE;
            return true;
        case G_SETPRIMCOLOR:
            sets[LEFT_OTHER] |= HAS_PRIM;
            return true;
        case G_SETENVCOLOR:
            sets[LEFT_OTHER] |= HAS_ENV;
            return true;
        case G_SETFOGCOLOR:
            sets[LEFT_OTHER] |= HAS_FOG;
            return true;
        case G_SETBLENDCOLOR:
            sets[LEFT_OTHER] |= HAS_BLEND;
            return true;
        case G_SETOTHERMODE_H:
            sets[LEFT_MODE_H] |= GetModeBits(w0);
            return true;
        case G_SETOTHERMODE_L:
            sets[LEFT_MODE_L] |= GetModeBits(w0);
            return true;
        case G_RDPSETOTHERMODE:
            sets[LEFT_MODE_H] = sets[LEFT_MODE_L] = 0xFFFFFFFF;
            return true;
        case G_GEOMETRYMODE:
            sets[LEFT_GEOMETRY] |= (~w0 & 0xFFFFFF) | w1;
            return true;
        default:
            return false;
    }
}

static void NeedCorners(Summary* summary, u32 word) {
    s32 i;

    for (i = 0; i < 3; i++) {
        u32 slot = ((word >> (16 - (i * 8))) & 0xFF) / 2;

        if (slot >= 32) {
            summary->isUnclear = true;
        } else if (!(summary->sets[LEFT_CORNERS] & (1U << slot))) {
            summary->needs[LEFT_CORNERS] |= 1U << slot;
        }
    }
    for (i = 0; i < LEFT_CORNERS; i++) {
        summary->needs[i] |= ~summary->sets[i];
    }
}

static void Read(Summary* summary, Gfx* gfx, s32 depth) {
    if ((gfx == NULL) || (depth > 6)) {
        summary->isUnclear = true;
        return;
    }
    for (;; gfx++) {
        u32 w0 = gfx->words.w0;
        u32 w1 = gfx->words.w1;

        if (--sCommandsLeft <= 0) {
            summary->isUnclear = true;
            return;
        }
        switch (w0 >> 24) {
            case G_ENDDL:
                return;
            case G_DL:
                Read(summary, ToList(w1), depth + 1);
                if (((w0 >> 16) & 1) || summary->isUnclear) {
                    return;
                }
                break;
            case G_MTX:
                // Another joint of the same skeleton
                if (((w1 >> 24) == 0x0D) && (((w1 & 0xFFFFFF) / sizeof(Mtx)) < 64)) {
                    s32 joint = (w1 & 0xFFFFFF) / sizeof(Mtx);

                    summary->joints[joint / 32] |= 1U << (joint % 32);
                    summary->sets[LEFT_OTHER] |= HAS_MTX;
                } else {
                    summary->isUnclear = true;
                    return;
                }
                break;
            case G_VTX: {
                s32 count = (w0 >> 12) & 0xFF;
                s32 first = ((w0 >> 1) & 0x7F) - count;
                s32 i;

                for (i = first; i < (first + count); i++) {
                    if ((i < 0) || (i >= 32)) {
                        summary->isUnclear = true;
                        return;
                    }
                    summary->sets[LEFT_CORNERS] |= 1U << i;
                }
                break;
            }
            case G_TRI1:
                NeedCorners(summary, w0);
                break;
            case G_TRI2:
            case G_QUAD:
                NeedCorners(summary, w0);
                NeedCorners(summary, w1);
                break;
            case G_SETTIMG:
            case G_NOOP:
            case G_RDPLOADSYNC:
            case G_RDPPIPESYNC:
            case G_RDPTILESYNC:
            case G_RDPFULLSYNC:
            case G_CULLDL:
                break;
            default:
                if (!ReadSetting(w0, w1, summary->sets)) {
                    summary->isUnclear = true;
                    return;
                }
                break;
        }
    }
}

static Summary* GetSummary(u32 address) {
    Gfx* list = ToList(address);
    u32 key = ((u32)list >> 3) * 2654435761U;
    s32 i;

    if (list == NULL) {
        return NULL;
    }
    for (i = 0; i < 24; i++) {
        Summary* summary = &sKnown[((key >> 16) + i) % MAX_KNOWN];

        if (summary->list == (u32)list) {
            return summary;
        }
        if (summary->list == 0) {
            bzero(summary, sizeof(Summary));
            summary->list = (u32)list;
            sCommandsLeft = 1500;
            Read(summary, list, 0);
            summary->needs[LEFT_OTHER] &= HAS_ALL & ~HAS_MTX; // Every limb brings its own.
            summary->needs[LEFT_GEOMETRY] &= 0xFFFFFF;
            return summary;
        }
    }
    return NULL;
}

static void Clear(Gfx* gfx) {
    gfx->words.w0 = SYNC_COMMAND;
    gfx->words.w1 = 0;
}

static s32 IsExtended(Gfx* gfx, u32 command) {
    return gfx->words.w0 == (((u32)RT64_EXTENDED_OPCODE << 24) | command);
}

static void TakeOut(Gfx* mtx, Gfx* list, Gfx* start, Gfx* end) {
    Clear(list);
    if (mtx == NULL) {
        return;
    }
    Clear(mtx);
    // The port puts a group around every limb, to recognize it in the next picture. Two places to begin it, one to end it.
    if ((list == (mtx + 1)) && ((mtx - 2) >= start) && ((list + 1) < end) && IsExtended(mtx - 2, G_EX_MATRIXGROUP_V1) &&
        IsExtended(list + 1, G_EX_POPMATRIXGROUP_V1)) {
        Clear(mtx - 2);
        Clear(mtx - 1);
        Clear(list + 1);
    }
}

// Whether nothing of it touches a part that can be seen
static s32 IsApart(const Summary* summary, const u32* isHidden, const u8* jointLimb, s32 jointCount) {
    s32 i;

    if (summary->isUnclear) {
        return false;
    }
    for (i = 0; i < 64; i++) {
        if (((summary->joints[i / 32] >> (i % 32)) & 1) &&
            ((i >= jointCount) || !((isHidden[jointLimb[i] / 32] >> (jointLimb[i] % 32)) & 1))) {
            return false;
        }
    }
    return true;
}

// "isHidden" has a bit for every limb that is shrunk.
void LimbSkip_Finish(PlayState* play, Gfx* start, Gfx* end, const u32* isHidden) {
    s32 count = 0;
    s32 next = 0;
    u8 jointLimb[64]; // Which limb each joint of a stretching skeleton belongs to
    s32 jointCount = 0;
    s32 limb = -1; // The one whose shape comes next
    s32 owner = -1;
    s32 isMoved = false; // Something was added to that matrix.
    Gfx* mtx = NULL;
    Gfx* gfx;
    s32 i;
    s32 k;
    s32 n;

    if ((sMarkCount == 0) || (sMarkCount > MAX_MARKS)) {
        return;
    }
    for (i = 0; (i < sMarkCount) && (jointCount < 64); i++) {
        if (sMarks[i].limb >= 0) {
            jointLimb[jointCount++] = sMarks[i].limb;
        }
    }
    if (((play->gameplayFrames - sKnownFrame) >= KNOWN_UPDATES) || (sKnownScene != play->sceneId)) {
        sKnownFrame = play->gameplayFrames;
        sKnownScene = play->sceneId;
        bzero(sKnown, sizeof(sKnown));
    }
    for (i = 0; i < 16; i++) {
        KeepSegment(i, (u32)gSegments[i]);
    }

    for (gfx = start; gfx < end; gfx++) {
        u32 w0 = gfx->words.w0;
        u32 w1 = gfx->words.w1;
        Entry* entry = &sEntries[count];

        while ((next < sMarkCount) && (sMarks[next].gfx <= gfx)) {
            limb = sMarks[next++].limb;
            mtx = NULL;
        }
        if (count >= MAX_ENTRIES) {
            return;
        }
        entry->gfx = gfx;
        entry->mtx = NULL;
        entry->summary = NULL;
        entry->owner = -1;
        entry->isHidden = entry->isSkipped = false;
        for (k = 0; k < LEFT_MAX; k++) {
            entry->sets[k] = 0;
        }
        switch (w0 >> 24) {
            case G_MTX: {
                u32 params = (w0 & 0xFF) ^ G_MTX_PUSH;

                if (params & G_MTX_PROJECTION) {
                    return;
                }
                if ((params & G_MTX_LOAD) && !(params & G_MTX_PUSH)) {
                    mtx = gfx;
                    owner = -1;
                    isMoved = false;
                } else {
                    isMoved = true;
                }
                break;
            }
            case G_POPMTX:
                isMoved = true;
                break;
            case G_VTX:
            case G_TRI1:
            case G_TRI2:
            case G_QUAD:
            case G_BRANCH_Z:
                return;
            case G_MOVEWORD:
                if (((w0 >> 16) & 0xFF) == G_MW_SEGMENT) {
                    KeepSegment((w0 & 0xFFFF) / 4, w1);
                }
                break;
            case RT64_EXTENDED_OPCODE:
                gfx += GetExtraPlaces(w0);
                break;
            case G_DL:
                if ((w0 >> 16) & 1) {
                    return;
                }
                entry->summary = GetSummary(w1);
                if (entry->summary == NULL) {
                    return;
                }
                for (k = 0; k < LEFT_MAX; k++) {
                    entry->sets[k] = entry->summary->sets[k];
                }
                if (mtx != NULL) {
                    owner = count;
                    if ((limb >= 0) && !isMoved && ((isHidden[limb / 32] >> (limb % 32)) & 1)) {
                        entry->mtx = mtx;
                        entry->isHidden = true;
                        entry->isSkipped = IsApart(entry->summary, isHidden, jointLimb, jointCount);
                    }
                } else if ((owner >= 0) && !isMoved && sEntries[owner].isHidden &&
                           !(sEntries[owner].summary->sets[LEFT_OTHER] & HAS_MTX)) {
                    entry->isSkipped = IsApart(entry->summary, isHidden, jointLimb, jointCount);
                }
                entry->owner = owner;
                limb = -1;
                mtx = NULL;
                count++;
                break;
            default:
                if (ReadSetting(w0, w1, entry->sets)) {
                    count++;
                }
                break;
        }
    }

    // From the last to the first, so that what has to stay can ask for something before it as well.
    for (i = count - 1; i >= 0; i--) {
        u32 needs[LEFT_MAX];
        s32 isUnclear;

        if ((sEntries[i].summary == NULL) || sEntries[i].isSkipped) {
            continue;
        }
        if (sEntries[i].owner >= 0) {
            sEntries[sEntries[i].owner].isSkipped = false;
        }
        isUnclear = sEntries[i].summary->isUnclear;
        for (k = 0; k < LEFT_MAX; k++) {
            needs[k] = isUnclear ? 0xFFFFFFFF : sEntries[i].summary->needs[k];
        }
        for (n = i - 1; n >= 0; n--) {
            s32 isUsed = false;
            u32 left = 0;

            for (k = 0; k < LEFT_MAX; k++) {
                isUsed |= (sEntries[n].sets[k] & needs[k]) != 0;
                needs[k] &= ~sEntries[n].sets[k];
                left |= needs[k];
            }
            if (isUsed) {
                sEntries[n].isSkipped = false;
            }
            if (left == 0) {
                break;
            }
        }
    }

    for (i = 0; i < count; i++) {
        if (sEntries[i].isSkipped) {
            TakeOut(sEntries[i].mtx, sEntries[i].gfx, start, end);
        }
    }
}
