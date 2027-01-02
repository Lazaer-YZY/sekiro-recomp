package com.sekirorecomp.menu;

import android.content.Context;
import android.graphics.Point;
import android.util.Log;
import android.view.Display;
import android.view.WindowManager;

import com.winlator.cmod.core.EnvVars;

import java.io.File;
import java.util.LinkedHashMap;
import java.util.Locale;
import java.util.Map;

/**
 * Sekiro port (Menu): what the Menu's settings mean at each launch. The app calls
 *   screenSize(activity, size)         where the X screen size is chosen (the Menu's Output, shaped by Fill screen);
 *   apply(activity, envVars, stubDir)   just before the game's environment is handed to the launcher; stubDir = the folder
 *                                       the game runs from, with our steam_api64.dll (the app's launch folder C:\sek\game,
 *                                       or the game folder itself for the device scripts); null = C:\sek\game if present.
 * apply() writes the environment switches (DXVK, FEX/AOT), steam_stub.ini [stub] (fill, scene, scene_stretch, scene_ui)
 * and GraphicsConfig.xml. A switch already in the container's environment is never overridden (by hand or a test
 * script: our notes 02 §5.2). It logs what Auto chose and why.
 */
public final class SekMenuLaunch {
    private SekMenuLaunch() {}

    static final String TAG = MenuSettings.TAG;
    static final String AOT_LIB = "C:\\sek\\libsekaot.so";

    /** The display in landscape (its real size, without system bars). */
    static Point panel(Context c) {
        Point p = new Point();
        try {
            WindowManager wm = (WindowManager) c.getSystemService(Context.WINDOW_SERVICE);
            Display d = wm.getDefaultDisplay();
            d.getRealSize(p);
        } catch (Exception e) {
            p.set(1920, 1080);
        }
        return new Point(Math.max(p.x, p.y), Math.min(p.x, p.y));
    }

    /** drive_c of the Wine prefix, from the launch environment's WINEPREFIX (or the app's default container). */
    static File driveC(Context c, EnvVars env) {
        String prefix = env != null ? env.get("WINEPREFIX") : null;
        if (prefix != null && !prefix.isEmpty()) return new File(prefix, "drive_c");
        return new File(c.getFilesDir(), "imagefs/home/xuser/.wine/drive_c");
    }

    /** The recompiled-code library for SEK_AOT_LIB (a Windows path), or null when there is none: the one the app imported
     *  (status.json "aot"), else C:\sek\libsekaot.so with our FEX DLL beside it (tools/device/sek_app.sh push-aot). */
    static String aotLib(Context c, File driveC) {
        AotBuild b = AotBuild.load(c);
        if (!b.pairFail().isEmpty()) return null;   // the launcher's check (0042): the DLL cannot run this library; the JIT this start
        if ((b.state().equals("built") || b.state().equals("stale")) && !b.lib().isEmpty()) return b.lib();   // stale: unchanged functions still use it
        PatchStatus st = PatchStatus.load(c);
        if (st.aot != null && !st.aot.isEmpty()) return st.aot;
        if (st.known && st.aot == null) return null;   // the app found no library
        if (driveC != null && new File(driveC, "sek/libsekaot.so").isFile() && new File(driveC, "sek/libarm64ecfex.dll").isFile()) return AOT_LIB;
        return null;
    }

    static boolean aotAvailable(Context c, File driveC) { return aotLib(c, driveC) != null; }

    /** The DXVK the game will use has the UI assist (the HUD at the output size): the container's system32, or the app's
     *  own copy that its launch puts there (C:\sek\dxvk, SEK_DXVK=1). */
    static boolean uiAssist(File driveC) {
        if (driveC == null || DxvkChoice.old(driveC)) return false;
        return GameFiles.hasUiAssist(new File(driveC, "windows/system32/d3d11.dll"))
            || GameFiles.hasUiAssist(new File(driveC, "sek/dxvk/d3d11.dll"));
    }

