#include "i_kbdlayout.h"

#ifdef _WIN32
#include <windows.h>

/* A layout has AltGr when Ctrl+Alt produces printable characters. Cached per
 * layout handle, so calling this every frame is cheap. */
int
I_LayoutHasAltGr(
    void
)
{
    static HKL cached;
    static int has_altgr;
    HKL hkl = GetKeyboardLayout(0);
    BYTE altgr[256] = {0}, none[256] = {0};
    WCHAR buf[8];
    UINT vk;

    if (hkl == cached)
        return has_altgr;
    cached = hkl;
    has_altgr = 0;
    altgr[VK_CONTROL] = altgr[VK_LCONTROL] = altgr[VK_MENU] = altgr[VK_RMENU] = 0x80;
    for (vk = 0x30; vk <= 0xFE && !has_altgr; vk++)
    {
        UINT sc = MapVirtualKeyExW(vk, MAPVK_VK_TO_VSC, hkl);
        int n;
        if (!sc)
            continue;
        // Flag 4: leave the keyboard's dead-key state untouched (Windows 10 1607+).
        n = ToUnicodeEx(vk, sc, altgr, buf, 8, 4, hkl);
        if (n > 0 && buf[0] >= 0x20)
            has_altgr = 1;
        if (n < 0)  // dead key on older Windows: flush it
            ToUnicodeEx(VK_SPACE, MapVirtualKeyExW(VK_SPACE, MAPVK_VK_TO_VSC, hkl),
                        none, buf, 8, 4, hkl);
    }
    return has_altgr;
}

#else

int
I_LayoutHasAltGr(
    void
)
{
    return 0;  // only Windows turns AltGr into a separate Left Ctrl key state
}

#endif
