// LAN co-op tests. Included from coop_tests.cpp so they can share its helpers
// (Reset, Fire, SetupHudScreen, Filled, Pixel, Rand, CHECK).

#include "net.h"
#include "netproto.h"
#include "lockstep.h"
#include "netgame.h"
#include "statehash.h"
#include "rapver.h"
#ifndef _WIN32
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

extern int netg_headless;
extern uint32_t netg_test_timeout_ms;
extern int (*netg_test_pause_input)(void);
extern void (*netg_test_read_keys)(void);
int NETG_TestStartIsNew(uint32_t last, uint32_t mission, int same_session);
void NETG_TestLobbyPoll(void);
extern int netg_test_drop, netg_test_dup, netg_test_swap;
extern uint32_t netg_test_mute_until;
void NETG_TestAttach(NET_SOCKET s, const NET_ADDR *peer, uint32_t session, uint32_t mission, int mode);
void NETG_TestBuildStart(NETP_MSG *m);
int NETG_TestApplyStart(const NETP_START *s);
const LOCKSTEP *NETG_TestLockstep(void);
void NETG_TestDetach(void);
void NETG_TestApplyRec(int p, const NETP_REC *r);
uint32_t NETG_TestDataCrc(void);
void NETG_TestSettings(int *mode, char *address, int *port, int *delay, char *name);
void NETG_TestResetSettings(void);
void NETG_TestVersion(char *out);
void NETG_TestGuest(const NET_ADDR *target);
void NETG_TestTakeEvent(int *event, int *arg);
int NETG_TestGuestReturns(void);
int NETG_TestGuestMsg(const NETP_MSG *m, const NET_ADDR *from, int *refusal_shown);
extern int wRandSeed;

// ---------------------------------------------------------------------------

static void ProtoRoundTrip(const NETP_MSG &in)
{
    uint8_t buf[NETP_MAX_PACKET + 1], buf2[NETP_MAX_PACKET];
    NETP_MSG out;
    int n = NETP_Encode(&in, buf, NETP_MAX_PACKET);
    CHECK(n > 0);
    CHECK(!std::memcmp(buf, "RPLN", 4));                   // little-endian magic on the wire
    CHECK(NETP_Decode(buf, n, &out));
    CHECK(out.type == in.type && out.session == in.session);
    CHECK(NETP_Encode(&out, buf2, sizeof(buf2)) == n && !std::memcmp(buf, buf2, (size_t)n));
    for (int k = 0; k < n; k++)
        CHECK(!NETP_Decode(buf, k, &out));                 // every truncation is refused
    buf[n] = 0;
    CHECK(!NETP_Decode(buf, n + 1, &out));                 // so is trailing junk
    buf[4] ^= 1;
    CHECK(!NETP_Decode(buf, n, &out));                     // and another protocol version
    buf[4] ^= 1; buf[0] ^= 0x20;
    CHECK(!NETP_Decode(buf, n, &out));                     // and stray traffic
}

static void NetProtocol()
{
    NETP_MSG m, out;
    uint8_t buf[NETP_MAX_PACKET];

    std::memset(&m, 0, sizeof(m)); m.type = NM_HELLO; m.session = 0;
    std::memset(m.u.hello.name, 'A', NETP_NAME_LEN);         // not terminated: must come back terminated
    std::snprintf(m.u.hello.version, NETP_VERSION_LEN, "Raptor ver 0.8.3");
    m.u.hello.data_crc = 0xDEADBEEF;
    {
        int n = NETP_Encode(&m, buf, sizeof(buf));
        CHECK(NETP_Decode(buf, n, &out) && std::strlen(out.u.hello.name) == NETP_NAME_LEN - 1);
        CHECK(out.u.hello.data_crc == 0xDEADBEEF && !std::strcmp(out.u.hello.version, "Raptor ver 0.8.3"));
    }
    m.u.hello.name[NETP_NAME_LEN - 1] = 0;
    ProtoRoundTrip(m);

    std::memset(&m, 0, sizeof(m)); m.type = NM_WELCOME; m.session = 0x01020304;
    std::snprintf(m.u.welcome.name, NETP_NAME_LEN, "HOST"); m.u.welcome.player = 1;
    ProtoRoundTrip(m);
    m.u.welcome.player = 2;                                  // only P2 can join
    CHECK(!NETP_Decode(buf, NETP_Encode(&m, buf, sizeof(buf)), &out));

    std::memset(&m, 0, sizeof(m)); m.type = NM_REFUSE; m.u.refuse.reason = NR_DATA;
    std::snprintf(m.u.refuse.text, NETP_TEXT_LEN, "versions");
    ProtoRoundTrip(m);

    std::memset(&m, 0, sizeof(m)); m.type = NM_START; m.session = 77;
    NETP_START &s = m.u.start;
    s.mission = 9; s.delay = 3; s.id_pic = 4; s.score = 4000000000u; s.sweapon = -1;
    s.cur_game = 2; s.game_wave[0] = 1; s.game_wave[2] = 8; s.diff[3] = 3; s.fintrain = 1;
    s.play_diff = 3; s.enemy_mask = 63;
    std::snprintf(s.name, sizeof(s.name), "MAVERICK"); std::snprintf(s.callsign, sizeof(s.callsign), "MAV");
    s.nobjs = NETP_MAX_OBJS;
    for (int i = 0; i < NETP_MAX_OBJS; i++) { s.objs[i].type = (uint8_t)(i % S_LAST_OBJECT); s.objs[i].num = -i * 1000; s.objs[i].inuse = (uint8_t)(i & 1); }
    ProtoRoundTrip(m);
    CHECK(NETP_Decode(buf, NETP_Encode(&m, buf, sizeof(buf)), &out) && out.u.start.score == 4000000000u
          && out.u.start.sweapon == -1 && out.u.start.objs[31].num == -31000);
    s.nobjs = NETP_MAX_OBJS + 1;
    CHECK(NETP_Encode(&m, buf, sizeof(buf)) == 0);
    s.nobjs = 1; s.delay = 0;
    CHECK(!NETP_Decode(buf, NETP_Encode(&m, buf, sizeof(buf)), &out));   // delay must be 1..6
    s.delay = LS_MAX_DELAY + 1;
    CHECK(!NETP_Decode(buf, NETP_Encode(&m, buf, sizeof(buf)), &out));

    std::memset(&m, 0, sizeof(m)); m.type = NM_START_ACK; m.u.start_ack.mission = 9;
    ProtoRoundTrip(m);

    std::memset(&m, 0, sizeof(m)); m.type = NM_INPUT; m.session = 0xFFFFFFFF;
    NETP_INPUT &in = m.u.input;
    in.first = 100; in.count = NETP_MAX_RECS; in.have = 99; in.hash_frame = 96; in.hash = 0xABCDEF01;
    in.send_ms = 123456; in.echo_ms = 123000; in.ended = NF_ENDED | NF_SAW_END;
    for (int i = 0; i < NETP_MAX_RECS; i++)
    {
        in.recs[i].x = (int16_t)(-5 * i); in.recs[i].y = (int16_t)(300 + i); in.recs[i].pic = (int16_t)i;
        in.recs[i].buttons = (uint8_t)i; in.recs[i].event = NE_SPECIAL; in.recs[i].arg = (uint8_t)(200 + i);
    }
    ProtoRoundTrip(m);
    CHECK(NETP_Decode(buf, NETP_Encode(&m, buf, sizeof(buf)), &out) && out.u.input.recs[15].x == -75
          && out.u.input.recs[15].arg == 215);
    in.ended = 4;
    CHECK(!NETP_Decode(buf, NETP_Encode(&m, buf, sizeof(buf)), &out));
    in.ended = 0;
    in.count = NETP_MAX_RECS + 1;
    CHECK(NETP_Encode(&m, buf, sizeof(buf)) == 0);

    std::memset(&m, 0, sizeof(m)); m.type = NM_PAUSE; m.u.pause.frame = 5; m.u.pause.state = NP_ABORT; m.u.pause.prompt = 1; m.u.pause.left = 1;
    ProtoRoundTrip(m);
    m.u.pause.state = NP_ABORT + 1;
    CHECK(!NETP_Decode(buf, NETP_Encode(&m, buf, sizeof(buf)), &out));

    std::memset(&m, 0, sizeof(m)); m.type = NM_BYE; m.u.bye.reason = NR_QUIT;
    ProtoRoundTrip(m);
    m.type = 99;
    CHECK(NETP_Encode(&m, buf, sizeof(buf)) == 0);

    NET_ADDR a;
    char text[32];
    CHECK(NET_ParseAddr("192.168.1.20", 7311, &a) && a.ip == 0xC0A80114u && a.port == 7311);
    CHECK(NET_ParseAddr("10.0.0.5:7400", 7311, &a) && a.ip == 0x0A000005u && a.port == 7400);
    NET_FormatAddr(&a, text, sizeof(text));
    CHECK(!std::strcmp(text, "10.0.0.5:7400"));
    CHECK(NET_ParseAddr("localhost", 7311, &a) && a.ip == 0x7F000001u);
    for (const char *bad : { "", ":7311", "1.2.3.4:0", "1.2.3.4:99999", "1.2.3.4:12x" })
        CHECK(!NET_ParseAddr(bad, 7311, &a));
    std::puts("PASS LAN packets round-trip exactly; truncated, padded, foreign or out-of-range packets are refused");
}

// ---------------------------------------------------------------------------
// Lockstep engines over a simulated link with loss, duplication and reordering.

static unsigned link_seed;
static int LinkRand(int n) { link_seed = link_seed * 1664525u + 1013904223u; return (int)((link_seed >> 8) % (unsigned)n); }

