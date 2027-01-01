#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <initializer_list>
#include <vector>
#include "SDL.h"
#include "demo.h"
#include "anims.h"
#include "bonus.h"
#include "enemy.h"
#include "eshot.h"
#include "entypes.h"
#include "input.h"
#include "joyapi.h"
#include "kbdapi.h"
#include "loadsave.h"
#include "objects.h"
#include "player.h"
#include "ptrapi.h"
#include "shots.h"
#include "gfxapi.h"
#include "rap.h"
#include "statehash.h"
#include "prefapi.h"
#include "tile.h"
#include "fx.h"
#include "dspapi.h"
#include "netgame.h"
#include "miniz.h"
#ifndef _WIN32
#include <unistd.h>
#endif

extern int control_pause, k_Up, k_Down, k_Left, k_Right;
extern int k_Fire, k_FireSp, k_ChangeSp, k_Mega, m_lookup[3];
extern int cur_play, max_play, think_cnt, objuse_flag, fx_volume;
extern int ipt_start, joy_rumble_count[MAX_CONTROLLERS];
extern RECORD playback[MAX_DEMO + 1];
extern SDL_GameController* ControllerHandles[MAX_CONTROLLERS];
extern char *glb_test_blob;
SHOTS *SHOTS_Remove(SHOTS *sh);
extern int fx_device, fx_channels, wRandSeed, lastascii;
extern TILESPOT *lastspot, tspots[];
extern int titems[], eitems[];
extern short hits[], tdead[];
void TClear(void);
void I_HandleKeyboardEvent(SDL_Event *sdlevent);
int RAP_TestMove(const char *from, const char *to);
extern int gameflag[4];
int RAP_TestInstallShareware(const char *zip_path, const char *dest_dir);

// Assertions must remain enabled in Release/RelWithDebInfo builds.
#define CHECK(condition) do { if (!(condition)) { \
    std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); \
    if (std::getenv("GITHUB_ACTIONS")) \
        std::fprintf(stderr, "::error file=%s,line=%d::Failed: %s\n", __FILE__, __LINE__, #condition); \
    std::exit(1); } } while (0)

static void Reset(int count = 2)
{
    std::memset(keyboard, 0, sizeof(int) * 256);
    std::memset(buttons, 0, sizeof(buttons));
    std::memset(&plr, 0, sizeof(plr));
    plr.sweapon = -1;
    reg_flag = 1;
    for (int i = 0; i < 4; i++) gameflag[i] = 1;
    OBJS_Init();
    OBJS_Add(S_ENERGY);
    RAP_InitPlayers(count);
    demo_mode = DEMO_OFF;
    control = I_KEYBOARD;
    control_pause = 0;
    startendwave = -1;
    godmode = 0;
    fx_volume = 0;
    curplr_diff = DIFF_1;
    ANIMS_Clear();
    joy_num_pads = 0;
    objuse_flag = think_cnt = 0;
    for (int i = 0; i < count; i++)
    {
        players[i].x = players[i].oldx = 120 + 40 * i;
        players[i].y = 120;
        players[i].cx = players[i].x + 16;
        players[i].cy = 136;
        players[i].energy = 100;
        players[i].basepic = players[i].pic = 3;
    }
    k_Up = SC_UP; k_Down = SC_DOWN; k_Left = SC_LEFT; k_Right = SC_RIGHT;
    k_Fire = SC_CTRL; k_FireSp = SC_ALT;
    k_ChangeSp = SC_SPACE; k_Mega = SC_RIGHT_SHIFT;
    for (int i = 0; i < 3; i++) m_lookup[i] = i;
    for (int i = 0; i < 4; i++) j_lookup[i] = i;
    mouseb1 = mouseb2 = mouseb3 = touchmode = 0;
    ipt_start = 0; haptic = 1; IPT_SetPauseScreen(0);
    std::memset(joy_rumble_count, 0, sizeof(joy_rumble_count));
}

// keyboard[SC_CTRL] and [SC_ALT] mean "either side", as the keyboard code keeps them.
static void SyncSides()
{
    keyboard[SC_CTRL] = keyboard[SC_LEFT_CTRL] || keyboard[SC_RIGHT_CTRL];
    keyboard[SC_ALT] = keyboard[SC_LEFT_ALT] || keyboard[SC_RIGHT_ALT];
}

// Stand-in game data: every item is this blob, both a short digital sound and
// an 8x8 picture. Lets the real weapon and sound code run without GLB files.
static void FakeAssets(bool on)
{
    static int32_t blob[4096];
    ((int16_t *)blob)[0] = 3; ((int16_t *)blob)[1] = 11025;      // sound format, rate
    blob[1] = 4000;                                              // sound length
    blob[3] = blob[4] = 8;                                       // picture width, height
    glb_test_blob = on ? (char *)blob : NULL;
    if (on)
    {
        fx_device = SND_DIGITAL; dig_flag = 1; fx_channels = 4;
        DSP_Init(fx_channels, 11025);
        SND_Setup();
        SHOTS_Init();
        lastspot = tspots;                                       // no map: no ground to hit
        first_enemy.prev = last_enemy.next = NULL;
        first_enemy.next = &last_enemy; last_enemy.prev = &first_enemy;
    }
    else
    {
        fx_volume = 0;
        SHOTS_Clear();
    }
}

static void KeyboardAndMouse()
{
    Reset();
    keyboard[SC_RIGHT] = keyboard[SC_A] = 1;
    keyboard[SC_RIGHT_CTRL] = keyboard[SC_LEFT_CTRL] = 1; SyncSides();
    IPT_MovePlayerPlr(0); IPT_MovePlayerPlr(1);
    CHECK(players[0].x > 120 && players[1].x < 160);
    CHECK(players[0].buttons[0] && players[1].buttons[0]);
    for (int count = 1; count <= 2; count++)
    {
        Reset(count);
        control = I_MOUSE;
        cur_mx = players[0].cx + 80; cur_my = players[0].cy;
        mouseb1 = mouseb2 = mouseb3 = 1;
        IPT_MovePlayerPlr(0);
        CHECK(players[0].x > 120);
        CHECK(players[0].buttons[0] && players[0].buttons[1] && players[0].buttons[2]);
        mouseb1 = mouseb2 = mouseb3 = 0;
        keyboard[count == 1 ? SC_CTRL : SC_RIGHT_CTRL] = 1;
        IPT_MovePlayerPlr(0);
        CHECK(players[0].buttons[0] && !players[0].buttons[1] && !players[0].buttons[2]);
    }
    std::puts("PASS keyboard independence and mouse/keyboard button merging (1P and 2P)");
}

static int DeviceIndex(SDL_JoystickID instance)
{
    for (int i = 0; i < SDL_NumJoysticks(); i++)
        if (SDL_JoystickGetDeviceInstanceID(i) == instance)
            return i;
    return -1;
}

static void Controllers()
{
    Reset(1);
    CHECK(SDL_Init(SDL_INIT_GAMECONTROLLER) == 0);
    for (int i = 0; i < 2; i++)
        CHECK(SDL_JoystickAttachVirtual(SDL_JOYSTICK_TYPE_GAMECONTROLLER, 6, 16, 0) >= 0);
    IPT_CalJoy(); CHECK(joy_num_pads == 2);
    // SDL versions differ in device enumeration order. Drive the actual slots.
    SDL_Joystick *pad[2]; SDL_JoystickID instance[2];
    for (int i = 0; i < 2; i++)
    {
        pad[i] = SDL_GameControllerGetJoystick(ControllerHandles[i]); CHECK(pad[i]);
        instance[i] = SDL_JoystickInstanceID(pad[i]);
        // Older SDL mappings span the full signed range for trigger axes.
        CHECK(SDL_JoystickSetVirtualAxis(pad[i], SDL_CONTROLLER_AXIS_TRIGGERLEFT, -32768) == 0);
        CHECK(SDL_JoystickSetVirtualAxis(pad[i], SDL_CONTROLLER_AXIS_TRIGGERRIGHT, -32768) == 0);
    }
    CHECK(SDL_JoystickSetVirtualAxis(pad[0], SDL_CONTROLLER_AXIS_LEFTX, 32767) == 0);
    CHECK(SDL_JoystickSetVirtualButton(pad[0], SDL_CONTROLLER_BUTTON_A, 1) == 0);
    SDL_JoystickUpdate();
    IPT_MovePlayerPlr(0);
    CHECK(players[0].x > 120 && players[0].buttons[0]);
    // A neutral connected pad must preserve keyboard acceleration.
    SDL_JoystickSetVirtualAxis(pad[0], SDL_CONTROLLER_AXIS_LEFTX, 0);
    SDL_JoystickUpdate();
    players[0].addx = 4; keyboard[SC_RIGHT] = 1;
    IPT_MovePlayerPlr(0); CHECK(players[0].addx == 5);
    // In controller mode, each ship reads its own controller.
    num_players = 2; players[1] = players[0];
    control = I_JOYSTICK;
    SDL_JoystickSetVirtualAxis(pad[0], SDL_CONTROLLER_AXIS_LEFTX, 32767);
    SDL_JoystickSetVirtualAxis(pad[1], SDL_CONTROLLER_AXIS_LEFTX, -32768);
    SDL_JoystickSetVirtualButton(pad[1], SDL_CONTROLLER_BUTTON_B, 1);
    SDL_JoystickUpdate();
    IPT_MovePlayerPlr(0); IPT_MovePlayerPlr(1);
    CHECK(players[0].addx > 0 && players[1].addx < 0);
    CHECK(players[0].buttons[0] && !players[1].buttons[0] && players[1].buttons[1]);
    IPT_CloJoy(1);
    for (int i = 0; i < 2; i++) CHECK(SDL_JoystickDetachVirtual(DeviceIndex(instance[i])) == 0);
    SDL_Quit();
    std::puts("PASS mixed keyboard/gamepad movement and two independent controllers");
}

