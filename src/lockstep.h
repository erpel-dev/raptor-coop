#pragma once

/* Two-player input lockstep, independent of sockets and of the game.
 *
 * Every frame each PC produces a record for its own player and schedules it
 * `delay` frames ahead. A frame runs only once both players' records for it
 * are present, so both PCs feed identical inputs to identical simulations.
 * Records are resent until acknowledged, events ride inside records, and the
 * PCs swap a state hash every LS_HASH_EVERY frames to detect desyncs.
 * Frames are numbered from 1; 0 means "none". */

#include <stdint.h>
#include "netproto.h"

#define LS_RING          256
#define LS_HASH_EVERY    12      // about every half second at ~23 game frames/s
#define LS_MAX_DELAY     6

typedef struct
{
    int me;                      // local player index (0 = host, 1 = guest)
    int delay;                   // input delay in frames
    uint32_t frame;              // next frame to simulate
    uint32_t local_hi;           // local records exist for frames < local_hi
    uint32_t remote_have;        // remote records exist for all frames < remote_have
    uint32_t peer_have;          // the peer holds all our records < peer_have
    NETP_REC local[LS_RING];
    NETP_REC remote[LS_RING];
    uint32_t remote_slot[LS_RING];   // which frame each remote slot holds
    uint32_t hash[LS_RING];
    uint32_t hash_slot[LS_RING];     // which frame each hash slot holds
    uint32_t send_hash_frame, send_hash;
    uint32_t peer_hash_frame, peer_hash;  // a peer hash we can't check yet
    uint32_t final;              // last frame of the local mission, 0 while it runs
    uint32_t peer_final;         // same for the peer
    int peer_saw_final;          // the peer knows that our mission ended
    int desync;
    uint32_t desync_frame;
    uint32_t last_recv_ms;
    uint32_t rtt_ms;
    uint32_t peer_send_ms, peer_send_at;
} LOCKSTEP;

/* init[p] = player p's record for the first `delay` frames (start position). */
void LS_Init(LOCKSTEP *ls, int me, int delay, const NETP_REC init[2], uint32_t now_ms);

/* Local player's record for this frame's input; it runs at frame + delay.
 * Calling it again in the same frame has no effect. */
void LS_Submit(LOCKSTEP *ls, const NETP_REC *rec);

/* 1 when both records for ls->frame are present. */
int LS_Ready(const LOCKSTEP *ls);

/* Both players' records for ls->frame, indexed by player. Requires LS_Ready. */
void LS_Records(const LOCKSTEP *ls, NETP_REC out[2]);

/* The current frame has been simulated; `hash` is the state after it. */
void LS_Advance(LOCKSTEP *ls, uint32_t hash);

/* The mission is complete: the last simulated frame was its final one. From now
 * on packets carry its hash, and a peer that ends differently is a desync. */
void LS_Finish(LOCKSTEP *ls);

/* Build the input packet to send now (unacknowledged records + ack + hash). */
void LS_MakeInput(LOCKSTEP *ls, NETP_MSG *msg, uint32_t session, uint32_t now_ms);

/* Process an input packet from the peer. */
void LS_OnInput(LOCKSTEP *ls, const NETP_INPUT *in, uint32_t now_ms);

void LS_PackButtons(NETP_REC *rec, const int buttons[4]);
void LS_UnpackButtons(const NETP_REC *rec, int buttons[4]);
