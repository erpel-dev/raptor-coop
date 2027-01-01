#include "netgame.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <io.h>
#else
#include <unistd.h>
#endif

#include "SDL.h"
#include "common.h"
#include "rap.h"
#include "player.h"
#include "input.h"
#include "kbdapi.h"
#include "joyapi.h"
#include "imsapi.h"
#include "ptrapi.h"
#include "gfxapi.h"
#include "glbapi.h"
#include "fileids.h"
#include "objects.h"
#include "enemy.h"
#include "loadsave.h"
#include "windows.h"
#include "i_video.h"
#include "prefapi.h"
#include "fx.h"
#include "demo.h"
#include "rapver.h"
#include "net.h"
#include "netproto.h"
#include "lockstep.h"
#include "statehash.h"
#ifdef __ANDROID__
#include <jni.h>
#endif

/* On-screen key names: phones have Back and touch instead of Esc and keys. */
#ifdef __ANDROID__
#define KEY_ESC   "BACK"
#define KEY_ANY   "TAP"
#else
#define KEY_ESC   "ESC"
#define KEY_ANY   "PRESS A KEY"
#endif

int netg_mode = NETG_OFF;
int netg_port = NETP_DEFAULT_PORT;
int netg_delay = 1;

static char netg_address[64];        // guest: host to join ("" = search the LAN)
static char netg_name[NETP_NAME_LEN] = "PILOT";
// Settings given on the command line; each one overrides its SETUP.INI value.
enum { ARG_MODE = 1, ARG_ADDRESS = 2, ARG_PORT = 4, ARG_DELAY = 8, ARG_NAME = 16 };
static int args_given;

/* Session */
static NET_SOCKET sock = NET_INVALID_SOCKET;
static NET_ADDR peer;
static int have_peer;
static uint32_t session;
static char peer_name[NETP_NAME_LEN];
static uint32_t mission_id;
static uint32_t start_session;       // guest: session of the last mission it ran
static uint32_t data_crc;

/* Mission */
static int active;
static int end_reason;
static LOCKSTEP ls;
static Player shadow;                // local player's input-side state
static int shadow_valid;
static int queued_event, queued_arg;
static uint32_t last_send_ms;
static uint32_t last_pause_frame;
static int last_pause_final = -1;
static int marker_color;

/* Guest between missions */
static int guest_connected;          // a host has accepted us
static int guest_searching;          // any host will do, not just guest_target
static NET_ADDR guest_target;        // where to ask: one host, or the whole LAN
static char guest_refusal[2][80];    // why a host turned us down, and its details
static int guest_refused;
static uint32_t guest_refused_ms;

#define CONNECT_TIMEOUT_MS   30000   // first contact in a mission (map loading)
#define PLAY_TIMEOUT_MS      10000
#define START_TIMEOUT_MS     5000    // a guest that doesn't answer the mission start loses its place
#define REFUSAL_SHOWN_MS     3000    // hosts repeat it at every try, twice a second

#ifdef RAPTOR_TESTING
/* Test hooks: no drawing, injected pause keys, short timeouts, packet faults. */
int netg_headless;
uint32_t netg_test_timeout_ms;
int (*netg_test_pause_input)(void);      // 0 = nothing, 1 = a key, 2 = Esc
void (*netg_test_read_keys)(void);       // what reading the real keyboard would do
int netg_test_drop, netg_test_dup, netg_test_swap;   // percent of sent packets
uint32_t netg_test_mute_until;                       // all packets until then are lost
static uint32_t fault_seed = 99;
static int fault_roll(void)
{
    fault_seed = fault_seed * 1103515245u + 12345u;
    return (int)((fault_seed >> 16) % 100);
}
static uint32_t play_timeout(void) { return netg_test_timeout_ms ? netg_test_timeout_ms : PLAY_TIMEOUT_MS; }
static uint32_t connect_timeout(void) { return netg_test_timeout_ms ? netg_test_timeout_ms : CONNECT_TIMEOUT_MS; }
static uint32_t start_timeout(void) { return netg_test_timeout_ms ? netg_test_timeout_ms : START_TIMEOUT_MS; }
#else
#define netg_headless 0
static uint32_t play_timeout(void) { return PLAY_TIMEOUT_MS; }
static uint32_t connect_timeout(void) { return CONNECT_TIMEOUT_MS; }
static uint32_t start_timeout(void) { return START_TIMEOUT_MS; }
#endif
#define STALL_BANNER_MS      400
#define ABORT_WAIT_MS        2000
#define END_LINGER_MS        1000    // keep answering a peer that may have missed our ending

/* Raise this whenever a change makes the same inputs play out differently, or
 * changes the mission start message: both PCs must agree on it to connect. */
#define NETG_RULES           2
#define RESEND_MS            30

/* ======================================================================== */

int NETG_Active(void) { return active; }
int NETG_LocalPlayer(void) { return netg_mode == NETG_GUEST ? 1 : 0; }
int NETG_EndReason(void) { return end_reason; }
int NETG_MarkerColor(void) { return marker_color; }

static uint32_t now_ms(void) { return SDL_GetTicks(); }

/* In-mission traffic carries the mission number in its session tag, so a late
 * packet from the previous mission (frames restart at 1) is never accepted. */
static uint32_t mission_tag(void) { return session ^ (mission_id * 0x9E3779B9u); }

static void
copy_name(
    char *dst,
    const char *src
)
{
    int j = 0;
    for (int i = 0; src[i] && j < NETP_NAME_LEN - 1; i++)
        if (src[i] >= ' ' && src[i] < 127)
            dst[j++] = src[i];
    dst[j] = 0;
}

int
NETG_ParseArgs(
    int argc,
    char **argv
)
{
    for (int i = 1; i < argc; i++)
    {
        if (!strcmp(argv[i], "-host"))
        {
            netg_mode = NETG_HOST;
            args_given |= ARG_MODE;
        }
        else if (!strcmp(argv[i], "-join"))
        {
            netg_mode = NETG_GUEST;
            args_given |= ARG_MODE;
            // "-join" alone means search the LAN, so it replaces a saved address too.
            netg_address[0] = 0;
            if (i + 1 < argc && argv[i + 1][0] != '-')
                snprintf(netg_address, sizeof(netg_address), "%s", argv[++i]);
            args_given |= ARG_ADDRESS;
        }
        else if (!strcmp(argv[i], "-port") && i + 1 < argc)
        {
            int p = atoi(argv[++i]);
            if (p > 0 && p < 65536)
            {
                netg_port = p;
                args_given |= ARG_PORT;
            }
        }
        else if (!strcmp(argv[i], "-netdelay") && i + 1 < argc)
        {
            netg_delay = atoi(argv[++i]);
            if (netg_delay < 1) netg_delay = 1;
            if (netg_delay > LS_MAX_DELAY) netg_delay = LS_MAX_DELAY;
            args_given |= ARG_DELAY;
        }
        else if (!strcmp(argv[i], "-name") && i + 1 < argc)
        {
            copy_name(netg_name, argv[++i]);
            args_given |= ARG_NAME;
        }
    }
    return args_given != 0;
}

