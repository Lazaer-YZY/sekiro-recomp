package com.sekirorecomp.menu;

import android.content.Context;
import android.util.Log;

import java.io.File;
import java.util.ArrayList;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Map;

/**
 * Sekiro port (Menu): the Menu's settings, files/sekmenu/menu.ini: plain key=value, the last line wins (as every
 * reader takes it), written whole, deduplicated and atomically (SafeWrite). A missing key means "auto".
 * App-level state (face buttons, the Menu button) lives in SharedPreferences "sekmenu" instead (02 §7).
 */
final class MenuSettings {
    static final String TAG = "SekMenu";

    // keys (every value is "auto" unless set)
    static final String PRESET = "preset";            // auto | low | medium | high
    static final String FPS = "fps";                  // auto | 30 | 40 | 60
    static final String AOT = "aot";                  // auto | on | off
    static final String FPS_COUNTER = "fps_counter";  // 0 | 1 (live)
    static final String BUILD_NOTE = "build_note";    // auto (shown) | 0 (live; BuildNote)
    static final String FILL = "fill";                // auto | 0 | 1 (up to 0.2.4 only 1 was ever stored: off was "no key", now Auto)
    static final String OUTPUT = "output";            // auto | WxH (the X screen)
    static final String SCENE = "scene";              // auto | native | WxH (the view's render size)
    static final String UPSCALER = "upscaler";        // auto | bilinear | sgsr | gsr2
    static final String SHARPNESS = "sharpness";      // auto | 0..100 (% of 4.0: SGSR's 2.0 = 50)
    static final String HUD_NATIVE = "hud_native";    // auto | 0 | 1 (the HUD at the output size)
    static final String QUALITY = "quality";          // auto | LOW | MEDIUM | HIGH | MAX (GraphicsConfig QualitySetting)
    static final String GFX = "gfx.";                 // gfx.<Item> = auto | DISABLE | LOW | MEDIUM | HIGH | MAX | ON | OFF
    static final String BELOW_LOW = "below_low";      // 0 | 1: "Off" offered for every quality item
    static final String UI_SOFTWARE = "ui_software";  // auto | 0 | 1 (CPU-drawn menus)
    static final String DISPLAY = "display";          // auto | direct | displayx | classic (how the picture reaches the screen, MenuPresets.displayX)
    static final String CORES = "cores";              // auto | one | two | off (the game's main thread alone on the fastest core, or on both of two: CoreLayout)
    static final String DXVK = "dxvk";                // auto | new | old (DxvkChoice)
    static final String LOW_MIST = "low_mist";        // auto | 1 | 0 (our DXVK switch; auto: Off on Low, On on Medium / High)
    static final String PROMPTS = "prompts";          // auto | controller | keyboard (the game's Controls Guide icons)
    static final String GFX_WRITTEN = "gfx_written";  // hash of the GraphicsConfig.xml the launch last wrote

    final Map<String, String> values = new LinkedHashMap<>();

    static File file(Context c) { return new File(new File(c.getFilesDir(), "sekmenu"), "menu.ini"); }

    static MenuSettings load(Context c) {
        MenuSettings s = new MenuSettings();
        File f = file(c);
        try {
            SafeWrite.repair(f);
            for (String line : SafeWrite.readLines(f)) {
                line = line.trim();
                if (line.isEmpty() || line.startsWith("#") || line.startsWith(";")) continue;
                int eq = line.indexOf('=');
                if (eq <= 0) continue;
                s.values.put(line.substring(0, eq).trim(), line.substring(eq + 1).trim()); // last line wins
            }
        } catch (Exception e) {
            Log.w(TAG, "menu.ini not read: " + e);
        }
        return s;
    }

    void save(Context c) {
        List<String> lines = new ArrayList<>();
        lines.add("# Sekiro port: the in-game Menu's settings (key=value, the last line wins; missing = auto)");
        for (Map.Entry<String, String> e : values.entrySet()) {
            String v = e.getValue();
            if (v == null || v.equals("auto")) continue;
            lines.add(e.getKey() + "=" + v);
        }
        File f = file(c);
        try {
            f.getParentFile().mkdirs();
            SafeWrite.writeLines(f, lines);
        } catch (Exception e) {
            Log.e(TAG, "menu.ini not written: " + e);
        }
    }

    MenuSettings copy() {
        MenuSettings s = new MenuSettings();
        s.values.putAll(values);
        return s;
    }

    String get(String key) {
        String v = values.get(key);
        return v == null || v.isEmpty() ? "auto" : v;
    }

    boolean isAuto(String key) { return "auto".equals(get(key)); }

    boolean on(String key) { return "1".equals(get(key)) || "on".equals(get(key)); }

    void put(String key, String value) {
        if (value == null || value.isEmpty() || value.equals("auto")) values.remove(key);
        else values.put(key, value);
    }

    /** The keys whose value differs between the two (missing = auto). */
    static List<String> changed(MenuSettings a, MenuSettings b) {
        List<String> out = new ArrayList<>();
        java.util.Set<String> keys = new java.util.LinkedHashSet<>(a.values.keySet());
        keys.addAll(b.values.keySet());
        for (String k : keys) if (!a.get(k).equals(b.get(k)) && !k.equals(GFX_WRITTEN)) out.add(k);
        return out;
    }

    /** The note on the screen while the game's code is not wholly rebuilt: on unless switched off. */
    boolean buildNote() { return !"0".equals(get(BUILD_NOTE)); }

    /** The keys the player set (not Auto), for the start log (02 §11.7). */
    String chosenByPlayer() {
        StringBuilder b = new StringBuilder();
        for (Map.Entry<String, String> e : values.entrySet()) {
            if (e.getKey().equals(GFX_WRITTEN) || e.getValue() == null || e.getValue().equals("auto")) continue;
            b.append(b.length() == 0 ? "" : ", ").append(e.getKey()).append('=').append(e.getValue());
        }
        return b.length() == 0 ? "none" : b.toString();
    }

    /** Applied while the game runs (02 §8); every other key at the next start. */
    static boolean live(String key) { return key.equals(FPS_COUNTER) || key.equals(BUILD_NOTE); }
}