static void Replays()
{
    Reset(1);
    demo_mode = DEMO_RECORD; cur_play = 1;
    players[0].x = 200; players[0].y = 80; players[0].pic = 4;
    players[0].buttons[0] = players[0].buttons[2] = 1;
    // Deliberately stale legacy values must not be recorded.
    playerx = playery = 0; std::memset(buttons, 0, sizeof(buttons));
    CHECK(DEMO_Think() == 0);
    CHECK(LE_SHORT(playback[1].px) == 200 && playback[1].b1 && playback[1].b3);
    std::memset(players[0].buttons, 0, sizeof(players[0].buttons));
    players[0].x = 120;
    demo_mode = DEMO_PLAYBACK; cur_play = 1; max_play = 2;
    CHECK(DEMO_Think() == 0);
    CHECK(players[0].x == 200 && players[0].y == 80 && players[0].pic == 4);
    CHECK(players[0].buttons[0] && players[0].buttons[2]);
    RAP_SyncPlayerGlobalsFrom(0);
    CHECK(playerx == 200 && player_cx == 216);
    std::puts("PASS canonical player-state replay record/playback round trip");
}

static int fired[MAX_PLAYERS];
static int Fire(int) { fired[g_shot_owner]++; return 1; }

static void Weapons()
{
    Reset();
    OBJS_Add(S_DUMB_MISSLE); OBJS_Add(S_MINI_GUN);
    plr.sweapon = S_DUMB_MISSLE;
    players[0].alive = 0; players[0].energy = 0;
    players[1].buttons[1] = 1;
    RAP_UsePlayerWeapons(); CHECK(plr.sweapon == S_MINI_GUN);
    players[1].buttons[1] = 1;
    RAP_UsePlayerWeapons(); CHECK(plr.sweapon == S_MINI_GUN); // held, no repeat
    RAP_UsePlayerWeapons(); // release
    players[1].buttons[1] = 1;
    RAP_UsePlayerWeapons(); CHECK(plr.sweapon == S_DUMB_MISSLE);
    players[0].alive = 1; players[0].energy = 100;
    players[1].b2_flag = 0;
    players[0].buttons[1] = players[1].buttons[1] = 1;
    RAP_UsePlayerWeapons(); CHECK(plr.sweapon == S_MINI_GUN); // one shared change
    // Exercise the actual action dispatch with an asset-free weapon action.
    OBJS_Add(S_FORWARD_GUNS);
    OBJS_GetLib(S_FORWARD_GUNS)->actf = Fire;
    plr.sweapon = -1;
    fired[0] = fired[1] = 0;
    players[0].buttons[0] = players[1].buttons[0] = 1;
    RAP_UsePlayerWeapons(); CHECK(fired[0] == 1 && fired[1] == 1);
    std::puts("PASS survivor weapon switching, hold/release, simultaneous change and shot ownership");
}

static void Shields()
{
    Reset();
    players[0].energy = 0; players[0].alive = 0;
    CHECK(RAP_LowestLivingEnergy() == 100);
    players[1].energy = 8; CHECK(RAP_LowestLivingEnergy() == 8);
    players[1].energy = 7; CHECK(RAP_LowestLivingEnergy() == 7);
    players[1].alive = 0; CHECK(RAP_LowestLivingEnergy() == 0);
    Reset(); curplr_diff = DIFF_1;
    players[0].energy = players[1].energy = 50;
    for (int i = 0; i < 97; i++) OBJS_Think();
    CHECK(players[0].energy == 51 && players[1].energy == 51);
    players[0].energy = 100; players[1].energy = 50;
    for (int i = 0; i < 97; i++) OBJS_Think();
    CHECK(players[0].energy == 100 && players[1].energy == 51);
    players[0].alive = 0; players[0].energy = 0;
    for (int i = 0; i < 97; i++) OBJS_Think();
    CHECK(players[0].energy == 0 && players[1].energy == 52);
    startendwave = 10;
    for (int i = 0; i < 97; i++) OBJS_Think();
    CHECK(players[1].energy == 52);
    Reset(); curplr_diff = DIFF_1;
    OBJS_GetLib(S_SUPER_SHIELD)->start_cnt = 50;
    OBJS_Add(S_SUPER_SHIELD);
    for (int i = 0; i < 97; i++) OBJS_Think();
    CHECK(OBJS_GetAmt(S_SUPER_SHIELD) == 50); // the super-shield never recharges by itself
    std::puts("PASS living-player shield warnings and fair, capped, mission-only regeneration");
}

extern BONUS first_bonus, last_bonus;
extern ESHOT first_eshot, last_eshot;
extern ESHOT *ESHOT_Get(void);

static void ControllerRemoval()
{
    Reset(); CHECK(SDL_Init(SDL_INIT_GAMECONTROLLER) == 0);
    SDL_JoystickID instance[3];
    for (int i = 0; i < 2; i++)
    {
        int device = SDL_JoystickAttachVirtual(SDL_JOYSTICK_TYPE_GAMECONTROLLER, 6, 16, 0);
        CHECK(device >= 0); instance[i] = SDL_JoystickGetDeviceInstanceID(device);
    }
    IPT_CalJoy(); IPT_CalJoy();
    CHECK(joy_num_pads == 2 && IPT_JoyPadAttached(0) && IPT_JoyPadAttached(1));
    for (int i = 0; i < 2; i++)
        instance[i] = SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(ControllerHandles[i]));
    SDL_GameController *survivor = SDL_GameControllerFromInstanceID(instance[1]);
    CHECK(SDL_JoystickDetachVirtual(DeviceIndex(instance[0])) == 0);
    SDL_PumpEvents(); IPT_CloJoy(0);
    CHECK(joy_num_pads == 1 && !IPT_JoyPadAttached(0) && IPT_JoyPadAttached(1));
    // The remaining controller keeps its owner even though its device index changed.
    control = I_JOYSTICK; keyboard[SC_RIGHT] = keyboard[SC_RIGHT_CTRL] = 1;
    IPT_MovePlayerPlr(0);
    CHECK(players[0].x > 120 && players[0].buttons[0]);
    CHECK(SDL_GameControllerFromInstanceID(instance[1]) == survivor);
    int device = SDL_JoystickAttachVirtual(SDL_JOYSTICK_TYPE_GAMECONTROLLER, 6, 16, 0);
    CHECK(device >= 0); instance[2] = SDL_JoystickGetDeviceInstanceID(device);
    IPT_CalJoy(); IPT_CalJoy();
    CHECK(joy_num_pads == 2 && IPT_JoyPadAttached(0) && IPT_JoyPadAttached(1));
    CHECK(SDL_GameControllerFromInstanceID(instance[1]) == survivor);
    IPT_CloJoy(1);
    // Repeated enumeration must not leak extra controller references.
    CHECK(!SDL_GameControllerFromInstanceID(instance[1]));
    CHECK(!SDL_GameControllerFromInstanceID(instance[2]));
    IPT_CalJoy();
    CHECK(SDL_JoystickDetachVirtual(DeviceIndex(instance[1])) == 0);
    CHECK(SDL_JoystickDetachVirtual(DeviceIndex(instance[2])) == 0);
    SDL_PumpEvents(); IPT_CloJoy(0);
    CHECK(joy_num_pads == 0 && !IPT_JoyPadAttached(0) && !IPT_JoyPadAttached(1));
    control = I_KEYBOARD; keyboard[SC_D] = keyboard[SC_LEFT_CTRL] = 1; SyncSides();
    IPT_MovePlayerPlr(1);
    CHECK(players[1].x > 160 && players[1].buttons[0]);
    SDL_Quit();
    std::puts("PASS disconnect fallback, surviving controller ownership, reconnect and handle lifetime");
}

static void LaserTargets()
{
    for (int near = 0; near < 2; near++)
    {
        Reset(); ESHOT_Clear();
        int far = 1 - near;
        players[near].cx = players[far].cx = 150;
        players[near].cy = 90; players[far].cy = 160;
        SPRITE source = {}; SPRITE_SHIP enemy = {};
        enemy.lib = &source; enemy.x = 154; enemy.y = 30;
        ESHOT_LIB laser = {}; laser.num_frames = 10; laser.hits = 2;
        ESHOT *shot = ESHOT_Get(); CHECK(shot);
        shot->lib = &laser; shot->en = &enemy; shot->type = ES_LASER;
        ESHOT_Think();
        CHECK(players[near].energy == 98 && players[far].energy == 100);
        CHECK(shot->move.y2 >= 88 && shot->move.y2 <= 91);
        players[near].alive = 0;
        ESHOT_Think(); CHECK(players[far].energy == 98);
        // A ship above the emitter and ships outside the beam cannot intercept it.
        players[near].alive = 1; players[near].cy = 10; players[far].cx = 200;
        ESHOT_Think();
        CHECK(players[near].energy == 98 && players[far].energy == 98);
        CHECK(shot->move.y2 == 200);
        ESHOT_Clear();
    }
    std::puts("PASS nearest laser interception in both player orders, dead targets and misses");
}