    /** The DXVK the game will use has the low-mist switch (in d3d11.dll or dxgi.dll). */
    /** The DXVK the game will use (C:\sek\dxvk, else system32) has this marker in d3d11.dll or dxgi.dll. */
    static boolean hasDxvkMarker(File driveC, String marker) {
        if (driveC == null || DxvkChoice.old(driveC)) return false;
        File own = new File(driveC, "sek/dxvk"), dir = new File(own, "d3d11.dll").isFile() ? own : new File(driveC, "windows/system32");
        return GameFiles.hasMarker(new File(dir, "d3d11.dll"), marker) || GameFiles.hasMarker(new File(dir, "dxgi.dll"), marker);
    }

    /** The GPU's name, as SekSetup.adrenoClass reads it ("" if unknown). */
    static String gpuRenderer(Context c) {
        try { String r = com.winlator.cmod.core.GPUInformation.getRenderer(null, c); return r == null ? "" : r; }
        catch (Throwable t) { Log.w(TAG, "GPU name: " + t); return ""; }
    }

    static boolean lowMist(File driveC) {
        if (driveC == null || DxvkChoice.old(driveC)) return false;
        File own = new File(driveC, "sek/dxvk"), dir = new File(own, "d3d11.dll").isFile() ? own : new File(driveC, "windows/system32");
        return GameFiles.hasLowMist(new File(dir, "d3d11.dll")) || GameFiles.hasLowMist(new File(dir, "dxgi.dll"));
    }

    /** The DXVK the game will use has a working GSR 2 (our 0005; see GameFiles.hasGsr2). */
    static boolean gsr2(File driveC) {
        if (driveC == null || DxvkChoice.old(driveC)) return false;
        File sys = new File(driveC, "windows/system32/d3d11.dll"), own = new File(driveC, "sek/dxvk/d3d11.dll");
        return GameFiles.hasGsr2(own.isFile() ? own : sys);
    }

    /** Fill screen on Auto needs its place in the player's exe: without it Auto is off (the picture would stay 16:9 in a wider frame). */
    static MenuSettings forExe(MenuSettings s, PatchStatus p) {
        if (!s.isAuto(MenuSettings.FILL) || !p.missing("fill")) return s;
        MenuSettings t = s.copy();
        t.put(MenuSettings.FILL, "0");
        return t;
    }

    static MenuPresets.Resolved resolve(Context c, MenuSettings s, File driveC) {
        Point p = panel(c);
        s = forExe(s, PatchStatus.load(c));
        return MenuPresets.resolve(s, GpuClass.get(), p.x, p.y, aotAvailable(c, driveC), uiAssist(driveC), gsr2(driveC));
    }

    /**
     * GSR 2's DXVK switches (patch 0005), for this game build's shaders (DXVK names = SHA-1 of the DXBC): the TAA resolve
     * (its velocity t3 and depth t2 are GSR 2's inputs; it and its copy-back are skipped), the camera-velocity pass (the
     * depth constants) and the G-buffer VS (the projection's jitter). A build whose shaders differ never matches: GSR 2 then
     * finds no inputs and DXVK scales with SGSR (DXVK_SEK_SCENE_UPSCALE=sgsr) while the game's own TAA runs.
     */
    static final String TAA = "FS_31c4c54590d212ed3926b091932d32cb47794176";
    static final String[][] GSR2_ENV = {
        {"DXVK_TUP", "1"},
        {"DXVK_TUP_TAA", TAA},
        {"DXVK_TUP_SKIP", TAA + ",FS_adf0c7d7e608b9ae203e2b7d134a6294dd92c400"},
        {"DXVK_TUP_DEPTHPARAM", "FS_34f4bfd77b9720fcebba6a6a49d23cd51021bc8d,p,0,32"},
        {"DXVK_TUP_JITTER", "VS_226c140027ab9043a9d366b541369d9b037937ec,v,8,264,280,1,-1"},
        {"DXVK_TUP_HIST", "rgb10a2"},
        {"DXVK_TUP_FLAGS", "48"},
    };

