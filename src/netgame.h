#pragma once

/* LAN co-op: two PCs, input lockstep (see lockstep.h). The host's PC owns the
 * campaign and plays P1; the guest plays P2 and only runs missions the host
 * starts. Started with -host / -join [address] or the LanMode setting. */

#include <stdint.h>

typedef enum
{
    NETG_OFF,
    NETG_HOST,
    NETG_GUEST
} NETG_MODE;

extern int netg_mode;        // NETG_MODE
extern int netg_port;
extern int netg_delay;       // input delay in game frames (1..6)

/* -host, -join [address[:port]], -port N, -netdelay N, -name NAME.
 * Returns 1 when a LAN option was given. */
int NETG_ParseArgs(int argc, char **argv);
/* SETUP.INI: LanMode (0 off, 1 host, 2 join), LanAddress, LanPort, LanDelay,
 * LanName. Command-line options win. */
void NETG_LoadPrefs(void);

/* A LAN mission is running on this PC. */
int NETG_Active(void);
int NETG_LocalPlayer(void);

/* Host: before each mission. Makes sure player 2 is connected (or lets the
 * host continue alone) and sends the mission. 1 = this mission is LAN. */
int NETG_HostPrepareMission(void);

/* Guest: replaces the menus; runs every mission the host starts. Never returns. */
void NETG_GuestMain(void);

/* Do_Game hooks. */
void NETG_MissionBegin(void);           // after RAP_InitPlayers(2)
/* Replaces local input; sample = 0 sends a frame without input (Android
 * resize frames). 1 = end the mission. */
int NETG_FrameInput(int sample);
void NETG_PollKeys(void);                // every frame: pause and abort keys
void NETG_QueueEvent(int event, int arg);
int NETG_FrameEnd(void);                // after the frame's logic; 1 = end the mission
/* After the last frame. completed = the mission ran to its end: both PCs then
 * compare their final state before it counts. 1 = they differ, so it doesn't. */
int NETG_MissionEnd(int completed);

/* Why the last LAN mission ended early (NETP_REASON), 0 if it didn't. */
int NETG_EndReason(void);

void NETG_Shutdown(void);

/* Palette index for the HUD's "this is your ship" marker. */
int NETG_MarkerColor(void);