static NETP_REC TruthRec(int p, uint32_t f)
{
    NETP_REC r = {};
    r.x = (int16_t)(p * 1000 + (int)(f % 997));
    r.y = (int16_t)(f * 7 % 160);
    r.pic = (int16_t)(f % 7);
    r.buttons = (uint8_t)((f * (p + 3)) & 15);
    r.event = (uint8_t)(f % 50 == 0 ? NE_SPECIAL : NE_NONE);
    r.arg = (uint8_t)p;
    return r;
}

static bool SameRec(const NETP_REC &a, const NETP_REC &b)
{
    return a.x == b.x && a.y == b.y && a.pic == b.pic && a.buttons == b.buttons && a.event == b.event && a.arg == b.arg;
}

struct Packet { int to; int due; std::vector<uint8_t> bytes; };

// Returns the frame each engine reached; checks every frame's records on both sides.
static void RunLinkedEngines(int delay, int drop, int dup, int jitter, uint32_t frames,
                             uint32_t desync_from, uint32_t out_desync[2])
{
    LOCKSTEP e[2];
    NETP_REC init[2];
    std::vector<Packet> wire;
    int submitted[2] = { 0, 0 };
    init[0] = TruthRec(0, 0); init[1] = TruthRec(1, 0);
    LS_Init(&e[0], 0, delay, init, 1);
    LS_Init(&e[1], 1, delay, init, 1);
    int tick = 0;
    while ((e[0].frame <= frames || e[1].frame <= frames) && !(e[0].desync && e[1].desync))
    {
        CHECK(++tick < 400000);                              // never deadlocks
        for (int p = 0; p < 2; p++)
        {
            LOCKSTEP &ls = e[p];
            if (ls.desync || ls.frame > frames)
                continue;
            if (!submitted[p])
            {
                NETP_REC r = TruthRec(p, ls.frame + (uint32_t)delay);
                LS_Submit(&ls, &r);
                LS_Submit(&ls, &r);                          // a repeat in the same frame is ignored
                submitted[p] = 1;
            }
            NETP_MSG m;
            LS_MakeInput(&ls, &m, 5, (uint32_t)tick + 1);
            CHECK(m.u.input.count <= NETP_MAX_RECS);
            uint8_t buf[NETP_MAX_PACKET];
            int n = NETP_Encode(&m, buf, sizeof(buf));
            CHECK(n > 0);
            if (LinkRand(100) >= drop)
            {
                int copies = LinkRand(100) < dup ? 2 : 1;
                for (int c = 0; c < copies; c++)
                    wire.push_back({ 1 - p, tick + LinkRand(jitter + 1), std::vector<uint8_t>(buf, buf + n) });
            }
        }
        for (size_t i = 0; i < wire.size();)
        {
            if (wire[i].due <= tick)
            {
                NETP_MSG m;
                CHECK(NETP_Decode(wire[i].bytes.data(), (int)wire[i].bytes.size(), &m));
                LS_OnInput(&e[wire[i].to], &m.u.input, (uint32_t)tick + 1);
                wire.erase(wire.begin() + (long)i);
            }
            else
                i++;
        }
        for (int p = 0; p < 2; p++)
        {
            LOCKSTEP &ls = e[p];
            if (ls.frame > frames || !LS_Ready(&ls))
                continue;
            NETP_REC r[2];
            LS_Records(&ls, r);
            uint32_t f = ls.frame;
            CHECK(SameRec(r[0], f <= (uint32_t)delay ? init[0] : TruthRec(0, f)));
            CHECK(SameRec(r[1], f <= (uint32_t)delay ? init[1] : TruthRec(1, f)));
            uint32_t hash = f * 2654435761u;
            if (desync_from && p == 1 && f >= desync_from)
                hash ^= 1;                                   // P2's simulation drifts here
            LS_Advance(&ls, hash);
            submitted[p] = 0;
        }
        int gap = (int)e[0].frame - (int)e[1].frame;
        CHECK(gap <= delay + 1 && gap >= -(delay + 1));      // neither runs ahead of its inputs
    }
    out_desync[0] = e[0].desync ? e[0].desync_frame : 0;
    out_desync[1] = e[1].desync ? e[1].desync_frame : 0;
    if (!desync_from)
        CHECK(e[0].frame == frames + 1 && e[1].frame == frames + 1);
}

static void LockstepFaults()
{
    uint32_t d[2];
    link_seed = 4242;
    for (int delay : { 1, 3, LS_MAX_DELAY })
    {
        RunLinkedEngines(delay, 0, 0, 0, 600, 0, d);         // clean link
        CHECK(!d[0] && !d[1]);
        RunLinkedEngines(delay, 25, 15, 6, 1500, 0, d);      // 25% loss, 15% dupes, reordering
        CHECK(!d[0] && !d[1]);
    }
    // A drifting simulation is caught by both PCs at the first hash exchange after it.
    RunLinkedEngines(2, 10, 5, 3, 1000, 301, d);
    CHECK(d[0] == 312 || d[1] == 312);
    CHECK((d[0] == 0 || d[0] == 312) && (d[1] == 0 || d[1] == 312));

    // Nonsense from the peer can't corrupt the engine.
    LOCKSTEP ls;
    NETP_REC init[2] = { TruthRec(0, 0), TruthRec(1, 0) };
    LS_Init(&ls, 0, 2, init, 1);
    NETP_INPUT in = {};
    in.have = 1000;                                          // acks records we never sent
    in.first = 500; in.count = 1;                            // far beyond anything plausible
    LS_OnInput(&ls, &in, 5);
    CHECK(ls.peer_have == 3 && ls.remote_have == 3);
    in.first = 1; in.count = 2; in.recs[0] = TruthRec(1, 99); in.recs[1] = TruthRec(1, 99);
    LS_OnInput(&ls, &in, 6);                                 // overwriting frames already fixed
    NETP_REC r[2];
    LS_Records(&ls, r);
    CHECK(SameRec(r[1], init[1]));
    std::puts("PASS lockstep keeps both PCs on identical inputs under loss, duplication and reordering; drift is caught");
}

// ---------------------------------------------------------------------------

static void UdpLoopback()
{
    NET_SOCKET a = NET_Open(0), b = NET_Open(0);
    CHECK(a != NET_INVALID_SOCKET && b != NET_INVALID_SOCKET);
    NET_ADDR to_a = { 0x7F000001u, (uint16_t)NET_LocalPort(a) }, to_b = { 0x7F000001u, (uint16_t)NET_LocalPort(b) };
    CHECK(to_a.port && to_b.port && to_a.port != to_b.port);
    uint8_t buf[NETP_MAX_PACKET];
    NET_ADDR from;
    CHECK(NET_Recv(a, &from, buf, sizeof(buf)) == 0);        // nothing waiting: no block, no error

    // A send to a closed port must not break later reads (ICMP port unreachable).
    NET_SOCKET c = NET_Open(0);
    NET_ADDR closed = { 0x7F000001u, (uint16_t)NET_LocalPort(c) };
    NET_Close(c);
    NET_Send(a, &closed, "x", 1);
    SDL_Delay(20);
    CHECK(NET_Recv(a, &from, buf, sizeof(buf)) == 0);

    LOCKSTEP e[2];
    NETP_REC init[2] = { TruthRec(0, 0), TruthRec(1, 0) };
    LS_Init(&e[0], 0, 2, init, SDL_GetTicks());
    LS_Init(&e[1], 1, 2, init, SDL_GetTicks());
    NET_SOCKET s[2] = { a, b };
    NET_ADDR dst[2] = { to_b, to_a };
    int submitted[2] = {};
    uint32_t start = SDL_GetTicks();
    link_seed = 77;
    while (e[0].frame <= 400 || e[1].frame <= 400)
    {
        CHECK(SDL_GetTicks() - start < 20000);
        for (int p = 0; p < 2; p++)
        {
            if (e[p].frame > 400)
                continue;
            if (!submitted[p])
            {
                NETP_REC r = TruthRec(p, e[p].frame + 2);
                LS_Submit(&e[p], &r);
                submitted[p] = 1;
            }
            NETP_MSG m;
            LS_MakeInput(&e[p], &m, 9, SDL_GetTicks());
            int n = NETP_Encode(&m, buf, sizeof(buf));
            if (LinkRand(100) >= 10)                         // 10% loss
                CHECK(NET_Send(s[p], &dst[p], buf, n) == n);
            int got;
            while ((got = NET_Recv(s[p], &from, buf, sizeof(buf))) > 0)
            {
                NETP_MSG in;
                CHECK(NETP_Decode(buf, got, &in) && in.type == NM_INPUT);
                CHECK(NET_SameAddr(&from, &dst[p]));
                LS_OnInput(&e[p], &in.u.input, SDL_GetTicks());
            }
            if (LS_Ready(&e[p]))
            {
                NETP_REC r[2];
                LS_Records(&e[p], r);
                uint32_t f = e[p].frame;
                CHECK(SameRec(r[0], f <= 2 ? init[0] : TruthRec(0, f)) && SameRec(r[1], f <= 2 ? init[1] : TruthRec(1, f)));
                LS_Advance(&e[p], f);
                submitted[p] = 0;
            }
        }
    }
    CHECK(!e[0].desync && !e[1].desync && e[0].rtt_ms < 1000);
    NET_Close(a);
    NET_Close(b);
    std::puts("PASS lockstep over real UDP on loopback with 10% loss; ICMP errors don't break reads");
}

// ---------------------------------------------------------------------------

