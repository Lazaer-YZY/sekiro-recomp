package com.sekirorecomp.controls;

import android.content.Context;
import android.content.SharedPreferences;
import android.view.InputDevice;

/**
 * Sekiro port, Controls module: the controller settings the Menu's Controls tab shows (02 §4), stored in
 * SharedPreferences "sekcontrols" (02 §7: controller state is app-level). Every value is live: {@link #save} applies it
 * to a running game at once. Design: our notes §3-4.
 */
public final class ControlsSettings {
    static final String PREFS = "sekcontrols";
    public static final String SHOW_AUTO = "auto", SHOW_ON = "on", SHOW_OFF = "off";

    /** On-screen controller: "auto" (shown without a pad; a touch shows it, pad input hides it) | "on" | "off". */
    public String show = SHOW_AUTO;
    /** All on-screen controls, 60..140 %. */
    public int size = 100;
    /** 25..100 %. */
    public int opacity = 100;
    /** Swipe camera speed, 25..300 %. */
    public int camera = 100;
    /** Rumble strength 0..100 % (0 = Off). */
    public int vibration = 100;

    public static ControlsSettings load(Context c) {
        SharedPreferences p = prefs(c);
        ControlsSettings s = new ControlsSettings();
        String show = p.getString("show", SHOW_AUTO);
        s.show = SHOW_ON.equals(show) || SHOW_OFF.equals(show) ? show : SHOW_AUTO;
        s.size = clamp(p.getInt("size", 100), 60, 140);
        s.opacity = clamp(p.getInt("opacity", 100), 25, 100);
        s.camera = clamp(p.getInt("camera", 100), 25, 300);
        s.vibration = clamp(p.getInt("vibration", 100), 0, 100);
        return s;
    }

    /** Stores the values and applies them to the running game (the overlay redraws, the next rumble uses the strength). */
    public void save(Context c) {
        prefs(c).edit().putString("show", show).putInt("size", clamp(size, 60, 140)).putInt("opacity", clamp(opacity, 25, 100))
            .putInt("camera", clamp(camera, 25, 300)).putInt("vibration", clamp(vibration, 0, 100)).apply();
        SekControls m = SekControls.current();
        if (m != null) m.reload();
    }

    /**
     * The touch layout's style: "thumb" (Thumb arc, the default) or "classic". A player who edited the layout before
     * the style existed (0.2.0 and earlier: layout_version 1, no style stored) keeps it as it was: classic.
     */
    public static String style(Context c) {
        SharedPreferences p = prefs(c);
        String s = p.getString("style", null);
        if (ControlsLayout.CLASSIC.equals(s) || ControlsLayout.THUMB.equals(s)) return s;
        return p.getInt("layout_version", 0) == 1 ? ControlsLayout.CLASSIC : ControlsLayout.THUMB;
    }

    /** A new style starts from its own default layout (an edited layout belongs to the style it was made in); live. */
    public static void setStyle(Context c, String style) {
        if (!ControlsLayout.CLASSIC.equals(style) && !ControlsLayout.THUMB.equals(style)) return;
        if (style.equals(style(c))) { prefs(c).edit().putString("style", style).apply(); return; }
        prefs(c).edit().putString("style", style).putInt("layout_version", 0).apply();
        SekControls m = SekControls.current();
        if (m != null) m.reload();
    }

    /** A physical game pad is connected now (for the Show row's "Auto (On)" / "Auto (Off)"). */
    public static boolean padConnected() {
        for (int id : InputDevice.getDeviceIds()) if (PadReader.isPad(InputDevice.getDevice(id))) return true;
        return false;
    }

    /** What Show = Auto resolves to now: the controller is shown when no pad is connected. */
    public static boolean autoShows() { return !padConnected(); }

    static SharedPreferences prefs(Context c) { return c.getSharedPreferences(PREFS, Context.MODE_PRIVATE); }

    static int clamp(int v, int lo, int hi) { return Math.max(lo, Math.min(hi, v)); }

    // ---- Remap buttons (02 §4 Controller): which game input each pad input sends, by position ----

    /** to[from]: the game input pad input {@code from} sends (PadState order); identity when nothing is stored. */
    public static int[] remap(Context c) {
        int[] to = identity();
        String s = prefs(c).getString("remap", "");
        for (String pair : s.split(",")) {
            int eq = pair.indexOf('=');
            if (eq <= 0) continue;
            int from = PadState.index(pair.substring(0, eq).trim()), dest = PadState.index(pair.substring(eq + 1).trim());
            if (from >= 0 && dest >= 0) to[from] = dest;
        }
        return to;
    }

    public static void setRemap(Context c, int[] to) {
        StringBuilder b = new StringBuilder();
        for (int i = 0; i < PadState.COUNT; ++i) {
            if (to[i] == i) continue;
            if (b.length() > 0) b.append(',');
            b.append(PadState.KEYS[i]).append('=').append(PadState.KEYS[to[i]]);
        }
        prefs(c).edit().putString("remap", b.toString()).apply();
        SekControls m = SekControls.current();
        if (m != null) m.reload();
    }

    /** "Default" or "2 changed" (the Menu's Remap buttons row value). */
    public static String remapSummary(Context c) {
        int[] to = remap(c);
        int n = 0;
        for (int i = 0; i < to.length; ++i) if (to[i] != i) ++n;
        return n == 0 ? "Default" : n + " changed";
    }

    static int[] identity() {
        int[] to = new int[PadState.COUNT];
        for (int i = 0; i < to.length; ++i) to[i] = i;
        return to;
    }

    /** The Menu's face-button check: "swapped" when the pad reports BUTTON_B for its bottom button (02 §6.1). */
    static boolean faceSwap(Context c) {
        return "swapped".equals(c.getSharedPreferences("sekmenu", Context.MODE_PRIVATE).getString("pad_face", ""));
    }

    /**
     * Pads whose face-button order the device itself tells: 1 = swapped (Nintendo order, the bottom button reports B),
     * 0 = as reported, -1 = unknown (the Menu's face-button check decides). The AYN Thor's built-in pad "Odin Controller"
     * is 0x2020:0x0111 in its Nintendo mode (the buttons send their printed letters: bottom B, right A, top X, left Y) and
     * 0x2020:0x0112 in its Xbox mode (system tile Controller Style, setting flip_button_layout). Changing the tile
     * re-registers the pad under the other product id, so deciding this per event follows the tile, also mid-game.
     * Source: RetroArch's autoconfig android/Odin_Controller.cfg; notes of the LR port ("Face buttons").
     * The Menu keeps the same table (com.sekirorecomp.menu.FaceButtonCheck.knownOrder): change both together.
     */
    public static int knownFaceOrder(InputDevice d) {
        if (d == null || d.getVendorId() != 0x2020) return -1;
        if (d.getProductId() == 0x0111) return 1;
        if (d.getProductId() == 0x0112) return 0;
        return -1;
    }

    /** The face-button order for one event's device: the device's own when known, else the Menu's check. */
    static boolean faceSwap(Context c, InputDevice d) {
        int k = knownFaceOrder(d);
        return k >= 0 ? k == 1 : faceSwap(c);
    }
}