static void AddHealthPickup()
{
    BONUS_Clear();
    BONUS_Add(S_ENERGY, players[0].cx - MAP_LEFT, players[0].cy - 1);
}

static void HealthPickups()
{
    for (int hurt = 0; hurt < 2; hurt++)
    {
        Reset(); players[1] = players[0];
        players[hurt].energy = 25;
        AddHealthPickup(); BONUS_Think();
        CHECK(players[hurt].energy == 50 && players[1-hurt].energy == 100);
        CHECK(first_bonus.next == &last_bonus);
    }
    Reset(); players[1] = players[0];
    players[0].energy = 60; players[1].energy = 20;
    AddHealthPickup(); BONUS_Think();
    CHECK(players[0].energy == 60 && players[1].energy == 45);
    Reset(); players[1] = players[0];
    AddHealthPickup(); BONUS_Think();
    CHECK(first_bonus.next != &last_bonus); // neither can use it
    players[1].energy = 50; BONUS_Think();
    CHECK(players[1].energy == 75 && first_bonus.next == &last_bonus);
    Reset(); players[1] = players[0];
    OBJS_GetLib(S_SUPER_SHIELD)->start_cnt = 50; OBJS_Add(S_SUPER_SHIELD);
    players[1].energy = 25;
    AddHealthPickup(); BONUS_Think();
    CHECK(players[1].energy == 50 && OBJS_GetAmt(S_SUPER_SHIELD) == 50);
    players[1].energy = 100;
    AddHealthPickup(); BONUS_Think();
    CHECK(OBJS_GetAmt(S_SUPER_SHIELD) == 50 + (MAX_SHIELD / 4 >> 2) && first_bonus.next == &last_bonus);
    Reset(); players[1] = players[0]; players[0].alive = 0; players[0].energy = 0;
    players[1].energy = 90;
    AddHealthPickup(); BONUS_Think();
    CHECK(players[0].energy == 0 && players[1].energy == 100);
    std::puts("PASS overlapping pickup fairness, full-health preservation, super-shield top-up and dead ships");
}

static void DamageEvents()
{
    Reset(); players[0].energy = 5; players[1].energy = 10;
    OBJS_Add(S_MINI_GUN);
    OBJS_SubEnergyPlr(1, 2);
    CHECK(players[1].energy == 8 && RAP_LowestLivingEnergy() == 5);
    CHECK(RAP_ApplyLowShieldDamage() == 1 && !OBJS_IsEquip(S_MINI_GUN));
    CHECK(RAP_ApplyLowShieldDamage() == 0); // consumed exactly once
    OBJS_Add(S_MINI_GUN); OBJS_Add(S_DUMB_MISSLE);
    int count = OBJS_GetNum();
    OBJS_SubEnergyPlr(0, 1); OBJS_SubEnergyPlr(1, 1);
    CHECK(RAP_ApplyLowShieldDamage() == 1 && OBJS_GetNum() == count - 1);
    CHECK(RAP_ApplyLowShieldDamage() == 0);
    Reset(); players[0].energy = 10; players[1].energy = 50;
    OBJS_Add(S_MINI_GUN); OBJS_SubEnergyPlr(0, 1);
    CHECK(RAP_ApplyLowShieldDamage() == 0 && OBJS_IsEquip(S_MINI_GUN));
    players[1].energy = 5; // no new damage; an old hit must not carry over
    CHECK(RAP_ApplyLowShieldDamage() == 0 && OBJS_IsEquip(S_MINI_GUN));
    OBJS_Add(S_SUPER_SHIELD); OBJS_SubEnergyPlr(0, 1);
    CHECK(RAP_ApplyLowShieldDamage() == 0 && OBJS_IsEquip(S_MINI_GUN));
    Reset(); players[0].energy = players[1].energy = 5;
    OBJS_SubEnergyPlr(1, 1);
    CHECK(RAP_ApplyLowShieldDamage() == 0); // no destructible weapon, no false damage message
    // The weapon-loss feedback goes only to the ship(s) whose hit caused it.
    for (int hit = 1; hit <= 3; hit++)
    {
        Reset(); players[0].energy = players[1].energy = 5;
        OBJS_Add(S_MINI_GUN); OBJS_Add(S_DUMB_MISSLE);
        if (hit & 1) OBJS_SubEnergyPlr(0, 1);
        if (hit & 2) OBJS_SubEnergyPlr(1, 1);
        CHECK(RAP_ApplyLowShieldDamage() == 1 && RAP_LowShieldHitMask() == hit);
    }
    std::puts("PASS per-player low-shield hits, one shared loss per frame, hit-ship feedback, event reset and shield absorption");
}

static void MissionExit()
{
    Reset(); IPT_PauseControl(1);
    players[0].addx = 7; players[1].addy = 3;
    IPT_MovePlayerPlr(0); IPT_MovePlayerPlr(1);
    CHECK(players[0].x == 120 && players[1].y == 120); // no uncontrolled drift
    for (int i = 0; i < END_FLYOFF; i++) RAP_FlyPlayersOffscreen();
    CHECK(players[0].y < -PLAYERHEIGHT && players[1].y < -PLAYERHEIGHT);
    CHECK(players[0].y == players[1].y && players[0].x < players[1].x);
    // Same columns as the spawn formation, centred on the screen.
    CHECK(players[0].x >= PLAYERINITX - 48 && players[0].x <= PLAYERINITX - 32);
    CHECK(players[1].x >= PLAYERINITX + 32 && players[1].x <= PLAYERINITX + 48);
    CHECK(players[0].energy == 100 && players[1].energy == 100);
    CHECK(players[1].cx == players[1].x + PLAYERWIDTH/2);
    for (int survivor = 0; survivor < 2; survivor++)
    {
        Reset(); players[1-survivor].alive = 0; players[1-survivor].energy = 0;
        for (int i = 0; i < END_FLYOFF; i++) RAP_FlyPlayersOffscreen();
        CHECK(players[survivor].y < -PLAYERHEIGHT && players[1-survivor].y == 120);
        CHECK(players[survivor].x >= PLAYERINITX - 8 && players[survivor].x <= PLAYERINITX + 8);
    }
    Reset(1);
    for (int i = 0; i < END_FLYOFF; i++) RAP_FlyPlayersOffscreen();
    CHECK(players[0].y < -PLAYERHEIGHT);
    std::puts("PASS two-ship formation exit, either single survivor, 1P exit and paused input");
}

static void FullScreenShortcut()
{
    Reset();
    CHECK(!IPT_BlocksFullScreenShortcut()); // menus: Alt+Enter still works
    ipt_start = 1;
    CHECK(IPT_BlocksFullScreenShortcut());  // co-op mission: Enter fires, Alt cycles
    // The P / Start pause dialog keeps input started but must allow the shortcut.
    IPT_SetPauseScreen(1); CHECK(!IPT_BlocksFullScreenShortcut());
    IPT_SetPauseScreen(0); CHECK(IPT_BlocksFullScreenShortcut());
    Reset(1); ipt_start = 1;
    CHECK(!IPT_BlocksFullScreenShortcut()); // 1P mission keeps the shortcut
    std::puts("PASS Alt+Enter is reserved for P1 fire / weapon cycling only during co-op play, not on pause");
}