static void StartRoundTrip()
{
    NETP_MSG m, wire;
    uint8_t buf[NETP_MAX_PACKET];

    Reset(1);
    std::snprintf(plr.name, sizeof(plr.name), "ICEMAN"); std::snprintf(plr.callsign, sizeof(plr.callsign), "ICE");
    plr.id_pic = 3; plr.score = 123456; plr.diff[1] = DIFF_3; plr.diff[0] = DIFF_2; plr.fintrain = 1; plr.trainflag = 0;
    OBJS_Add(S_FORWARD_GUNS); OBJS_Add(S_MINI_GUN); OBJS_Add(S_DUMB_MISSLE); OBJS_Add(S_MEGA_BOMB);
    OBJS_MakeSpecial(S_DUMB_MISSLE);
    cur_game = 1; game_wave[0] = 8; game_wave[1] = 2; game_wave[2] = 0;
    std::vector<int> types, nums, inuse;
    for (OBJ *o = first_objs.next; o != &last_objs; o = o->next) { types.push_back(o->type); nums.push_back(o->num); inuse.push_back(o->inuse); }
    int sweapon = plr.sweapon;
    // The host plays sector 2 on the level it last had set, with secret enemies on.
    curplr_diff = DIFF_2;
    cur_diff = EB_EASY_LEVEL | EB_MED_LEVEL | EB_SECRET_1 | EB_SECRET_2 | EB_SECRET_3;
    const int mask = cur_diff;

    NETG_TestBuildStart(&m);
    CHECK(NETP_Decode(buf, NETP_Encode(&m, buf, sizeof(buf)), &wire));

    // The guest starts from a different state and must end up identical.
    OBJS_Clear(); std::memset(&plr, 0, sizeof(plr)); cur_game = 0; game_wave[0] = game_wave[1] = 0; curplr_diff = DIFF_0; cur_diff = 0;
    CHECK(NETG_TestApplyStart(&wire.u.start));
    CHECK(!std::strcmp(plr.name, "ICEMAN") && !std::strcmp(plr.callsign, "ICE") && plr.id_pic == 3 && plr.score == 123456);
    CHECK(plr.sweapon == sweapon && plr.diff[1] == DIFF_3 && plr.fintrain == 1);
    CHECK(cur_game == 1 && game_wave[0] == 8 && game_wave[1] == 2);
    CHECK(curplr_diff == DIFF_2 && cur_diff == mask);        // same damage rules and same enemies
    size_t i = 0;
    for (OBJ *o = first_objs.next; o != &last_objs; o = o->next, i++)
        CHECK(i < types.size() && o->type == types[i] && o->num == nums[i] && o->inuse == inuse[i]);
    CHECK(i == types.size());                                // same inventory, same order (weapon cycling)

    // Out-of-range campaign values are refused before anything is touched.
    NETP_START bad = wire.u.start;
    bad.cur_game = 7;
    CHECK(!NETG_TestApplyStart(&bad) && cur_game == 1 && plr.score == 123456);
    bad = wire.u.start; bad.game_wave[1] = 40;
    CHECK(!NETG_TestApplyStart(&bad));
    bad = wire.u.start; bad.objs[0].type = 200;
    CHECK(!NETG_TestApplyStart(&bad) && OBJS_GetAmt(S_MINI_GUN) > 0);
    bad = wire.u.start; bad.sweapon = -2;
    CHECK(!NETG_TestApplyStart(&bad));
    bad = wire.u.start; bad.sweapon = S_LAST_OBJECT;
    CHECK(!NETG_TestApplyStart(&bad));
    for (int level : { -1, DIFF_3 + 1 })
    {
        bad = wire.u.start; bad.play_diff = level;
        CHECK(!NETG_TestApplyStart(&bad));
    }
    bad = wire.u.start; bad.cur_game = 3;                    // there are three sectors
    CHECK(!NETG_TestApplyStart(&bad));
    gameflag[1] = 0;                                         // a sector this PC has no data for
    CHECK(!NETG_TestApplyStart(&wire.u.start));
    gameflag[1] = 1;
    bad = wire.u.start; bad.diff[2] = 9;
    CHECK(!NETG_TestApplyStart(&bad));
    for (int num : { -1, 2000000000 })
    {
        bad = wire.u.start; bad.objs[0].num = num;
        CHECK(!NETG_TestApplyStart(&bad));
    }
    bad = wire.u.start; bad.nobjs = MAX_OBJS + 1;            // fits the packet but not the ship
    CHECK(!NETG_TestApplyStart(&bad));
    CHECK(OBJS_GetAmt(S_MINI_GUN) > 0 && plr.score == 123456); // still nothing touched
    bad = wire.u.start; bad.enemy_mask = EB_NOT_USED | EB_EASY_LEVEL;
    CHECK(!NETG_TestApplyStart(&bad));

    // After the host sells its damage detector, the guest doesn't get it back.
    Reset(2);
    OBJS_Add(S_DETECT); OBJS_Sell(S_DETECT);
    uint32_t sold = RAP_StateHash();
    NETG_TestBuildStart(&m);
    CHECK(NETP_Decode(buf, NETP_Encode(&m, buf, sizeof(buf)), &wire) && NETG_TestApplyStart(&wire.u.start));
    CHECK(OBJS_GetAmt(S_DETECT) == 0 && RAP_StateHash() == sold);

    // A fresh pilot has no special weapon (-1): it stays -1 and nothing is indexed with it.
    Reset(1); OBJS_Clear();
    OBJS_Add(S_FORWARD_GUNS); OBJS_Add(S_ENERGY);
    plr.sweapon = -1;
    NETG_TestBuildStart(&m);
    CHECK(m.u.start.sweapon == -1);
    CHECK(NETP_Decode(buf, NETP_Encode(&m, buf, sizeof(buf)), &wire));
    OBJS_Clear(); std::memset(&plr, 0, sizeof(plr));
    CHECK(NETG_TestApplyStart(&wire.u.start) && plr.sweapon == -1);

    // A selection that isn't an equipped special weapon is settled the same way on both PCs.
    Reset(1); OBJS_Clear();
    OBJS_Add(S_FORWARD_GUNS); OBJS_Add(S_ENERGY); OBJS_Add(S_MINI_GUN);
    plr.sweapon = S_ENERGY;
    NETG_TestBuildStart(&m);
    CHECK(plr.sweapon == S_MINI_GUN && m.u.start.sweapon == S_MINI_GUN);
    CHECK(NETP_Decode(buf, NETP_Encode(&m, buf, sizeof(buf)), &wire));
    OBJS_Clear(); std::memset(&plr, 0, sizeof(plr));
    CHECK(NETG_TestApplyStart(&wire.u.start) && plr.sweapon == S_MINI_GUN);
    std::puts("PASS the mission start gives the guest the host's exact campaign state and inventory order");
}

// ---------------------------------------------------------------------------

static void LanInputRules()
{
    NET_SOCKET s = NET_Open(0);
    NET_ADDR nowhere = { 0x7F000001u, 9 };
    char *saved_pal = palette, *saved_screen = displayscreen;

    for (int mode : { NETG_HOST, NETG_GUEST })
    {
        Reset(2); SetupHudScreen();
        NETG_TestAttach(s, &nowhere, 1, 1, mode);
        NETG_MissionBegin();
        CHECK(NETG_Active() && NETG_LocalPlayer() == (mode == NETG_GUEST ? 1 : 0));
        CHECK(NETG_MarkerColor() != 0);

        // Each player has a keyboard of their own: Alt+Enter isn't reserved.
        ipt_start = 1;
        CHECK(!IPT_BlocksFullScreenShortcut());

        // The HUD marks your own shield bar, on rows the bars never draw.
        RAP_DisplayCoopShields();
        int mine = mode == NETG_HOST ? MAP_RIGHT + 4 : MAP_LEFT - 8;
        int theirs = mode == NETG_HOST ? MAP_LEFT - 8 : MAP_RIGHT + 4;
        for (int x = mine; x < mine + 4; x++)
            CHECK(screen[x] == NETG_MarkerColor() && screen[2 * 320 + x] == NETG_MarkerColor());
        for (int x = theirs; x < theirs + 4; x++)
            CHECK(screen[x] == 0 && screen[2 * 320 + x] == 0);
        CHECK(Filled(309) == 100 && Filled(9) == 100);        // bars themselves unchanged

        NETG_TestDetach();
    }

    // Rumble: only this PC's ship, on this PC's first pad, in gamepad mode.
    CHECK(SDL_Init(SDL_INIT_GAMECONTROLLER) == 0);
    int dev = SDL_JoystickAttachVirtual(SDL_JOYSTICK_TYPE_GAMECONTROLLER, 6, 16, 0);
    CHECK(dev >= 0);
    SDL_JoystickID id = SDL_JoystickGetDeviceInstanceID(dev);
    Reset(2); IPT_CalJoy(); CHECK(IPT_JoyPadAttached(0));
    NETG_TestAttach(s, &nowhere, 1, 1, NETG_GUEST);
    control = I_JOYSTICK;
    IPT_RumblePlayer(0, RUMBLE_HIGH);                         // the host's ship: not ours
    CHECK(joy_rumble_count[0] == 0);
    IPT_RumblePlayer(1, RUMBLE_HIGH);
    CHECK(joy_rumble_count[0] == 1 && joy_rumble_count[1] == 0);
    control = I_KEYBOARD;
    IPT_RumblePlayer(1, RUMBLE_HIGH);                         // single-player rule: gamepad mode only
    CHECK(joy_rumble_count[0] == 1);
    NETG_TestDetach();
    IPT_CloJoy(1);
    CHECK(SDL_JoystickDetachVirtual(DeviceIndex(id)) == 0);
    SDL_Quit();

    // Values off the wire are clamped before they can index sprites or leave the screen.
    Reset(2);
    NETP_REC wild = {};
    wild.x = 30000; wild.y = -500; wild.pic = 99; wild.buttons = 0xFF;
    NETG_TestApplyRec(1, &wild);
    CHECK(players[1].x == PLAYERMAXX - PLAYERWIDTH && players[1].y == MINPLAYERY && players[1].pic == 6);
    CHECK(players[1].cx == players[1].x + PLAYERWIDTH / 2 && players[1].buttons[3] == 1);
    wild.x = -30000; wild.y = 30000; wild.pic = -4;
    NETG_TestApplyRec(1, &wild);
    CHECK(players[1].x == PLAYERMINX && players[1].y == MAXPLAYERY && players[1].pic == 0);
    players[1].alive = 0; players[1].x = 50;                  // wrecks don't move
    NETG_TestApplyRec(1, &wild);
    CHECK(players[1].x == 50 && players[1].buttons[0] == 0);

    NET_Close(s);
    palette = saved_pal; displayscreen = saved_screen;
    std::puts("PASS LAN players get single-player input rules: own rumble, Alt+Enter free, own bar marked");
}

