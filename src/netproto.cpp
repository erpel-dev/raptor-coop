#include "netproto.h"

#include <string.h>

typedef struct
{
    uint8_t *p;
    const uint8_t *r;
    int len, pos, err;
} NETP_BUF;

static void put8(NETP_BUF *b, uint32_t v)
{
    if (b->pos + 1 > b->len) { b->err = 1; return; }
    b->p[b->pos++] = (uint8_t)v;
}
static void put16(NETP_BUF *b, uint32_t v) { put8(b, v & 255); put8(b, (v >> 8) & 255); }
static void put32(NETP_BUF *b, uint32_t v) { put16(b, v & 0xffff); put16(b, v >> 16); }
static void putstr(NETP_BUF *b, const char *s, int n)
{
    for (int i = 0; i < n; i++)
        put8(b, (i < n - 1 && s) ? (uint8_t)s[i] : 0);   // always NUL-terminated
}

static uint32_t get8(NETP_BUF *b)
{
    if (b->pos + 1 > b->len) { b->err = 1; return 0; }
    return b->r[b->pos++];
}
static uint32_t get16(NETP_BUF *b) { uint32_t lo = get8(b); return lo | (get8(b) << 8); }
static uint32_t get32(NETP_BUF *b) { uint32_t lo = get16(b); return lo | (get16(b) << 16); }
static void getstr(NETP_BUF *b, char *s, int n)
{
    for (int i = 0; i < n; i++)
        s[i] = (char)get8(b);
    s[n - 1] = 0;
}

static void putrec(NETP_BUF *b, const NETP_REC *r)
{
    put16(b, (uint16_t)r->x);
    put16(b, (uint16_t)r->y);
    put16(b, (uint16_t)r->pic);
    put8(b, r->buttons);
    put8(b, r->event);
    put8(b, r->arg);
}

static void getrec(NETP_BUF *b, NETP_REC *r)
{
    r->x = (int16_t)get16(b);
    r->y = (int16_t)get16(b);
    r->pic = (int16_t)get16(b);
    r->buttons = (uint8_t)get8(b);
    r->event = (uint8_t)get8(b);
    r->arg = (uint8_t)get8(b);
}

int
NETP_Encode(
    const NETP_MSG *m,
    uint8_t *buf,
    int cap
)
{
    NETP_BUF b = { buf, NULL, cap, 0, 0 };
    int i;

    put32(&b, NETP_MAGIC);
    put8(&b, NETP_VERSION);
    put8(&b, m->type);
    put32(&b, m->session);

    switch (m->type)
    {
    case NM_HELLO:
        putstr(&b, m->u.hello.name, NETP_NAME_LEN);
        putstr(&b, m->u.hello.version, NETP_VERSION_LEN);
        put32(&b, m->u.hello.data_crc);
        break;
    case NM_WELCOME:
        putstr(&b, m->u.welcome.name, NETP_NAME_LEN);
        put8(&b, m->u.welcome.player);
        break;
    case NM_REFUSE:
        put8(&b, m->u.refuse.reason);
        putstr(&b, m->u.refuse.text, NETP_TEXT_LEN);
        break;
    case NM_START:
    {
        const NETP_START *s = &m->u.start;
        if (s->nobjs > NETP_MAX_OBJS)
            return 0;
        put32(&b, s->mission);
        put8(&b, s->delay);
        putstr(&b, s->name, sizeof(s->name));
        putstr(&b, s->callsign, sizeof(s->callsign));
        put32(&b, (uint32_t)s->id_pic);
        put32(&b, s->score);
        put32(&b, (uint32_t)s->sweapon);
        put32(&b, (uint32_t)s->cur_game);
        for (i = 0; i < 3; i++) put32(&b, (uint32_t)s->game_wave[i]);
        for (i = 0; i < 4; i++) put32(&b, (uint32_t)s->diff[i]);
        put32(&b, (uint32_t)s->trainflag);
        put32(&b, (uint32_t)s->fintrain);
        put32(&b, (uint32_t)s->play_diff);
        put32(&b, (uint32_t)s->enemy_mask);
        put8(&b, s->nobjs);
        for (i = 0; i < s->nobjs; i++)
        {
            put8(&b, s->objs[i].type);
            put32(&b, (uint32_t)s->objs[i].num);
            put8(&b, s->objs[i].inuse);
        }
        break;
    }
    case NM_START_ACK:
        put32(&b, m->u.start_ack.mission);
        break;
    case NM_INPUT:
    {
        const NETP_INPUT *in = &m->u.input;
        if (in->count > NETP_MAX_RECS)
            return 0;
        put32(&b, in->first);
        put8(&b, in->count);
        for (i = 0; i < in->count; i++)
            putrec(&b, &in->recs[i]);
        put32(&b, in->have);
        put32(&b, in->hash_frame);
        put32(&b, in->hash);
        put32(&b, in->send_ms);
        put32(&b, in->echo_ms);
        put8(&b, in->ended);
        break;
    }
    case NM_PAUSE:
        put32(&b, m->u.pause.frame);
        put8(&b, m->u.pause.state);
        put8(&b, m->u.pause.prompt);
        put8(&b, m->u.pause.left);
        break;
    case NM_BYE:
        put8(&b, m->u.bye.reason);
        break;
    default:
        return 0;
    }
    return b.err ? 0 : b.pos;
}