void
NETG_LoadPrefs(
    void
)
{
    char buf[64];

    if (!(args_given & ARG_MODE))
    {
        netg_mode = INI_GetPreferenceLong("Setup", "LanMode", NETG_OFF);
        if (netg_mode < NETG_OFF || netg_mode > NETG_GUEST)
            netg_mode = NETG_OFF;
    }
    if (!(args_given & ARG_ADDRESS))
        INI_GetPreference("Setup", "LanAddress", netg_address, sizeof(netg_address), "");
    if (!(args_given & ARG_PORT))
    {
        netg_port = INI_GetPreferenceLong("Setup", "LanPort", NETP_DEFAULT_PORT);
        if (netg_port <= 0 || netg_port > 65535)
            netg_port = NETP_DEFAULT_PORT;
    }
    if (!(args_given & ARG_DELAY))
    {
        netg_delay = INI_GetPreferenceLong("Setup", "LanDelay", 1);
        if (netg_delay < 1) netg_delay = 1;
        if (netg_delay > LS_MAX_DELAY) netg_delay = LS_MAX_DELAY;
    }
    if (!(args_given & ARG_NAME))
    {
        INI_GetPreference("Setup", "LanName", buf, sizeof(buf), "PILOT");
        copy_name(netg_name, buf);
    }

    // A per-PC setting that changes the game, like the cheat keys: off in LAN co-op.
    if (netg_mode != NETG_OFF)
        godmode = 0;
}

/* ======================================================================== */
/* Game data checksum: both PCs must run the same GLB files.                 */

static uint32_t
crc32_update(
    uint32_t crc,
    const uint8_t *p,
    size_t n
)
{
    crc = ~crc;
    while (n--)
    {
        crc ^= *p++;
        for (int k = 0; k < 8; k++)
            crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1)));
    }
    return ~crc;
}

static FILE *
open_glb(
    int num
)
{
    // The same places in the same order as GLB_OpenFile: with several copies
    // around, this must read the one the game runs on.
    char path[1024];
    for (int external = 0; external < 2; external++)
    {
        const char *dir = external ? RAP_GetPath() : "";
        snprintf(path, sizeof(path), "%sfile%04d.glb", dir, num);
        if (access(path, 0))                 // only its absence makes the uppercase name count
            snprintf(path, sizeof(path), "%sFILE%04d.GLB", dir, num);
        FILE *f = fopen(path, "rb");
        if (f)
            return f;
    }
    return NULL;
}

static uint32_t
game_data_crc(
    void
)
{
    static uint8_t chunk[65536];
    uint32_t crc = 0;

    for (int i = 0; i < 6; i++)          // as many as GLB_InitSystem looks for
    {
        FILE *f = open_glb(i);
        uint8_t present = f ? 1 : 0;
        crc = crc32_update(crc, &present, 1);
        if (!f)
            continue;
        size_t n;
        while ((n = fread(chunk, 1, sizeof(chunk), f)) > 0)
            crc = crc32_update(crc, chunk, n);
        fclose(f);
    }
    return crc;
}

/* ======================================================================== */
/* Transport                                                                 */

/* Android: hold a Wi-Fi multicast lock while LAN co-op is in use (see
 * RaptorSDL2Activity.setLanMulticast). No-op elsewhere. */
static void
lan_multicast(
    int on
)
{
#ifdef __ANDROID__
    JNIEnv *env = (JNIEnv *)SDL_AndroidGetJNIEnv();
    jobject activity = (jobject)SDL_AndroidGetActivity();
    if (!env || !activity)
        return;
    jclass cls = env->GetObjectClass(activity);
    jmethodID mid = cls ? env->GetStaticMethodID(cls, "setLanMulticast", "(Z)V") : NULL;
    if (mid)
        env->CallStaticVoidMethod(cls, mid, (jboolean)(on ? JNI_TRUE : JNI_FALSE));
    if (env->ExceptionCheck())
        env->ExceptionClear();
    if (cls)
        env->DeleteLocalRef(cls);
    env->DeleteLocalRef(activity);
#else
    (void)on;
#endif
}

static int
open_socket(
    void
)
{
    if (sock != NET_INVALID_SOCKET)
        return 1;
    if (!NET_Init())
        return 0;
    sock = NET_Open(netg_mode == NETG_HOST ? (uint16_t)netg_port : 0);
    if (sock == NET_INVALID_SOCKET)
        return 0;
    if (!data_crc)
        data_crc = game_data_crc() | 1;   // never 0
    lan_multicast(1);
    atexit(NETG_Shutdown);
    return 1;
}

static int
send_msg(
    const NET_ADDR *to,
    NETP_MSG *m
)
{
    uint8_t buf[NETP_MAX_PACKET];
    int len = NETP_Encode(m, buf, sizeof(buf));
    if (len <= 0)
        return 0;
#ifdef RAPTOR_TESTING
    static uint8_t held[NETP_MAX_PACKET];
    static int held_len;
    static NET_ADDR held_to;
    if (SDL_GetTicks() < netg_test_mute_until || (netg_test_drop && fault_roll() < netg_test_drop))
        return 1;
    if (netg_test_swap && !held_len && fault_roll() < netg_test_swap)
    {
        memcpy(held, buf, (size_t)len);      // send after the next packet: reordered
        held_len = len;
        held_to = *to;
        return 1;
    }
    NET_Send(sock, to, buf, len);
    if (netg_test_dup && fault_roll() < netg_test_dup)
        NET_Send(sock, to, buf, len);
    if (held_len)
    {
        NET_Send(sock, &held_to, held, held_len);
        held_len = 0;
    }
    return 1;
#else
    return NET_Send(sock, to, buf, len) > 0;
#endif
}

static void
send_simple(
    int type,
    int reason
)
{
    NETP_MSG m;
    if (!have_peer)
        return;
    memset(&m, 0, sizeof(m));
    m.type = (uint8_t)type;
    m.session = session;
    m.u.bye.reason = (uint8_t)reason;
    send_msg(&peer, &m);
}

/* The last mission, for a peer that still waits for our part of its ending after
 * we have left it (ls and the last pause keep their contents until the next one). */
static NET_ADDR last_peer;
static uint32_t last_session, last_tag;

