// What travels between the two games, in 32-bit words. Shared by the mod and its library.
#ifndef NET_H
#define NET_H

#define PROTOCOL_VERSION 8

#define MAX_PLAYERS 4 // The host is number 0. At most 4, because of the roster.

enum {
    ST_SCENE,         // the area, or -1 when not in play
    ST_X, ST_Y, ST_Z, // floats
    ST_ROT_XY,        // from here on, two angles per word...
    ST_ROT_Z_HEAD_X,
    ST_HEAD_YZ,
    ST_UPPER_XY,
    ST_UPPER_Z_TWIST,
    ST_ROLL,          // the Goron's rolling
    ST_JOINTS,        // 22 joints of 3 angles
    ST_HORSE_ROT = ST_JOINTS + 33,
    ST_ANGLES_END, // ...up to here
    ST_SCALE_X = ST_ANGLES_END, ST_SCALE_Y, ST_SCALE_Z, // floats
    ST_Y_OFFSET, ST_HIP_OFFSET, ST_SPEED, ST_FLOOR,
    ST_HORSE_X, ST_HORSE_Y, ST_HORSE_Z,
    ST_FLOATS_END,
    ST_FACE = ST_FLOATS_END, // from here on, nothing that can be blended
    ST_MODEL,         // form, mask, left hand, right hand
    ST_EQUIP,         // sheath, shield, sword, item
    ST_FLAGS1,
    ST_FLAGS3,
    ST_HELD,          // what is carried: its kind and parameters, or 0...
    ST_HELD_HOME_XY,  // ...where it stood at first, to find the same one in the other game
    ST_HELD_HOME_Z_YAW,
    ST_HELD_THROW,    // forward and upward speed, times 256
    ST_HELD_STATE,
    ST_HORSE_INFO,    // animation plus one, or 0 without a horse, whether it jumps, frame
    ST_CLOCK,         // day and time
    ST_CLOCK_SPEED,   // and how much slower or faster it runs than usual
    ST_WORDS
};

// The root joint's first three numbers are a position rather than angles.
#define ST_ROOT_POS ST_JOINTS

enum { HELD_CARRIED, HELD_LET_GO };
enum { ROLE_OFF, ROLE_HOST, ROLE_JOIN };
enum { LINK_OFF, LINK_WAITING, LINK_CONNECTED, LINK_FAILED, LINK_OTHER_VERSION, LINK_FULL };

enum { INFO_LINK, INFO_PING, INFO_DELAY, INFO_LOST, INFO_LATE, INFO_SESSION, INFO_WAITING,
    INFO_ME, INFO_MASK, // our number, and a bit for everyone else who is there
    INFO_WORDS };

// How the host can be found
enum { WAY_SWAP, WAY_PORT, WAY_ADDRESS, WAY_AUTO, WAY_MAX }; // The last one is with a short code and a server.

// Where to go to: an address, or a code that holds one
#define CODE_LETTERS 12
#define SHORT_LETTERS 8
enum { CODE_PORT, CODE_SWAP, CODE_SHORT }; // With an open port, or without one: then the host needs a code back
enum { TG_NONE, TG_ADDRESS, TG_CODE, TG_SHORT };
enum { TG_KIND, TG_PARTS, TG_LETTERS = TG_PARTS + 4, TG_WAY = TG_LETTERS + CODE_LETTERS, TG_WORDS };

// Our own code
enum { CS_NONE, CS_LOOKING, CS_READY, CS_STRICT, CS_FAILED };
enum { CI_STATE, CI_KIND, CI_FRIENDS, CI_VIA, CI_LETTERS, CI_WORDS = CI_LETTERS + CODE_LETTERS };

enum { VIA_NOTHING, VIA_DIRECT, VIA_SERVER };

enum { OPT_PING, OPT_JITTER, OPT_LOSS, OPT_WAY, OPT_SERVERS, OPT_RELAY, OPT_WORDS }; // The last two are texts.

// Things that happen, which always arrive, once and in the right order
#define EV_MAX 60 // words in one

// What is only there to be looked at, once per tick
#define SHOW_PACKETS 3
#define SHOW_WORDS (SHOW_PACKETS * WD_PACKET)


// Townspeople, animals and enemies. Each is looked after by one of the two games, and copied by the other.
enum {
    WD_KEY,       // which one
    WD_INFO,      // joints, flags, health
    WD_X, WD_Y, WD_Z, // floats
    WD_ROT_XY,
    WD_ROT_Z_YAW, // and the way it moves
    WD_SCALE,     // float
    WD_SIZE,      // without joints
    WD_ROOT = WD_SIZE, // the root's place, two words
    WD_JOINTS = WD_ROOT + 2 // 10 bits per angle, without the root's place
};
#define WD_MAX_LIMBS 40
#define WD_MAX_WORDS (WD_JOINTS + WD_MAX_LIMBS - 1)
#define WD_LENGTH(info) (((info) >> 24) ? (WD_JOINTS + ((info) >> 24) - 1) : WD_SIZE)
#define WD_BUSY 1 // talked to, fought with or carried by this player
#define WD_DEAD 2
#define WD_FLAGS(info) (((info) >> 16) & 0xFF)
#define WD_PACKET 288 // words in one message, so that it fits everywhere
#define WD_PACKETS 2  // per tick
#define WD_BUDGET (WD_PACKET * WD_PACKETS)
#define WD_ENTITIES 128

#endif