static void PadSpeedAndRumble()
{
    Reset(); CHECK(SDL_Init(SDL_INIT_GAMECONTROLLER) == 0);
    SDL_JoystickID instance[2];
    for (int i = 0; i < 2; i++)
        CHECK(SDL_JoystickAttachVirtual(SDL_JOYSTICK_TYPE_GAMECONTROLLER, 6, 16, 0) >= 0);
    IPT_CalJoy(); CHECK(joy_num_pads == 2);
    SDL_Joystick *pad[2];
    for (int i = 0; i < 2; i++)
    {
        pad[i] = SDL_GameControllerGetJoystick(ControllerHandles[i]); CHECK(pad[i]);
        instance[i] = SDL_JoystickInstanceID(pad[i]);
        SDL_JoystickSetVirtualAxis(pad[i], SDL_CONTROLLER_AXIS_TRIGGERLEFT, -32768);
        SDL_JoystickSetVirtualAxis(pad[i], SDL_CONTROLLER_AXIS_TRIGGERRIGHT, -32768);
    }
    // A fully deflected stick reaches the same top speed as keyboard / original pad code.
    control = I_JOYSTICK;
    SDL_JoystickSetVirtualAxis(pad[0], SDL_CONTROLLER_AXIS_LEFTX, 32767);
    SDL_JoystickSetVirtualAxis(pad[0], SDL_CONTROLLER_AXIS_LEFTY, 32767);
    SDL_JoystickSetVirtualAxis(pad[1], SDL_CONTROLLER_AXIS_LEFTX, -32768);
    SDL_JoystickSetVirtualAxis(pad[1], SDL_CONTROLLER_AXIS_LEFTY, -32768);
    SDL_JoystickUpdate();
    IPT_MovePlayerPlr(0); IPT_MovePlayerPlr(1);
    CHECK(players[0].addx == 10 && players[0].addy == 8);
    CHECK(players[1].addx == -10 && players[1].addy == -8);
    // Each player's controller slot, in every control mode.
    CHECK(IPT_PlayerPadSlot(0) == 0 && IPT_PlayerPadSlot(1) == 1);
    control = I_KEYBOARD;
    CHECK(IPT_PlayerPadSlot(0) == -1 && IPT_PlayerPadSlot(1) == 0);
    control = I_MOUSE;
    CHECK(IPT_PlayerPadSlot(0) == -1 && IPT_PlayerPadSlot(1) == 0);
    // Only the hit player's controller rumbles, whatever P1 uses.
    control = I_KEYBOARD;
    IPT_RumblePlayer(1, RUMBLE_LOW);
    IPT_RumblePlayer(0, RUMBLE_LOW);
    CHECK(joy_rumble_count[0] == 1 && joy_rumble_count[1] == 0);
    control = I_JOYSTICK;
    IPT_RumblePlayer(1, RUMBLE_MEDIUM);
    CHECK(joy_rumble_count[0] == 1 && joy_rumble_count[1] == 1);
    haptic = 0; IPT_RumblePlayer(0, RUMBLE_HIGH);
    CHECK(joy_rumble_count[0] == 1);
    // Single player keeps the original rule: rumble only in gamepad mode.
    haptic = 1; num_players = 1;
    control = I_KEYBOARD; IPT_RumblePlayer(0, RUMBLE_LOW); CHECK(joy_rumble_count[0] == 1);
    control = I_JOYSTICK; IPT_RumblePlayer(0, RUMBLE_LOW); CHECK(joy_rumble_count[0] == 2);
    num_players = 2;
    IPT_CloJoy(1);
    for (int i = 0; i < 2; i++) CHECK(SDL_JoystickDetachVirtual(DeviceIndex(instance[i])) == 0);
    CHECK(IPT_PlayerPadSlot(0) == -1 && IPT_PlayerPadSlot(1) == -1);
    IPT_RumblePlayer(1, RUMBLE_LOW); // no pad: no-op
    SDL_Quit();
    std::puts("PASS full analog stick speed, per-player controller slots and per-player rumble");
}

static void EnemyRams()
{
    Reset(); players[1] = players[0]; // both ships inside the enemy
    SPRITE_SHIP enemy = {};
    enemy.x = players[0].cx - 20; enemy.x2 = players[0].cx + 20;
    enemy.y = players[0].cy - 20; enemy.y2 = players[0].cy + 20;
    enemy.width = enemy.height = 40; enemy.hits = 100;
    ENEMY_RamPlayers(&enemy);
    CHECK(players[0].energy == 90 && players[1].energy == 90);
    CHECK(enemy.hits == 100 - PLAYERWIDTH);
    players[1].alive = 0; players[0].cx = enemy.x2 + 1; // one dead, one clear
    ENEMY_RamPlayers(&enemy);
    CHECK(players[0].energy == 90 && players[1].energy == 90 && enemy.hits == 100 - PLAYERWIDTH);
    std::puts("PASS an enemy ramming overlapping ships damages each living ship it touches");
}

extern SHOTS first_shots, last_shots;
extern SHOTS *SHOTS_Get(void);
extern ANIMS first_anims, last_anims;
extern ANIMLIB animlib[];

static void DeadOwnerEffects()
{
    SHOT_LIB beam = {};
    beam.type = S_FORWARD_LASER; beam.beam = S_LINE;
    beam.numframes = 100; beam.meffect = 1; beam.fplrx = beam.fplry = 1;
    animlib[A_PLAYER_SHOOT].numframes = 100;
    animlib[A_PLAYER_SHOOT].playerflag = 1;
    for (int count = 1; count <= 2; count++)
    {
        Reset(count); SHOTS_Clear();
        g_shot_owner = 0;
        SHOTS *shot = SHOTS_Get(); CHECK(shot);
        shot->lib = &beam; shot->startx = players[0].cx; shot->starty = players[0].cy;
        ANIMS_StartPlayerAnim(A_PLAYER_SHOOT, 0, 0, 0);
        SHOTS_Think(); ANIMS_Think();
        CHECK(first_shots.next == shot && first_anims.next != &last_anims); // owner alive
        players[0].alive = 0; players[0].energy = 0;
        SHOTS_Think(); ANIMS_Think();
        if (count == 2)
        {
            // Co-op: the wreck's beam and muzzle flash end; nothing jumps to P2.
            CHECK(first_shots.next == &last_shots && first_anims.next == &last_anims);
        }
        else
        {
            // Single player keeps the original behaviour.
            CHECK(first_shots.next == shot && first_anims.next != &last_anims);
        }
        SHOTS_Clear(); ANIMS_Clear();
    }
    std::puts("PASS a destroyed co-op ship's beams and locked effects end with it (1P unchanged)");
}

static unsigned char screen[64000];
static char test_pal[768];

// Rows a bar has filled in one screen column (bars use every other line).
static int Filled(int x)
{
    int n = 0;
    for (int row = 0; row < MAX_SHIELD; row++)
        if (screen[(199 - row * 2) * 320 + x]) n++;
    return n;
}

static int Pixel(int x, int row) { return screen[(199 - row * 2) * 320 + x]; }

// Synthetic palette (warm shield ramp at 65-74, blue ramp at 100-109) and an
// in-memory screen, so HUD drawing can be checked without assets or a window.
static void SetupHudScreen()
{
    std::memset(test_pal, 0, sizeof(test_pal));
    for (int k = 0; k <= SHIELD_COLOR_RUN; k++)
    {
        int v = 60 - k * 4;
        char *warm = &test_pal[(SHIELD_COLOR_TOP - k) * 3];
        warm[0] = (char)v; warm[1] = (char)(v / 3);
        char *blue = &test_pal[(100 + k) * 3];
        blue[0] = (char)(v / 4); blue[1] = (char)((v * 5) / 8); blue[2] = (char)v;
    }
    palette = test_pal; displayscreen = (char*)screen;
    for (int y = 0; y < 200; y++) ylookup[y] = y * 320;
    std::memset(screen, 0, sizeof(screen));
    RAP_InitSuperShieldRamp();
}

static void CoopShieldHud()
{
    char *saved_pal = palette, *saved_screen = displayscreen;
    SetupHudScreen();
    const char *ramp = RAP_SuperShieldRamp();
    for (int k = 0; k <= SHIELD_COLOR_RUN; k++) CHECK((unsigned char)ramp[k] == 100 + k);

    Reset(); std::memset(screen, 0, sizeof(screen));
    players[0].energy = 60; players[1].energy = 40;
    RAP_DisplayCoopShields();
    for (int x = 308; x <= 311; x++) CHECK(Filled(x) == 60);  // P1, right
    for (int x = 8; x <= 11; x++) CHECK(Filled(x) == 40);     // P2, left
    for (int x : {3, 4, 5, 314, 315, 316}) CHECK(Filled(x) == 0); // no super yet
    for (int x : {2, 6, 7, 12, 312, 313, 317}) CHECK(Filled(x) == 0); // gaps stay clear
    CHECK(Pixel(308, 0) == SHIELD_COLOR_TOP && Pixel(8, 0) == SHIELD_COLOR_TOP);

    // Super-shield active: shown on both sides, and P2's own shield stays visible.
    OBJS_GetLib(S_SUPER_SHIELD)->start_cnt = 80; OBJS_Add(S_SUPER_SHIELD);
    RAP_DisplayCoopShields();
    for (int x : {3, 4, 5, 314, 315, 316}) CHECK(Filled(x) == 80);
    for (int x = 8; x <= 11; x++) CHECK(Filled(x) == 40);
    for (int x = 308; x <= 311; x++) CHECK(Filled(x) == 60);
    CHECK(Pixel(3, 0) == 100 && Pixel(316, 0) == 100 && Pixel(3, 79) != Pixel(3, 0));
    CHECK(Pixel(3, 0) != Pixel(8, 0)); // distinct from the ship's shield colors

    // A destroyed P2 shows an empty bar; super and P1 are unaffected.
    players[1].alive = 0; players[1].energy = 0;
    RAP_DisplayCoopShields();
    for (int x = 8; x <= 11; x++) CHECK(Filled(x) == 0);
    CHECK(Filled(4) == 80 && Filled(309) == 60);

    // A big hit uses up the super-shield: its bars clear, P1's shield is untouched.
    OBJS_SubEnergyPlr(0, 200);
    CHECK(OBJS_GetAmt(S_SUPER_SHIELD) == 0 && players[0].energy == 60);
    RAP_DisplayCoopShields();
    CHECK(Filled(4) == 0 && Filled(315) == 0);

    // The single-player bar is unchanged: 4 px, original colors.
    std::memset(screen, 0, sizeof(screen));
    RAP_DisplayShieldLevel(MAP_RIGHT + 4, 30);
    CHECK(Filled(308) == 30 && Filled(311) == 30 && !Filled(312) && Pixel(308, 0) == SHIELD_COLOR_TOP);

    palette = saved_pal; displayscreen = saved_screen;
    std::puts("PASS co-op HUD keeps both shields visible, with the shared super-shield on both sides");
}

