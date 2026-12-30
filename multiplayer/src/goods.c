#include "modding.h"
#include "goods.h"
#include "share.h"
#include "net.h"
#include "menu.h"
#include "recomputils.h"

// What both players have together: items, weapons, masks, songs and the bank. Rupees, hearts and ammunition are everyone's
// own. Who joins gets what the host has. After that, whatever one of them finds, both have. What he had more than the host
// stays his, so that nobody's own game is given away by it.

typedef enum {
    GOODS_HELLO,    // "I'm in the game now": the host tells what he has
    GOODS_SLOT,     // which one, item
    GOODS_QUEST,    // bits
    GOODS_UPGRADE,  // which one, size
    GOODS_SWORD,
    GOODS_SHIELD,
    GOODS_DUNGEON,  // which one, bits
    GOODS_MAGIC,
    GOODS_BANK_SET,
    GOODS_BANK_ADD,
} Goods;

#define FULL 0x100 // One of everything the host has, rather than something new

#define SLOTS 48
#define DUNGEONS 10
#define MOST_IN_BANK 5000
#define QUEST_BITS                                                                                       \
    ((1 << QUEST_REMAINS_ODOLWA) | (1 << QUEST_REMAINS_GOHT) | (1 << QUEST_REMAINS_GYORG) |              \
     (1 << QUEST_REMAINS_TWINMOLD) | (1 << QUEST_SONG_SONATA) | (1 << QUEST_SONG_LULLABY) |              \
     (1 << QUEST_SONG_BOSSA_NOVA) | (1 << QUEST_SONG_ELEGY) | (1 << QUEST_SONG_OATH) |                   \
     (1 << QUEST_SONG_SARIA) | (1 << QUEST_SONG_TIME) | (1 << QUEST_SONG_HEALING) |                      \
     (1 << QUEST_SONG_EPONA) | (1 << QUEST_SONG_SOARING) | (1 << QUEST_SONG_STORMS) |                    \
     (1 << QUEST_SONG_SUN) | (1 << QUEST_BOMBERS_NOTEBOOK) | (1 << QUEST_SONG_LULLABY_INTRO))

typedef struct {
    u8 items[SLOTS];
    u32 quest;
    u8 upgrades[UPG_DEKU_NUTS + 1];
    u8 sword;
    u8 shield;
    u8 dungeons[DUNGEONS];
    u8 magic;
    s32 bank;
} Has;

static Has sLast;
static u8 sIsReady;
static u8 sHasBank;  // The one who joined uses the host's
static s32 sOwnBank; // and gets his own back afterwards
static s16 sNewTimer;

static s32 IsBottle(s32 slot) {
    return (slot >= SLOT_BOTTLE_1) && (slot <= SLOT_BOTTLE_6);
}

static s32 IsShared(s32 slot) {
    switch (slot) {
        case SLOT_BOMBCHU:
        case SLOT_DEKU_STICK:
        case SLOT_DEKU_NUT:
        case SLOT_MAGIC_BEANS:
        case SLOT_POWDER_KEG:
            return false; // These are used up.
        default:
            return (slot >= 0) && (slot < SLOTS);
    }
}

static s32 IsTraded(s32 slot) {
    return (slot == SLOT_TRADE_DEED) || (slot == SLOT_TRADE_KEY_MAMA) || (slot == SLOT_TRADE_COUPLE);
}

static void Look(Has* has) {
    SavePlayerData* data = &gSaveContext.save.saveInfo.playerData;
    Inventory* inventory = &gSaveContext.save.saveInfo.inventory;
    s32 i;

    for (i = 0; i < SLOTS; i++) {
        has->items[i] = inventory->items[i];
    }
    has->quest = inventory->questItems & QUEST_BITS;
    for (i = 0; i <= UPG_DEKU_NUTS; i++) {
        has->upgrades[i] = CUR_UPG_VALUE(i);
    }
    has->sword = GET_CUR_EQUIP_VALUE(EQUIP_TYPE_SWORD);
    has->shield = GET_CUR_EQUIP_VALUE(EQUIP_TYPE_SHIELD);
    for (i = 0; i < DUNGEONS; i++) {
        has->dungeons[i] = inventory->dungeonItems[i];
    }
    has->magic = data->isMagicAcquired ? (data->isDoubleMagicAcquired ? 2 : 1) : 0;
    has->bank = HS_GET_BANK_RUPEES();
}

static void Tell(Goods what, u32 a, u32 b) {
    u32 words[GOODS_WORDS];

    words[0] = what;
    words[1] = a;
    words[2] = b;
    Share_SendGoods(words);
}

