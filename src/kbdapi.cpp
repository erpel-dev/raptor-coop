#include <string.h>
#include <ctype.h>
#include "SDL.h"
#include "common.h"
#include "kbdapi.h"
#include "i_video.h"

int kbd_ack;
int capslock;
int lastscan, lastascii;
int keyboard[256];
void (*kbdhook)(void);

#if defined(__ANDROID__) || defined(RAPTOR_TESTING)
/* Android's Back gesture sends press and release at once, so Back counts as
 * held for a moment after the press; otherwise the game never sees it. */
#define BACK_HOLD_MS 100
static int back_down;
static Uint32 back_down_at;
#endif

int ASCIINames[] = {
    0x00, 0x1B, 0x31, 0x32, 0x33, 0x34, 0x35, 0x36, 0x37, 0x38, 0x39, 0x30, 0x2D, 0x3D, 0x08, 0x09,
    0x71, 0x77, 0x65, 0x72, 0x74, 0x79, 0x75, 0x69, 0x6F, 0x70, 0x5B, 0x5D, 0x0D, 0x00, 0x61, 0x73,
    0x64, 0x66, 0x67, 0x68, 0x6A, 0x6B, 0x6C, 0x3B, 0x27, 0x60, 0x00, 0x5C, 0x7A, 0x78, 0x63, 0x76,
    0x62, 0x6E, 0x6D, 0x2C, 0x2E, 0x2F, 0x00, 0x2A, 0x00, 0x20, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x37, 0x38, 0x39, 0x2D, 0x34, 0x35, 0x36, 0x2B, 0x31,
    0x32, 0x33, 0x30, 0x7F, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x1B, 0x21, 0x40, 0x23, 0x24, 0x25, 0x5E, 0x26, 0x2A, 0x28, 0x29, 0x5F, 0x2B, 0x08, 0x09,
    0x51, 0x57, 0x45, 0x52, 0x54, 0x59, 0x55, 0x49, 0x4F, 0x50, 0x7B, 0x7D, 0x0D, 0x00, 0x41, 0x53,
    0x44, 0x46, 0x47, 0x48, 0x4A, 0x4B, 0x4C, 0x3A, 0x22, 0x7E, 0x00, 0x7C, 0x5A, 0x58, 0x43, 0x56,
    0x42, 0x4E, 0x4D, 0x3C, 0x3E, 0x3F, 0x00, 0x2A, 0x00, 0x20, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x37, 0x38, 0x39, 0x2D, 0x34, 0x35, 0x36, 0x2B, 0x31,
    0x32, 0x33, 0x30, 0x7F, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
};

int ScanCodeMap[] = {
    0,
    0,
    0,
    0,
    0x1e,
    0x30,
    0x2e,
    0x20,
    0x12,
    0x21,

    0x22,
    0x23,
    0x17,
    0x24,
    0x25,
    0x26,
    0x32,
    0x31,
    0x18,
    0x19,

    0x10,
    0x13,
    0x1f,
    0x14,
    0x16,
    0x2f,
    0x11,
    0x2d,
    0x15,
    0x2c,

    0x02,
    0x03,
    0x04,
    0x05,
    0x06,
    0x07,
    0x08,
    0x09,
    0x0a,
    0x0b,

    0x1c,
    0x01,
    0x0e,
    0x0f,
    0x39,
    0x0c,
    0x0d,
    0x1a,
    0x1b,
    0x2b,

    0,
    0x27,
    0x28,
    0x29,
    0x33,
    0x34,
    0x35,
    0x3a,
    0x3b,
    0x3c,

    0x3d,
    0x3e,
    0x3f,
    0x40,
    0x41,
    0x42,
    0x43,
    0x44,
    0x56,
    0x58,

    0xe0,
    0x46,
    0xe0,
    0x52,
    0x47,
    0x49,
    0x53,
    0x4f,
    0x51,
    0x4d,

    0x4b,
    0x50,
    0x48,
    0x45,
    0xe0,
    0x37,
    0x4a,
    0x4e,
    0x1c,
    0x4f,

    0x50,
    0x51,
    0x4b,
    0x4c,
    0x4d,
    0x47,
    0x48,
    0x49,
    0x52,
    0x53,
};

/***************************************************************************
I_HandleKeyboardEvent() - Get current key status
 ***************************************************************************/
