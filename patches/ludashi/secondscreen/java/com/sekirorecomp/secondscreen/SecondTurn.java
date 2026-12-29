package com.sekirorecomp.secondscreen;

import android.util.Log;
import android.view.Surface;

/** Sekiro port: the native calls of the lower screen's thread (SecondSurface): the size and the turn of the surface's next buffers, and its cores. */
final class SecondTurn {
    static final boolean LOADED = load();

    private static boolean load() {
        try { System.loadLibrary("seksecond"); return true; }
        catch (Throwable e) { Log.w(SecondScreen.TAG, "turned buffer: no library: " + e); return false; }
    }

    /** Buffers of bw x bh pixels whose content is already turned clockwise by turn (90 or 270). False = not set, draw upright. */
    static boolean set(Surface s, int bw, int bh, int turn) {
        try { return LOADED && s != null && s.isValid() && nativeSet(s, bw, bh, turn) == 0; }
        catch (Throwable e) { Log.w(SecondScreen.TAG, "turned buffer: " + e); return false; }
    }

    /** Back to upright buffers of the surface's own size. */
    static void reset(Surface s) {
        try { if (LOADED && s != null && s.isValid()) nativeSet(s, 0, 0, 0); } catch (Throwable e) { Log.w(SecondScreen.TAG, "turned buffer: " + e); }
    }

    /**
     * Puts the calling thread on the phone's slowest cores (little), or on those between the slowest and the fastest (else all of them).
     * The mask, or 0: all cores alike, not readable, refused or no library (then nothing changes).
     */
    static int cores(boolean little) {
        try { return LOADED ? nativeCores(little) : 0; }
        catch (Throwable e) { return 0; }
    }

    private static native int nativeCores(boolean little);
    private static native int nativeSet(Surface s, int bw, int bh, int turn);
}
