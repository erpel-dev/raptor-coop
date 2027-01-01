#pragma once

/* LAN co-op wire format. Every packet: magic, protocol version, type, session.
 * All integers little-endian; decoding is bounds-checked and rejects anything
 * malformed, so stray or hostile datagrams are simply ignored. */

#include <stdint.h>

#define NETP_MAGIC          0x4E4C5052u   // "RPLN"
#define NETP_VERSION        1
#define NETP_DEFAULT_PORT   7311
#define NETP_MAX_PACKET     1200
#define NETP_NAME_LEN       16
#define NETP_VERSION_LEN    24
#define NETP_TEXT_LEN       64
#define NETP_MAX_RECS       16            // records per input packet
#define NETP_MAX_OBJS       32            // inventory entries in a mission start

typedef enum
{
    NM_HELLO = 1,       // guest -> host (unicast or broadcast): ask to join
    NM_WELCOME,         // host -> guest: accepted, session id in header
    NM_REFUSE,          // host -> guest: not accepted, with reason
    NM_START,           // host -> guest: mission parameters + shared campaign state
    NM_START_ACK,       // guest -> host: mission loaded and ready
    NM_INPUT,           // both ways, every frame: player records + ack + hash
    NM_PAUSE,           // both ways while paused: pause state agreement
    NM_BYE              // either side leaving
} NETP_TYPE;

typedef enum
{
    NR_NONE,
    NR_VERSION,         // protocol or game version differs
    NR_DATA,            // game data files differ
    NR_FULL,            // host already has a player 2
    NR_QUIT,            // player left the game
    NR_TIMEOUT,         // no traffic for too long
    NR_DESYNC           // state hashes differ
} NETP_REASON;

/* Events ride inside a player's frame record, so both PCs apply them on the
 * same frame. */
typedef enum
{
    NE_NONE,
    NE_PAUSE,           // arg 0 = pause, 1 = pause with "abort mission?" prompt
    NE_SPECIAL          // arg = special weapon type picked with a number key
} NETP_EVENT;

typedef struct
{
    int16_t x, y, pic;
    uint8_t buttons;    // bit i = buttons[i]
    uint8_t event;      // NETP_EVENT
    uint8_t arg;
} NETP_REC;

typedef struct { uint8_t type; int32_t num; uint8_t inuse; } NETP_OBJ;

typedef struct
{
    char name[NETP_NAME_LEN];
    char version[NETP_VERSION_LEN];
    uint32_t data_crc;
} NETP_HELLO;

typedef struct { char name[NETP_NAME_LEN]; uint8_t player; } NETP_WELCOME;
typedef struct { uint8_t reason; char text[NETP_TEXT_LEN]; } NETP_REFUSE;

typedef struct
{
    uint32_t mission;           // increments every mission the host starts
    uint8_t delay;              // input delay in frames, chosen by the host
    // campaign state (PLAYEROBJ fields + current wave)
    char name[20];
    char callsign[12];
    int32_t id_pic;
    uint32_t score;
    int32_t sweapon;
    int32_t cur_game;
    int32_t game_wave[3];
    int32_t diff[4];
    int32_t trainflag;
    int32_t fintrain;
    // What the host's game really uses: picking another sector doesn't refresh
    // these from diff[], and secret enemies are switched on only in cur_diff.
    int32_t play_diff;          // curplr_diff
    int32_t enemy_mask;         // cur_diff (EB_* bits)
    uint8_t nobjs;
    NETP_OBJ objs[NETP_MAX_OBJS];   // in inventory order (weapon cycling depends on it)
} NETP_START;

typedef struct { uint32_t mission; } NETP_START_ACK;

/* End of a completed mission: both PCs compare their last state before it counts. */
typedef enum
{
    NF_ENDED = 1,               // the sender's mission ended on hash_frame, with hash
    NF_SAW_END = 2              // the sender knows that the receiver's mission ended
} NETP_ENDED;

typedef struct
{
    uint32_t first;             // frame of recs[0]
    uint8_t count;
    NETP_REC recs[NETP_MAX_RECS];
    uint32_t have;              // every remote frame below this has arrived
    uint32_t hash_frame;        // a state hash the sender computed (0 = none)
    uint32_t hash;
    uint32_t send_ms;           // sender clock, echoed back for ping
    uint32_t echo_ms;
    uint8_t ended;              // NETP_ENDED bits
} NETP_INPUT;

typedef enum { NP_PAUSED, NP_RESUME, NP_ABORT } NETP_PAUSE_STATE;

typedef struct
{
    uint32_t frame;             // frame the pause started on (identifies it)
    uint8_t state;              // NETP_PAUSE_STATE
    uint8_t prompt;             // 1 = "abort mission?" prompt
    uint8_t left;               // 1 = the sender has left this pause and repeats its decision
} NETP_PAUSE;

typedef struct { uint8_t reason; } NETP_BYE;

typedef struct
{
    uint8_t type;               // NETP_TYPE
    uint32_t session;
    union
    {
        NETP_HELLO hello;
        NETP_WELCOME welcome;
        NETP_REFUSE refuse;
        NETP_START start;
        NETP_START_ACK start_ack;
        NETP_INPUT input;
        NETP_PAUSE pause;
        NETP_BYE bye;
    } u;
} NETP_MSG;

/* Returns the encoded length, or 0 if the message is invalid or too big. */
int NETP_Encode(const NETP_MSG *msg, uint8_t *buf, int cap);
/* Returns 1 and fills msg for a well-formed packet of this protocol version. */
int NETP_Decode(const uint8_t *buf, int len, NETP_MSG *msg);

const char *NETP_ReasonText(int reason);