// ---------------------------------------------------------------------------
// Two real processes play a game against each other through the LAN module.

#ifndef _WIN32
enum LanScenario { LAN_PLAY, LAN_PAUSE, LAN_ABORT, LAN_PAUSE_ABORT, LAN_DESYNC, LAN_QUIT, LAN_VANISH, LAN_MUTED,
                   LAN_PAUSE_LOST, LAN_REPAUSE_LOST, LAN_ABORT_LOST, LAN_END_DESYNC, LAN_END_LOST, LAN_END_QUIT,
                   LAN_END_HELLO, LAN_END_EARLY };
static const int LAN_END_FRAME = 300;    // the LAN_END_* missions are complete after this frame

static const int LAN_FRAMES = 640;

struct LanResult
{
    int frames;          // frames simulated
    int ended;           // the mission ended early
    int reason;          // NETG_EndReason()
    int pause_polls;     // times the pause loop asked for a key
    int specials;        // special-weapon events this PC sent
    int picks_applied;   // frames where a networked pick changed the special weapon
    int delay;
    uint32_t ms;         // how long this PC took
    int voided;          // the mission was finished but doesn't count
    uint32_t hashes[LAN_FRAMES + 1];
    int16_t sent[LAN_FRAMES + 1][2];      // local ship position this PC sent at frame t
    int16_t pos[LAN_FRAMES + 1][2][2];    // both ships' positions after frame t's records
    uint8_t steer[LAN_FRAMES + 1][2];     // ship p alive and steerable at frame t
};

static int lan_role, lan_scenario, lan_pause_polls, lan_outages;
static uint32_t lan_pause_entered;

// Everything this PC sends is lost for a while.
static void StartOutage(uint32_t ms) { netg_test_mute_until = SDL_GetTicks() + ms; }

static int LanPauseInput()
{
    lan_pause_polls++;
    if (!lan_pause_entered)
        lan_pause_entered = SDL_GetTicks();
    if (SDL_GetTicks() - lan_pause_entered < 80)
        return 0;
    // Both resume by themselves, but the guest never hears the host's decision
    // before the host has gone on.
    if (lan_scenario == LAN_PAUSE_LOST || lan_scenario == LAN_REPAUSE_LOST)
    {
        if (lan_role == NETG_HOST && !lan_outages)
        {
            lan_outages++;
            StartOutage(500);
        }
        lan_pause_entered = 0;                                // a later pause needs a new key press
        return 1;
    }
    // Both abort by themselves, and the host is gone before the guest hears of it.
    if (lan_scenario == LAN_ABORT_LOST)
    {
        if (lan_role == NETG_HOST && !lan_outages)
        {
            lan_outages++;
            StartOutage(1500);
        }
        return 2;
    }
    // Only one PC answers; the other must follow it.
    if (lan_scenario == LAN_PAUSE)
        return lan_role == NETG_GUEST ? 1 : 0;
    if (lan_scenario == LAN_ABORT || lan_scenario == LAN_PAUSE_ABORT)
        return lan_role == NETG_HOST ? 2 : 0;
    return 1;
}

static void RunLanPeer(int role, NET_SOCKET s, NET_ADDR peer_addr, int scenario, LanResult *res)
{
    std::memset(res, 0, sizeof(*res));
    const uint32_t started = SDL_GetTicks();
    lan_role = role; lan_scenario = scenario; lan_pause_polls = 0; lan_pause_entered = 0; lan_outages = 0;
    Reset(2); SHOTS_Clear(); ANIMS_Clear(); ESHOT_Clear(); BONUS_Clear(); SetupHudScreen();
    OBJS_Add(S_FORWARD_GUNS);
    for (int t : { S_FORWARD_GUNS, S_DUMB_MISSLE, S_MINI_GUN, S_MEGA_BOMB })
        OBJS_GetLib(t)->actf = Fire;
    OBJS_Add(S_DUMB_MISSLE); OBJS_Add(S_MINI_GUN);
    if (scenario == LAN_MUTED)
    {
        // The real weapons and sounds; only the host has its sound turned up.
        FakeAssets(true);
        for (int t : { S_FORWARD_GUNS, S_DUMB_MISSLE, S_MINI_GUN, S_MEGA_BOMB })
            OBJS_GetLib(t)->actf = SHOTS_PlayerShoot;
        fx_volume = role == NETG_HOST ? 85 : 0;
    }
    ESHOT_LIB bolt = {};
    bolt.num_frames = 4; bolt.speed = 4; bolt.hits = 3;
    std::memcpy(gpal, palette, sizeof(gpal));
    if (role == NETG_HOST)
    {
        // The host already flew a wave alone; the guest process is fresh.
        gl_cnt = 4321; think_cnt = 7; objuse_flag = 1;
        for (int i = 0; i < 3; i++) RAP_PaletteStuff();
    }
    wsrand(1234);
    RAP_ResetMissionState();                                  // as Do_Game does

    netg_headless = 1;
    netg_test_timeout_ms = scenario == LAN_VANISH ? 1500 : 4000;
    netg_test_pause_input = LanPauseInput;
    netg_test_mute_until = 0;
    netg_test_drop = 8; netg_test_dup = 5; netg_test_swap = 5;
    netg_delay = 2;
    NETG_TestAttach(s, &peer_addr, 0x5EED, 3, role);
    NETG_MissionBegin();

    soak_seed = 777;                                          // shared world events
    unsigned local_seed = role == NETG_HOST ? 1 : 2;          // each PC's own player input
    auto LocalRand = [&](int n) { local_seed = local_seed * 22695477u + 1u; return (int)((local_seed >> 16) % (unsigned)n); };
    const int keys[] = { SC_UP, SC_DOWN, SC_LEFT, SC_RIGHT, SC_LEFT_CTRL, SC_RIGHT_ALT, SC_SPACE };

    for (int t = 0; t < LAN_FRAMES; t++)
    {
        // Each PC presses keys only on its own keyboard.
        for (int k : keys) keyboard[k] = LocalRand(3) == 0;
        SyncSides();
        if (LocalRand(60) == 0)
        {
            NETG_QueueEvent(NE_SPECIAL, LocalRand(2) ? S_DUMB_MISSLE : S_MINI_GUN);
            res->specials++;
        }
        if (scenario == LAN_PAUSE && role == NETG_HOST && t == 200)
            NETG_QueueEvent(NE_PAUSE, 0);
        if (scenario == LAN_PAUSE_LOST && role == NETG_HOST && t == 200)
            NETG_QueueEvent(NE_PAUSE, 0);
        if (scenario == LAN_REPAUSE_LOST && role == NETG_HOST && (t == 200 || t == 201))
            NETG_QueueEvent(NE_PAUSE, 0);
        // The guest lacks the host's input for its last frames when the host is done.
        if (scenario == LAN_END_LOST && role == NETG_HOST && t == LAN_END_FRAME - 3)
            StartOutage(800);
        if (scenario == LAN_ABORT_LOST && role == NETG_HOST && t == 200)
            NETG_QueueEvent(NE_PAUSE, 1);
        // A join request from long ago arrives in the middle of the mission.
        if (scenario == LAN_END_HELLO && role == NETG_GUEST && t == LAN_END_FRAME - 10)
        {
            NETP_MSG hello = {};
            uint8_t buf[NETP_MAX_PACKET];
            hello.type = NM_HELLO;
            NETG_TestVersion(hello.u.hello.version);
            NET_Send(s, &peer_addr, buf, NETP_Encode(&hello, buf, sizeof(buf)));
        }
        // The host's mission ends, the guest's goes on and into a pause.
        if (scenario == LAN_END_EARLY && role == NETG_GUEST && t == LAN_END_FRAME - 1)
            NETG_QueueEvent(NE_PAUSE, 0);
        if (scenario == LAN_ABORT && role == NETG_GUEST && t == 300)
            NETG_QueueEvent(NE_PAUSE, 1);
        if (scenario == LAN_PAUSE_ABORT && t == 300)          // same frame: host pauses, guest asks to abort
            NETG_QueueEvent(NE_PAUSE, role == NETG_GUEST ? 1 : 0);
        if (role == NETG_GUEST && t == 200 && scenario == LAN_QUIT)
        {
            netg_test_drop = 0;
            NETG_Shutdown();                                  // says goodbye
            break;
        }
        if (role == NETG_GUEST && t == 200 && scenario == LAN_VANISH)
            break;                                            // just goes silent

        int sweapon_before = plr.sweapon;
        if (NETG_FrameInput(1))
        {
            res->ended = 1;
            break;
        }
        res->picks_applied += plr.sweapon != sweapon_before;   // only events change it here
        {
            const LOCKSTEP *l = NETG_TestLockstep();
            const NETP_REC &mine = l->local[(l->frame + (uint32_t)l->delay) % LS_RING];
            res->delay = l->delay;
            res->sent[t][0] = mine.x; res->sent[t][1] = mine.y;
            for (int p = 0; p < 2; p++)
            {
                res->pos[t][p][0] = (int16_t)players[p].x; res->pos[t][p][1] = (int16_t)players[p].y;
                res->steer[t][p] = players[p].alive && players[p].energy > 0 && !control_pause;
            }
        }
        RAP_SyncPlayerGlobalsFrom(RAP_FirstLivingPlayer());
        RAP_UsePlayerWeapons();
        gl_cnt++;

        // World events, identical on both PCs because the state is identical.
        if (Rand(4) == 0)
        {
            ESHOT *e = ESHOT_Get();
            if (e)
            {
                e->lib = &bolt; e->type = ES_ATPLAYER; e->speed = 1;
                e->move.x = Rand(320); e->move.y = Rand(100);
                int ti = RAP_NearestPlayerTo(e->move.x, e->move.y);
                e->move.x2 = players[ti].cx; e->move.y2 = players[ti].cy;
                InitMobj(&e->move);
            }
        }
        if (Rand(12) == 0)
        {
            SPRITE_SHIP enemy = {};
            int target = Rand(2);
            enemy.x = players[target].cx - 10 - Rand(20); enemy.x2 = enemy.x + 40;
            enemy.y = players[target].cy - 10 - Rand(20); enemy.y2 = enemy.y + 40;
            enemy.width = enemy.height = 8 + Rand(40); enemy.hits = 100;
            ENEMY_RamPlayers(&enemy);
        }
        if (Rand(20) == 0)
        {
            int who = Rand(2);
            BONUS_Add(S_ENERGY, players[who].cx - MAP_LEFT + Rand(24) - 12, players[who].cy - 1);
        }
        if (t == LAN_FRAMES - 40)
        {
            startendwave = END_FLYOFF;
            IPT_PauseControl(1);
        }
        if (t >= LAN_FRAMES - 40)
            RAP_FlyPlayersOffscreen();
        ESHOT_Think(); BONUS_Think(); SHOTS_Think(); ANIMS_Think(); OBJS_Think();
        RAP_ApplyLowShieldDamage();
        for (int i = 0; i < 2; i++)
            if (players[i].alive && players[i].energy <= 0)
                players[i].alive = players[i].draw = 0;
        RAP_DisplayCoopShields();
        RAP_PaletteStuff();
        if (scenario == LAN_DESYNC && role == NETG_GUEST && t == 150)
            wrand();                                          // a planted divergence
        if ((scenario == LAN_END_DESYNC || scenario == LAN_END_HELLO) && role == NETG_GUEST && t == LAN_END_FRAME)
            wrand();                                          // on the very last frame
        if (scenario == LAN_END_HELLO && role == NETG_GUEST && t == LAN_END_FRAME)
            StartOutage(700);                                 // and the host can't be told at once
        res->hashes[res->frames++] = RAP_StateHash();
        if (NETG_FrameEnd())
        {
            res->ended = 1;
            break;
        }
        if (RAP_LivingPlayerCount() == 0 || (scenario >= LAN_END_DESYNC && t == LAN_END_FRAME && !(scenario == LAN_END_EARLY && role == NETG_GUEST)))
            break;
    }
    if (scenario == LAN_END_QUIT && role == NETG_GUEST)
    {
        SDL_Delay(300);                                       // the host is waiting for our final state
        netg_test_drop = netg_test_swap = 0;
        NETG_Shutdown();
    }
    else if (!res->ended && !(role == NETG_GUEST && (scenario == LAN_QUIT || scenario == LAN_VANISH)))
        res->voided = NETG_MissionEnd(1);
    else if (res->ended)
        NETG_MissionEnd(0);
    res->reason = NETG_EndReason();
    res->ms = SDL_GetTicks() - started;
    if (scenario == LAN_END_HELLO && role == NETG_GUEST)
        for (int i = 0; i < 200; i++)                         // back on the waiting screen
        {
            NETG_TestLobbyPoll();
            SDL_Delay(10);
        }
    res->pause_polls = lan_pause_polls;
    IPT_PauseControl(0);
    NETG_TestDetach();
    netg_headless = 0; netg_test_timeout_ms = 0; netg_test_pause_input = NULL;
    netg_test_drop = netg_test_dup = netg_test_swap = 0;
    netg_delay = 1;
    if (scenario == LAN_MUTED)
        FakeAssets(false);
}