static void AltGrShadow()
{
    int saved = ipt_altgr_adds_lctrl;
    // -1 = auto-detect (always "no AltGr shadow" off Windows), 0 = layout without
    // AltGr (US), 1 = Windows layout with AltGr (German, French, ...).
    for (int mode = -1; mode <= 1; mode++)
    {
        int altgr_layout = mode == 1;
        ipt_altgr_adds_lctrl = mode;
        // P1 presses Right Alt to cycle while Left Ctrl is down: on an AltGr layout
        // the Ctrl is Windows' shadow; otherwise it is P2's genuine fire chord.
        Reset(); keyboard[SC_RIGHT_ALT] = keyboard[SC_LEFT_CTRL] = 1; SyncSides();
        IPT_MovePlayerPlr(0); IPT_MovePlayerPlr(1);
        CHECK(players[0].buttons[1]);                           // P1 cycles either way
        CHECK(players[1].buttons[0] == (altgr_layout ? 0 : 1)); // genuine chord keeps P2 firing
        // P2's own fire and cycle keys are unaffected when Right Alt is up.
        Reset(); keyboard[SC_LEFT_CTRL] = keyboard[SC_LEFT_ALT] = 1; SyncSides();
        IPT_MovePlayerPlr(1);
        CHECK(players[1].buttons[0] && players[1].buttons[1]);
    }
    ipt_altgr_adds_lctrl = saved;
    std::puts("PASS P1's AltGr no longer fires P2 on AltGr layouts; genuine Ctrl+Right Alt chords still fire");
}

static const int SOAK_MAX_ANIMS = 100; // MAX_ANIMS in anims.cpp

// Deterministic pseudo-random source for the soak test.
static unsigned soak_seed = 12345;
static int Rand(int n) { soak_seed = soak_seed * 1103515245u + 12345u; return (int)((soak_seed >> 16) % (unsigned)n); }

static void CheckSoakInvariants()
{
    int count = 0;
    for (SHOTS *s = first_shots.next; s != &last_shots; s = s->next)
    {
        CHECK(++count <= MAX_SHOTS && s->lib && s->next->prev == s);
        if (num_players > 1 && (s->lib->fplrx || s->lib->fplry))
            CHECK(RAP_PlayerIsLiving(s->owner)); // no beam left on a wreck
    }
    count = 0;
    for (ANIMS *a = first_anims.next; a != &last_anims; a = a->next)
    {
        CHECK(++count <= SOAK_MAX_ANIMS && a->lib && a->next->prev == a);
        if (num_players > 1 && a->lib->playerflag && a->player >= 0)
            CHECK(RAP_PlayerIsLiving(a->player)); // no effect jumped from a wreck
    }
    count = 0;
    for (ESHOT *e = first_eshot.next; e != &last_eshot; e = e->next)
        CHECK(++count <= 80 && e->lib && e->next->prev == e);
    count = 0;
    for (BONUS *b = first_bonus.next; b != &last_bonus; b = b->next)
        CHECK(++count <= 200 && b->next->prev == b);
    int super = OBJS_GetAmt(S_SUPER_SHIELD);
    if (super > MAX_SHIELD) super = MAX_SHIELD;
    for (int i = 0; i < num_players; i++)
    {
        CHECK(players[i].energy >= 0 && players[i].energy <= MAX_SHIELD);
        if (!players[i].alive) CHECK(players[i].energy == 0); // nothing revives a wreck mid-mission
        if (startendwave == -1 && players[i].alive)
        {
            CHECK(players[i].x >= PLAYERMINX && players[i].x + PLAYERWIDTH <= PLAYERMAXX);
            CHECK(players[i].y >= MINPLAYERY && players[i].y <= MAXPLAYERY);
            CHECK(players[i].cx == players[i].x + PLAYERWIDTH / 2);
        }
        int slot = IPT_PlayerPadSlot(i);
        CHECK(slot == -1 || IPT_JoyPadAttached(slot));
    }
    int attached = 0;
    for (int i = 0; i < MAX_CONTROLLERS; i++) attached += IPT_JoyPadAttached(i);
    CHECK(attached == joy_num_pads);
    if (num_players > 1)
    {
        CHECK(Filled(309) == (RAP_PlayerIsLiving(0) ? players[0].energy : 0));
        CHECK(Filled(9) == (RAP_PlayerIsLiving(1) ? players[1].energy : 0));
        CHECK(Filled(4) == super && Filled(315) == super);
        CHECK(!Filled(6) && !Filled(13) && !Filled(312) && !Filled(318));
    }
}

static void SetPadState(SDL_GameController *pad)
{
    SDL_Joystick *j = SDL_GameControllerGetJoystick(pad);
    if (!j) return;
    static const int axes[] = { -32768, -20000, 0, 0, 0, 20000, 32767 };
    SDL_JoystickSetVirtualAxis(j, SDL_CONTROLLER_AXIS_LEFTX, (Sint16)axes[Rand(7)]);
    SDL_JoystickSetVirtualAxis(j, SDL_CONTROLLER_AXIS_LEFTY, (Sint16)axes[Rand(7)]);
    SDL_JoystickSetVirtualAxis(j, SDL_CONTROLLER_AXIS_TRIGGERLEFT, Rand(4) ? -32768 : 32767);
    SDL_JoystickSetVirtualAxis(j, SDL_CONTROLLER_AXIS_TRIGGERRIGHT, Rand(3) ? -32768 : 32767);
    for (int b = SDL_CONTROLLER_BUTTON_A; b <= SDL_CONTROLLER_BUTTON_DPAD_RIGHT; b++)
        SDL_JoystickSetVirtualButton(j, b, Rand(5) == 0);
}

// A fixed simulation whose state digest must be the same constant on every
// machine and compiler: LAN co-op needs x86 PCs and ARM phones to compute
// exactly the same game. Keyboard and mouse input only, so the result doesn't
// depend on SDL's controller handling.
static const uint32_t GOLDEN_DIGEST = 0xde99817fu;

static uint32_t RunDigestSimulation()
{
    ESHOT_LIB bolt = {};
    bolt.num_frames = 4; bolt.speed = 4; bolt.hits = 3;
    SHOT_LIB beam = {};
    beam.type = S_FORWARD_LASER; beam.beam = S_LINE; beam.meffect = 1; beam.fplrx = beam.fplry = 1;
    animlib[A_PLAYER_SHOOT].playerflag = 1;
    char *saved_pal = palette, *saved_screen = displayscreen;
    SetupHudScreen();
    unsigned seed = 2026;
    auto R = [&](int n) { seed = seed * 1103515245u + 12345u; return (int)((seed >> 16) % (unsigned)n); };
    const int keys[] = { SC_UP, SC_DOWN, SC_LEFT, SC_RIGHT, SC_RIGHT_CTRL, SC_RIGHT_ALT, SC_ENTER,
                         SC_W, SC_A, SC_S, SC_D, SC_LEFT_CTRL, SC_LEFT_ALT, SC_M, SC_SPACE };
    uint32_t digest = 0;
    for (int mission = 0; mission < 24; mission++)
    {
        int count = (mission / 6) % 2 ? 1 : 2;
        Reset(count); SHOTS_Clear(); ANIMS_Clear(); ESHOT_Clear(); BONUS_Clear();
        control = mission % 2 ? I_MOUSE : I_KEYBOARD;
        curplr_diff = (mission / 2) % 4;
        wsrand(mission * 977 + 1);
        RAP_ResetMissionState();                     // as Do_Game does
        OBJS_Add(S_FORWARD_GUNS);
        for (int t : { S_FORWARD_GUNS, S_DUMB_MISSLE, S_MINI_GUN, S_MEGA_BOMB })
            OBJS_GetLib(t)->actf = Fire;
        for (int t = 0; t < 300; t++)
        {
            for (int k : keys) keyboard[k] = R(3) == 0;
            SyncSides();
            cur_mx = R(320); cur_my = R(200); mouseb1 = R(3) == 0; mouseb2 = R(9) == 0;
            for (int i = 0; i < num_players; i++) IPT_MovePlayerPlr(i);
            RAP_UsePlayerWeapons();
            if (R(40) == 0) OBJS_Add(R(2) ? S_DUMB_MISSLE : S_MINI_GUN);
            if (R(3) == 0)
            {
                g_shot_owner = R(num_players);
                SHOTS *s = SHOTS_Get();
                if (s) { s->lib = &beam; beam.numframes = 3 + R(30); s->startx = players[s->owner].cx; s->starty = players[s->owner].cy; }
            }
            if (R(4) == 0) { animlib[A_PLAYER_SHOOT].numframes = 2 + R(20); ANIMS_StartPlayerAnim(A_PLAYER_SHOOT, 0, 0, R(num_players + 1) - 1); }
            if (R(4) == 0)
            {
                ESHOT *e = ESHOT_Get();
                if (e)
                {
                    e->lib = &bolt; e->type = ES_ATPLAYER; e->speed = 1;
                    e->move.x = R(320); e->move.y = R(120);
                    int ti = RAP_NearestPlayerTo(e->move.x, e->move.y);
                    e->move.x2 = players[ti].cx; e->move.y2 = players[ti].cy;
                    InitMobj(&e->move);
                }
            }
            if (R(10) == 0)
            {
                SPRITE_SHIP enemy = {};
                int target = R(num_players);
                enemy.x = players[target].cx - 10 - R(20); enemy.x2 = enemy.x + 40;
                enemy.y = players[target].cy - 10 - R(20); enemy.y2 = enemy.y + 40;
                enemy.width = enemy.height = 8 + R(40); enemy.hits = 100;
                ENEMY_RamPlayers(&enemy);
            }
            if (R(25) == 0) { int who = R(num_players); BONUS_Add(S_ENERGY, players[who].cx - MAP_LEFT + R(24) - 12, players[who].cy - 1); }
            if (R(20) == 0) { int who = R(num_players); OBJS_AddEnergyPlr(who, MAX_SHIELD / 4); }
            if (R(150) == 0 && OBJS_GetAmt(S_SUPER_SHIELD) < 1) { OBJS_GetLib(S_SUPER_SHIELD)->start_cnt = 10 + R(90); OBJS_Add(S_SUPER_SHIELD); }
            if (t == 260) { startendwave = END_FLYOFF; IPT_PauseControl(1); }
            if (t >= 260) RAP_FlyPlayersOffscreen();
            ESHOT_Think(); BONUS_Think(); SHOTS_Think(); ANIMS_Think(); OBJS_Think();
            RAP_ApplyLowShieldDamage();
            for (int i = 0; i < num_players; i++)
                if (players[i].alive && players[i].energy <= 0)
                    players[i].alive = players[i].draw = 0;
            if (num_players > 1) RAP_DisplayCoopShields();
            for (int i = 0; i < 4; i++) wrand();          // the game draws randomness every frame too
            digest = digest * 31u + RAP_StateHash();
            if (RAP_LivingPlayerCount() == 0) break;
        }
        IPT_PauseControl(0);
    }
    SHOTS_Clear(); ANIMS_Clear(); ESHOT_Clear(); BONUS_Clear();
    palette = saved_pal; displayscreen = saved_screen;
    return digest;
}