static void
answer_last_mission(
    const NETP_MSG *m
)
{
    NETP_MSG r;

    memset(&r, 0, sizeof(r));
    if (m->type == NM_PAUSE)
    {
        if (m->u.pause.left || m->u.pause.frame != last_pause_frame || last_pause_final < 0)
            return;
        r.type = NM_PAUSE;
        r.session = last_tag;
        r.u.pause = m->u.pause;
        r.u.pause.state = (uint8_t)last_pause_final;
        r.u.pause.left = 1;
    }
    else if (ls.desync)
    {
        r.type = NM_BYE;
        r.session = last_session;
        r.u.bye.reason = NR_DESYNC;
    }
    else
    {
        // No answer to a peer that knows how our mission ended: if it has left
        // as well, the two would go on answering each other.
        if (!ls.final || (m->u.input.ended & NF_SAW_END))
            return;
        LS_OnInput(&ls, &m->u.input, now_ms());
        LS_MakeInput(&ls, &r, last_tag, now_ms());
    }
    send_msg(&last_peer, &r);
}

/* Next datagram from the current peer for this session (or a HELLO). */
static int
recv_msg(
    NETP_MSG *m,
    NET_ADDR *from
)
{
    uint8_t buf[NETP_MAX_PACKET];
    for (;;)
    {
        int len = NET_Recv(sock, from, buf, sizeof(buf));
        if (len <= 0)
            return 0;
        if (!NETP_Decode(buf, len, m))
            continue;
        if (m->type == NM_HELLO || m->type == NM_WELCOME || m->type == NM_REFUSE)
            return 1;                         // session not settled yet
        if (!active && last_tag && (m->type == NM_INPUT || m->type == NM_PAUSE)
            && m->session == last_tag && NET_SameAddr(from, &last_peer))
        {
            answer_last_mission(m);
            continue;
        }
        if (!have_peer || !NET_SameAddr(from, &peer))
            continue;
        if (m->type == NM_INPUT || m->type == NM_PAUSE)
        {
            if (m->session == mission_tag())
                return 1;
        }
        else if (m->session == session)
            return 1;
    }
}

void
NETG_Shutdown(
    void
)
{
    if (sock == NET_INVALID_SOCKET)
        return;
    if (have_peer)
        for (int i = 0; i < 5; i++)
            send_simple(NM_BYE, NR_QUIT);
    NET_Close(sock);
    sock = NET_INVALID_SOCKET;
    have_peer = 0;
    active = 0;
    lan_multicast(0);
}

/* ======================================================================== */
/* Screens                                                                   */

static FONT *
font(void)
{
    return (FONT *)GLB_GetItem(FILE104_FONT2_FNT);
}

static void
print_centered(
    int y,
    const char *text
)
{
    char tmp[128];
    snprintf(tmp, sizeof(tmp), "%s", text);
    int w = GFX_StrPixelLen(font(), tmp, (int)strlen(tmp));
    GFX_Print((320 - w) / 2, y, tmp, font(), 84);
}

/* Full-screen message, up to four lines. */
static void
show_screen(
    const char *l1,
    const char *l2,
    const char *l3,
    const char *l4
)
{
    if (netg_headless)
        return;
    memset(displaybuffer, 0, 64000);
    if (l1) print_centered(70, l1);
    if (l2) print_centered(90, l2);
    if (l3) print_centered(110, l3);
    if (l4) print_centered(140, l4);
    GFX_MarkUpdate(0, 0, 320, 200);
    GFX_DisplayUpdate();
}

/* One-line banner over the game picture. */
static void
show_banner(
    const char *text
)
{
    if (netg_headless)
        return;
    GFX_ColorBox(MAP_LEFT, 88, 320 - 2 * MAP_LEFT, 22, 0);
    print_centered(95, text);
    GFX_MarkUpdate(0, 88, 320, 22);
    GFX_DisplayUpdate();
}

/* Keys are read without waiting for their release: the other PC depends on this
 * one to keep answering. Each press counts once, however long it lasts. */
static int esc_held, abort_held, pause_held;
static int keys_fresh;               // the next poll only notes which keys are down already

static int esc_down(void) { return KBD_Key(SC_ESC) || JOY_GetButton(JOYBACK); }
static int abort_down(void) { return esc_down() || (KBD_Key(SC_X) && KBD_Key(SC_ALT)); }
static int pause_down(void) { return KBD_Key(SC_P) || JOY_GetButton(JOYSTART); }

static int
newly_down(
    int *held,
    int down
)
{
    int pressed = down && !*held;
    *held = down;
    return pressed;
}

static int esc_pressed(void) { return newly_down(&esc_held, esc_down()); }

/* Keys that are down now don't count until they are pressed again. */
static void
ignore_held_keys(
    void
)
{
    esc_held = esc_down();
    abort_held = abort_down();
    pause_held = pause_down();
}

static int
any_key_down(
    void
)
{
    for (int i = 0; i < 256; i++)
        if (KBD_Key(i))
            return 1;
    return JOY_GetInput() || mouseb1 || mouseb2 || mouseb3;
}

static void
wait_key_release(
    void
)
{
    uint32_t t = now_ms();
    while ((IMS_IsAck() || any_key_down()) && now_ms() - t < 3000)
    {
        I_GetEvent();
        SDL_Delay(5);
    }
    ignore_held_keys();
    KBD_Clear();
}

static void
message_and_wait(
    const char *l1,
    const char *l2
)
{
    wait_key_release();
    uint32_t t = now_ms();
    while (now_ms() - t < 60000)
    {
        show_screen(l1, l2, NULL, KEY_ANY);
        if (IMS_IsAck() || esc_pressed())
            break;
    }
    wait_key_release();
}

/* ======================================================================== */
/* Mission start message (host -> guest)                                     */

/* Both PCs settle the selected special weapon the same way before a mission:
 * -1 (none, as for a fresh pilot) stays, anything not equipped as a special
 * weapon moves to the next one that is. */
static void
settle_special(
    void
)
{
    if (plr.sweapon == -1)
        return;
    if (plr.sweapon < 0 || plr.sweapon >= S_LAST_OBJECT
        || !OBJS_IsEquip(plr.sweapon) || !OBJS_GetLib(plr.sweapon)->specialw)
        OBJS_GetNext();
}

static void
build_start(
    NETP_MSG *m
)
{
    NETP_START *s = &m->u.start;
    OBJ *cur;

    settle_special();
    memset(m, 0, sizeof(*m));
    m->type = NM_START;
    m->session = session;
    s->mission = mission_id;
    s->delay = (uint8_t)netg_delay;
    memcpy(s->name, plr.name, sizeof(s->name));
    s->name[sizeof(s->name) - 1] = 0;
    memcpy(s->callsign, plr.callsign, sizeof(s->callsign));
    s->callsign[sizeof(s->callsign) - 1] = 0;
    s->id_pic = plr.id_pic;
    s->score = plr.score;
    s->sweapon = plr.sweapon;
    s->cur_game = cur_game;
    for (int i = 0; i < 3; i++) s->game_wave[i] = game_wave[i];
    for (int i = 0; i < 4; i++) s->diff[i] = plr.diff[i];
    s->trainflag = plr.trainflag;
    s->fintrain = plr.fintrain;
    s->play_diff = curplr_diff;
    s->enemy_mask = cur_diff;
    for (cur = first_objs.next; cur != &last_objs && s->nobjs < NETP_MAX_OBJS; cur = cur->next)
    {
        s->objs[s->nobjs].type = (uint8_t)cur->type;
        s->objs[s->nobjs].num = cur->num;
        s->objs[s->nobjs].inuse = (uint8_t)cur->inuse;
        s->nobjs++;
    }
}

