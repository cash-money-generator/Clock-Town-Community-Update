#ifndef LINK_H
#define LINK_H

#include "base.h"

// Playing together with someone else, through the two player mod. What happens in one game is passed on to the other.

#define LINK_BUILD 21801 // Both need the same one. What travels are plain copies of the mod's own memory.
#define LINK_EVENT 58    // words at most
#define LINK_PEERS 4     // The others have numbers below this. Ours is one of them, and stays unused.

typedef enum {
    LINK_HELLO = 1,
    LINK_SETTINGS,
    LINK_PERSON,
    LINK_SPLATS,
    LINK_GUARD,     // One more, sent after the player
    LINK_SHOT,
    LINK_GRENADE,
    LINK_FIRE,      // Of the flamethrower
    LINK_BLAST,     // What an explosion looks and sounds like. The bomb itself comes by another way.
    LINK_BREAK,
    LINK_SPROUT_HIT,
    LINK_UNIT_HIT,
    LINK_CLOCK,     // Stopped or running
    LINK_HURT,      // One of theirs hit the player of the other game.
    LINK_TRACER,
    LINK_SOUND,
    LINK_MEMORY,    // Part of something that stays in an area, see MemoryKind
    LINK_BLOOD,     // On the one who sends it. Older versions ignore this, so the build stays the same.
    LINK_RULES,     // The host: whether players can hurt each other. Ignored by older versions as well.
    LINK_PVP,       // A player hit another one.
    LINK_VEST,      // It went off.
    LINK_POLICE,    // Switched on or off in the debug menu
    LINK_SWITCH_PVP, // The same for hurting each other
    LINK_BODY,      // A bullet hit someone who is dead, or a loose part. Ignored by older versions.
    LINK_ZORA,      // What he has in his hands during an execution. Ignored as well.
    LINK_BLOOD_SEED, // From the host: what the random stains look like. Ignored by older versions.
    LINK_GUN_MOVE,  // An execution with a gun, every update. Ignored as well.
    LINK_HOLE,      // Of a bullet, exactly where it is in the game of whoever fired it
    LINK_LIE,       // Where someone who is dead lies or goes, see corpse_link.c
} LinkEvent;

// What is remembered of every area. Whoever wasn't there hears about it in the background, wherever they are.
typedef enum {
    MEM_DEAD,
    MEM_BODY,
    MEM_SPLATS,
    MEM_POOL,
    MEM_GORE,
    MEM_BREAK,
    MEM_GONE,
    MEM_HOLE,
    MEM_CRATER,
    MEM_RUBBLE,
    MEM_BLAST,
    MEM_BURNT,
    MEM_KINDS,
} MemoryKind;
#define MEM_WORDS 800 // at most
#define MEM_IS(type, bytes) ((bytes) == (s32)((sizeof(type) + 3) & ~3))

typedef enum {
    SPLAT_SPRAY,
    SPLAT_JET,
    SPLAT_CHUNKS,
    SPLAT_WOOD,
    SPLAT_EXIT,
    SPLAT_POOL,
    SPLAT_FINE,
    SPLAT_DROPLETS,
} SplatKind;

// What the other player's side of things looks like right now
typedef enum {
    SHOW_GUN = 1,
    SHOW_VEHICLE,
    SHOW_SPROUT,
    SHOW_HOST,
    SHOW_UNIT,
    SHOW_SHELL,
    SHOW_HATMAN,
} LinkShow;

s32 Link_IsOn(void);        // Connected, and both in the same area
s32 Link_IsReplaying(void); // This is something that the other one did.
void Link_SetQuiet(s32 change); // Nothing is passed on while this is above 0, because both games do it by themselves.
s32 Link_CanSend(void);
void Link_Send(LinkEvent event, u32* words, s32 size); // To everyone
void Link_SendTo(s32 peer, LinkEvent event, u32* words, s32 size);
// Returns true if it shouldn't be done at all.
s32 Link_Splat(SplatKind kind, Vec3f* pos, Vec3f* dir, s16 yaw, s32 count, f32 speed, f32 up, f32 size);
u32 Link_GetSplatSeed(void); // Of the last one. Everyone has the same.
extern s32 gLinkPeer; // The one whose things are being looked at
Player* Link_GetFriend(s32 peer); // NULL if that one isn't here
s32 Link_IsFriend(Actor* actor);
Actor* Link_GetNearest(PlayState* play, Vec3f* pos); // Any player
s32 Link_IsPuppet(NpcData* data);
void Link_SeedSever(NpcData* data);
void Link_EndSever(void);
u32 Link_GetKey(Actor* actor);
Actor* Link_FindActor(PlayState* play, u32 key);
u32 Link_Word(f32 value);
f32 Link_Float(u32 word);
void Link_Copy(void* to, void* from, s32 words);
s32 Link_IsPvp(void);
s32 Link_IsTogether(void);
void Link_SwitchPvp(s32 isOn); // Whether players can hurt each other
void Link_HurtFriend(Actor* friend, s32 damage, s32 push, s16 yaw);
void Link_AddShow(LinkShow kind, s32 index, void* data, s32 bytes);

