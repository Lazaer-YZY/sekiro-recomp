package com.sekirorecomp.menu;

import android.app.Activity;
import android.content.Context;
import android.util.Log;

/**
 * Sekiro port (Menu): the Controls tab's link to the on-screen controller and pad module (
 * com.sekirorecomp.controls: ControlsSettings, SekControls), called by reflection so the Menu builds and runs without
 * it (its rows are greyed then). Agreed names: ControlsSettings fields show ("auto" | "on" | "off"), size 60-140,
 * opacity 25-100, camera 25-300, vibration 0-100 (0 = Off); load(Context), save(Context) (applies at once),
 * autoShows(), remapSummary(Context); SekControls.current(), editLayout(Runnable), remapButtons(Activity, Runnable).
 */
final class ControlsBridge {
    private static final String SETTINGS = "com.sekirorecomp.controls.ControlsSettings";
    private static final String MODULE = "com.sekirorecomp.controls.SekControls";

    final Object settings;
    String show; int size, opacity, camera, vibration;

    private ControlsBridge(Object s) throws Exception {
        settings = s;
        Class<?> k = s.getClass();
        show = (String) k.getField("show").get(s);
        size = k.getField("size").getInt(s);
        opacity = k.getField("opacity").getInt(s);
        camera = k.getField("camera").getInt(s);
        vibration = k.getField("vibration").getInt(s);
    }

    /** The module's settings, or null when this build has no Controls module. */
    static ControlsBridge load(Context c) {
        try {
            Object s = Class.forName(SETTINGS).getMethod("load", Context.class).invoke(null, c);
            return s == null ? null : new ControlsBridge(s);
        } catch (Throwable t) {
            Log.i(SekMenu.TAG, "no Controls module: " + t);
            return null;
        }
    }

    boolean differs(String show, int size, int opacity, int camera, int vibration) {
        return !this.show.equals(show) || this.size != size || this.opacity != opacity || this.camera != camera || this.vibration != vibration;
    }

    /** Stores and applies the values (live). */
    boolean save(Context c, String show, int size, int opacity, int camera, int vibration) {
        try {
            Class<?> k = settings.getClass();
            k.getField("show").set(settings, show);
            k.getField("size").setInt(settings, size);
            k.getField("opacity").setInt(settings, opacity);
            k.getField("camera").setInt(settings, camera);
            k.getField("vibration").setInt(settings, vibration);
            k.getMethod("save", Context.class).invoke(settings, c);
            return true;
        } catch (Throwable t) {
            Log.e(SekMenu.TAG, "Controls not saved", t);
            return false;
        }
    }

    /** The touch layout's style ("thumb" | "classic"), or "" without the module. */
    static String style(Context c) {
        try { return String.valueOf(Class.forName(SETTINGS).getMethod("style", Context.class).invoke(null, c)); }
        catch (Throwable t) { return ""; }
    }

    /** Switches the style (its default layout; live). */
    static boolean setStyle(Context c, String style) {
        try { Class.forName(SETTINGS).getMethod("setStyle", Context.class, String.class).invoke(null, c, style); return true; }
        catch (Throwable t) { Log.e(SekMenu.TAG, "layout style not saved", t); return false; }
    }

    static boolean autoShows() {
        try { return (Boolean) Class.forName(SETTINGS).getMethod("autoShows").invoke(null); }
        catch (Throwable t) { return true; }
    }

    static String remapSummary(Context c) {
        try { return String.valueOf(Class.forName(SETTINGS).getMethod("remapSummary", Context.class).invoke(null, c)); }
        catch (Throwable t) { return ""; }
    }

    private static Object module() {
        try { return Class.forName(MODULE).getMethod("current").invoke(null); }
        catch (Throwable t) { return null; }
    }

    /** The module runs in this game activity (Edit layout and Remap need it). */
    static boolean running() { return module() != null; }

    static boolean editLayout(Runnable done) {
        Object m = module();
        if (m == null) return false;
        try { m.getClass().getMethod("editLayout", Runnable.class).invoke(m, done); return true; }
        catch (Throwable t) { Log.e(SekMenu.TAG, "Edit layout not opened", t); return false; }
    }

    static boolean remapButtons(Activity a, Runnable done) {
        Object m = module();
        if (m == null) return false;
        try { m.getClass().getMethod("remapButtons", Activity.class, Runnable.class).invoke(m, a, done); return true; }
        catch (Throwable t) { Log.e(SekMenu.TAG, "Remap not opened", t); return false; }
    }
}