static void RunLanPair(int scenario, LanResult *host, LanResult *guest)
{
    NET_SOCKET a = NET_Open(0), b = NET_Open(0);
    CHECK(a != NET_INVALID_SOCKET && b != NET_INVALID_SOCKET);
    NET_ADDR to_a = { 0x7F000001u, (uint16_t)NET_LocalPort(a) }, to_b = { 0x7F000001u, (uint16_t)NET_LocalPort(b) };
    int fds[2];
    CHECK(pipe(fds) == 0);
    std::fflush(stdout); std::fflush(stderr);
    pid_t pid = fork();
    CHECK(pid >= 0);
    alarm(60);                         // a broken agreement must fail, not hang
    if (pid == 0)
    {
        close(fds[0]);
        NET_Close(a);
        RunLanPeer(NETG_GUEST, b, to_a, scenario, guest);
        size_t off = 0;
        while (off < sizeof(*guest))
        {
            ssize_t n = write(fds[1], (char *)guest + off, sizeof(*guest) - off);
            if (n <= 0) _exit(3);
            off += (size_t)n;
        }
        _exit(0);
    }
    close(fds[1]);
    NET_Close(b);
    RunLanPeer(NETG_HOST, a, to_b, scenario, host);
    size_t off = 0;
    while (off < sizeof(*guest))
    {
        ssize_t n = read(fds[0], (char *)guest + off, sizeof(*guest) - off);
        CHECK(n > 0);
        off += (size_t)n;
    }
    int status = 0;
    CHECK(waitpid(pid, &status, 0) == pid && WIFEXITED(status) && WEXITSTATUS(status) == 0);
    alarm(0);
    close(fds[0]);
    NET_Close(a);
}

static LanResult lan_host, lan_guest;

// Wait up to 3 s for one datagram on s and decode it.
static int RecvWithin(NET_SOCKET s, NETP_MSG *m, NET_ADDR *from)
{
    uint8_t buf[NETP_MAX_PACKET];
    uint32_t t = SDL_GetTicks();
    while (SDL_GetTicks() - t < 3000)
    {
        int n = NET_Recv(s, from, buf, sizeof(buf));
        if (n > 0 && NETP_Decode(buf, n, m))
            return 1;
        SDL_Delay(1);
    }
    return 0;
}

// The real host joining flow against a scripted guest in a child process.
static void LanHostHandshake()
{
    NET_SOCKET probe = NET_Open(0);
    int port = NET_LocalPort(probe);
    NET_Close(probe);
    uint32_t crc = NETG_TestDataCrc();
    Reset(1);
    std::snprintf(plr.name, sizeof(plr.name), "GOOSE");
    plr.score = 777; cur_game = 0; game_wave[0] = 3;
    OBJS_Add(S_FORWARD_GUNS);

    std::fflush(stdout); std::fflush(stderr);
    pid_t pid = fork();
    CHECK(pid >= 0);
    alarm(30);
    if (pid == 0)
    {
        NET_SOCKET g = NET_Open(0), intruder = NET_Open(0);
        NET_ADDR host = { 0x7F000001u, (uint16_t)port }, from;
        NETP_MSG m, r;
        uint8_t buf[NETP_MAX_PACKET];
        auto Send = [&](NET_SOCKET s, NETP_MSG &msg) { NET_Send(s, &host, buf, NETP_Encode(&msg, buf, sizeof(buf))); };
        std::memset(&m, 0, sizeof(m));
        m.type = NM_HELLO;
        std::snprintf(m.u.hello.name, NETP_NAME_LEN, "ROOSTER");
        std::snprintf(m.u.hello.version, NETP_VERSION_LEN, "Raptor ver 0.0.1");
        m.u.hello.data_crc = crc;
        SDL_Delay(200);                                       // let the host bind its port
        Send(g, m);
        if (!RecvWithin(g, &r, &from) || r.type != NM_REFUSE || r.u.refuse.reason != NR_VERSION) _exit(11);
        // The first LAN release plays by other rules, even if the version number matches.
        std::snprintf(m.u.hello.version, NETP_VERSION_LEN, "%.*s", NETP_VERSION_LEN - 1, startver);
        Send(g, m);
        if (!RecvWithin(g, &r, &from) || r.type != NM_REFUSE || r.u.refuse.reason != NR_VERSION) _exit(19);
        NETG_TestVersion(m.u.hello.version);
        m.u.hello.data_crc = crc ^ 0x100;
        Send(g, m);
        if (!RecvWithin(g, &r, &from) || r.type != NM_REFUSE || r.u.refuse.reason != NR_DATA) _exit(12);
        m.u.hello.data_crc = crc;
        Send(g, m);
        if (!RecvWithin(g, &r, &from) || r.type != NM_WELCOME || r.u.welcome.player != 1 || !r.session) _exit(13);
        uint32_t session = r.session;
        // The host sends the mission; a second guest is turned away meanwhile.
        if (!RecvWithin(g, &r, &from) || r.type != NM_START || r.session != session) _exit(14);
        if (std::strcmp(r.u.start.name, "GOOSE") || r.u.start.score != 777 || r.u.start.game_wave[0] != 3
            || r.u.start.nobjs < 2 || r.u.start.delay != netg_delay) _exit(15);
        Send(intruder, m);
        NETP_MSG f;
        if (!RecvWithin(intruder, &f, &from) || f.type != NM_REFUSE || f.u.refuse.reason != NR_FULL) _exit(16);
        NETP_MSG ack;
        std::memset(&ack, 0, sizeof(ack));
        ack.type = NM_START_ACK; ack.session = session; ack.u.start_ack.mission = r.u.start.mission;
        Send(g, ack);
        // Leaving the game says goodbye.
        do { if (!RecvWithin(g, &f, &from)) _exit(17); } while (f.type != NM_BYE);
        if (f.u.bye.reason != NR_QUIT) _exit(18);
        _exit(0);
    }
    netg_headless = 1;
    netg_mode = NETG_HOST;
    netg_port = port;
    CHECK(NETG_HostPrepareMission() == 1);
    CHECK(NETG_Active() && NETG_LocalPlayer() == 0);
    NETG_Shutdown();
    int status = 0;
    CHECK(waitpid(pid, &status, 0) == pid && WIFEXITED(status));
    if (WEXITSTATUS(status))
        std::fprintf(stderr, "scripted guest failed at step %d\n", WEXITSTATUS(status));
    CHECK(WEXITSTATUS(status) == 0);
    alarm(0);
    netg_headless = 0;
    netg_mode = NETG_OFF;
    netg_port = NETP_DEFAULT_PORT;
    std::puts("PASS host join flow: wrong version and wrong data refused, second guest refused, mission sent, goodbye on exit");
}

