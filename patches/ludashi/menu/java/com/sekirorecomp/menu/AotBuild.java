package com.sekirorecomp.menu;

import android.content.Context;
import android.util.Log;

import java.io.File;
import java.util.LinkedHashMap;
import java.util.Map;

/**
 * Sekiro port (Menu): the recompiled-code (AOT) library built on the phone (no PC needed). The app
 * (com.sekirorecomp.app.SekAot) owns the build and writes files/sek/aot_build.ini, key=value:
 *   state=built|building|none|stale|failed, percent=0..100, stage=<words>, exe_sha256=, lib=<C:\sek\libsekaot.so or empty>,
 *   source=phone|pc|none, error=<text>.
 * The Menu shows it and starts a build through SekAot.requestBuild(ctx, rebuild) / SekAot.canBuild(ctx), called by
 * reflection so the Menu builds without the app's class too.
 */
final class AotBuild {
    final Map<String, String> v = new LinkedHashMap<>();

    static File file(Context c) { return new File(new File(c.getFilesDir(), "sek"), "aot_build.ini"); }

    static AotBuild load(Context c) {
        AotBuild a = new AotBuild();
        try {
            for (String line : SafeWrite.readLines(file(c))) {
                int eq = line.indexOf('=');
                if (eq > 0) a.v.put(line.substring(0, eq).trim(), line.substring(eq + 1).trim());
            }
        } catch (Exception ignored) {}
        return a;
    }

    String state() { String s = v.get("state"); return s == null || s.isEmpty() ? "unknown" : s; }

    /** The build waits while the game runs (the app's service stops it for the game and goes on when the game ends). */
    boolean paused() {
        String st = v.get("stage");
        return state().equals("paused") || (state().equals("building") && st != null && st.toLowerCase(java.util.Locale.ROOT).startsWith("paused"));
    }

    private String percent() { String p = v.get("percent"); return p == null || p.isEmpty() ? "" : " " + p + " %"; }

    boolean known() { return !v.isEmpty(); }

    String lib() { String l = v.get("lib"); return l == null ? "" : l; }

    /** A rebuild over a complete library runs or waits (app patch 0052, rebuild_left=1): the current library stays in use. */
    boolean rebuilding() { return "built".equals(state()) && "1".equals(v.get("rebuild_left")); }
    /** Stage 1's library is in use and stage 2 (the rest of the game) has not finished. */
    boolean finishing() { return "built".equals(state()) && "1".equals(v.get("build_stage")) && !otherStage1(); }
    /** Stage 1's library was made by another recompiler package than this app's, and nothing builds now (app patch 0088): its stage 2 never
     *  goes on. The app starts this package's build of the whole game at a start; until then the row offers Rebuild. */
    boolean otherStage1() { return "built".equals(state()) && "1".equals(v.get("build_stage")) && !"1".equals(v.get("rebuild_left")) && newerTool(); }
    /** The background build of those two: its own progress keys (stage2_*). */
    private boolean bgPaused() { String s = v.get("stage2_stage"); return s != null && s.toLowerCase(java.util.Locale.ROOT).startsWith("paused"); }
    /** App patch 0097: the last try of the background build found too little free memory (SekAotBuildService; gone once it runs again). */
    private boolean bgNoMemory() { return "1".equals(v.get("stage2_nomem")); }
    private String bgError() { String e = v.get("stage2_error"); return e == null ? "" : e; }
    private String bgPercent() { String p = v.get("stage2_percent"); return p == null || p.isEmpty() ? "" : " " + p + " %"; }
    /** App patch 0082: ", about N min left" from the build's percent and its active time (not while paused or stopped). */
    private String bgLeft() { String l = v.get("stage2_left"); return l == null || l.isEmpty() || bgPaused() || !bgError().isEmpty() ? "" : ", about " + l + " min left"; }
    /** App patch 0081/0082: the new library failed its first start and the previous one came back. */
    boolean rolledBack() { return v.containsKey("rolled_back") && "built".equals(state()) && !rebuilding(); }

    /** The row's value: Built / Building 42 % / Paused 42 % / Rebuilding 42 % / Not built / Out of date / Failed. */
    String summary() {
        if (rebuilding()) return !bgError().isEmpty() ? "Rebuild stopped" : (bgPaused() ? "Rebuilding, paused" : "Rebuilding") + bgPercent() + bgLeft();
        if (finishing()) return !bgError().isEmpty() ? "Built, finishing stopped" : (bgPaused() ? "Built, finishing paused" : "Built, finishing") + bgPercent() + bgLeft();
        if (rolledBack()) return "Built (previous version)";
        if (otherStage1()) return "Built in part";
        if (paused()) return "Paused" + percent();
        if (needsRebuild() && !busy()) return "Rebuild needed";
        switch (state()) {
            case "built": return "Built" + ("pc".equals(v.get("source")) ? " (from a PC)" : "");
            case "building": return "Building" + percent();
            case "none": return "Not built";
            case "stale": return "Out of date";
            case "failed": return "Failed";
            default: return "Not checked yet";
        }
    }

