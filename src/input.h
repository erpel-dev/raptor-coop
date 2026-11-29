#pragma once

typedef enum
{
	I_KEYBOARD,
	I_MOUSE,
	I_JOYSTICK,
	I_FORCE
}ITYPE;

#define BUT_1 ( buttons[0] )
#define BUT_2 ( buttons[1] )
#define BUT_3 ( buttons[2] )
#define BUT_4 ( buttons[3] )

extern int buttons[4];
extern int j_lookup[4];
extern int control;
extern int haptic;
extern int joy_ipt_MenuNew;
extern int g_addx, g_addy;
extern int ipt_altgr_adds_lctrl;
extern int control_pause;

void IPT_LoadPrefs(void);
void IPT_GetButtons(void);
void IPT_Start(void);
void IPT_PauseControl(int flag);
void IPT_FMovePlayer(int addx, int addy);
void IPT_MovePlayer(void);
void IPT_MovePlayerPlr(int pidx);
void IPT_SampleButtonsPlr(int pidx);
void IPT_End(void);
void IPT_Init(void);
int IPT_BlocksFullScreenShortcut(void);
void IPT_SetPauseScreen(int open);
int IPT_PlayerPadSlot(int pidx);

typedef enum
{
	RUMBLE_LOW,
	RUMBLE_MEDIUM,
	RUMBLE_HIGH
} IPT_RUMBLE;

void IPT_RumblePlayer(int pidx, IPT_RUMBLE level);