/* What a guest does with a mission start: 0 = nothing (a late copy of an earlier
 * one), 1 = confirm again (it has played this one), 2 = play it. */
static int
start_is_new(
    uint32_t mission
)
{
    if (start_session != session || mission_id == 0)
        return 2;
    return mission == mission_id ? 1 : (int32_t)(mission - mission_id) > 0 ? 2 : 0;
}

static int
apply_start(
    const NETP_START *s
)
{
    OBJ inobj;

    if (s->cur_game < 0 || s->cur_game > 2 || !gameflag[s->cur_game] || s->nobjs > MAX_OBJS)
        return 0;
    for (int i = 0; i < 3; i++)
        if (s->game_wave[i] < 0 || s->game_wave[i] > 8)
            return 0;
    for (int i = 0; i < s->nobjs; i++)
        if (s->objs[i].type >= S_LAST_OBJECT || s->objs[i].num < 0
            || s->objs[i].num > OBJS_GetLib(s->objs[i].type)->max_cnt)
            return 0;
    for (int i = 0; i < 4; i++)
        if (s->diff[i] < DIFF_0 || s->diff[i] > DIFF_3)
            return 0;
    if (s->sweapon < -1 || s->sweapon >= S_LAST_OBJECT)
        return 0;
    if (s->play_diff < DIFF_0 || s->play_diff > DIFF_3)
        return 0;
    if (s->enemy_mask & ~(EB_SECRET_1 | EB_SECRET_2 | EB_SECRET_3 | EB_EASY_LEVEL | EB_MED_LEVEL | EB_HARD_LEVEL))
        return 0;

    OBJS_Clear();
    memset(&plr, 0, sizeof(plr));
    memcpy(plr.name, s->name, sizeof(plr.name));
    memcpy(plr.callsign, s->callsign, sizeof(plr.callsign));
    plr.id_pic = s->id_pic;
    plr.score = s->score;
    plr.sweapon = s->sweapon;
    plr.cur_game = s->cur_game;
    for (int i = 0; i < 3; i++) plr.game_wave[i] = s->game_wave[i];
    for (int i = 0; i < 4; i++) plr.diff[i] = s->diff[i];
    plr.trainflag = s->trainflag;
    plr.fintrain = s->fintrain;
    for (int i = 0; i < s->nobjs; i++)
    {
        memset(&inobj, 0, sizeof(inobj));
        inobj.type = s->objs[i].type;
        inobj.num = s->objs[i].num;
        inobj.inuse = s->objs[i].inuse;
        if (!OBJS_Load(&inobj))
            break;
    }
    cur_game = s->cur_game;
    for (int i = 0; i < 3; i++) game_wave[i] = s->game_wave[i];
    settle_special();
    curplr_diff = s->play_diff;
    cur_diff = s->enemy_mask;
    netg_delay = s->delay;
    mission_id = s->mission;
    start_session = session;
    return 1;
}

/* ======================================================================== */
/* Host                                                                      */

/* Version sent when joining: the release number and the rules revision, such
 * as "0.8.3-coop.3 r2". */
static void
net_version(
    char out[NETP_VERSION_LEN]
)
{
    char release[NETP_VERSION_LEN - 5] = "";     // room for " r" and the revision
    sscanf(startver, "Raptor ver %18s", release);
    snprintf(out, NETP_VERSION_LEN, "%s r%d", release, NETG_RULES);
}

static int
version_ok(
    const NETP_HELLO *h
)
{
    char mine[NETP_VERSION_LEN];
    net_version(mine);
    return !strncmp(h->version, mine, NETP_VERSION_LEN - 1);
}

/* 1 = the sender is our player 2 (now or already). */
static int
handle_hello(
    const NETP_MSG *m,
    const NET_ADDR *from
)
{
    NETP_MSG r;
    memset(&r, 0, sizeof(r));

    if (have_peer && !NET_SameAddr(from, &peer))
    {
        r.type = NM_REFUSE;
        r.u.refuse.reason = NR_FULL;
        send_msg(from, &r);
        return 0;
    }
    if (!version_ok(&m->u.hello) || m->u.hello.data_crc != data_crc)
    {
        r.type = NM_REFUSE;
        r.u.refuse.reason = version_ok(&m->u.hello) ? NR_DATA : NR_VERSION;
        char mine[NETP_VERSION_LEN];
        net_version(mine);
        snprintf(r.u.refuse.text, sizeof(r.u.refuse.text), "HOST RUNS %s", mine);
        send_msg(from, &r);
        return 0;
    }
    if (!have_peer)
    {
        peer = *from;
        have_peer = 1;
        session = (now_ms() * 2654435761u) ^ (from->ip + from->port) ^ (uint32_t)rand();
        if (!session)
            session = 1;
        copy_name(peer_name, m->u.hello.name);
    }
    r.type = NM_WELCOME;
    r.session = session;
    r.u.welcome.player = 1;
    snprintf(r.u.welcome.name, sizeof(r.u.welcome.name), "%s", netg_name);
    send_msg(&peer, &r);
    return 1;
}

static void
drop_peer(
    void
)
{
    have_peer = 0;
    session = 0;
}

