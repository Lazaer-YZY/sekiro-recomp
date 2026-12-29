package com.sekirorecomp.menu;

import android.content.Context;

import org.json.JSONArray;
import org.json.JSONObject;

import java.io.File;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.util.LinkedHashMap;
import java.util.Map;

/**
 * Sekiro port (Menu): what the app's analysis of the player's exe found. The app (SekStatus) writes it at
 * every start to files/sek/status.json: {"build": "Sekiro 1.6.0.0", "wrapped": true,
 * "features": [{"name": "fill", "pattern": "fill", "ok": true, "note": "found"}, ...], "mods": [...], "aot": path or null}.
 * A feature whose pattern was not found greys only its rows, with NOT_FOUND as their help. Before the first analysis
 * every feature counts as found (the stub still finds its sites itself and logs what it patched).
 */
final class PatchStatus {
    static final String NOT_FOUND = "Not found in this game build.";

    /** feature -> ok (a feature with several patterns is ok only when all are). */
    final Map<String, Boolean> features = new LinkedHashMap<>();
    final Map<String, String> notes = new LinkedHashMap<>();
    String build = "", aot;
    boolean wrapped, known;
    String mods = "";

    static File file(Context c) { return new File(new File(c.getFilesDir(), "sek"), "status.json"); }

    static PatchStatus load(Context c) {
        PatchStatus s = new PatchStatus();
        File f = file(c);
        try {
            if (!f.isFile()) return s;
            JSONObject o = new JSONObject(new String(Files.readAllBytes(f.toPath()), StandardCharsets.UTF_8));
            s.known = true;
            s.build = o.optString("build", "").trim();
            s.wrapped = o.optBoolean("wrapped");
            s.aot = o.isNull("aot") ? null : o.optString("aot", null);
            JSONArray fs = o.optJSONArray("features");
            for (int i = 0; fs != null && i < fs.length(); ++i) {
                JSONObject e = fs.getJSONObject(i);
                String name = e.optString("name");
                boolean ok = e.optBoolean("ok", true);
                Boolean was = s.features.get(name);
                s.features.put(name, (was == null || was) && ok);
                String note = e.optString("pattern", name) + ": " + e.optString("note", ok ? "found" : "not found");
                s.notes.put(name, s.notes.containsKey(name) ? s.notes.get(name) + "; " + note : note);
            }
            JSONArray ms = o.optJSONArray("mods");
            StringBuilder b = new StringBuilder();
            for (int i = 0; ms != null && i < ms.length(); ++i) b.append(i > 0 ? ", " : "").append(ms.optString(i));
            s.mods = b.toString();
        } catch (Exception e) {
            android.util.Log.w(MenuSettings.TAG, "status.json not read: " + e);
        }
        return s;
    }

    /** The feature's pattern was not found in this exe (or found more than once). */
    boolean missing(String feature) { return Boolean.FALSE.equals(features.get(feature)); }

    /** "Sekiro 1.6.0.0 · 3 of 3 patches", or "Not checked yet". */
    String summary() {
        if (!known) return "Not checked yet";
        int ok = 0;
        for (Boolean b : features.values()) if (b) ++ok;
        return (build.isEmpty() ? "Unknown build" : build) + " · " + ok + " of " + features.size() + " patches";
    }

    /** The Game build page. */
    String details() {
        if (!known) return "The game's exe has not been checked yet. It is checked when the game starts.";
        StringBuilder b = new StringBuilder();
        b.append("Build: ").append(build.isEmpty() ? "unknown" : build).append('\n');
        b.append("Steam wrapper: ").append(wrapped ? "none in the app's copy" : "none").append('\n');
        b.append("Recompiled code: ").append(aot == null ? "none" : aot).append('\n');
        if (!mods.isEmpty()) b.append("Mods: ").append(mods).append('\n');
        b.append('\n');
        for (Map.Entry<String, Boolean> e : features.entrySet())
            b.append(e.getValue() ? "✓ " : "✗ ").append(e.getKey()).append(e.getValue() ? "" : " (off)").append(" · ").append(notes.get(e.getKey())).append('\n');
        return b.toString().trim();
    }
}
