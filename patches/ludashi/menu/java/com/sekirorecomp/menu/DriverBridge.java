package com.sekirorecomp.menu;

import android.content.Context;
import android.util.Log;

/**
 * Sekiro port (Menu): the Advanced tab's GPU driver row. The app's launcher (com.sekirorecomp.app.SekSettings,
 * files/sek/settings.json) reads key gpu.driver at the next launch: "auto" (Adreno 6xx/7xx: Turnip 27.0.0, 8xx: Turnip Gen8,
 * else the phone's own driver) or a driver id, which then wins; also one the player added (GpuDrivers). Called by reflection so the Menu builds without it (the
 * row is greyed then).
 */
final class DriverBridge {
    private static final String SETTINGS = "com.sekirorecomp.app.SekSettings";
    static final String KEY = "gpu.driver";
    static final String TURNIP = "turnip27.0.0", GEN8 = "turnip-gen8-v39p", SYSTEM = "System";

    private DriverBridge() {}

    /** The stored choice ("auto" or a driver id), or null when this build has no launcher settings. */
    static String load(Context c) {
        try {
            Object v = Class.forName(SETTINGS).getMethod("get", Context.class, String.class, String.class).invoke(null, c, KEY, "auto");
            return v == null || ((String) v).isEmpty() ? "auto" : (String) v;
        } catch (Throwable t) {
            Log.i(SekMenu.TAG, "no launcher settings: " + t);
            return null;
        }
    }

    static boolean save(Context c, String value) {
        try {
            Class.forName(SETTINGS).getMethod("put", Context.class, String.class, Object.class).invoke(null, c, KEY, value);
            return true;
        } catch (Throwable t) {
            Log.e(SekMenu.TAG, "GPU driver not saved", t);
            return false;
        }
    }

    /** The drivers this GPU may use: Turnip 27.0.0 has no Adreno 8xx support, Turnip Gen8 only 8xx, and a phone without an
     *  Adreno only has its own. */
    private static String[] own(GpuClass g) {
        if (g.family != GpuClass.Family.ADRENO) return new String[] {"auto", SYSTEM};
        if (g.series() >= 8) return new String[] {"auto", GEN8, SYSTEM};
        return new String[] {"auto", TURNIP, SYSTEM};
    }

    /** Those, then the ones the player added (0094), on any phone. */
    static String[] values(GpuClass g, java.util.List<String> added) {
        java.util.List<String> l = new java.util.ArrayList<>(java.util.Arrays.asList(own(g)));
        for (String id : added) if (!l.contains(id)) l.add(id);
        return l.toArray(new String[0]);
    }

    static String name(String id) {
        return TURNIP.equals(id) ? "Turnip 27" : GEN8.equals(id) ? "Turnip Gen8" : SYSTEM.equals(id) ? "Phone's own" : id;
    }

    /** What Auto picks here (the launcher's rule). */
    static String auto(GpuClass g) {
        int s = g.family == GpuClass.Family.ADRENO ? g.series() : 0;
        return s >= 8 ? GEN8 : s == 6 || s == 7 ? TURNIP : SYSTEM;
    }
}