int
NETG_HostPrepareMission(
    void
)
{
    char addr_line[64], tmp[32];
    NETP_MSG m, start;
    NET_ADDR from;
    uint32_t last_start = 0, start_since = 0;
    int cant_play = 0;

    active = 0;
    end_reason = 0;
    if (netg_mode != NETG_HOST)
        return 0;
    if (!open_socket())
    {
        message_and_wait("LAN CO-OP: CAN'T OPEN THE NETWORK PORT", "PLAYING THIS MISSION ALONE");
        return 0;
    }

    // Requests that piled up while the host was in the hangar may be from guests
    // long gone. Whoever still wants to join asks again within a moment.
    while (recv_msg(&m, &from))
        if (m.type == NM_BYE)
            drop_peer();

    NET_ADDR me = { NET_LocalIPv4(), (uint16_t)netg_port };
    if (me.ip)
    {
        NET_FormatAddr(&me, tmp, sizeof(tmp));
        snprintf(addr_line, sizeof(addr_line), "JOIN ADDRESS: %s", tmp);
    }
    else
        snprintf(addr_line, sizeof(addr_line), "PORT %d", netg_port);

    if (!netg_headless)
    {
        GFX_SetPalette(palette, 0);
        wait_key_release();
    }
    mission_id++;

    for (;;)
    {
        while (recv_msg(&m, &from))
        {
            if (m.type == NM_HELLO)
            {
                // Only a new player 2 gets the full time to answer the mission start.
                int known = have_peer;
                if (handle_hello(&m, &from) && !known)
                {
                    start_since = 0;
                    cant_play = 0;
                }
            }
            else if (m.type == NM_START_ACK && m.u.start_ack.mission == mission_id)
            {
                active = 1;
                return 1;
            }
            else if (m.type == NM_BYE)
            {
                cant_play = m.u.bye.reason == NR_DATA;
                drop_peer();
            }
        }

        if (have_peer)
        {
            // Send the mission until player 2 confirms it.
            if (!start_since)
                start_since = now_ms();
            if (now_ms() - last_start > 250)
            {
                build_start(&start);
                send_msg(&peer, &start);
                last_start = now_ms();
            }
            if (now_ms() - start_since > start_timeout())
                drop_peer();       // stopped answering; wait for a new HELLO
        }

        char who[64];
        snprintf(who, sizeof(who), "PLAYER 2: %s", have_peer ? peer_name : cant_play ? "CAN'T PLAY THIS MISSION" : "NOT CONNECTED");
        show_screen("WAITING FOR PLAYER 2", addr_line, who, KEY_ESC " = PLAY THIS MISSION ALONE");
        if (esc_pressed())
        {
            wait_key_release();
            return 0;
        }
    }
}

/* ======================================================================== */
/* Guest                                                                     */

static void
play_wave_song(
    void
)
{
    extern int songsg1[], songsg2[], songsg3[];
    int w = game_wave[cur_game];
    switch (cur_game)
    {
    default:
    case 0: SND_PlaySong(songsg1[w], 1, 1); break;
    case 1: SND_PlaySong(songsg2[w], 1, 1); break;
    case 2: SND_PlaySong(songsg3[w], 1, 1); break;
    }
}

/* A host's answer while the guest waits between missions. */
static void
guest_lobby_msg(
    const NETP_MSG *m,
    const NET_ADDR *from,
    char *result,
    int result_cap
)
{
    // Once connected only our host counts; before that, the one we asked for.
    if (guest_connected ? !NET_SameAddr(from, &peer) : !guest_searching && !NET_SameAddr(from, &guest_target))
        return;

    if (m->type == NM_WELCOME)
    {
        // A renewed welcome (the host dropped us and took us back) updates the session.
        peer = *from;
        have_peer = 1;
        session = m->session;
        copy_name(peer_name, m->u.welcome.name);
        guest_connected = 1;
        guest_refused = 0;
    }
    else if (m->type == NM_REFUSE)
    {
        // Keep asking: the host may get a free place, and another one on the LAN may accept us.
        int j = 0;
        if (guest_connected)
        {
            guest_connected = 0;
            drop_peer();
        }
        snprintf(guest_refusal[0], sizeof(guest_refusal[0]), "HOST REFUSED: %s", NETP_ReasonText(m->u.refuse.reason));
        for (int i = 0; i < NETP_TEXT_LEN && m->u.refuse.text[i]; i++)
            if (m->u.refuse.text[i] >= ' ' && m->u.refuse.text[i] < 127)
                guest_refusal[1][j++] = m->u.refuse.text[i];
        guest_refusal[1][j] = 0;
        guest_refused = 1;
        guest_refused_ms = now_ms();
    }
    else if (m->type == NM_BYE && guest_connected)
    {
        guest_connected = 0;
        drop_peer();
        snprintf(result, result_cap, "HOST LEFT THE GAME");
    }
}

/* Back from a mission, which takes a few seconds. A mission start that waited in
 * the socket all that time may be one the host has given up on; flying off on it
 * would leave both PCs waiting for each other. A host that still wants us repeats it. */
static void
guest_drop_old_msgs(
    char *result,
    int result_cap
)
{
    NETP_MSG m;
    NET_ADDR from;
    while (recv_msg(&m, &from))
        if (m.type == NM_BYE)
            guest_lobby_msg(&m, &from, result, result_cap);
}

static int
guest_refusal_shown(
    void
)
{
    return !guest_connected && guest_refused && now_ms() - guest_refused_ms < REFUSAL_SHOWN_MS;
}

void
NETG_GuestMain(
    void
)
{
    NETP_MSG m, hello;
    NET_ADDR from;
    char line2[96], result[96] = "";
    uint32_t last_hello = 0;
    int can_send = 1;

    guest_connected = 0;
    guest_refused = 0;
    guest_searching = netg_address[0] == 0;

    if (!open_socket())
    {
        message_and_wait("LAN CO-OP: CAN'T OPEN A NETWORK SOCKET", NULL);
        EXIT_Clean();
    }
    if (guest_searching)
        guest_target = NET_BroadcastAddr((uint16_t)netg_port);
    else if (!NET_ParseAddr(netg_address, (uint16_t)netg_port, &guest_target))
    {
        message_and_wait("LAN CO-OP: UNKNOWN HOST ADDRESS", netg_address);
        EXIT_Clean();
    }

    memset(&hello, 0, sizeof(hello));
    hello.type = NM_HELLO;
    snprintf(hello.u.hello.name, sizeof(hello.u.hello.name), "%s", netg_name);
    net_version(hello.u.hello.version);
    hello.u.hello.data_crc = data_crc;

    GFX_SetPalette(palette, 0);
    SND_PlaySong(FILE058_HANGAR_MUS, 1, 1);

    for (;;)
    {
        while (recv_msg(&m, &from))
        {
            guest_lobby_msg(&m, &from, result, sizeof(result));
            if (m.type == NM_START && guest_connected)
            {
                NETP_MSG ack;
                memset(&ack, 0, sizeof(ack));
                ack.type = NM_START_ACK;
                ack.session = session;
                // A resend of the mission we already ran (same host session): confirm again.
                int play = start_is_new(m.u.start.mission);
                if (!play)
                    continue;
                if (play == 1)
                {
                    ack.u.start_ack.mission = mission_id;   // a resend: confirm again
                    send_msg(&peer, &ack);
                    continue;
                }
                if (!apply_start(&m.u.start))
                {
                    // Give the place back, or the host would offer the same mission forever.
                    for (int i = 0; i < 5; i++)
                        send_simple(NM_BYE, NR_DATA);
                    guest_connected = 0;
                    drop_peer();
                    message_and_wait("THE HOST'S MISSION CAN'T BE PLAYED HERE", NULL);
                    continue;
                }
                ack.u.start_ack.mission = mission_id;
                for (int i = 0; i < 3; i++)
                    send_msg(&peer, &ack);

                // Run the mission exactly as the host does.
                active = 1;
                end_reason = 0;
                play_wave_song();
                WIN_LoadComp();
                RAP_LoadMap();
                Do_Game();
                active = 0;
                GFX_SetPalette(palette, 0);
                SND_PlaySong(FILE058_HANGAR_MUS, 1, 1);

                if (end_reason)
                {
                    snprintf(result, sizeof(result), "MISSION ENDED: %s", NETP_ReasonText(end_reason));
                    if (end_reason == NR_TIMEOUT || end_reason == NR_QUIT || end_reason == NR_DESYNC)
                    {
                        guest_connected = 0;
                        drop_peer();
                    }
                }
                else if (RAP_LivingPlayerCount() <= 0)
                    snprintf(result, sizeof(result), "BOTH SHIPS WERE LOST");
                else
                    snprintf(result, sizeof(result), "MISSION OVER");
                wait_key_release();
                guest_drop_old_msgs(result, sizeof(result));
            }
        }

        // Keep saying hello while waiting, so a host that gave up on us takes us back.
        if (now_ms() - last_hello > (guest_connected ? 2000u : 500u))
        {
            can_send = send_msg(guest_connected ? &peer : &guest_target, &hello);
            last_hello = now_ms();
        }

        if (guest_connected)
        {
            snprintf(line2, sizeof(line2), "CONNECTED TO %s", peer_name);
            show_screen(line2, "WAITING FOR THE HOST TO START A MISSION", result[0] ? result : NULL, KEY_ESC " = QUIT");
        }
        else
        {
            if (guest_searching)
                snprintf(line2, sizeof(line2), "SEARCHING THE LAN ON PORT %d", netg_port);
            else
                snprintf(line2, sizeof(line2), "CONNECTING TO %s", netg_address);
            if (!can_send)
                show_screen(line2, "THIS DEVICE CAN'T SEND TO THE NETWORK", "CHECK ITS CONNECTION AND FIREWALL", KEY_ESC " = QUIT");
            else if (guest_refusal_shown())
                show_screen(line2, guest_refusal[0], guest_refusal[1], KEY_ESC " = QUIT");
            else
                show_screen(line2, "THE HOST JOINS YOU AT ITS NEXT MISSION START", result[0] ? result : NULL, KEY_ESC " = QUIT");
        }
        if (esc_pressed())
        {
            NETG_Shutdown();
            EXIT_Clean();
        }
    }
}

