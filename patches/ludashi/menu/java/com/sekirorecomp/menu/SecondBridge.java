package com.sekirorecomp.menu;

import android.app.Activity;
import android.content.Context;
import android.util.Log;

/**
 * Sekiro port (Menu): the Second screen tab over our module (patches/ludashi/secondscreen,
 * com.sekirorecomp.secondscreen.SecondScreen: available(activity), isOn(ctx), setOn(ctx, on); live). Called by
 * reflection, so a build without that module has no Second screen tab (our notes 02 §4: the tab is
 * shown only on dual-screen devices).
 */
final class SecondBridge {
    private SecondBridge() {}

    private static final String MODULE = "com.sekirorecomp.secondscreen.SecondScreen";

    private static Class<?> module() {
        try { return Class.forName(MODULE); } catch (Throwable t) { return null; }
    }

    /** A second display the HUD can go to is attached now (false without the module). */
    static boolean available(Activity a) {
        Class<?> m = module();
        if (m == null) return false;
        try { return (Boolean) m.getMethod("available", Activity.class).invoke(null, a); }
        catch (Throwable t) { Log.w(MenuSettings.TAG, "second screen: available() failed: " + t); return false; }
    }

    static boolean isOn(Context c) {
        Class<?> m = module();
        if (m == null) return false;
        try { return (Boolean) m.getMethod("isOn", Context.class).invoke(null, c); }
        catch (Throwable t) { Log.w(MenuSettings.TAG, "second screen: isOn() failed: " + t); return false; }
    }

    /** "Hide HUD on main screen": isHide(ctx) / setHide(ctx, on), live; false without it. */
    static boolean isHide(Context c) {
        Class<?> m = module();
        if (m == null) return false;
        try { return (Boolean) m.getMethod("isHide", Context.class).invoke(null, c); }
        catch (Throwable t) { Log.w(MenuSettings.TAG, "second screen: isHide() failed: " + t); return false; }
    }

    /** The module has the Hide row's calls (an older module has not: the row is left out). */
    static boolean hasHide() {
        Class<?> m = module();
        try { return m != null && m.getMethod("setHide", Context.class, boolean.class) != null; } catch (Throwable t) { return false; }
    }

    static boolean setHide(Context c, boolean on) {
        Class<?> m = module();
        if (m == null) return false;
        try { m.getMethod("setHide", Context.class, boolean.class).invoke(null, c, on); return true; }
        catch (Throwable t) { Log.w(MenuSettings.TAG, "second screen: setHide() failed: " + t); return false; }
    }

    /** "Combat art and ninjutsu": isArts(ctx) / setArts(ctx, on), live, key "arts" in "sek_second"; false without it. */
    static boolean isArts(Context c) {
        Class<?> m = module();
        if (m == null) return false;
        try { return (Boolean) m.getMethod("isArts", Context.class).invoke(null, c); }
        catch (Throwable t) { Log.w(MenuSettings.TAG, "second screen: isArts() failed: " + t); return false; }
    }

    /** The module has the Arts row's calls (an older module has not: the row is left out). */
    static boolean hasArts() {
        Class<?> m = module();
        try { return m != null && m.getMethod("setArts", Context.class, boolean.class) != null; } catch (Throwable t) { return false; }
    }

    static boolean setArts(Context c, boolean on) {
        Class<?> m = module();
        if (m == null) return false;
        try { m.getMethod("setArts", Context.class, boolean.class).invoke(null, c, on); return true; }
        catch (Throwable t) { Log.w(MenuSettings.TAG, "second screen: setArts() failed: " + t); return false; }
    }

    /** Live: the module shows or dismisses the second-screen HUD at once. True when it was set. */
    static boolean setOn(Context c, boolean on) {
        Class<?> m = module();
        if (m == null) return false;
        try { m.getMethod("setOn", Context.class, boolean.class).invoke(null, c, on); return true; }
        catch (Throwable t) { Log.w(MenuSettings.TAG, "second screen: setOn() failed: " + t); return false; }
    }
}