    /**
     * A bench launch (tools/device/sek_app.sh start): the script touches files/sek/launch_bench right before it starts the
     * game; for 2 minutes after that, the launch is the bench's and the Menu changes nothing (screen size, environment,
     * steam_stub.ini, GraphicsConfig.xml). A crashed bench run cannot leave it behind: older markers are ignored.
     */
    static boolean benchLaunch(Context c) {
        File f = new File(c.getFilesDir(), "sek/launch_bench");
        long age = System.currentTimeMillis() - f.lastModified();
        return f.isFile() && age >= -5000 && age < 120000;
    }

    /** The X screen size: the Menu's Output (with Fill screen, the display's shape); {@code fallback} on any error. */
    public static String screenSize(Context c, String fallback) {
        if (benchLaunch(c)) { Log.i(TAG, "bench launch: X screen " + fallback + " as set"); return fallback; }
        try {
            MenuSettings s = MenuSettings.load(c);
            MenuPresets.Resolved r = resolve(c, s, driveC(c, null));
            String size = r.outW + "x" + r.outH;
            Log.i(TAG, "X screen " + size + " (was " + fallback + ")");
            return size;
        } catch (Throwable t) {
            Log.e(TAG, "screen size not set: " + t);
            return fallback;
        }
    }

    /** The display method for this start ("1" DisplayX, "0" the classic renderer), or null to leave the container as it is (a bench start, an error). */
    public static String displayX(Context c) {
        if (benchLaunch(c)) return null;
        try {
            MenuSettings s = MenuSettings.load(c);
            GpuClass g = GpuClass.get();
            boolean on = MenuPresets.displayX(s, g);
            Log.i(TAG, "display method: " + (on ? "DisplayX" : "classic") + (s.isAuto(MenuSettings.DISPLAY) ? " (auto: " + g.why() + ")" : " (set in the Menu)"));
            return on ? "1" : "0";
        } catch (Throwable t) {
            Log.e(TAG, "display method not set: " + t);
            return null;
        }
    }

    private static boolean autoDriver(Context c) { String d = DriverBridge.load(c); return d == null || d.isEmpty() || d.equals("auto"); }

    static boolean directAuto(Context c) { return MenuPresets.directAuto(GpuClass.get(), autoDriver(c), DxvkChoice.old(driveC(c, null))); }

    /** 0098: "1" = each frame straight to Android (DisplayX's own layer), "0" = not, null = leave the container as it is. */
    public static String displayDirect(Context c) {
        if (benchLaunch(c)) return null;
        try {
            boolean on = MenuPresets.direct(MenuSettings.load(c), GpuClass.get(), autoDriver(c), DxvkChoice.old(driveC(c, null)));
            Log.i(TAG, "frames straight to Android: " + (on ? "on" : "off"));
            return on ? "1" : "0";
        } catch (Throwable t) {
            Log.e(TAG, "direct display not set: " + t);
            return null;
        }
    }

    /** One frame in DXVK's queue beside the direct display; an entry of this kind that is there already wins. */
    private static void oneFrame(EnvVars env) {
        String k = "dxgi.maxFrameLatency", v = env.has("DXVK_CONFIG") ? env.get("DXVK_CONFIG") : "";
        if (v.contains(k)) { Log.i(TAG, "frames in the queue kept as set (" + v + ")"); return; }
        env.put("DXVK_CONFIG", v.isEmpty() ? k + "=1" : v + ";" + k + "=1");
        Log.i(TAG, "one frame in the queue: DXVK_CONFIG=" + env.get("DXVK_CONFIG"));
    }

    /** Auto for the game's button icons: controller icons, unless a real keyboard is connected and no pad (the touch
     *  controller and pads show Xbox letters). */
    static String promptsAuto(Context c) {
        boolean keyboard = false, pad = false;
        for (int id : android.view.InputDevice.getDeviceIds()) {
            android.view.InputDevice d = android.view.InputDevice.getDevice(id);
            if (d == null || d.isVirtual()) continue;
            int src = d.getSources();
            if ((src & android.view.InputDevice.SOURCE_GAMEPAD) == android.view.InputDevice.SOURCE_GAMEPAD
                || (src & android.view.InputDevice.SOURCE_JOYSTICK) == android.view.InputDevice.SOURCE_JOYSTICK) pad = true;
            else if (d.getKeyboardType() == android.view.InputDevice.KEYBOARD_TYPE_ALPHABETIC
                && (android.os.Build.VERSION.SDK_INT < 29 || d.isExternal())) keyboard = true;
        }
        return keyboard && !pad ? "keyboard" : "controller";
    }