/* ======================================================================== */
/* In-mission lockstep                                                       */

static void
player_rec(
    const Player *p,
    NETP_REC *r
)
{
    memset(r, 0, sizeof(*r));
    r->x = (int16_t)p->x;
    r->y = (int16_t)p->y;
    r->pic = (int16_t)p->pic;
    LS_PackButtons(r, p->buttons);
}

void
NETG_MissionBegin(
    void
)
{
    NETP_REC init[2];

    if (!active)
        return;
    // Discard anything queued from before this mission; live records are resent.
    {
        uint8_t junk[NETP_MAX_PACKET];
        NET_ADDR from;
        while (NET_Recv(sock, &from, junk, sizeof(junk)) > 0)
        {
        }
    }
    player_rec(&players[0], &init[0]);
    player_rec(&players[1], &init[1]);
    init[0].buttons = init[1].buttons = 0;
    LS_Init(&ls, NETG_LocalPlayer(), netg_delay, init, now_ms());
    shadow_valid = 0;
    queued_event = NE_NONE;
    queued_arg = 0;
    last_send_ms = 0;
    last_pause_frame = 0;
    last_pause_final = -1;
    last_peer = peer;
    last_session = session;
    last_tag = mission_tag();
    keys_fresh = 1;
    marker_color = palette ? GFX_Remap(palette, 63, 63, 63) : 255;
}

/* Pause and abort requests go out with this PC's input, so that both PCs act on
 * them on the same frame. */
void
NETG_PollKeys(
    void
)
{
    if (keys_fresh)
    {
        // The mission start and the pause clear the keyboard state, so a key that
        // is still held would look like a new press.
#ifdef RAPTOR_TESTING
        if (netg_test_read_keys)
            netg_test_read_keys();
        else
#endif
            KBD_PollFromSDL();
        ignore_held_keys();
        keys_fresh = 0;
        return;
    }
    esc_held = esc_down();                   // not a reason to leave if the game stalls now
    if (newly_down(&abort_held, abort_down()))
        NETG_QueueEvent(NE_PAUSE, 1);        // "abort mission?"; outranks a pause
    if (newly_down(&pause_held, pause_down()))
        NETG_QueueEvent(NE_PAUSE, 0);
}

void
NETG_QueueEvent(
    int event,
    int arg
)
{
    // One event per frame; a pause outranks a weapon pick.
    if (queued_event == NE_PAUSE)
        return;
    queued_event = event;
    queued_arg = arg;
}

/* Run the local player's input as in single player, on its input-side copy.
 * The real ship follows `delay` frames later, when the record comes due. */
static void
sample_local(
    NETP_REC *rec,
    int sample
)
{
    int me = NETG_LocalPlayer();
    Player *real = &players[me];
    Player saved = players[0];
    int saved_np = num_players;

    if (!shadow_valid || control_pause || !real->alive || real->energy <= 0)
    {
        shadow = *real;
        shadow_valid = 1;
    }
    shadow.alive = real->alive;
    shadow.energy = real->energy;

    if (sample)
    {
        players[0] = shadow;
        num_players = 1;
        IPT_MovePlayerPlr(0);
        shadow = players[0];
        players[0] = saved;
        num_players = saved_np;
    }
    else
        memset(shadow.buttons, 0, sizeof(shadow.buttons));   // a frame without input

    player_rec(&shadow, rec);
    rec->event = (uint8_t)queued_event;
    rec->arg = (uint8_t)queued_arg;
    queued_event = NE_NONE;
    queued_arg = 0;
}

static int
clampi(int v, int lo, int hi)
{
    return v < lo ? lo : v > hi ? hi : v;
}

static void
apply_rec(
    int p,
    const NETP_REC *r
)
{
    Player *pl = &players[p];

    if (!pl->alive || pl->energy <= 0 || control_pause)
    {
        // Wrecks don't move, and the fly-out at mission end steers the ships.
        memset(pl->buttons, 0, sizeof(pl->buttons));
        return;
    }
    // Values off the wire are clamped: a bad record must never index outside
    // the ship sprites or leave the playfield.
    pl->x = clampi(r->x, PLAYERMINX, PLAYERMAXX - PLAYERWIDTH);
    pl->y = clampi(r->y, MINPLAYERY, MAXPLAYERY);
    pl->cx = pl->x + PLAYERWIDTH / 2;
    pl->cy = pl->y + PLAYERHEIGHT / 2;
    pl->pic = clampi(r->pic, 0, 6);
    LS_UnpackButtons(r, pl->buttons);
}

static void
send_input(
    void
)
{
    NETP_MSG m;
    LS_MakeInput(&ls, &m, mission_tag(), now_ms());
    send_msg(&peer, &m);
    last_send_ms = now_ms();
}