static void LanTwoProcess()
{
    // Full mission with packet faults, special-weapon picks from both PCs, the
    // fly-out and deaths: both processes must hold the same state every frame.
    RunLanPair(LAN_PLAY, &lan_host, &lan_guest);
    CHECK(!lan_host.ended && !lan_guest.ended && lan_host.reason == 0 && lan_guest.reason == 0);
    CHECK(lan_host.frames == lan_guest.frames && lan_host.frames > 100);
    for (int f = 0; f < lan_host.frames; f++)
        CHECK(lan_host.hashes[f] == lan_guest.hashes[f]);
    CHECK(lan_host.specials > 0 && lan_guest.specials > 0);
    CHECK(lan_host.picks_applied > 0 && lan_host.picks_applied == lan_guest.picks_applied);
    // Each ship follows its own PC's input, exactly `delay` frames later, on both PCs.
    int checked = 0, moved = 0;
    const int D = lan_host.delay;
    CHECK(D == 2 && lan_guest.delay == 2);
    for (int t = D; t < lan_host.frames; t++)
    {
        for (int k = 0; k < 2; k++)
        {
            CHECK(lan_host.pos[t][0][k] == lan_guest.pos[t][0][k] && lan_host.pos[t][1][k] == lan_guest.pos[t][1][k]);
            if (lan_host.steer[t][0] && lan_host.steer[t - D][0])
                CHECK(lan_host.pos[t][0][k] == lan_host.sent[t - D][k]);
            if (lan_guest.steer[t][1] && lan_guest.steer[t - D][1])
                CHECK(lan_guest.pos[t][1][k] == lan_guest.sent[t - D][k]);
        }
        checked += lan_host.steer[t][0] + lan_guest.steer[t][1];
        moved += lan_host.pos[t][0][0] != lan_host.pos[t - 1][0][0];
        moved += lan_host.pos[t][1][0] != lan_host.pos[t - 1][1][0];
    }
    CHECK(checked > 200 && moved > 100);
    int distinct = 0;
    for (int f = 1; f < lan_host.frames; f++) distinct += lan_host.hashes[f] != lan_host.hashes[f - 1];
    CHECK(distinct > lan_host.frames / 2);                    // the state really evolves

    // One PC muted, the other not: still the same game.
    RunLanPair(LAN_MUTED, &lan_host, &lan_guest);
    CHECK(!lan_host.ended && !lan_guest.ended && lan_host.frames == lan_guest.frames && lan_host.frames > 100);
    for (int f = 0; f < lan_host.frames; f++)
        CHECK(lan_host.hashes[f] == lan_guest.hashes[f]);

    // Host pauses, only the guest presses a key: both resume on the same frame.
    RunLanPair(LAN_PAUSE, &lan_host, &lan_guest);
    CHECK(!lan_host.ended && !lan_guest.ended && lan_host.pause_polls > 0 && lan_guest.pause_polls > 0);
    CHECK(lan_host.frames == lan_guest.frames);
    for (int f = 0; f < lan_host.frames; f++)
        CHECK(lan_host.hashes[f] == lan_guest.hashes[f]);

    // Guest asks "abort mission?", the host answers Esc: both end on the same frame.
    RunLanPair(LAN_ABORT, &lan_host, &lan_guest);
    CHECK(lan_host.ended && lan_guest.ended && lan_host.reason == 0 && lan_guest.reason == 0);
    CHECK(lan_host.frames == lan_guest.frames && lan_host.frames > 300 && lan_host.frames < 310);

    // Pause and abort request on the same frame: the abort prompt wins, so Esc aborts.
    RunLanPair(LAN_PAUSE_ABORT, &lan_host, &lan_guest);
    CHECK(lan_host.ended && lan_guest.ended && lan_host.reason == 0 && lan_guest.reason == 0);
    CHECK(lan_host.frames == lan_guest.frames && lan_host.frames > 300 && lan_host.frames < 310);

    // A planted divergence is caught at the next hash exchange, on both PCs.
    RunLanPair(LAN_DESYNC, &lan_host, &lan_guest);
    CHECK(lan_host.ended && lan_guest.ended);
    CHECK(lan_host.reason == NR_DESYNC && lan_guest.reason == NR_DESYNC);
    CHECK(lan_host.frames > 150 && lan_host.frames < 150 + 2 * LS_HASH_EVERY);
    for (int f = 0; f < 150; f++)
        CHECK(lan_host.hashes[f] == lan_guest.hashes[f]);

    // Both resume at once and the host's decision is lost on the way: the guest
    // must still get out of the pause, even if the host has paused again meanwhile.
    for (LanScenario scenario : { LAN_PAUSE_LOST, LAN_REPAUSE_LOST })
    {
        RunLanPair(scenario, &lan_host, &lan_guest);
        CHECK(!lan_host.ended && !lan_guest.ended && lan_host.reason == 0 && lan_guest.reason == 0);
        CHECK(lan_host.frames == lan_guest.frames && lan_host.frames > 210);
        CHECK(lan_outages == 1);
        for (int f = 0; f < lan_host.frames; f++)
            CHECK(lan_host.hashes[f] == lan_guest.hashes[f]);
    }

    // The games differ on the last frame only: the finished mission counts on neither PC.
    RunLanPair(LAN_END_DESYNC, &lan_host, &lan_guest);
    CHECK(lan_host.frames == LAN_END_FRAME + 1 && lan_guest.frames == LAN_END_FRAME + 1);
    CHECK(lan_host.reason == NR_DESYNC && lan_guest.reason == NR_DESYNC);
    // Found in the last frame itself if the peer's final state was already here, else right after it.
    CHECK(lan_host.ended || lan_host.voided);
    CHECK(lan_guest.ended || lan_guest.voided);

    // The host finishes while the guest still lacks input: it waits, and both complete.
    RunLanPair(LAN_END_LOST, &lan_host, &lan_guest);
    CHECK(lan_host.frames == LAN_END_FRAME + 1 && lan_guest.frames == LAN_END_FRAME + 1);
    CHECK(!lan_host.voided && !lan_guest.voided && lan_host.reason == 0 && lan_guest.reason == 0);

    // The games differ on the last frame, the guest's word of it is lost, and an old
    // join request suggests that the guest has simply gone on: still no win.
    RunLanPair(LAN_END_HELLO, &lan_host, &lan_guest);
    CHECK(lan_host.frames == LAN_END_FRAME + 1 && lan_host.reason == NR_DESYNC && (lan_host.ended || lan_host.voided));

    // The guest pauses on a frame that the host's mission no longer has: both must notice.
    RunLanPair(LAN_END_EARLY, &lan_host, &lan_guest);
    CHECK(lan_host.reason == NR_DESYNC && lan_guest.reason == NR_DESYNC);

    // Both abort and the host's word of it is lost: an abort all the same, and soon.
    RunLanPair(LAN_ABORT_LOST, &lan_host, &lan_guest);
    CHECK(lan_host.ended && lan_guest.ended && lan_host.reason == 0 && lan_guest.reason == 0);
    CHECK(lan_guest.ms < 3900);                               // not the 4 s after which a silent peer counts as lost

    // The guest leaves after the last frame: the host keeps the finished mission.
    RunLanPair(LAN_END_QUIT, &lan_host, &lan_guest);
    CHECK(lan_host.frames == LAN_END_FRAME + 1 && !lan_host.ended && !lan_host.voided && lan_host.reason == 0);

    // Player 2 quits: the host ends at once with "other player left".
    RunLanPair(LAN_QUIT, &lan_host, &lan_guest);
    CHECK(lan_host.ended && lan_host.reason == NR_QUIT);

    // Player 2 vanishes without a word: the host times out instead of hanging.
    uint32_t t0 = SDL_GetTicks();
    RunLanPair(LAN_VANISH, &lan_host, &lan_guest);
    CHECK(lan_host.ended && lan_host.reason == NR_TIMEOUT);
    CHECK(SDL_GetTicks() - t0 < 8000);
    std::puts("PASS two processes play over UDP with packet faults: identical state every frame; pause, abort, desync, quit, timeout and the final check all end cleanly on both");
}
#endif

// ---------------------------------------------------------------------------
// Each command-line option overrides only its own SETUP.INI setting.