    /** The row's help line. */
    String help() {
        if (rebuilding()) return !bgError().isEmpty() ? bgError() + " The current version is still used; Try again goes on from where it stopped."
            : bgNoMemory() ? "The rest of the rebuild needs more free memory: quit the game and close other apps, and it goes on by itself."
            : "The faster version is being built; the game uses the current one until it is complete. It waits while you play and goes on when you quit the game.";
        if (finishing()) return !bgError().isEmpty() ? bgError() + " The game plays as now; Try again goes on from where it stopped."
            : bgNoMemory() ? "Playable now. The rest of the rebuild needs more free memory: quit the game and close other apps, and it goes on by itself."
            : "Playable now: the rest of the game is still being recompiled. It waits while you play and goes on when you quit the game.";
        if (rolledBack()) return "The faster version did not start properly on this phone, so the previous one is used again. Nothing is lost. "
            + "Advanced > Save report writes a file you can send us; Rebuild tries again.";
        if (otherStage1()) return "Playable now: the most used part of the game is recompiled. Rebuild recompiles all of it.";
        if (paused()) return "Paused while you play: it goes on when you quit the game.";
        if (needsRebuild() && !busy()) return "This version of the app cannot use it: the game runs slower until it is rebuilt.";
        switch (state()) {
            case "built": return "Recompiled for this game build.";
            case "building": return v.containsKey("stage") ? v.get("stage") : "Recompiling the game's code.";
            case "none": return v.containsKey("error") && !v.get("error").isEmpty() ? v.get("error") : "Not built: the game runs slower.";
            case "stale": return "The game's exe changed: rebuild it. Until then the game runs slower.";
            case "failed": return v.containsKey("error") ? v.get("error") : "The last build failed.";
            default: return "The app checks it at the next start.";
        }
    }

    /** The line on the game's screen (BuildNote) while the code is not wholly rebuilt, or null. Not after the player's own Stop. */
    String note() {
        boolean back = rebuilding() || finishing();
        if (back && !bgError().isEmpty()) return bgError().startsWith("Stopped by you") ? null : "Rebuild stopped";
        if (!back && !paused()) return null;
        String p = back ? bgPercent() : percent();
        if (p.trim().startsWith("100")) p = "";   // not done, so an old figure: a build asked for, whose tool has not run yet
        return "Rebuilding" + p;   // short; what it means is in Menu > Game
    }

    /** "Rebuild" (from scratch) when a library exists or is out of date; after a failed or stopped build "Try again"
     *  goes on from where it stopped (the app keeps the finished parts unless asked to rebuild). */
    boolean rebuild() { String s = state(); return s.equals("built") || s.equals("stale"); }

    boolean retry() { return state().equals("failed") || ((rebuilding() || finishing()) && !bgError().isEmpty()); }

    /** The runtime refused the library on the last run (needs_rebuild=1, reason=): the game ran on the JIT. */
    boolean needsRebuild() { return "1".equals(v.get("needs_rebuild")); }
    /** The launcher found that the FEX DLL and the library do not belong together (patch 0042): this start runs on the JIT. */
    String pairFail() { String x = v.get("pair_fail"); return x == null ? "" : x; }

    /** A phone-built library made by an older recompiler than this APK's (tool= vs tool_apk=): a rebuild is faster. */
    boolean newerTool() {
        String t = v.get("tool"), a = v.get("tool_apk");
        return "phone".equals(v.get("source")) && t != null && a != null && !t.isEmpty() && !a.isEmpty() && !t.equals(a);
    }

    /** A build runs or waits for the game: no second request. */
    boolean busy() { return state().equals("building") || paused() || ((rebuilding() || finishing()) && bgError().isEmpty()); }

    /** The app can build on this phone; why not in why[0]. */
    static boolean canBuild(Context c, String[] why) {
        try {
            Class<?> k = Class.forName("com.sekirorecomp.app.SekAot");
            boolean ok = (Boolean) k.getMethod("canBuild", Context.class).invoke(null, c);
            if (!ok) why[0] = "This build of the app cannot recompile the game on the phone yet.";
            return ok;
        } catch (Throwable t) {
            why[0] = "This build of the app cannot recompile the game on the phone.";
            return false;
        }
    }

    /** Starts the build in the app's service; null when it started, else the reason for the player. */
    static String request(Context c, boolean rebuild) {
        try {
            Class<?> k = Class.forName("com.sekirorecomp.app.SekAot");
            Object why = k.getMethod("requestBuild", Context.class, boolean.class).invoke(null, c, rebuild);
            Log.i(MenuSettings.TAG, "AOT " + (rebuild ? "rebuild" : "build") + " requested: " + (why == null ? "started" : why));
            return (String) why;
        } catch (Throwable t) {
            Log.e(MenuSettings.TAG, "AOT build not started", t);
            return "The build could not be started: " + t;
        }
    }
}