static void
send_pause(
    uint32_t frame,
    int state,
    int prompt,
    int left
)
{
    NETP_MSG m;
    memset(&m, 0, sizeof(m));
    m.type = NM_PAUSE;
    m.session = mission_tag();
    m.u.pause.frame = frame;
    m.u.pause.state = (uint8_t)state;
    m.u.pause.prompt = (uint8_t)prompt;
    m.u.pause.left = (uint8_t)left;
    send_msg(&peer, &m);
}

/* The peer still waits in a pause we have already left: repeat our decision.
 * Repeats are never answered, or both PCs would go on answering each other. */
static void
answer_old_pause(
    const NETP_PAUSE *p
)
{
    if (!p->left && p->frame == last_pause_frame && last_pause_final >= 0)
        send_pause(last_pause_frame, last_pause_final, p->prompt, 1);
}

static int
fail(
    int reason
)
{
    end_reason = reason;
    if (reason != NR_TIMEOUT)
        for (int i = 0; i < 5; i++)          // no acks for a goodbye: say it a few times
            send_simple(NM_BYE, reason);
    if (reason == NR_DESYNC)
        printf("LAN co-op: state hashes differ at frame %u\n", ls.desync_frame);
    if (netg_mode == NETG_HOST)
        drop_peer();       // player 2 rejoins at the next mission start
    return 1;
}

/* The peer's mission is over, but ours goes on: the games differ. */
static int
peer_ended_before_us(
    void
)
{
    return ls.peer_final && !ls.final && ls.frame > ls.peer_final;
}

/* Drain the socket during play. Returns a NETP_REASON to end the mission. */
static int
pump(
    void
)
{
    NETP_MSG m;
    NET_ADDR from;

    while (recv_msg(&m, &from))
    {
        switch (m.type)
        {
        case NM_INPUT:
            LS_OnInput(&ls, &m.u.input, now_ms());
            break;
        case NM_BYE:
            return m.u.bye.reason == NR_DESYNC ? NR_DESYNC : NR_QUIT;
        case NM_PAUSE:
            answer_old_pause(&m.u.pause);
            break;
        case NM_HELLO:
            // A new guest while one is playing: refuse; the same guest reconnecting: welcome.
            handle_hello(&m, &from);
            break;
        case NM_START:
            // The host still sends this mission: our confirmations were lost. Confirm again,
            // or it never starts and both PCs wait on each other.
            if (netg_mode == NETG_GUEST && m.u.start.mission == mission_id)
            {
                NETP_MSG ack;
                memset(&ack, 0, sizeof(ack));
                ack.type = NM_START_ACK;
                ack.session = session;
                ack.u.start_ack.mission = mission_id;
                send_msg(&peer, &ack);
            }
            break;
        default:
            break;
        }
    }
    if (ls.desync || peer_ended_before_us())
        return NR_DESYNC;
    uint32_t limit = ls.rtt_ms || ls.peer_send_ms ? play_timeout() : connect_timeout();
    if (now_ms() - ls.last_recv_ms > limit)
        return NR_TIMEOUT;
    return 0;
}

/* Both PCs reach the frame carrying the pause and agree here, outside the
 * simulation, on resume or abort. 1 = abort the mission. */
static int
pause_loop(
    int initiator,
    int prompt
)
{
    uint32_t frame = ls.frame, last_tx = 0, decided_at = 0, aborted_at = 0;
    int state = NP_PAUSED, peer_state = NP_PAUSED, armed = 0;
    char text[80];
    NETP_MSG m;
    NET_ADDR from;

    if (prompt)
#ifdef __ANDROID__
        snprintf(text, sizeof(text), "ABORT MISSION?  BACK = YES   TAP = NO");
    else
        snprintf(text, sizeof(text), "PAUSED BY PLAYER %d - TAP TO GO ON", initiator + 1);
#else
        snprintf(text, sizeof(text), "ABORT MISSION?  ESC = YES   OTHER KEY = NO");
    else
        snprintf(text, sizeof(text), "PAUSED BY PLAYER %d - PRESS A KEY", initiator + 1);
#endif
    KBD_Clear();

    for (;;)
    {
        while (recv_msg(&m, &from))
        {
            if (m.type == NM_INPUT)
                LS_OnInput(&ls, &m.u.input, now_ms());
            else if (m.type == NM_BYE)
            {
                fail(m.u.bye.reason == NR_DESYNC ? NR_DESYNC : NR_QUIT);
                return 1;
            }
            else if (m.type == NM_PAUSE && m.u.pause.frame == frame)
            {
                peer_state = m.u.pause.state;
                if (peer_state == NP_ABORT)
                    state = NP_ABORT;               // abort wins any race
                else if (peer_state == NP_RESUME && state == NP_PAUSED)
                    state = NP_RESUME;
            }
            else if (m.type == NM_PAUSE)
                answer_old_pause(&m.u.pause);       // we already paused again
        }
        if (ls.desync || peer_ended_before_us())
        {
            fail(NR_DESYNC);
            return 1;
        }
        if (now_ms() - ls.last_recv_ms > play_timeout())
        {
            fail(NR_TIMEOUT);
            return 1;
        }

        int key = 0;               // 0 = nothing, 1 = a key, 2 = Esc / Back
#ifdef RAPTOR_TESTING
        if (netg_test_pause_input)
            key = netg_test_pause_input();
        else
#endif
        {
            I_GetEvent();
            key = esc_down() ? 2 : IMS_IsAck() ? 1 : 0;
            if (!armed && any_key_down())
                key = 1;           // a held key reports only now and then
        }
        if (!armed)
            armed = key == 0;      // the key that paused must be released first
        else if (state == NP_PAUSED && key)
            state = (key == 2 && prompt) ? NP_ABORT : NP_RESUME;

        if (now_ms() - last_tx > 50)
        {
            send_pause(frame, state, prompt, 0);
            send_input();                           // keeps the peer's records flowing
            last_tx = now_ms();
        }

        if (state != NP_PAUSED && peer_state == state)
        {
            if (!decided_at)
                decided_at = now_ms();
            send_pause(frame, state, prompt, 0);
            if (now_ms() - decided_at > 150)
                break;
        }

        // Nothing can undo an abort, so don't wait long for a peer whose answer got
        // lost and who may have left already.
        if (state != NP_ABORT)
            aborted_at = now_ms();
        else if (now_ms() - aborted_at > ABORT_WAIT_MS)
            break;

        show_banner(text);
        SDL_Delay(2);
    }

    last_pause_frame = frame;
    last_pause_final = state;
    if (!netg_headless)
    {
        wait_key_release();
        IMS_StartAck();
        keys_fresh = 1;
    }
    if (state == NP_ABORT)
    {
        end_reason = 0;    // an agreed abort, not a failure
        return 1;
    }
    return 0;
}