// Settings of whoever hosts the game count for both.
u32 Setting_Get_u32(const char* name);
double Setting_Get_double(const char* name);

#define LINK_PACK(a, b) (((u32)(u16)(a) << 16) | (u16)(b))
#define LINK_HIGH(word) ((s16)((word) >> 16))
#define LINK_LOW(word) ((s16)(word))

// In the other files
void Guns_Describe(void);
void Guns_See(u32* words, s32 size);
void Guns_Unsee(void);
void Guns_SwapFriend(void);
void Guns_OnLink(PlayState* play, LinkEvent event, u32* words, s32 size);
s32 Link_GetUs(void);
void Vehicle_Describe(PlayState* play);
void Vehicle_See(u32* words, s32 size);
void Vehicle_Unsee(void);
s32 Vehicle_IsTogether(s32 peer); // In the same vehicle as our own player
void Vest_OnLink(s32 peer);
void Vest_ForgetFriend(s32 peer);
s32 Vest_IsFriendBlownUp(s32 peer);
s32 Vest_IsFriendDead(s32 peer);
s32 Vest_IsFriendInPieces(s32 peer);
// The other players, or our own Link, once they are dead. NULL for everyone else.
NpcData* Vest_GetBody(Actor* actor);
Actor* Vest_GetBodyOf(PlayState* play, s32 peer);
void Corpse_OnLink(PlayState* play, u32* words);
void CorpseLink_Touch(NpcData* data);
void CorpseLink_OnDeath(PlayState* play, NpcData* data, s32 wasDead);
void CorpseLink_TellAgain(NpcData* data);
void CorpseLink_Join(PlayState* play);
void Link_TellPerson(Actor* actor, s32 peer);
void CorpseLink_Update(PlayState* play);
void CorpseLink_OnLink(PlayState* play, u32* words, s32 size);
s32 Link_GetUs(void);
s32 Vest_DrawFriend(Actor* friend, PlayState* play, ActorFunc draw);
void Pvp_OnHit(PlayState* play, Player* player, u32* words);
s32 Vehicle_GetPose(Player* player);
void Vehicle_DrawFriend(PlayState* play);
void Vehicle_DrawFriendPlayer(Actor* actor, PlayState* play);
void Sprout_Describe(PlayState* play);
void Sprout_See(PlayState* play, LinkShow kind, s32 index, u32* words, s32 size);
void Sprout_Unsee(void);
void Sprout_Settle(void);
void Sprout_OnSound(u32* words);
void Sprout_OnHit(PlayState* play, u32* words);
void Army_Describe(PlayState* play);
void Army_See(PlayState* play, LinkShow kind, s32 index, u32* words, s32 size);
void Army_Unsee(void);
void Army_Settle(void);
void Army_OnBlast(PlayState* play, Vec3f* pos, u32 flags);
void Army_OnHit(PlayState* play, u32* words);
void Army_OnTracer(PlayState* play, u32* words);
void HatMan_Describe(void);
void HatMan_See(u32* words, s32 size);
void HatMan_Unsee(void);
void Destruction_OnBreak(PlayState* play, u32* words);
void Destruction_OnHole(PlayState* play, u32* words);
void Props_SetFriend(Player* player);

// Everything that is remembered has a bit for each player who knows about it already.
extern u8 gLinkTell; // The bit of the one who is being told now
u8 Link_GetKnown(void); // For something that happens now
s32 Link_CanTell(u8 known);
s32 Link_IsAlong(s32 scene); // Whether the one who is being told is in this area, together with us
void Link_Tell(MemoryKind kind, u32 time, void* data, s32 bytes);
#define LINK_MARK(known, set, clear) ((known) = ((known) | (set)) & ~(clear))

void Respawn_Tell(void);
void Respawn_Learn(PlayState* play, MemoryKind kind, void* data, s32 bytes);
void Respawn_MarkKnown(u8 set, u8 clear);
void Respawn_ForgetElsewhere(s32 scene);
void Splatter_Tell(void);
void Splatter_Learn(MemoryKind kind, void* data, s32 bytes);
void Splatter_MarkKnown(u8 set, u8 clear);
void Gore_Tell(void);
void Gore_Learn(void* data, s32 bytes);
void Gore_MarkKnown(u8 set, u8 clear);
void Destruction_Tell(void);
void Destruction_Learn(PlayState* play, MemoryKind kind, void* data, s32 bytes);
void Destruction_MarkKnown(u8 set, u8 clear);
void Destruction_StartOver(void);
void Carve_Tell(void);
void Carve_Learn(PlayState* play, void* data, s32 bytes);
void Carve_MarkKnown(u8 set, u8 clear);
void Carve_StartOver(void);
void TreeFire_Tell(void);
void TreeFire_Learn(void* data, s32 bytes);
void TreeFire_MarkKnown(u8 set, u8 clear);

void DebugMenu_SetClock(s32 isStopped);
s32 DebugMenu_IsClockStopped(void);

#endif