void 
I_HandleKeyboardEvent(
    SDL_Event *sdlevent
)
{
    int key = 0, side = 0;
    
    if (sdlevent->type != SDL_KEYDOWN && sdlevent->type != SDL_KEYUP)
        return;
    
    switch (sdlevent->key.keysym.scancode)
    {
    case SDL_SCANCODE_LCTRL:
        key = SC_CTRL;
        side = SC_LEFT_CTRL;
        break;

    case SDL_SCANCODE_RCTRL:
        key = SC_CTRL;
        side = SC_RIGHT_CTRL;
        break;
    
    case SDL_SCANCODE_LSHIFT:
        key = SC_LEFT_SHIFT;
        break;
    
    case SDL_SCANCODE_RSHIFT:
        key = SC_RIGHT_SHIFT;
        break;
    
    case SDL_SCANCODE_LALT:
        key = SC_ALT;
        side = SC_LEFT_ALT;
        break;

    case SDL_SCANCODE_RALT:
        key = SC_ALT;
        side = SC_RIGHT_ALT;
        break;

#if defined(__ANDROID__) || defined(RAPTOR_TESTING)
    case SDL_SCANCODE_AC_BACK:
        key = SC_ESC;
        if (sdlevent->type == SDL_KEYDOWN)
        {
            back_down = 1;
            back_down_at = SDL_GetTicks();
        }
        break;
#endif

    default:
        if (sdlevent->key.keysym.scancode >= 0 && sdlevent->key.keysym.scancode < 100)
            key = ScanCodeMap[sdlevent->key.keysym.scancode];
        break;
    }
    
    if (!key)
        return;

    if (sdlevent->type == SDL_KEYUP)
    {
        kbd_ack = 0;
        keyboard[key] = 0;
        if (side)
        {
            keyboard[side] = 0;
            keyboard[SC_CTRL] = keyboard[SC_LEFT_CTRL] || keyboard[SC_RIGHT_CTRL];
            keyboard[SC_ALT] = keyboard[SC_LEFT_ALT] || keyboard[SC_RIGHT_ALT];
        }
        if (key == SC_CAPS_LOCK)
            capslock = 0;
    }
    else
    {
        kbd_ack = 1;
        lastscan = key;
        keyboard[key] = 1;
        if (side)
            keyboard[side] = 1;
        if (key >= 128)
            lastascii = 0;      // no ASCII names for extended keys
        else if (key && KBD_ISCAPS != 0)
            lastascii = ASCIINames[128 + key];
        else
            lastascii = ASCIINames[key];
        if (key == SC_CAPS_LOCK)
            capslock = 1;
    }
}

/***************************************************************************
   KBD_Clear() - Resets all flags
 ***************************************************************************/
void 
KBD_Clear(
    void
)
{
    lastscan = SC_NONE;
    memset(keyboard, 0, sizeof(keyboard));
#if defined(__ANDROID__) || defined(RAPTOR_TESTING)
    back_down = 0;
#endif
}

/***************************************************************************
   KBD_PollFromSDL() - Rebuild held-key state from SDL (helps multi-key play)
 ***************************************************************************/
void
KBD_PollFromSDL(
    void
)
{
    const Uint8 *st;
    int i, mapped;

    st = SDL_GetKeyboardState(NULL);
    if (!st)
        return;

    memset(keyboard, 0, sizeof(keyboard));

    if (st[SDL_SCANCODE_LCTRL])
        keyboard[SC_CTRL] = keyboard[SC_LEFT_CTRL] = 1;
    if (st[SDL_SCANCODE_RCTRL])
        keyboard[SC_CTRL] = keyboard[SC_RIGHT_CTRL] = 1;
    if (st[SDL_SCANCODE_LSHIFT])
        keyboard[SC_LEFT_SHIFT] = 1;
    if (st[SDL_SCANCODE_RSHIFT])
        keyboard[SC_RIGHT_SHIFT] = 1;
    if (st[SDL_SCANCODE_LALT])
        keyboard[SC_ALT] = keyboard[SC_LEFT_ALT] = 1;
    if (st[SDL_SCANCODE_RALT])
        keyboard[SC_ALT] = keyboard[SC_RIGHT_ALT] = 1;

#if defined(__ANDROID__) || defined(RAPTOR_TESTING)
    if (back_down && SDL_GetTicks() - back_down_at >= BACK_HOLD_MS)
        back_down = 0;
    if (back_down || st[SDL_SCANCODE_AC_BACK])
        keyboard[SC_ESC] = 1;
#endif

    for (i = 0; i < 100; i++)
    {
        if (!st[i])
            continue;
        mapped = ScanCodeMap[i];
        if (mapped > 0 && mapped < 256)
            keyboard[mapped] = 1;
    }
}

/***************************************************************************
 KBD_SetKeyboardHook() - Sets User function to call from keyboard handler
 ***************************************************************************/
void                       // RETURN: none
KBD_SetKeyboardHook(
    void (*hook)(void)     // INPUT : pointer to function
)
{
    kbdhook = hook;
}

/***************************************************************************
   KBD_Ascii2Scan () - converts most ASCII chars to keyboard scan code
 ***************************************************************************/
int                       // RETURN: scan code
KBD_Ascii2Scan(
    int ascii             // INPUT : ASCII character
)
{
    int loop;
    
    ascii = tolower(ascii);
    
    for (loop = 0; loop < 100; loop++)
    {
        if (ASCIINames[loop] == ascii)
            return loop;
    }
    
    return 0;
}

/***************************************************************************
KBD_Wait() - Waits for Key to be released
 ***************************************************************************/
void 
KBD_Wait(
    int scancode           // SCANCODE see kbdapi.h
)
{
    while (KBD_Key(scancode))
    {
        I_GetEvent();
    }
    
    lastscan = SC_NONE;
    lastascii = SC_NONE;
}

/***************************************************************************
KBD_IsKey() - Tests to see if key is down if so waits for release
 ***************************************************************************/
int 
KBD_IsKey(
    int scancode          // SCANCODE see kbdapi.h
)
{
    if (KBD_Key(scancode))
    {
        KBD_Wait(scancode);
        return 1;
    }
    
    return 0;
}

/***************************************************************************
   KBD_Install() - Sets up keyboard system
 ***************************************************************************/
void 
KBD_Install(
    void
)
{
    memset(keyboard, 0, sizeof(keyboard));
}

/***************************************************************************
   KBD_End() - Shuts down KBD system
 ***************************************************************************/
void 
KBD_End(
    void
)
{

}