static void SimulationDigest()
{
    uint32_t a = RunDigestSimulation(), b = RunDigestSimulation();
    CHECK(a == b);                                           // reproducible in one process
    if (GOLDEN_DIGEST)
    {
        if (a != GOLDEN_DIGEST)
            std::fprintf(stderr, "state digest %08x, expected %08x\n", a, GOLDEN_DIGEST);
        CHECK(a == GOLDEN_DIGEST);                           // and identical on every machine
    }
    std::printf("PASS the same simulation gives state digest %08x on this machine, as on every other\n", a);
}

// Random co-op sessions across every system that runs without assets. Each
// frame mirrors the game loop's order, then checks invariants.
static void CoopSoak()
{
    SHOT_LIB beam = {}, bullet = {};
    beam.type = S_FORWARD_LASER; beam.beam = S_LINE; beam.meffect = 1;
    beam.fplrx = beam.fplry = 1;
    bullet.type = S_FORWARD_GUNS; bullet.beam = S_LINE; bullet.meffect = 1;
    ESHOT_LIB bolt = {}, laser = {};
    bolt.num_frames = 4; bolt.speed = 4; bolt.hits = 3;
    laser.num_frames = 10; laser.hits = 2;
    static SPRITE gun_lib; static SPRITE_SHIP gunner;
    gunner.lib = &gun_lib;
    animlib[A_PLAYER_SHOOT].playerflag = 1;
    char *saved_pal = palette, *saved_screen = displayscreen;
    int saved_altgr = ipt_altgr_adds_lctrl;
    // CI uses the fixed default; set RAPTOR_SOAK_SEED to explore other runs.
    if (const char *seed = std::getenv("RAPTOR_SOAK_SEED"))
        soak_seed = (unsigned)std::strtoul(seed, NULL, 10);
    SetupHudScreen();
    CHECK(SDL_Init(SDL_INIT_GAMECONTROLLER) == 0);
    std::vector<SDL_JoystickID> pads;
    const int keys[] = { SC_UP, SC_DOWN, SC_LEFT, SC_RIGHT, SC_RIGHT_CTRL, SC_RIGHT_ALT, SC_ENTER,
                         SC_W, SC_A, SC_S, SC_D, SC_LEFT_CTRL, SC_LEFT_ALT, SC_M, SC_SPACE };
    const int specials[] = { S_DUMB_MISSLE, S_MINI_GUN, S_MEGA_BOMB };
    int frames = 0, deaths = 0, rams = 0, eshots = 0, pickups = 0, plugs = 0, missions = 0;
    uint32_t digest = 0;     // every frame's state hash, folded together
    // Control mode, difficulty and player count are independent dimensions:
    // every 24 missions run all 3 x 4 x 2 combinations; 72 missions run each
    // three times, twice without and once with the AltGr shadow setting.
    for (int mission = 0; mission < 72; mission++, missions++)
    {
        int count = (mission / 12) % 2 ? 1 : 2;
        Reset(count); SHOTS_Clear(); ANIMS_Clear(); ESHOT_Clear(); BONUS_Clear();
        IPT_CloJoy(0); // Reset() zeroes the pad count; recount the pads still plugged in
        static const int modes[] = { I_KEYBOARD, I_JOYSTICK, I_MOUSE };
        control = modes[mission % 3];
        curplr_diff = (mission / 3) % 4;     // DIFF_0 .. DIFF_3
        ipt_altgr_adds_lctrl = (mission / 24) % 2;
        // Reset() reinitialises the object table; firing needs asset-free stubs.
        OBJS_Add(S_FORWARD_GUNS);
        OBJS_GetLib(S_FORWARD_GUNS)->actf = Fire;
        for (int sp : specials) OBJS_GetLib(sp)->actf = Fire;
        std::memset(screen, 0, sizeof(screen));
        for (int t = 0; t < 400; t++, frames++)
        {
            // Controllers come and go, as SDL device events would report.
            if (Rand(120) == 0)
            {
                if (pads.size() < 3 && (pads.empty() || Rand(2)))
                {
                    int device = SDL_JoystickAttachVirtual(SDL_JOYSTICK_TYPE_GAMECONTROLLER, 6, 16, 0);
                    CHECK(device >= 0);
                    pads.push_back(SDL_JoystickGetDeviceInstanceID(device));
                    IPT_CalJoy();
                }
                else
                {
                    int k = Rand((int)pads.size());
                    CHECK(SDL_JoystickDetachVirtual(DeviceIndex(pads[k])) == 0);
                    pads.erase(pads.begin() + k);
                    SDL_PumpEvents(); IPT_CloJoy(0);
                }
                plugs++;
            }
            for (int i = 0; i < MAX_CONTROLLERS; i++)
                if (IPT_JoyPadAttached(i)) SetPadState(ControllerHandles[i]);
            SDL_JoystickUpdate();
            for (int k : keys) keyboard[k] = Rand(3) == 0;
            SyncSides();
            cur_mx = Rand(320); cur_my = Rand(200);
            mouseb1 = Rand(3) == 0; mouseb2 = Rand(8) == 0; mouseb3 = Rand(12) == 0;

            for (int i = 0; i < num_players; i++) IPT_MovePlayerPlr(i);
            RAP_UsePlayerWeapons();
            if (Rand(40) == 0) OBJS_Add(specials[Rand(3)]);

            if (Rand(3) == 0)
            {
                g_shot_owner = Rand(num_players);
                SHOTS *s = SHOTS_Get();
                if (s)
                {
                    s->lib = Rand(2) ? &beam : &bullet;
                    s->lib->numframes = 3 + Rand(40);
                    s->startx = players[s->owner].cx; s->starty = players[s->owner].cy;
                }
            }
            if (Rand(4) == 0)
            {
                animlib[A_PLAYER_SHOOT].numframes = 2 + Rand(30);
                ANIMS_StartPlayerAnim(A_PLAYER_SHOOT, 0, 0, Rand(num_players + 1) - 1);
            }
            if (Rand(5) == 0)
            {
                // Aimed enemy bolt at the nearest living ship, or a vertical laser.
                ESHOT *e = ESHOT_Get();
                if (e)
                {
                    eshots++;
                    if (Rand(8) == 0)
                    {
                        gunner.x = 20 + Rand(260); gunner.y = Rand(60);
                        e->lib = &laser; e->en = &gunner; e->type = ES_LASER;
                    }
                    else
                    {
                        e->lib = &bolt; e->type = ES_ATPLAYER; e->speed = 1;
                        e->move.x = Rand(320); e->move.y = Rand(120);
                        int ti = RAP_NearestPlayerTo(e->move.x, e->move.y);
                        e->move.x2 = players[ti].cx; e->move.y2 = players[ti].cy;
                        InitMobj(&e->move);
                    }
                }
            }
            if (Rand(10) == 0)
            {
                SPRITE_SHIP enemy = {};
                int target = Rand(num_players);
                enemy.x = players[target].cx - 10 - Rand(20); enemy.x2 = enemy.x + 40;
                enemy.y = players[target].cy - 10 - Rand(20); enemy.y2 = enemy.y + 40;
                enemy.width = enemy.height = 8 + Rand(40); enemy.hits = 100;
                ENEMY_RamPlayers(&enemy); rams++;
            }
            if (Rand(25) == 0)
            {
                int who = Rand(num_players);
                int dx = Rand(24) - 12;
                BONUS_Add(S_ENERGY, players[who].cx - MAP_LEFT + dx, players[who].cy - 1);
                pickups++;
            }
            // Draw random values in sequence: argument evaluation order differs by compiler.
            if (Rand(6) == 0) { int who = Rand(num_players); OBJS_SubEnergyPlr(who, 1 + Rand(12)); }
            // Direct heals hit dead ships too, so the guard inside the heal itself is exercised.
            if (Rand(20) == 0) OBJS_AddEnergyPlr(Rand(num_players), MAX_SHIELD / 4);
            if (Rand(150) == 0 && OBJS_GetAmt(S_SUPER_SHIELD) < 1)
            {
                OBJS_GetLib(S_SUPER_SHIELD)->start_cnt = 10 + Rand(90);
                OBJS_Add(S_SUPER_SHIELD);
            }
            if (t >= 360)
            {
                if (t == 360) { startendwave = END_FLYOFF; IPT_PauseControl(1); }
                RAP_FlyPlayersOffscreen();
            }
            ESHOT_Think(); BONUS_Think(); SHOTS_Think(); ANIMS_Think(); OBJS_Think();
            RAP_ApplyLowShieldDamage();
            for (int i = 0; i < num_players; i++)
                if (players[i].alive && players[i].energy <= 0)
                {
                    // Same transition RAP_DisplayStats makes for a destroyed ship.
                    players[i].alive = players[i].draw = 0; deaths++;
                }
            if (num_players > 1) RAP_DisplayCoopShields();
            CheckSoakInvariants();
            digest = digest * 31u + RAP_StateHash();
            if (RAP_LivingPlayerCount() == 0) break;
        }
        IPT_PauseControl(0);
        // A surviving crew must carry a positive shield into the store and save game.
        if (RAP_LivingPlayerCount() > 0)
        {
            OBJS_SyncEnergyFromPlayers();
            CHECK(OBJS_GetAmt(S_ENERGY) > 0);
        }
    }
    // Coverage floors, well below what any seed reaches, so the run can't silently shrink.
    CHECK(frames > 15000 && deaths > 15 && rams > 1500 && eshots > 3000);
    CHECK(pickups > 600 && plugs > 100 && missions == 72);
    SHOTS_Clear(); ANIMS_Clear(); ESHOT_Clear(); BONUS_Clear();
    IPT_CloJoy(1);
    for (SDL_JoystickID id : pads) CHECK(SDL_JoystickDetachVirtual(DeviceIndex(id)) == 0);
    SDL_Quit();
    palette = saved_pal; displayscreen = saved_screen; ipt_altgr_adds_lctrl = saved_altgr;
    std::printf("PASS soak: %d frames, %d missions, %d deaths, %d rams, %d enemy shots, "
                "%d pickups, %d controller changes; all invariants held (state digest %08x)\n",
                frames, missions, deaths, rams, eshots, pickups, plugs, digest);
}