static void LanSettings()
{
    const char *ini = "lan_settings_test.ini";
    FILE *f = std::fopen(ini, "w");
    CHECK(f != NULL);
    std::fputs("[Setup]\nLanMode=1\nLanAddress=10.0.0.9\nLanPort=7400\nLanDelay=3\nLanName=BOB\n", f);
    std::fclose(f);
    CHECK(INI_InitPreference(ini));

    int mode, port, delay;
    char address[64], name[64];
    auto Launch = [&](std::vector<const char *> args) {
        std::vector<char *> argv = { (char *)"raptor" };
        for (const char *a : args) argv.push_back((char *)a);
        NETG_TestResetSettings();
        NETG_ParseArgs((int)argv.size(), argv.data());
        NETG_LoadPrefs();
        NETG_TestSettings(&mode, address, &port, &delay, name);
    };

    Launch({});
    CHECK(mode == NETG_HOST && !std::strcmp(address, "10.0.0.9") && port == 7400 && delay == 3 && !std::strcmp(name, "BOB"));
    godmode = 1;                                               // would differ between the PCs
    Launch({ "-host" });
    CHECK(godmode == 0);
    Launch({ "-name", "Alice" });                              // keeps the saved host mode
    CHECK(mode == NETG_HOST && port == 7400 && delay == 3 && !std::strcmp(name, "Alice"));
    Launch({ "-join", "192.168.1.2" });                        // keeps the saved port
    CHECK(mode == NETG_GUEST && !std::strcmp(address, "192.168.1.2") && port == 7400 && delay == 3 && !std::strcmp(name, "BOB"));
    Launch({ "-join" });                                       // search the LAN instead of the saved address
    CHECK(mode == NETG_GUEST && address[0] == 0 && port == 7400);
    Launch({ "-port", "99999" });                              // an invalid value overrides nothing
    CHECK(mode == NETG_HOST && port == 7400);
    Launch({ "-host", "-port", "7500", "-netdelay", "9" });
    CHECK(mode == NETG_HOST && port == 7500 && delay == LS_MAX_DELAY && !std::strcmp(address, "10.0.0.9"));

    std::remove(ini);
    INI_InitPreference("no_such_setup_file.ini");
    NETG_TestResetSettings();
    std::puts("PASS each LAN command-line option overrides only its own saved setting");
}

// ---------------------------------------------------------------------------
// Counters a mission's simulation uses restart with every mission, so a guest
// that just joined runs the same game as a host that already flew a wave.

static void MissionStateReset()
{
    char *saved_pal = palette, *saved_screen = displayscreen;
    auto Played = [&]() {                                        // what an earlier solo wave leaves behind
        gl_cnt = 4321; think_cnt = 7; objuse_flag = 1; spark_delay = 2; flare_delay = 3;
        startfadeflag = 1; fadecnt = 5;
        for (int i = 0; i < 3; i++) RAP_PaletteStuff();
        BONUS_Think();
    };
    auto Mission = [&](bool played, bool reset) {
        std::vector<uint32_t> hashes;
        Reset(2); SetupHudScreen();                              // (the test Reset() zeroes a few counters itself)
        std::memcpy(gpal, palette, sizeof(gpal));
        if (played)
            Played();
        SHOTS_Clear(); ANIMS_Clear(); ESHOT_Clear(); BONUS_Clear();
        OBJS_Add(S_FORWARD_GUNS);
        curplr_diff = DIFF_0;
        wsrand(4096);
        if (reset)
            RAP_ResetMissionState();
        for (int t = 0; t < 200; t++)
        {
            gl_cnt++;
            if (t % 9 == 0)
                BONUS_Add(S_ENERGY, 60 + (t * 7) % 160, 10);
            if (t % 5 == 0)
                for (int i = 0; i < 2; i++)
                    players[i].energy -= 3;                      // something for the shields to recharge
            BONUS_Think(); OBJS_Think();
            RAP_PaletteStuff();                                  // draws random numbers on its own phase
            hashes.push_back(RAP_StateHash());
        }
        return hashes;
    };

    std::vector<uint32_t> fresh = Mission(false, true);
    std::vector<uint32_t> later = Mission(true, true);
    CHECK(fresh == later);
    CHECK(spark_delay == 0 && flare_delay == 0 && startfadeflag == 0 && fadecnt == 0);
    CHECK(Mission(true, false) != fresh);                        // the counters really matter

    // A weapon fired just before an aborted mission is ready again in the next one.
    Reset(2); FakeAssets(true);
    OBJS_Add(S_DEATH_RAY); plr.sweapon = S_DEATH_RAY;
    for (int mission = 0; mission < 2; mission++)
    {
        SHOTS_Clear();
        players[0].buttons[0] = players[1].buttons[0] = 1;
        RAP_UsePlayerWeapons();
        CHECK(ShotsInList() == 2);                               // both ships fire at once
    }
    FakeAssets(false);

    BONUS_Clear(); SHOTS_Clear(); ANIMS_Clear(); ESHOT_Clear();
    palette = saved_pal; displayscreen = saved_screen;
    std::puts("PASS every mission starts its simulation counters and weapon cooldowns afresh, whatever ran before");
}

// ---------------------------------------------------------------------------
// The host keeps sending the mission start until it hears a confirmation; a
// guest already in the mission must confirm again, or both wait forever.

static void LanStartReconfirm()
{
    NET_SOCKET g = NET_Open(0), h = NET_Open(0);
    CHECK(g != NET_INVALID_SOCKET && h != NET_INVALID_SOCKET);
    NET_ADDR to_h = { 0x7F000001u, (uint16_t)NET_LocalPort(h) }, to_g = { 0x7F000001u, (uint16_t)NET_LocalPort(g) };
    Reset(2);
    netg_headless = 1; netg_test_timeout_ms = 400;
    NETG_TestAttach(g, &to_h, 0x77, 5, NETG_GUEST);
    NETG_MissionBegin();

    uint8_t buf[NETP_MAX_PACKET];
    for (uint32_t mission : { 4u, 5u })                          // a stale start, then this mission's
    {
        NETP_MSG m;
        std::memset(&m, 0, sizeof(m));
        m.type = NM_START; m.session = 0x77;
        m.u.start.mission = mission; m.u.start.delay = 1;
        int len = NETP_Encode(&m, buf, sizeof(buf));
        CHECK(len > 0);
        NET_Send(h, &to_g, buf, len);
    }
    int frames = 0;                                              // the host never sends records here,
    while (!NETG_FrameInput(1) && frames < 20)                   // so the guest stalls after its first
    {                                                            // frames and times out
        CHECK(!NETG_FrameEnd());
        frames++;
    }
    CHECK(frames < 20 && NETG_EndReason() == NR_TIMEOUT);

    int acks_now = 0, acks_stale = 0;
    NETP_MSG r;
    NET_ADDR from;
    int n;
    while ((n = NET_Recv(h, &from, buf, sizeof(buf))) > 0)
        if (NETP_Decode(buf, n, &r) && r.type == NM_START_ACK && r.session == 0x77)
            (r.u.start_ack.mission == 5 ? acks_now : acks_stale)++;
    CHECK(acks_now >= 1 && acks_stale == 0);

    NETG_TestDetach();
    netg_headless = 0; netg_test_timeout_ms = 0;
    NET_Close(g); NET_Close(h);
    std::puts("PASS a guest already in the mission confirms the host's resent mission start");
}

// Holding a key must not stop a PC from answering the other one: every press is
// noticed once, at once, without waiting for the release.
static int held_key, held_second;
static void ReadHeldKeys()
{
    std::memset(keyboard, 0, sizeof(int) * 256);
    keyboard[held_key] = 1;
    if (held_second) keyboard[held_second] = 1;
}
static void ReadNoKeys() { std::memset(keyboard, 0, sizeof(int) * 256); }

static void LanHeldKeys()
{
    NET_SOCKET s = NET_Open(0);
    NET_ADDR nowhere = { 0x7F000001u, 9 };
    char *saved_pal = palette, *saved_screen = displayscreen;
    struct { int key, second, event_arg; } keys[] = {
        { SC_P, SC_NONE, 0 }, { SC_ESC, SC_NONE, 1 }, { SC_X, SC_ALT, 1 }, { SC_P, SC_ESC, 1 } };   // the abort prompt outranks a pause

    for (auto &k : keys)
    {
        Reset(2); SetupHudScreen();
        NETG_TestAttach(s, &nowhere, 1, 1, NETG_HOST);
        netg_test_read_keys = ReadNoKeys;
        NETG_MissionBegin();
        int event, arg;
        NETG_PollKeys(); NETG_TestTakeEvent(&event, &arg);
        CHECK(event == NE_NONE);
        for (int press = 0; press < 2; press++)
        {
            keyboard[k.key] = 1;
            if (k.second) keyboard[k.second] = 1;
            for (int frame = 0; frame < 50; frame++)
            {
                NETG_PollKeys(); NETG_TestTakeEvent(&event, &arg);
                CHECK(event == (frame == 0 ? NE_PAUSE : NE_NONE) && (frame || arg == k.event_arg));
                CHECK(keyboard[k.key]);
            }
            keyboard[k.key] = 0;
            if (k.second) keyboard[k.second] = 0;
            NETG_PollKeys(); NETG_TestTakeEvent(&event, &arg);
            CHECK(event == NE_NONE);
        }
        // A key that is already down when the mission starts doesn't count.
        // (Do_Game clears the keyboard state around NETG_MissionBegin.)
        held_key = k.key; held_second = k.second;
        netg_test_read_keys = ReadHeldKeys;
        KBD_Clear(); NETG_MissionBegin(); KBD_Clear();
        for (int frame = 0; frame < 5; frame++)
        {
            NETG_PollKeys(); NETG_TestTakeEvent(&event, &arg);
            CHECK(event == NE_NONE);
            ReadHeldKeys();
        }
        ReadNoKeys(); NETG_PollKeys(); ReadHeldKeys(); NETG_PollKeys(); NETG_TestTakeEvent(&event, &arg);
        CHECK(event == NE_PAUSE && arg == k.event_arg);           // but pressing it again does
        netg_test_read_keys = NULL;
        NETG_TestDetach();
    }
    NET_Close(s); KBD_Clear();
    palette = saved_pal; displayscreen = saved_screen;
    std::puts("PASS held pause and abort keys count once and never stop a LAN game");
}