    /** One line per launch naming the bundled DXVK (assets/sek/dxvk_build.txt, written by tools/android/sek_app_assets.sh), so a log
     *  shows which build ran (2026-12-22: a test APK carried ec-2.7.1-dl instead of the release's ec-2.7.1-g4i). */
    static void logBuild(Context c) {
        String name = "?", assist = "?";
        try (java.io.InputStream in = c.getAssets().open("sek/dxvk_build.txt")) {
            java.io.ByteArrayOutputStream o = new java.io.ByteArrayOutputStream();
            byte[] buf = new byte[4096];
            for (int n; (n = in.read(buf)) > 0; ) o.write(buf, 0, n);
            for (String line : o.toString("UTF-8").split("\n")) {
                line = line.trim();
                if (line.startsWith("name=")) name = line.substring(5);
                else if (line.startsWith("ui_assist=")) assist = line.substring(10);
            }
        } catch (Exception e) {
            name = "none (" + e.getClass().getSimpleName() + ")";
        }
        Log.i(TAG, "bundled DXVK: " + name + " (ui_assist " + assist + ")");
    }

    /** Everything the Menu sets for this launch. Never throws: a failure is logged and the game starts as it was. */
    public static void apply(Context c, EnvVars env, File stubDir) {
        logBuild(c);
        try {
            MenuSettings s = MenuSettings.load(c);
            if (benchLaunch(c)) {
                // the bench writes GraphicsConfig.xml itself: never take it as the player's, at this or the next launch
                s.put(MenuSettings.GFX_WRITTEN, "auto");
                s.save(c);
                Log.i(TAG, "bench launch: the Menu's settings not applied (the bench's environment, stub and GraphicsConfig.xml as set)");
                return;
            }
            File driveC = driveC(c, env);
            File gfx = graphicsFile(driveC);
            final File dc = driveC;
            if (takeGameChanges(s, gfx, t -> resolve(c, t, dc), GameWatch.lastRun(c))) s.save(c);
            GameWatch.clearRun(c);   // a run GameWatch does not see (switched off) leaves "no run known": taken as before
            MenuPresets.Resolved r = resolve(c, s, driveC);
            Log.i(TAG, MenuPresets.describe(r));
            // the value in effect and where it comes from (2026-12-24: "auto High" was logged while a hand value LOW won)
            String tex = r.items.get("TextureQuality"), texSet = s.get(MenuSettings.GFX + "TextureQuality");
            Log.i(TAG, "texture quality " + tex + (texSet == null || texSet.equals("auto")
                ? " (Auto by memory: " + MenuPresets.textureWhy() + ")"
                : " (set by hand in menu.ini; Auto would be " + MenuPresets.textureWhy() + ")"));
            Log.i(TAG, "settings not on Auto: " + s.chosenByPlayer());

            // environment: DXVK and FEX/AOT switches (a key already set wins)
            put(env, "DXVK_FRAME_RATE", String.valueOf(r.fps));
            // the 120 Hz guard (PanelRate, off unless files/sek/panel120): told the cap in effect (a container value wins, as above)
            if (c instanceof android.app.Activity) PanelRate.launched((android.app.Activity) c, env.get("DXVK_FRAME_RATE"));
            if (!r.lowMist && lowMist(driveC)) put(env, "DXVK_SEK_LOW_MIST", "0");   // only with a DXVK that has the switch
            String fog = MenuPresets.fogShadow(r);   // our 0045: only with a DXVK that has the switch
            if (fog != null && hasDxvkMarker(driveC, "DXVK_SEK_FOG_SHADOW")) put(env, "DXVK_SEK_FOG_SHADOW", fog);
            // DXVK's own log files (2026-12-25: under Wine DXVK writes only to Wine's console unless DXVK_LOG_PATH is set, and
            // that console goes nowhere without SEK_WINELOG): sekiro_d3d11.log / sekiro_dxgi.log in the launch folder, ~14 KB a start,
            // for the Save report's key lines; the previous start's pair kept as prev_*.log (a restart before the report)
            File dxLogs = new File(driveC, "sek/game");
            if (dxLogs.isDirectory()) {
                for (String n : new String[] { "sekiro_d3d11.log", "sekiro_dxgi.log" }) {
                    File cur = new File(dxLogs, n), prev = new File(dxLogs, "prev_" + n);
                    if (cur.isFile()) { if (prev.isFile()) prev.delete(); if (!cur.renameTo(prev)) Log.w(TAG, n + " not kept as prev_" + n); }
                }
                put(env, "DXVK_LOG_PATH", "C:\\sek\\game");
            }
            // the memory switches of our DXVK: phones below 10 GB (small shadow maps: after GraphicsConfig.xml, below)
            long freeNow = MenuPresets.freeMiB();
            for (java.util.Map.Entry<String, String> e : MenuPresets.memoryEnv(MenuPresets.ramMiB(), freeNow, r.scene() ? r.sceneH : 0).entrySet())
                if (hasDxvkMarker(driveC, e.getKey())) put(env, e.getKey(), e.getValue());
            com.sekirorecomp.app.SekLog.i("memory: " + MenuPresets.ramMiB() + " MiB, " + freeNow + " free: step by step " + (env.has("DXVK_SEK_LOW_MEM") ? env.get("DXVK_SEK_LOW_MEM") : "-")
                    + ", largest texture side " + (env.has("DXVK_SEK_MIP_DROP") ? env.get("DXVK_SEK_MIP_DROP") : "whole"));
            // patch 0087 (0.2.4): the cheaper buffer maps on every phone, whatever its memory, when this DXVK has them (ship6:
            // DXVK patch 0060). They need the command lists used once. A container value wins (DXVK_SEK_MAP=0 / DXVK_SEK_ONCE_LISTS=0: off).
            // maps_adreno6=0 in assets/sek/defaults.txt (12-27: if the S10 does not prove them): off on Adreno 6xx (DXVK_SEK_MAP=0)
            boolean mapsOff6 = "0".equals(com.sekirorecomp.app.SekDefaults.load(c).get("maps_adreno6")) && hasDxvkMarker(driveC, "DXVK_SEK_MAP")
                    && com.sekirorecomp.app.SekDefaults.adrenoClass(gpuRenderer(c)) == 6;
            if (mapsOff6) { put(env, "DXVK_SEK_MAP", "0"); Log.i(TAG, "cheaper buffer maps: off on Adreno 6xx (the build's default), DXVK_SEK_MAP=" + env.get("DXVK_SEK_MAP")); }
            else if (hasDxvkMarker(driveC, "DXVK_SEK_MAP")) {
                put(env, "DXVK_SEK_ONCE_LISTS", "1");
                put(env, "DXVK_SEK_MAP", "7");
                Log.i(TAG, "cheaper buffer maps: DXVK_SEK_MAP=" + env.get("DXVK_SEK_MAP") + ", DXVK_SEK_ONCE_LISTS=" + env.get("DXVK_SEK_ONCE_LISTS"));
            }
            if (MenuPresets.direct(s, GpuClass.get(), autoDriver(c), DxvkChoice.old(driveC))) oneFrame(env);
            int cap = r.fps;
            try { cap = Integer.parseInt(env.get("DXVK_FRAME_RATE")); } catch (Exception ignored) {}   // a container value wins, as above
            CoreLayout.launched(c, MenuPresets.cores(s, GpuClass.get(), cap, CoreLayout.kind(), CoreLayout.tested(c)), env.has("SEK_CORES") ? env.get("SEK_CORES") : null, cap);
            FpsText.launched(r);   // the FPS counter names the upscaler
            if (r.scene() && r.hudNative) {
                put(env, "DXVK_SEK_UI_ASSIST", "1");
                boolean gsr2 = MenuPresets.gsr2Runs(r);
                // GSR 2 falls back to SGSR on frames without the TAA's inputs (menus, loading screens)
                put(env, "DXVK_SEK_SCENE_UPSCALE", gsr2 ? "sgsr" : r.upscaler);
                if (gsr2 || r.upscaler.equals("sgsr")) put(env, "DXVK_SEK_SGSR_SHARPNESS", String.format(Locale.ROOT, "%.2f", r.sharpness));
                if (gsr2) for (String[] kv : GSR2_ENV) put(env, kv[0], kv[1]);
            }
            if (!r.aot && env.has("SEK_AOT_LIB") && s.get(MenuSettings.AOT).equals("off")) {
                // agreed with the app: the Menu's Off removes the app's own SEK_AOT_LIB (the game runs on the JIT)
                Log.i(TAG, "recompiled code off in the Menu: SEK_AOT_LIB " + env.get("SEK_AOT_LIB") + " removed");
                env.remove("SEK_AOT_LIB");
            } else if (r.aot && !env.has("SEK_AOT_LIB")) {
                put(env, "SEK_FEX", "1");
                put(env, "SEK_AOT_LIB", aotLib(c, driveC));
            }

            // the pipeline list's progress (app patch 0050 sets the list): a line at the bottom while it takes more than 3 s
            if (env.has("DXVK_SEK_PIPE_PREBUILD") && c instanceof android.app.Activity) {
                File st = new File(driveC, "sek/pipes_status.txt");
                if (st.isFile() && !st.delete()) Log.w(TAG, "old " + st + " not removed");   // our own file: no old numbers
                put(env, "DXVK_SEK_PIPE_STATUS", "C:\\sek\\pipes_status.txt");
                ShaderCount.listOnly = "1".equals(env.get("DXVK_SEK_PIPE_LAZYLIB"));   // our hybrid: count only the list (also LoadingCover)
                final android.app.Activity act = (android.app.Activity) c;
                act.runOnUiThread(() -> ShaderProgress.start(act, st));
            }
            // what happens when sekiro.exe ends by itself (GameWatch): on by default, SEK_GAMEWATCH=0 or files/sek/gamewatch_off turns it off
            GameWatch.containerSwitch(env.get("SEK_GAMEWATCH"));
            // the game above our window (GameOnTop): on with a pad and nothing of ours shown; SEK_GAME_ON_TOP=0 or files/sek/game_on_top_off turns it off
            GameOnTop.containerSwitch(env.get("SEK_GAME_ON_TOP"));
            // our dark loading picture until the game's first real picture (LoadingCover): opt-in (files/sek/loading_cover, or SEK_LOADING_COVER=1) until a Thor check passes
            if (c instanceof android.app.Activity && LoadingCover.enabled(c, env.get("SEK_LOADING_COVER"))) {
                final android.app.Activity act = (android.app.Activity) c;
                final File st = env.has("DXVK_SEK_PIPE_PREBUILD") ? new File(driveC, "sek/pipes_status.txt") : null;
                act.runOnUiThread(() -> LoadingCover.start(act, st));
            }

            // our Steam stub's options, next to the exe the game runs from
            if (stubDir == null && new File(driveC, "sek/game").isDirectory()) stubDir = new File(driveC, "sek/game");
            if (stubDir != null && stubDir.isDirectory()) {
                Map<String, String> stub = new LinkedHashMap<>();
                stub.put("fill", r.fill ? "1" : "0");
                stub.put("scene", r.scene() ? r.sceneW + "x" + r.sceneH : "");
                stub.put("scene_stretch", r.scene() ? "1" : "0");
                stub.put("scene_ui", r.scene() && r.hudNative ? r.outW + "x" + r.outH : "");
                boolean changed = GameFiles.writeStub(new File(stubDir, "steam_stub.ini"), stub);
                Log.i(TAG, "steam_stub.ini " + (changed ? "written" : "unchanged") + ": " + stub);
                // the game's Controls Guide icons (stub [input] prompts=, tools/steamstub/sek_input.c): set at load, by pattern
                String pr = s.get(MenuSettings.PROMPTS);
                if (!pr.equals("controller") && !pr.equals("keyboard")) pr = promptsAuto(c);
                Map<String, String> in = new LinkedHashMap<>();
                in.put("prompts", pr);
                GameFiles.writeSection(new File(stubDir, "steam_stub.ini"), "input", in);
                Log.i(TAG, "button prompts: " + pr + (s.isAuto(MenuSettings.PROMPTS) ? " (auto)" : ""));
            } else {
                Log.w(TAG, "no launch folder: steam_stub.ini not written (" + stubDir + ")");
            }

            // the game's own quality settings
            String quality = r.quality;
            for (String item : MenuPresets.ITEMS)
                if (!r.items.get(item).equals(implied(quality, item))) { quality = "CUSTOM"; break; }
            gfx.getParentFile().mkdirs();
            SafeWrite.write(gfx, GameFiles.utf16(GameFiles.graphicsText(r.outW, r.outH, quality, r.items)));
            Map<String, String> written = GameFiles.readGraphics(gfx);
            s.put(MenuSettings.GFX_WRITTEN, GameFiles.qualityHash(written));
            s.save(c);
            Log.i(TAG, "GraphicsConfig.xml: " + r.outW + "x" + r.outH + " " + quality + " " + r.items);
            // our small shadow maps: from the file as written for this start (its ShadowQuality), not from the preset or menu.ini
            if (MenuPresets.smallShadow(MenuPresets.ramMiB(), written.get("ShadowQuality")) && hasDxvkMarker(driveC, "DXVK_SEK_SMALL_SHADOW")) {
                put(env, "DXVK_SEK_SMALL_SHADOW", "1");
                Log.i(TAG, "small shadow maps on: shadows off in GraphicsConfig.xml for this start, " + MenuPresets.ramMiB() + " MiB memory");
            }
            // patch 0087: the shader list for Low when shadows are off in the file as written for this start; only when the
            // list in the environment is ours, this app version packed pipes_low.skp and the GPU is in the build's scope (assets/sek/defaults.txt)
            boolean lowPresent = com.sekirorecomp.app.SekDefaults.lowPacked(c) && new File(driveC, "sek/pipes_low.skp").isFile();
            if (lowPresent) {
                String rend = gpuRenderer(c);
                String scope = com.sekirorecomp.app.SekDefaults.scope(c);
                String pre = env.get("DXVK_SEK_PIPE_PREBUILD");
                if (com.sekirorecomp.app.SekDefaults.lowList(pre, true, written.get("ShadowQuality"), scope,
                        com.sekirorecomp.app.SekDefaults.adrenoClass(rend))) {
                    env.put("DXVK_SEK_PIPE_PREBUILD", "C:\\sek\\pipes_low.skp");
                    env.put("DXVK_SEK_PIPE_GUARD", "C:\\sek\\pipes_low_guard.txt");
                    Log.i(TAG, "pipeline list: " + env.get("DXVK_SEK_PIPE_PREBUILD") + ", guard " + env.get("DXVK_SEK_PIPE_GUARD")
                            + " (the Low list: shadows off, scope " + scope + ", GPU \"" + rend + "\")");
                } else {
                    Log.i(TAG, "pipeline list: " + pre + " (shadows " + written.get("ShadowQuality") + ", scope " + scope + ")");
                }
            }
        } catch (Throwable t) {
            Log.e(TAG, "Menu settings not applied to this launch", t);
        }
    }