int
NETP_Decode(
    const uint8_t *buf,
    int len,
    NETP_MSG *m
)
{
    NETP_BUF b = { NULL, buf, len, 0, 0 };
    int i;

    if (!buf || len <= 0)
        return 0;
    memset(m, 0, sizeof(*m));
    if (get32(&b) != NETP_MAGIC || get8(&b) != NETP_VERSION)
        return 0;
    m->type = (uint8_t)get8(&b);
    m->session = get32(&b);

    switch (m->type)
    {
    case NM_HELLO:
        getstr(&b, m->u.hello.name, NETP_NAME_LEN);
        getstr(&b, m->u.hello.version, NETP_VERSION_LEN);
        m->u.hello.data_crc = get32(&b);
        break;
    case NM_WELCOME:
        getstr(&b, m->u.welcome.name, NETP_NAME_LEN);
        m->u.welcome.player = (uint8_t)get8(&b);
        if (m->u.welcome.player != 1)
            return 0;
        break;
    case NM_REFUSE:
        m->u.refuse.reason = (uint8_t)get8(&b);
        getstr(&b, m->u.refuse.text, NETP_TEXT_LEN);
        break;
    case NM_START:
    {
        NETP_START *s = &m->u.start;
        s->mission = get32(&b);
        s->delay = (uint8_t)get8(&b);
        getstr(&b, s->name, sizeof(s->name));
        getstr(&b, s->callsign, sizeof(s->callsign));
        s->id_pic = (int32_t)get32(&b);
        s->score = get32(&b);
        s->sweapon = (int32_t)get32(&b);
        s->cur_game = (int32_t)get32(&b);
        for (i = 0; i < 3; i++) s->game_wave[i] = (int32_t)get32(&b);
        for (i = 0; i < 4; i++) s->diff[i] = (int32_t)get32(&b);
        s->trainflag = (int32_t)get32(&b);
        s->fintrain = (int32_t)get32(&b);
        s->play_diff = (int32_t)get32(&b);
        s->enemy_mask = (int32_t)get32(&b);
        s->nobjs = (uint8_t)get8(&b);
        if (s->nobjs > NETP_MAX_OBJS || s->delay < 1 || s->delay > 6)  // LS_MAX_DELAY
            return 0;
        for (i = 0; i < s->nobjs; i++)
        {
            s->objs[i].type = (uint8_t)get8(&b);
            s->objs[i].num = (int32_t)get32(&b);
            s->objs[i].inuse = (uint8_t)get8(&b);
        }
        break;
    }
    case NM_START_ACK:
        m->u.start_ack.mission = get32(&b);
        break;
    case NM_INPUT:
    {
        NETP_INPUT *in = &m->u.input;
        in->first = get32(&b);
        in->count = (uint8_t)get8(&b);
        if (in->count > NETP_MAX_RECS)
            return 0;
        for (i = 0; i < in->count; i++)
            getrec(&b, &in->recs[i]);
        in->have = get32(&b);
        in->hash_frame = get32(&b);
        in->hash = get32(&b);
        in->send_ms = get32(&b);
        in->echo_ms = get32(&b);
        in->ended = (uint8_t)get8(&b);
        if (in->ended > (NF_ENDED | NF_SAW_END))
            return 0;
        break;
    }
    case NM_PAUSE:
        m->u.pause.frame = get32(&b);
        m->u.pause.state = (uint8_t)get8(&b);
        m->u.pause.prompt = (uint8_t)get8(&b);
        m->u.pause.left = (uint8_t)get8(&b);
        if (m->u.pause.state > NP_ABORT || m->u.pause.left > 1)
            return 0;
        break;
    case NM_BYE:
        m->u.bye.reason = (uint8_t)get8(&b);
        break;
    default:
        return 0;
    }
    // Reject truncated packets and trailing garbage alike.
    return !b.err && b.pos == len;
}

const char *
NETP_ReasonText(
    int reason
)
{
    switch (reason)
    {
    case NR_VERSION: return "GAME VERSIONS DIFFER";
    case NR_DATA:    return "GAME DATA FILES DIFFER";
    case NR_FULL:    return "HOST ALREADY HAS A PLAYER 2";
    case NR_QUIT:    return "OTHER PLAYER LEFT";
    case NR_TIMEOUT: return "CONNECTION LOST";
    case NR_DESYNC:  return "GAMES OUT OF SYNC";
    default:         return "DISCONNECTED";
    }
}
