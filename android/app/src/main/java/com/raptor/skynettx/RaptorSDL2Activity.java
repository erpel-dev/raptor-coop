package com.raptor.skynettx;

import android.content.Context;
import android.net.wifi.WifiManager;

import org.libsdl.app.SDL;
import org.libsdl.app.SDLActivity;

public class RaptorSDL2Activity extends SDLActivity
{
    private static WifiManager.MulticastLock lanLock;

    @Override
    protected String[] getLibraries() {
        return new String[]{
                "SDL2",
                "raptor"
        };
    }

    /* Called from native code (netgame.cpp) while LAN co-op is in use.
     * Android Wi-Fi drops incoming broadcast packets unless an app holds a
     * multicast lock, so without it a host would never hear a searching guest. */
    public static void setLanMulticast(boolean on) {
        try {
            if (on) {
                if (lanLock == null) {
                    Context context = SDL.getContext();
                    if (context == null)
                        return;
                    WifiManager wifi = (WifiManager) context.getApplicationContext()
                            .getSystemService(Context.WIFI_SERVICE);
                    if (wifi == null)
                        return;
                    lanLock = wifi.createMulticastLock("raptor-lan");
                    lanLock.setReferenceCounted(false);
                }
                if (!lanLock.isHeld())
                    lanLock.acquire();
            } else if (lanLock != null && lanLock.isHeld()) {
                lanLock.release();
            }
        } catch (RuntimeException e) {
            // No Wi-Fi service or permission: joining by address still works.
        }
    }
}