// ---------------------------------------------------------------------------

// Whether and how loud a sound plays depends on each PC's settings, so playing
// one must not touch the random numbers that drive the game.
static void SoundRandomness()
{
    Reset(2); FakeAssets(true);
    for (int type = 0; type < FX_LAST_SND; type++)
        for (int volume : { 0, 1, 127 })
        {
            fx_volume = volume;
            wsrand(1234);
            SND_Patch(type, 127);
            SND_3DPatch(type, 100, 50);
            CHECK(wRandSeed == 1234);
        }
    for (int near = 0; near < 2; near++)                         // and sounds really do start here
    {
        SND_StopPatches();
        near ? SND_3DPatch(FX_HIT, 100, 50) : SND_Patch(FX_HIT, 127);
        CHECK(SND_IsPatchPlaying(FX_HIT));
    }
    SND_StopPatches();
    FakeAssets(false);
    std::puts("PASS sounds leave the game's random numbers alone at any volume");
}

static int ShotsInList()
{
    int n = 0;
    for (SHOTS *s = first_shots.next; s != &last_shots; s = s->next)
    {
        CHECK(s && s->next->prev == s);
        CHECK(++n <= MAX_SHOTS);
    }
    return n;
}

// Two fully upgraded ships holding fire have more shots in the air than one ship
// ever could; every one of them must stay in the list.
static void ShotPool()
{
    int peak = 0;
    for (int special : { S_DUMB_MISSLE, S_MISSLE_PODS, S_AIR_MISSLE, S_GRD_MISSLE, S_ENERGY_GRAB, S_PULSE_CANNON, S_FORWARD_LASER })
    {
        Reset(2); FakeAssets(true); ANIMS_Clear();
        for (int t : { (int)S_FORWARD_GUNS, (int)S_PLASMA_GUNS, (int)S_MICRO_MISSLE, special }) OBJS_Add(t);
        plr.sweapon = special;
        for (int i = 0; i < 2; i++) { players[i].y = MAXPLAYERY; players[i].cy = MAXPLAYERY + 16; }
        for (int t = 0; t < 200; t++)
        {
            int before = ShotsInList();
            players[0].buttons[0] = players[1].buttons[0] = 1;
            RAP_UsePlayerWeapons();
            int now = ShotsInList();
            CHECK(now >= before);                                // firing never loses shots
            if (now > peak) peak = now;
            SHOTS_Think();
            ShotsInList();
        }
    }
    CHECK(peak > 70);                                            // more than the old pool could hold

    // Running out is refused cleanly, and a freed slot is usable again.
    SHOTS_Clear();
    for (int i = 0; i < MAX_SHOTS; i++) CHECK(SHOTS_Get());
    CHECK(!SHOTS_Get() && ShotsInList() == MAX_SHOTS);
    SHOTS_Remove(first_shots.next);
    CHECK(ShotsInList() == MAX_SHOTS - 1 && SHOTS_Get() && !SHOTS_Get());
    FakeAssets(false);
    std::printf("PASS two upgraded ships holding fire keep every shot (%d at once), and a full pool refuses more\n", peak);
}

static void DetectorSale()
{
    Reset(1);
    OBJS_Add(S_DETECT);
    CHECK(OBJS_GetAmt(S_DETECT) == 1 && OBJS_Sell(S_DETECT) == 0);
    CHECK(OBJS_GetAmt(S_DETECT) == 0 && OBJS_GetTotal(S_DETECT) == 0);
    for (OBJ *o = first_objs.next; o != &last_objs; o = o->next)
        CHECK(o->type != S_DETECT);                              // nothing left to come back from a save
    plr.score = OBJS_GetCost(S_DETECT);
    CHECK(OBJS_Buy(S_DETECT) == OBJ_GOTIT && OBJS_GetAmt(S_DETECT) == 1);
    std::puts("PASS a sold damage detector is really gone and can be bought again");
}

static void Key(SDL_Scancode code, bool down)
{
    SDL_Event e = {};
    e.type = down ? SDL_KEYDOWN : SDL_KEYUP;
    e.key.keysym.scancode = code;
    I_HandleKeyboardEvent(&e);
}

static void ModifierKeys()
{
    // One player: either Ctrl fires and either Alt cycles, also with Shift held.
    for (SDL_Scancode ctrl : { SDL_SCANCODE_LCTRL, SDL_SCANCODE_RCTRL })
        for (SDL_Scancode alt : { SDL_SCANCODE_LALT, SDL_SCANCODE_RALT })
            for (int shift = 0; shift < 2; shift++)
            {
                Reset(1); KBD_Clear();
                Key(SDL_SCANCODE_LSHIFT, shift);
                Key(ctrl, true);
                CHECK(KBD_LASTSCAN == SC_CTRL && lastascii == 0);
                Key(alt, true);
                CHECK(KBD_LASTSCAN == SC_ALT && lastascii == 0);
                IPT_MovePlayerPlr(0);
                CHECK(players[0].buttons[0] && players[0].buttons[1]);
                Key(ctrl, false); Key(alt, false);
                IPT_MovePlayerPlr(0);
                CHECK(!players[0].buttons[0] && !players[0].buttons[1]);
            }
    // Releasing one side doesn't release the other.
    Reset(1); KBD_Clear();
    Key(SDL_SCANCODE_LCTRL, true); Key(SDL_SCANCODE_RCTRL, true); Key(SDL_SCANCODE_LCTRL, false);
    CHECK(KBD_Key(SC_CTRL) && !KBD_Key(SC_LEFT_CTRL) && KBD_Key(SC_RIGHT_CTRL));

    // Two players on one keyboard: each side belongs to one player.
    for (int side = 0; side < 2; side++)
    {
        Reset(2); KBD_Clear();
        Key(side ? SDL_SCANCODE_LCTRL : SDL_SCANCODE_RCTRL, true);
        Key(side ? SDL_SCANCODE_LALT : SDL_SCANCODE_RALT, true);
        IPT_MovePlayerPlr(0); IPT_MovePlayerPlr(1);
        CHECK(players[side].buttons[0] && players[side].buttons[1]);
        CHECK(!players[1 - side].buttons[0] && !players[1 - side].buttons[1]);
    }
    KBD_Clear();
    std::puts("PASS either Ctrl and Alt work in single player; in local co-op each side belongs to one player");
}