int
NETG_FrameInput(
    int sample
)
{
    NETP_REC rec, r[2];
    uint32_t start = now_ms();
    int reason;

    if (!active)
        return 0;

    sample_local(&rec, sample);
    LS_Submit(&ls, &rec);
    send_input();

    while (!LS_Ready(&ls))
    {
        if ((reason = pump()) != 0)
            return fail(reason);
        if (LS_Ready(&ls))
            break;
        if (now_ms() - last_send_ms >= RESEND_MS)
            send_input();
        if (now_ms() - start > STALL_BANNER_MS)
        {
            show_banner("WAITING FOR THE OTHER PLAYER - " KEY_ESC " = LEAVE");
            I_GetEvent();
            if (esc_pressed())
                return fail(NR_QUIT);
        }
        else
            I_GetEvent();
        SDL_Delay(1);
    }
    if ((reason = pump()) != 0)
        return fail(reason);

    LS_Records(&ls, r);
    apply_rec(0, &r[0]);
    apply_rec(1, &r[1]);

    // Events apply in player order, identically on both PCs.
    for (int p = 0; p < 2; p++)
        if (r[p].event == NE_SPECIAL && r[p].arg < S_LAST_OBJECT)
            OBJS_MakeSpecial(r[p].arg);
    // Both players may pause on the same frame; an abort request wins, so
    // Esc from either PC always reaches the abort prompt.
    int pauser = -1;
    for (int p = 0; p < 2; p++)
        if (r[p].event == NE_PAUSE && (pauser < 0 || (r[p].arg && !r[pauser].arg)))
            pauser = p;
    if (pauser >= 0)
        return pause_loop(pauser, r[pauser].arg ? 1 : 0);
    return 0;
}

int
NETG_FrameEnd(
    void
)
{
    if (!active)
        return 0;
    LS_Advance(&ls, RAP_StateHash());
    if (ls.desync)
        return fail(NR_DESYNC);
    return 0;
}

/* Wait until the other PC has finished the mission too and both final states
 * are compared. Returns a NETP_REASON, or 0 when both agree. */
static int
final_check(
    void
)
{
    uint32_t start = now_ms(), seen_at = 0;
    int reason, seen = 0;

    LS_Finish(&ls);
    send_input();
    for (;;)
    {
        if ((reason = pump()) != 0)
            return reason;
        if (now_ms() - start > play_timeout() && !ls.peer_final)
            return NR_TIMEOUT;               // still there, but never gets to the end
        if (ls.peer_final)
        {
            if (!seen)
            {
                seen = 1;
                seen_at = now_ms();
                send_input();                // tell the peer that we saw it end
            }
            if (ls.peer_saw_final || now_ms() - seen_at > END_LINGER_MS)
                break;
        }
        if (now_ms() - last_send_ms >= RESEND_MS)
            send_input();
        if (now_ms() - start > STALL_BANNER_MS)
        {
            show_banner("WAITING FOR THE OTHER PLAYER - " KEY_ESC " = LEAVE");
            I_GetEvent();
            if (esc_pressed())
            {
                for (int i = 0; i < 5; i++)
                    send_simple(NM_BYE, NR_QUIT);
                return NR_QUIT;
            }
        }
        else
            I_GetEvent();
        SDL_Delay(1);
    }
    for (int i = 0; i < 3; i++)              // so the peer needn't linger for us
        send_input();
    return 0;
}

int
NETG_MissionEnd(
    int completed
)
{
    int reason = 0;

    if (!active)
        return 0;
    if (completed && !end_reason)
    {
        reason = final_check();
        if (reason == NR_DESYNC)
            fail(reason);
        else if (reason && netg_mode == NETG_HOST)
            drop_peer();                     // gone after the last frame: the mission still counts
        else if (reason)
            end_reason = reason;
        active = 0;
        return reason == NR_DESYNC;
    }
    // Aborted: let the peer leave too, keep answering for a moment.
    uint32_t t = now_ms();
    while (now_ms() - t < 300 && !end_reason)
    {
        pump();
        if (now_ms() - last_send_ms >= RESEND_MS)
            send_input();
        SDL_Delay(2);
    }
    active = 0;
    return 0;
}

#ifdef RAPTOR_TESTING
void NETG_TestVersion(char *out) { net_version(out); }

int NETG_TestGuestReturns(void)
{
    char result[96];
    guest_connected = 1;
    guest_drop_old_msgs(result, sizeof(result));
    return guest_connected;
}
int NETG_TestStartIsNew(uint32_t last, uint32_t mission, int same_session)
{
    mission_id = last; session = 1; start_session = same_session ? 1 : 2;
    return start_is_new(mission);
}
void NETG_TestLobbyPoll(void)            // as the waiting screens do
{
    NETP_MSG m;
    NET_ADDR from;
    while (recv_msg(&m, &from))
    {
    }
}
void NETG_TestTakeEvent(int *event, int *arg)
{
    *event = queued_event; *arg = queued_arg;
    queued_event = NE_NONE; queued_arg = 0;
}

/* A guest asking one host (target) or any (NULL), and the answers it gets. */
void NETG_TestGuest(const NET_ADDR *target)
{
    guest_connected = 0; guest_refused = 0; have_peer = 0;
    guest_searching = target == NULL;
    if (target) guest_target = *target;
}
int NETG_TestGuestMsg(const NETP_MSG *m, const NET_ADDR *from, int *refusal_shown)
{
    char result[96];
    guest_lobby_msg(m, from, result, sizeof(result));
    *refusal_shown = guest_refusal_shown();
    return guest_connected;
}

void
NETG_TestAttach(
    NET_SOCKET s,
    const NET_ADDR *peer_addr,
    uint32_t sess,
    uint32_t mission,
    int mode
)
{
    sock = s;
    peer = *peer_addr;
    have_peer = 1;
    session = sess;
    mission_id = mission;
    netg_mode = mode;
    active = 1;
    end_reason = 0;
}

void NETG_TestBuildStart(NETP_MSG *m) { build_start(m); }
void NETG_TestApplyRec(int p, const NETP_REC *r) { apply_rec(p, r); }
int NETG_TestApplyStart(const NETP_START *s) { return apply_start(s); }
const LOCKSTEP *NETG_TestLockstep(void) { return &ls; }
void NETG_TestDetach(void) { sock = NET_INVALID_SOCKET; have_peer = 0; active = 0; last_tag = 0; }
uint32_t NETG_TestDataCrc(void) { return game_data_crc() | 1; }
void NETG_TestSettings(int *mode, char *address, int *port, int *delay, char *name)
{
    *mode = netg_mode; *port = netg_port; *delay = netg_delay;
    strcpy(address, netg_address); strcpy(name, netg_name);
}
void NETG_TestResetSettings(void)
{
    args_given = 0; netg_mode = NETG_OFF; netg_address[0] = 0;
    netg_port = NETP_DEFAULT_PORT; netg_delay = 1; strcpy(netg_name, "PILOT");
}
#endif