    /** What an item is at a quality level (Antialiasing: Off at Low, On above). */
    static String implied(String quality, String item) {
        if (item.equals("Antialiasing")) return quality.equals("LOW") ? "OFF" : "ON";
        return quality;
    }

    private static void put(EnvVars env, String key, String value) {
        if (env.has(key)) { Log.i(TAG, key + " kept as set (" + env.get(key) + "), the Menu's " + value + " not used"); return; }
        env.put(key, value);
    }

    /** The game's quality options file in this prefix. */
    static File graphicsFile(File driveC) { return new File(driveC, "users/xuser/AppData/Roaming/Sekiro/GraphicsConfig.xml"); }

    /**
     * The game rewrites GraphicsConfig.xml when the player changes its options (the Menu and the game's options are two views
     * of one setting, 2026-12-14). If the file is not what the last launch wrote, its quality level and items become
     * the Menu's: an item equal to what Auto resolves to stays Auto, anything else is stored as set. Called when the Menu
     * opens (changes made in the game this session) and at each launch. The file's hash is recorded, so the launch does
     * not take the same change again over a newer Menu choice. True when menu.ini changed.
     */
    static boolean takeGameChanges(MenuSettings s, File gfx, java.util.function.Function<MenuSettings, MenuPresets.Resolved> res,
                                   long[] run) {
        if (s.isAuto(MenuSettings.GFX_WRITTEN)) return false;      // never written by us: nothing of the player's to keep
        Map<String, String> g = GameFiles.readGraphics(gfx);
        if (g.isEmpty()) return false;
        String hash = GameFiles.qualityHash(g);
        if (hash.equals(s.get(MenuSettings.GFX_WRITTEN))) return false;
        // only a change the game can have made is the player's: written while it ran (GameWatch's last run). A file written
        // outside a run (a bench start, a script's restore) is not taken; the launch writes the Menu's values over it
        String why = GameWatchRules.notTaken(gfx.lastModified(), run[0], run[1], System.currentTimeMillis());
        if (why != null) {
            Log.i(TAG, "GraphicsConfig.xml changed but not taken as the player's: " + why + " (modified " + gfx.lastModified()
                + ", last run " + run[0] + "-" + run[1] + ", now " + System.currentTimeMillis() + ")");
            return false;
        }
        String q = g.get("QualitySetting");
        boolean level = false;
        for (String l : MenuPresets.LEVELS) level |= l.equals(q);
        if (level) {
            MenuSettings t = s.copy();
            t.put(MenuSettings.QUALITY, "auto");
            s.put(MenuSettings.QUALITY, q.equals(res.apply(t).quality) ? "auto" : q);
        }
        boolean upscalerGsr2 = res.apply(s).upscaler.equals("gsr2");
        StringBuilder taken = new StringBuilder();
        for (String item : MenuPresets.ITEMS) {
            String v = g.get(item);
            if (v == null) continue;
            MenuSettings t = s.copy();
            t.put(MenuSettings.GFX + item, "auto");
            String auto = res.apply(t).items.get(item);
            String was = s.get(MenuSettings.GFX + item);
            String wrote = res.apply(s).items.get(item);
            if (v.equals("HIGH") && !wrote.equals("HIGH") && !GameFiles.inGameList(item, wrote)) {
                // the game's options have no entry for the value we wrote (its lists: GameFiles.inGameList) and save it as
                // HIGH when the player leaves them: that HIGH is not the player's choice
                Log.i(TAG, item + ": the game saved HIGH for our " + wrote + " (not in its list): kept");
                continue;
            }
            s.put(MenuSettings.GFX + item, v.equals(auto) ? "auto" : v);
            if (!s.get(MenuSettings.GFX + item).equals(was)) taken.append(taken.length() == 0 ? "" : ", ").append(item).append('=').append(v);
        }
        // Antialiasing turned off in the game while GSR 2 ran: GSR 2 cannot run without the TAA's inputs, so the player's
        // choice means no temporal upscaler: an upscaler set to GSR 2 by hand goes back to Auto (SGSR with AA off)
        if (upscalerGsr2 && "OFF".equals(g.get("Antialiasing")) && s.get(MenuSettings.UPSCALER).equals("gsr2")) {
            s.put(MenuSettings.UPSCALER, "auto");
            taken.append(", upscaler GSR 2 -> Auto (antialiasing off)");
        }
        s.put(MenuSettings.GFX_WRITTEN, hash);
        Log.i(TAG, "GraphicsConfig.xml was changed in the game: taken into the Menu (" + q + "; "
            + (taken.length() == 0 ? "no item differs" : taken) + ")");
        return true;
    }
}