// Android's Back button acts as Esc. The held keys are re-read from SDL after
// every event, which must not lose it, even for a gesture's instant press.
static void AndroidBack()
{
    KBD_Clear();
    Key(SDL_SCANCODE_AC_BACK, true); KBD_PollFromSDL();
    CHECK(KBD_Key(SC_ESC));
    Key(SDL_SCANCODE_AC_BACK, false); KBD_PollFromSDL();
    CHECK(KBD_Key(SC_ESC));                                      // still seen by the next frame
    SDL_Delay(120); KBD_PollFromSDL();
    CHECK(!KBD_Key(SC_ESC));                                     // and then let go
    Key(SDL_SCANCODE_AC_BACK, true);
    KBD_Clear(); KBD_PollFromSDL();
    CHECK(!KBD_Key(SC_ESC));                                     // one press isn't handled twice
    std::puts("PASS Android's Back button reaches the game as Esc");
}

static void ShipDeaths()
{
    // One player: the ship burns, still steerable, and only then blows up.
    Reset(1); ANIMS_Clear();
    players[0].energy = 0;
    CHECK(RAP_PlayerFlies(0));                                   // no gap between the hit and the fire
    RAP_PlayerDeaths();
    CHECK(startendwave == END_DURATION && RAP_PlayerFlies(0) && RAP_LivingPlayerCount() == 0);
    keyboard[SC_RIGHT] = 1;
    int burning = 0, x = players[0].x;
    while (startendwave > 0)
    {
        startendwave--;
        IPT_MovePlayerPlr(0);
        RAP_PlayerDeaths();
        burning += RAP_PlayerFlies(0);
        CHECK(RAP_PlayerFlies(0) == (startendwave > END_EXPLODE));
    }
    CHECK(burning == END_DURATION - END_EXPLODE - 1 && players[0].x > x);
    x = players[0].x;
    IPT_MovePlayerPlr(0);
    CHECK(players[0].x == x);                                    // a wreck doesn't move

    // Co-op: a wreck is gone at once, and the mission goes on for the other ship.
    Reset(2); ANIMS_Clear();
    players[1].energy = 0;
    RAP_PlayerDeaths();
    CHECK(!RAP_PlayerFlies(1) && RAP_PlayerFlies(0) && startendwave == -1);
    players[0].energy = 0;
    RAP_PlayerDeaths();
    CHECK(!RAP_PlayerFlies(0) && startendwave == END_DURATION);
    ANIMS_Clear();
    std::puts("PASS a single ship burns before it blows up; in co-op a wreck makes way at once");
}

// A burning tile that scrolls off the screen just before it turns into its
// wreck: the change must still reach that tile, and no other.
static void TileOffScreen()
{
    const int spot = 900, row = MAP_ONSCREEN * MAP_COLS;
    Reset(1); ANIMS_Clear(); TClear();
    std::memset(hits, 0, MAP_SIZE * sizeof(hits[0]));
    std::memset(tdead, 0, MAP_SIZE * sizeof(tdead[0]));
    for (int i = 0; i < MAP_SIZE; i++) titems[i] = eitems[i] = i;
    eitems[spot] = 7777;
    tilepos = spot; tileyoff = -10;
    tspots[0].mapspot = spot;
    TILE_Explode(&tspots[0], 1);
    tilepos = spot - row;                                        // one row below the last visible one
    for (int t = 0; t < 4; t++) TILE_Think();
    for (int i = 0; i < MAP_SIZE; i++)
        CHECK(titems[i] == (i == spot ? 7777 : i));
    std::memset(titems, 0, MAP_SIZE * sizeof(titems[0]));
    std::memset(eitems, 0, MAP_SIZE * sizeof(eitems[0]));
    std::memset(hits, 0, MAP_SIZE * sizeof(hits[0]));
    TClear(); ANIMS_Clear(); tilepos = tileyoff = 0;
    std::puts("PASS a tile that burns down just off the screen changes that tile only");
}

static void MissionShips()
{
    Reset(1);
    for (int coop = 0; coop < 2; coop++)
    {
        coop_enabled = coop;
        netg_mode = NETG_OFF;
        CHECK(RAP_MissionPlayers() == 1 + coop);
        netg_mode = NETG_HOST;                                   // no guest in this mission
        CHECK(RAP_MissionPlayers() == 1);
    }
    netg_mode = NETG_OFF; coop_enabled = 1; demo_mode = DEMO_PLAYBACK;
    CHECK(RAP_MissionPlayers() == 1);
    demo_mode = DEMO_OFF; coop_enabled = 0;
    std::puts("PASS a LAN host playing a mission alone flies one ship, whatever the co-op setting");
}

static void ShieldCheat()
{
    Reset(1); players[0].energy = 5; plr.score = 1000;
    RAP_BackspaceCheat();
    CHECK(players[0].energy == 80 && OBJS_GetAmt(S_ENERGY) == 80 && OBJS_GetAmt(S_DEATH_RAY) == 1 && plr.score == 0);
    RAP_BackspaceCheat();
    CHECK(players[0].energy == MAX_SHIELD);
    Reset(2); players[0].energy = 5; players[1].alive = 0; players[1].energy = 0;
    RAP_BackspaceCheat();
    CHECK(players[0].energy == 80 && players[1].energy == 0);    // no resurrection
    std::puts("PASS the Backspace cheat refills the shield of every ship still flying");
}

#ifndef _WIN32
static void WriteFile(const char *name, const char *text)
{
    FILE *f = std::fopen(name, "wb");
    CHECK(f && std::fputs(text, f) >= 0);
    std::fclose(f);
}

static bool FileHas(const char *name, const char *text)
{
    char got[64] = "";
    FILE *f = std::fopen(name, "rb");
    if (!f) return false;
    size_t n = std::fread(got, 1, sizeof(got) - 1, f);
    std::fclose(f);
    return n == std::strlen(text) && !std::memcmp(got, text, n);
}

// A download that isn't the shareware 1.2 package installs nothing and leaves
// the user's files alone.
static void SharewareInstall()
{
    char old_dir[1024], dir[] = "/tmp/raptor_test_XXXXXX";
    CHECK(getcwd(old_dir, sizeof(old_dir)) && mkdtemp(dir) && chdir(dir) == 0);

    mz_zip_archive zip;
    std::memset(&zip, 0, sizeof(zip));
    CHECK(mz_zip_writer_init_file(&zip, "wrong.zip", 0));
    CHECK(mz_zip_writer_add_mem(&zip, "FILE0000.GLB", "other", 5, MZ_BEST_SPEED));
    CHECK(mz_zip_writer_add_mem(&zip, "FILE0001.GLB", "other", 5, MZ_BEST_SPEED));
    CHECK(mz_zip_writer_finalize_archive(&zip) && mz_zip_writer_end(&zip));
    WriteFile("empty.zip", "");

    for (const char *download : { "wrong.zip", "empty.zip", "missing.zip" })
    {
        WriteFile("file0000.glb", "mine");
        CHECK(!RAP_TestInstallShareware(download, "./"));
        CHECK(FileHas("file0000.glb", "mine"));
        for (const char *left : { "FILE0000.GLB", "FILE0001.GLB" })
            CHECK(access(left, 0) != 0);
    }
    // A file that appears while the download is being unpacked isn't replaced either.
    WriteFile("new.part", "new"); WriteFile("FILE0001.GLB", "mine");
    CHECK(RAP_TestMove("new.part", "FILE0001.GLB") && FileHas("FILE0001.GLB", "mine") && access("new.part", 0) != 0);
    CHECK(unlink("FILE0001.GLB") == 0);
    WriteFile("new.part", "new");
    CHECK(RAP_TestMove("new.part", "FILE0001.GLB") && FileHas("FILE0001.GLB", "new") && access("new.part", 0) != 0);
    CHECK(unlink("FILE0001.GLB") == 0);
    for (const char *name : { "wrong.zip", "empty.zip", "file0000.glb" }) CHECK(unlink(name) == 0);
    CHECK(chdir(old_dir) == 0 && rmdir(dir) == 0);               // and no temporary file is left behind
    std::puts("PASS a wrong or broken shareware download installs nothing and keeps the user's files");
}
#endif

#include "lan_tests.inc"

int main()
{
    KeyboardAndMouse(); Controllers(); Replays(); Weapons(); Shields();
    ControllerRemoval(); LaserTargets(); HealthPickups(); DamageEvents(); MissionExit();
    FullScreenShortcut(); PadSpeedAndRumble(); EnemyRams(); DeadOwnerEffects();
    CoopShieldHud(); AltGrShadow(); CoopSoak(); SimulationDigest();
    SoundRandomness(); ShotPool(); DetectorSale(); ModifierKeys(); AndroidBack();
    ShipDeaths(); TileOffScreen(); MissionShips(); ShieldCheat();
#ifndef _WIN32
    SharewareInstall();
#endif
    RunLanTests();
#ifdef _WIN32
    std::puts("All 37 co-op and LAN regression groups passed");
#else
    std::puts("All 42 co-op and LAN regression groups passed");
#endif
    return 0;
}
