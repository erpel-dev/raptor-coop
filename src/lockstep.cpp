#include "lockstep.h"

#include <string.h>

#define SLOT(f) ((f) % LS_RING)

void
LS_Init(
    LOCKSTEP *ls,
    int me,
    int delay,
    const NETP_REC init[2],
    uint32_t now_ms
)
{
    uint32_t f;

    memset(ls, 0, sizeof(*ls));
    if (delay < 1)
        delay = 1;
    if (delay > LS_MAX_DELAY)
        delay = LS_MAX_DELAY;
    ls->me = me ? 1 : 0;
    ls->delay = delay;
    ls->frame = 1;
    memset(ls->remote_slot, 0xff, sizeof(ls->remote_slot));
    memset(ls->hash_slot, 0xff, sizeof(ls->hash_slot));

    // Frames 1..delay run from the known start positions on both PCs.
    for (f = 1; f <= (uint32_t)delay; f++)
    {
        ls->local[SLOT(f)] = init[ls->me];
        ls->remote[SLOT(f)] = init[1 - ls->me];
        ls->remote_slot[SLOT(f)] = f;
    }
    ls->local_hi = (uint32_t)delay + 1;
    ls->remote_have = (uint32_t)delay + 1;
    ls->peer_have = (uint32_t)delay + 1;
    ls->last_recv_ms = now_ms;
}

void
LS_Submit(
    LOCKSTEP *ls,
    const NETP_REC *rec
)
{
    uint32_t target = ls->frame + (uint32_t)ls->delay;
    if (target < ls->local_hi)
        return;  // already submitted for this frame
    ls->local[SLOT(target)] = *rec;
    ls->local_hi = target + 1;
}

int
LS_Ready(
    const LOCKSTEP *ls
)
{
    return ls->remote_have > ls->frame && ls->local_hi > ls->frame && !ls->desync;
}

void
LS_Records(
    const LOCKSTEP *ls,
    NETP_REC out[2]
)
{
    out[ls->me] = ls->local[SLOT(ls->frame)];
    out[1 - ls->me] = ls->remote[SLOT(ls->frame)];
}

static void
check_hash(
    LOCKSTEP *ls,
    uint32_t frame,
    uint32_t peer_hash
)
{
    if (ls->hash_slot[SLOT(frame)] != frame)
        return;  // too old to check
    if (ls->hash[SLOT(frame)] != peer_hash && !ls->desync)
    {
        ls->desync = 1;
        ls->desync_frame = frame;
    }
}

void
LS_Advance(
    LOCKSTEP *ls,
    uint32_t hash
)
{
    uint32_t f = ls->frame;

    ls->hash[SLOT(f)] = hash;
    ls->hash_slot[SLOT(f)] = f;
    if (f % LS_HASH_EVERY == 0)
    {
        ls->send_hash_frame = f;
        ls->send_hash = hash;
    }
    if (ls->peer_hash_frame == f)
    {
        check_hash(ls, f, ls->peer_hash);
        ls->peer_hash_frame = 0;
    }
    ls->frame = f + 1;
}

static void
check_final(
    LOCKSTEP *ls
)
{
    if (ls->final && ls->peer_final && ls->final != ls->peer_final && !ls->desync)
    {
        ls->desync = 1;
        ls->desync_frame = ls->final < ls->peer_final ? ls->final : ls->peer_final;
    }
}

void
LS_Finish(
    LOCKSTEP *ls
)
{
    ls->final = ls->frame - 1;
    ls->send_hash_frame = ls->final;
    ls->send_hash = ls->hash[SLOT(ls->final)];
    check_final(ls);
}

void
LS_MakeInput(
    LOCKSTEP *ls,
    NETP_MSG *m,
    uint32_t session,
    uint32_t now_ms
)
{
    NETP_INPUT *in = &m->u.input;
    uint32_t first = ls->peer_have, n, i;

    memset(m, 0, sizeof(*m));
    m->type = NM_INPUT;
    m->session = session;

    // Oldest unacknowledged first: the peer needs its records in order.
    n = ls->local_hi > first ? ls->local_hi - first : 0;
    if (n > NETP_MAX_RECS)
        n = NETP_MAX_RECS;
    in->first = first;
    in->count = (uint8_t)n;
    for (i = 0; i < n; i++)
        in->recs[i] = ls->local[SLOT(first + i)];
    in->have = ls->remote_have;
    in->hash_frame = ls->send_hash_frame;
    in->hash = ls->send_hash;
    in->ended = (uint8_t)((ls->final ? NF_ENDED : 0) | (ls->peer_final ? NF_SAW_END : 0));
    in->send_ms = now_ms ? now_ms : 1;
    in->echo_ms = ls->peer_send_ms ? ls->peer_send_ms + (now_ms - ls->peer_send_at) : 0;
}

void
LS_OnInput(
    LOCKSTEP *ls,
    const NETP_INPUT *in,
    uint32_t now_ms
)
{
    uint32_t i;

    ls->last_recv_ms = now_ms;

    // The peer can't hold records we haven't produced; ignore nonsense acks.
    if (in->have > ls->peer_have && in->have <= ls->local_hi)
        ls->peer_have = in->have;

    for (i = 0; i < in->count; i++)
    {
        uint32_t f = in->first + i;
        if (f < ls->remote_have)
            continue;                              // duplicate
        if (f >= ls->remote_have + LS_RING / 2)
            break;                                 // implausibly far ahead
        ls->remote[SLOT(f)] = in->recs[i];
        ls->remote_slot[SLOT(f)] = f;
    }
    while (ls->remote_slot[SLOT(ls->remote_have)] == ls->remote_have)
        ls->remote_have++;

    if (in->hash_frame)
    {
        if (in->hash_frame < ls->frame)
            check_hash(ls, in->hash_frame, in->hash);
        else
        {
            ls->peer_hash_frame = in->hash_frame;  // peer is ahead; check later
            ls->peer_hash = in->hash;
        }
    }

    if ((in->ended & NF_ENDED) && in->hash_frame)
    {
        ls->peer_final = in->hash_frame;
        check_final(ls);
    }
    if (in->ended & NF_SAW_END)
        ls->peer_saw_final = 1;

    if (in->echo_ms && now_ms - in->echo_ms < 10000)
        ls->rtt_ms = now_ms - in->echo_ms;
    if (in->send_ms)
    {
        ls->peer_send_ms = in->send_ms;
        ls->peer_send_at = now_ms;
    }
}

void
LS_PackButtons(
    NETP_REC *rec,
    const int buttons[4]
)
{
    rec->buttons = 0;
    for (int i = 0; i < 4; i++)
        if (buttons[i])
            rec->buttons |= (uint8_t)(1 << i);
}

void
LS_UnpackButtons(
    const NETP_REC *rec,
    int buttons[4]
)
{
    for (int i = 0; i < 4; i++)
        buttons[i] = (rec->buttons >> i) & 1;
}