// With an empty "before", that is everything.
static void TellNew(Has* before, Has* now, u32 full) {
    s32 i;

    for (i = 0; i <= UPG_DEKU_NUTS; i++) {
        if (now->upgrades[i] > before->upgrades[i]) {
            Tell(GOODS_UPGRADE | full, i, now->upgrades[i]);
        }
    }
    for (i = 0; i < SLOTS; i++) {
        if (!IsShared(i) || (now->items[i] == ITEM_NONE) || (now->items[i] == before->items[i]) ||
            (IsBottle(i) && (before->items[i] != ITEM_NONE))) {
            continue;
        }
        Tell(GOODS_SLOT | full, i, IsBottle(i) ? ITEM_BOTTLE : now->items[i]);
    }
    if (now->quest & ~before->quest) {
        Tell(GOODS_QUEST | full, now->quest & ~before->quest, 0);
    }
    if (now->sword > before->sword) {
        Tell(GOODS_SWORD | full, now->sword, 0);
    }
    if (now->shield > before->shield) {
        Tell(GOODS_SHIELD | full, now->shield, 0);
    }
    for (i = 0; i < DUNGEONS; i++) {
        if (now->dungeons[i] & ~before->dungeons[i]) {
            Tell(GOODS_DUNGEON | full, i, now->dungeons[i] & ~before->dungeons[i]);
        }
    }
    if (now->magic > before->magic) {
        Tell(GOODS_MAGIC | full, now->magic, 0);
    }
}

static void TellAll(void) {
    static Has sNothing;
    static Has sNow;
    s32 i;

    bzero(&sNothing, sizeof(sNothing));
    for (i = 0; i < SLOTS; i++) {
        sNothing.items[i] = ITEM_NONE;
    }
    Look(&sNow);
    TellNew(&sNothing, &sNow, FULL);
    Tell(GOODS_BANK_SET | FULL, sNow.bank, 0);
}

static void SetBank(s32 rupees) {
    rupees = CLAMP(rupees, 0, MOST_IN_BANK);
    HS_SET_BANK_RUPEES(rupees);
    sLast.bank = rupees;
}

static s32 TakeSlot(s32 slot, s32 item, s32 isFull) {
    Inventory* inventory = &gSaveContext.save.saveInfo.inventory;
    u8 old;

    if (!IsShared(slot) || (item < 0) || (item > ITEM_MASK_GIANT) ||
        (IsBottle(slot) ? (item != ITEM_BOTTLE) : (gItemSlots[item] != slot))) {
        return false;
    }
    old = inventory->items[slot];
    if ((old == item) || ((old != ITEM_NONE) && (IsBottle(slot) || (isFull && IsTraded(slot))))) {
        return false;
    }
    inventory->items[slot] = item;
    if (old == ITEM_NONE) {
        // The same as when he had found it himself
        if (slot == SLOT_BOW) {
            inventory->ammo[slot] = CUR_CAPACITY(UPG_QUIVER);
        } else if (slot == SLOT_BOMB) {
            inventory->ammo[slot] = CUR_CAPACITY(UPG_BOMB_BAG);
        }
    }
    return true;
}

static s32 TakeSword(PlayState* play, s32 sword) {
    u8* button = &BUTTON_ITEM_EQUIP(PLAYER_FORM_HUMAN, EQUIP_SLOT_B);

    if ((sword > EQUIP_VALUE_SWORD_GILDED) || (sword <= (s32)GET_CUR_EQUIP_VALUE(EQUIP_TYPE_SWORD))) {
        return false;
    }
    SET_EQUIP_VALUE(EQUIP_TYPE_SWORD, sword);
    if (sword == EQUIP_VALUE_SWORD_RAZOR) {
        gSaveContext.save.saveInfo.playerData.swordHealth = 100;
    }
    // In some games there is something else on the button for a while.
    if ((*button == ITEM_NONE) || ((*button >= ITEM_SWORD_KOKIRI) && (*button <= ITEM_SWORD_GILDED))) {
        *button = ITEM_SWORD_KOKIRI + sword - EQUIP_VALUE_SWORD_KOKIRI;
        if (CUR_FORM == PLAYER_FORM_HUMAN) {
            Interface_LoadItemIconImpl(play, EQUIP_SLOT_B);
        }
    }
    return true;
}

static s32 TakeMagic(s32 magic) {
    SavePlayerData* data = &gSaveContext.save.saveInfo.playerData;

    if ((magic > 2) || (magic <= (data->isMagicAcquired ? (data->isDoubleMagicAcquired ? 2 : 1) : 0))) {
        return false;
    }
    data->isMagicAcquired = true;
    data->isDoubleMagicAcquired = magic == 2;
    data->magic = magic * MAGIC_NORMAL_METER;
    data->magicLevel = 0; // The game makes the bar grow by itself after this.
    return true;
}