#ifndef _WIN32
// With several copies of a data file around, the join check must read the one
// that the game runs on.
static void LanDataFiles()
{
    char old_dir[1024], dir[] = "/tmp/raptor_test_XXXXXX";
    CHECK(getcwd(old_dir, sizeof(old_dir)) && mkdtemp(dir) && chdir(dir) == 0);
    WriteFile("FILE0001.GLB", "upper"); WriteFile("file0001.glb", "lower");
    if (FileHas("FILE0001.GLB", "upper"))                         // not on a case-blind disk
    {
        uint32_t crc = NETG_TestDataCrc();
        WriteFile("FILE0001.GLB", "other");                       // the game prefers the lowercase file
        CHECK(NETG_TestDataCrc() == crc);
        WriteFile("file0001.glb", "other");
        CHECK(NETG_TestDataCrc() != crc);
    }
    if (geteuid() != 0 && FileHas("FILE0001.GLB", "other"))
    {
        // A lowercase file that can't be read hides the uppercase one from the game.
        CHECK(chmod("file0001.glb", 0) == 0);
        uint32_t crc = NETG_TestDataCrc();
        WriteFile("FILE0001.GLB", "again");
        CHECK(NETG_TestDataCrc() == crc);
    }
    unlink("FILE0001.GLB"); unlink("file0001.glb");
    CHECK(chdir(old_dir) == 0 && rmdir(dir) == 0);
    std::puts("PASS the join check reads the same data files as the game");
}
#endif

// A refusal is shown but never ends the guest's search, and only hosts it has
// asked have a say.
static void LanGuestRefusal()
{
    const NET_ADDR a = { 0xC0A80101u, 7311 }, b = { 0xC0A80102u, 7311 };
    NETP_MSG welcome = {}, refuse = {}, bye = {};
    int shown;
    welcome.type = NM_WELCOME; welcome.session = 5; welcome.u.welcome.player = 1;
    refuse.type = NM_REFUSE; refuse.u.refuse.reason = NR_FULL;
    std::memset(refuse.u.refuse.text, '\x01', NETP_TEXT_LEN);      // unprintable and unterminated
    bye.type = NM_BYE;

    // Joining one host by address: the others are ignored.
    NETG_TestGuest(&a);
    CHECK(!NETG_TestGuestMsg(&refuse, &b, &shown) && !shown);
    CHECK(!NETG_TestGuestMsg(&welcome, &b, &shown));
    CHECK(!NETG_TestGuestMsg(&refuse, &a, &shown) && shown);      // told why, still trying
    CHECK(NETG_TestGuestMsg(&welcome, &a, &shown) && !shown);     // a place became free

    // Searching: a busy host answers first, a free one still gets us.
    NETG_TestGuest(NULL);
    CHECK(!NETG_TestGuestMsg(&refuse, &a, &shown) && shown);
    CHECK(NETG_TestGuestMsg(&welcome, &b, &shown) && !shown);
    CHECK(NETG_TestGuestMsg(&refuse, &a, &shown));                // no longer any of a's business
    CHECK(NETG_TestGuestMsg(&bye, &a, &shown));
    CHECK(!NETG_TestGuestMsg(&refuse, &b, &shown) && shown);      // our host gave the place away
    CHECK(NETG_TestGuestMsg(&welcome, &b, &shown));
    CHECK(!NETG_TestGuestMsg(&bye, &b, &shown));
    NETG_TestDetach();

    // Mission starts: a copy of the last one is confirmed, older ones are ignored.
    CHECK(NETG_TestStartIsNew(5, 6, 1) == 2 && NETG_TestStartIsNew(5, 5, 1) == 1);
    CHECK(NETG_TestStartIsNew(5, 4, 1) == 0 && NETG_TestStartIsNew(5, 1, 1) == 0);
    CHECK(NETG_TestStartIsNew(5, 1, 0) == 2 && NETG_TestStartIsNew(0, 1, 1) == 2);    // another host, or the first one
    CHECK(NETG_TestStartIsNew(0xFFFFFFFFu, 1, 1) == 2);

    // Back from a mission: an old mission start is dropped, a goodbye still counts.
    NET_SOCKET h = NET_Open(0), g = NET_Open(0);
    NET_ADDR host = { 0x7F000001u, (uint16_t)NET_LocalPort(h) }, guest = { 0x7F000001u, (uint16_t)NET_LocalPort(g) }, from;
    uint8_t buf[NETP_MAX_PACKET];
    NETP_MSG start = {};
    start.type = NM_START; start.session = bye.session = 0x77; start.u.start.delay = 1;
    for (int left = 0; left < 2; left++)
    {
        NETG_TestAttach(g, &host, 0x77, 4, NETG_GUEST);
        for (int i = 0; i < 3; i++)
            CHECK(NET_Send(h, &guest, buf, NETP_Encode(&start, buf, sizeof(buf))) > 0);
        if (left)
            CHECK(NET_Send(h, &guest, buf, NETP_Encode(&bye, buf, sizeof(buf))) > 0);
        SDL_Delay(20);
        CHECK(NETG_TestGuestReturns() == !left);
        CHECK(NET_Recv(g, &from, buf, sizeof(buf)) == 0);
    }
    NETG_TestDetach(); netg_mode = NETG_OFF;
    NET_Close(h); NET_Close(g);
    std::puts("PASS a refused guest keeps trying, and only the hosts it asked can refuse or accept it");
}

#ifndef _WIN32
// Player 2 vanished in the hangar, leaving requests behind. A new guest who keeps
// asking must get the place soon, not hold it open for the one who left. If the
// host no longer counts on that one (counted = false), the new guest isn't even
// turned away: the old requests are worth nothing. With chatty, the other one is
// still there and says hello, but never confirms the mission.
static void LanVanishedGuest(bool counted, bool chatty = false)
{
    NET_SOCKET h = NET_Open(0), ghost = NET_Open(0);
    NET_ADDR host = { 0x7F000001u, (uint16_t)NET_LocalPort(h) }, gone = { 0x7F000001u, (uint16_t)NET_LocalPort(ghost) };
    NETP_MSG m, r;
    uint8_t buf[NETP_MAX_PACKET];
    std::memset(&m, 0, sizeof(m));
    m.type = NM_HELLO;
    NETG_TestVersion(m.u.hello.version);
    m.u.hello.data_crc = NETG_TestDataCrc();
    int len = NETP_Encode(&m, buf, sizeof(buf));
    for (int i = 0; i < 20; i++)
        NET_Send(ghost, &host, buf, len);
    Reset(1); OBJS_Add(S_FORWARD_GUNS);

    std::fflush(stdout); std::fflush(stderr);
    pid_t pid = fork();
    CHECK(pid >= 0);
    alarm(20);
    if (pid == 0)
    {
        NET_SOCKET g = NET_Open(0);
        NET_ADDR from;
        int refused = 0;
        uint32_t session = 0, t = SDL_GetTicks(), asked = 0, ghost_asked = 0;
        while (SDL_GetTicks() - t < 8000)
        {
            if (chatty && SDL_GetTicks() - ghost_asked > 400)
            {
                NET_Send(ghost, &host, buf, len);
                ghost_asked = SDL_GetTicks();
            }
            if (!session && SDL_GetTicks() - asked > (chatty ? 20u : 200u))   // more often than the place expires
            {
                NET_Send(g, &host, buf, len);
                asked = SDL_GetTicks();
            }
            uint8_t in[NETP_MAX_PACKET];
            int n = NET_Recv(g, &from, in, sizeof(in));
            if (n > 0 && NETP_Decode(in, n, &r))
            {
                if (r.type == NM_REFUSE && r.u.refuse.reason == NR_FULL) refused++;
                if (r.type == NM_WELCOME) session = r.session;
                if (r.type == NM_START && session && r.session == session)
                {
                    NETP_MSG ack = {};
                    ack.type = NM_START_ACK; ack.session = session; ack.u.start_ack.mission = r.u.start.mission;
                    NET_Send(g, &host, in, NETP_Encode(&ack, in, sizeof(in)));
                    _exit((refused > 0) == counted ? 0 : 21);
                }
            }
            SDL_Delay(1);
        }
        _exit(22);
    }
    netg_headless = 1; netg_test_timeout_ms = 1000;
    NETG_TestAttach(h, &gone, 0x1234, 7, NETG_HOST);
    if (!counted)
        NETG_TestGuest(NULL);                                     // no player 2 at all
    uint32_t t = SDL_GetTicks();
    CHECK(NETG_HostPrepareMission() == 1);
    CHECK(SDL_GetTicks() - t < (chatty ? 8000u : 3000u));
    int status = 0;
    CHECK(waitpid(pid, &status, 0) == pid && WIFEXITED(status));
    if (WEXITSTATUS(status))
        std::fprintf(stderr, "scripted guest failed at step %d\n", WEXITSTATUS(status));
    CHECK(WEXITSTATUS(status) == 0);
    alarm(0);
    NETG_TestDetach();
    netg_headless = 0; netg_test_timeout_ms = 0; netg_mode = NETG_OFF;
    NET_Close(h); NET_Close(ghost);
}
#endif

static void RunLanTests()
{
    NetProtocol();
    LockstepFaults();
    UdpLoopback();
    StartRoundTrip();
    LanInputRules();
    LanSettings();
    MissionStateReset();
    LanStartReconfirm();
    LanGuestRefusal();
    LanHeldKeys();
#ifndef _WIN32
    LanDataFiles();
    LanTwoProcess();
    LanHostHandshake();
    LanVanishedGuest(true); LanVanishedGuest(false); LanVanishedGuest(true, true);         // need the handshake's data checksum
    std::puts("PASS a guest who vanished between missions soon loses its place to one who is there");
#endif
}