void Goods_OnEvent(PlayState* play, u32* words) {
    Inventory* inventory = &gSaveContext.save.saveInfo.inventory;
    s32 isFull = (words[0] & FULL) != 0;
    s32 a = words[1];
    s32 b = words[2];
    s32 isNew = false;

    if (!sIsReady) {
        return;
    }
    switch (words[0] & 0xFF) {
        case GOODS_HELLO:
            if (gRole == ROLE_HOST) {
                gSendTo = 1u << gPeer;
                TellAll();
                gSendTo = TO_ALL;
            }
            return;
        case GOODS_SLOT:
            isNew = TakeSlot(a, b, isFull);
            break;
        case GOODS_QUEST:
            isNew = ((u32)a & QUEST_BITS & ~inventory->questItems) != 0;
            inventory->questItems |= (u32)a & QUEST_BITS;
            break;
        case GOODS_UPGRADE:
            if ((a >= 0) && (a <= UPG_DEKU_NUTS) && (b > (s32)CUR_UPG_VALUE(a)) && (b <= ((a == UPG_WALLET) ? 2 : 3))) {
                Inventory_ChangeUpgrade(a, b);
                isNew = true;
            }
            break;
        case GOODS_SWORD:
            isNew = TakeSword(play, a);
            break;
        case GOODS_SHIELD:
            if ((a <= EQUIP_VALUE_SHIELD_MIRROR) && (a > (s32)GET_CUR_EQUIP_VALUE(EQUIP_TYPE_SHIELD))) {
                SET_EQUIP_VALUE(EQUIP_TYPE_SHIELD, a);
                Player_SetEquipmentData(play, GET_PLAYER(play));
                isNew = true;
            }
            break;
        case GOODS_DUNGEON:
            if ((a >= 0) && (a < DUNGEONS)) {
                isNew = (b & 7 & ~inventory->dungeonItems[a]) != 0;
                inventory->dungeonItems[a] |= b & 7;
            }
            break;
        case GOODS_MAGIC:
            isNew = TakeMagic(a);
            break;
        case GOODS_BANK_SET:
            if (gRole == ROLE_JOIN) {
                if (!sHasBank) {
                    sOwnBank = HS_GET_BANK_RUPEES();
                    sHasBank = true;
                }
                SetBank(a);
            }
            return;
        case GOODS_BANK_ADD:
            if ((a > -MOST_IN_BANK - 1) && (a < MOST_IN_BANK + 1)) {
                SetBank(HS_GET_BANK_RUPEES() + a);
            }
            return;
        default:
            return;
    }
    if (isNew) {
        s32 bank = sLast.bank;

        Look(&sLast); // It came from the other one, so he doesn't have to hear about it.
        sLast.bank = bank;
        if (!isFull) {
            sNewTimer = 80;
            Audio_PlaySfx(NA_SE_SY_GET_ITEM);
        }
    }
}

// Another file is opened: nothing of what was known before counts for that one.
RECOMP_HOOK("Sram_OpenSave") void Goods_OnOpenSave(void) {
    sIsReady = false;
    sHasBank = false;
}

void Goods_Update(PlayState* play) {
    static u32 sSession;
    // Whoever joined goes by the host. The host only by whether anyone is there: each one asks for everything himself.
    s32 isConnected = (gRole == ROLE_JOIN) ? IS_THERE(0) : (gInfo[INFO_LINK] == LINK_CONNECTED);
    u32 session = (gRole == ROLE_JOIN) ? gPeerInfo[0][INFO_SESSION] : 0;
    static Has sNow;
    s32 isPlaying = (gSaveContext.gameMode == GAMEMODE_NORMAL) && (gSaveContext.fileNum != 0xFF);

    if (sNewTimer > 0) {
        sNewTimer--;
    }
    if (!isPlaying) {
        sIsReady = false;
        sHasBank = false;
        return;
    }
    if (!isConnected || (session != sSession)) {
        if (sHasBank) {
            SetBank(sOwnBank);
            sHasBank = false;
        }
        sIsReady = false;
        sSession = session;
        if (!isConnected) {
            return;
        }
    }
    if (!sIsReady) {
        sIsReady = true;
        Look(&sLast);
        if (gRole != ROLE_HOST) {
            gSendTo = 1;
            Tell(GOODS_HELLO, 0, 0);
            gSendTo = TO_ALL;
        }
        return;
    }
    Look(&sNow);
    TellNew(&sLast, &sNow, 0);
    if ((sNow.bank != sLast.bank) && ((gRole == ROLE_HOST) || sHasBank)) {
        Tell(GOODS_BANK_ADD, sNow.bank - sLast.bank, 0);
    }
    sLast = sNow;
}

s32 Goods_IsNew(void) {
    return sNewTimer > 0;
}
