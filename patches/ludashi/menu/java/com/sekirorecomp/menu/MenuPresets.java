package com.sekirorecomp.menu;

import java.util.LinkedHashMap;
import java.util.Locale;
import java.util.Map;

/**
 * Sekiro port (Menu): the one preset table (our notes 02 §5) and what every row resolves to on this
 * device. The Menu (Auto labels) and the launch (SekMenuLaunch) both read it, so the two cannot drift.
 * Precedence, highest first: a key already in the container's environment (by hand, test scripts) -> a Menu key that is
 * not Auto -> the preset -> the class default (the preset Auto picks).
 * Exact fixes are never preset values: AOT and CPU-drawn menus have one default for every class.
 */
final class MenuPresets {
    private MenuPresets() {}

    enum Level { SAFE, LOW, MEDIUM, HIGH }

    /** One preset's values. scene: 0 = native (the output size), else the scene's height (width from the output's shape). */
    static final class Values {
        final int outputH, sceneH, fps;
        final String upscaler;     // bilinear | sgsr | gsr2 (with a scene below the output)
        final boolean hudNative;   // the HUD at the output size (stub scene_ui + DXVK UI assist)
        final String quality;      // GraphicsConfig QualitySetting
        final boolean aa;          // Antialiasing ON
        final boolean fill;        // Fill screen on a screen wider than 16:9
        final Map<String, String> items = new LinkedHashMap<>();   // quality items the preset sets apart from its level
        Values(int outputH, int sceneH, String upscaler, boolean hudNative, String quality, boolean aa, int fps, boolean fill) {
            this.outputH = outputH; this.sceneH = sceneH; this.upscaler = upscaler; this.hudNative = hudNative;
            this.quality = quality; this.aa = aa; this.fps = fps; this.fill = fill;
            items.put("SSAO", "LOW");   // SSAO Low in every preset; Off is the player's choice only
        }
        Values item(String item, String value) { items.put(item, value); return this; }
    }

    /** Values.outputH for "the screen's own resolution" (High). */
    static final int SCREEN = -1;

    /**
     * The table (design: our notes §3; decided 2026-12-22. Low is 360p, upscaled to 720p (mist
     * off), Medium is 540p, upscaled to 720p with GSR 2. High is 720p, upscaled to the screen.
     * At first all of them ran at 30 fps). GSR 2 needs the game's TAA (Antialiasing On: jitter and velocity), whose resolve DXVK then
     * skips; resolve() keeps Antialiasing On while it runs. Low is 640x360 on every phone, also picked by hand on a 7xx or
     * 8xx (2026-12-22: the older 540p floor was about the Thor's defaults, which Medium
     * keeps); the Scene row offers 360p and 540p by hand on every phone. Low's upscaler is SGSR with Antialiasing Off
     * (decided for 0.2.1): GSR 2 at 360p cost the S10 about 3 ms a frame more than SGSR and showed a
     * dark dot grid while the camera turns; GSR 2 stays selectable by hand in the Upscaler row. Low moves back to
     * GSR 2 once that is fixed.
     * Since 0.3.0 Medium and High run at 40 fps. Adreno 8xx gets High (720p, upscaled with GSR 2 to
     * the screen), 7xx from 723 up Medium (540p, upscaled with GSR 2 to 720p). Both have Fill screen on by default. Low and Safe
     * stay at 30 FPS with Fill screen off.
     */
    static Values values(Level l, GpuClass g) {
        switch (l) {
            // Low and Medium: depth of field and motion blur off (our decision)
            case LOW:    return new Values(720, 360, "sgsr", true, "LOW", false, 30, false)   // SGSR, AA Off (decided for 0.2.1, see above)
                .item("DepthOfField", "DISABLE").item("MotionBlur", "DISABLE")
                .item("ShadowQuality", "DISABLE");   // shadows off on Low only
            case MEDIUM: return new Values(720, 540, "gsr2", true, "LOW", false, 40, true)
                .item("DepthOfField", "DISABLE").item("MotionBlur", "DISABLE");
            // High: a 720p scene, GSR 2 to the screen's own resolution; on a 720p screen that is native (no upscaler, AA On)
            case HIGH:   return new Values(SCREEN, 720, "gsr2", true, "MEDIUM", true, 40, true);
            default:     return new Values(720, 0, "sgsr", true, "LOW", false, 30, false); // SAFE: native, the game's own look
        }
    }

    /** "6 GB" phones report about 5.5 GiB, "8 GB" ones about 7.3: below this the game only fits with everything small. */
    static final long LOW_RAM_MIB = 6656;

    /** autoLevel with the memory looked at too: a phone below LOW_RAM_MIB gets Low whatever its GPU (Low makes the smallest pictures and
     *  no shadow maps, about 0.2 GB less than Medium). Unknown memory (0): by the GPU alone. A preset set by hand is left as it is. */
    static Level autoLevel(GpuClass g, long ramMiB) {
        Level l = autoLevel(g);
        return ramMiB > 0 && ramMiB < LOW_RAM_MIB && (l == Level.MEDIUM || l == Level.HIGH) ? Level.LOW : l;
    }

    /** What Auto picks on this GPU, and why (for the log and the Menu). */
    static Level autoLevel(GpuClass g) {
        switch (g.family) {
            case MALI: case POWERVR: return Level.LOW;
            case ADRENO:
                if (g.adreno == 0) return Level.SAFE;
                if (g.series() == 6) return Level.LOW;
                if (g.series() == 7) return g.adreno <= 722 ? Level.LOW : Level.MEDIUM;   // 2026-12-22: 702-722 on Low
                if (g.series() >= 8) return Level.HIGH;   // 2026-12-28 (before: Medium)
                return Level.SAFE;
            default: return Level.SAFE;
        }
    }

    static String levelName(Level l) {
        switch (l) {
            case LOW: return "Low";
            case MEDIUM: return "Medium";
            case HIGH: return "High";
            default: return "Safe";
        }
    }

    static final String[] PRESET_VALUES = {"low", "medium", "high"};
    static final String[] PRESET_NAMES = {"Low", "Medium", "High"};

    /** The lines the picture has on this screen: all of them, or on a screen taller than 16:9 without Fill screen those of the 16:9
     *  picture that fits its width (else High on a 3392x2400 tablet would draw 4266x2400). */
    static int pictureH(int panelW, int panelH, boolean fill) {
        int w = Math.max(panelW, panelH), h = Math.min(panelW, panelH);
        return fill ? h : Math.min(h, w * 9 / 16);
    }

    /** The output height a preset's Auto gives for a picture of panelH lines (pictureH; High: all of them; never above it). */
    static int autoOutputH(Values v, int panelH) {
        if (v.outputH == SCREEN) return panelH > 0 ? panelH : 720;
        return panelH > 0 ? Math.min(v.outputH, panelH) : v.outputH;
    }


    // ---- the game's own quality items (GraphicsConfig.xml), as the game names them ----

    static final String[] ITEMS = {"TextureQuality", "Antialiasing", "SSAO", "DepthOfField", "MotionBlur", "ShadowQuality",
        "LightingQuality", "EffectsQuality", "VolumetricEffectQuality", "ReflectionQuality", "WaterSurfaceQuality",
        "ShadeQuality", "LodQuality"};
    static final String[] ITEM_NAMES = {"Texture quality", "Antialiasing", "SSAO", "Depth of field", "Motion blur",
        "Shadow quality", "Lighting quality", "Effects quality", "Volumetric quality", "Reflection quality",
        "Water surface quality", "Shader quality", "Level of detail"};
    /** Items whose "Off" (DISABLE) the Menu offers without Advanced's "Allow Off for every item". */
    static boolean offIsPlain(String item) {
        return item.equals("SSAO") || item.equals("DepthOfField") || item.equals("MotionBlur") || item.equals("ShadowQuality");
    }

    static final String[] LEVELS = {"LOW", "MEDIUM", "HIGH", "MAX"};
    static final String[] LEVEL_NAMES = {"Low", "Medium", "High", "Max"};

    static String levelLabel(String v) {
        if ("DISABLE".equals(v)) return "Off";
        if ("ON".equals(v)) return "On";
        if ("OFF".equals(v)) return "Off";
        for (int i = 0; i < LEVELS.length; ++i) if (LEVELS[i].equals(v)) return LEVEL_NAMES[i];
        return v;
    }

    // ---- everything resolved for this device ----

    static final class Resolved {
        Level preset;            // the preset in effect
        boolean presetAuto;      // picked by Auto
        String why;              // "Adreno 7xx: kgsl gpu_model Adreno740v2"
        int outW, outH;          // the X screen
        int sceneW, sceneH;      // 0: native (no stub scene)
        String upscaler;         // bilinear | sgsr | gsr2 (gsr2 only with a DXVK that has it)
        float sharpness;         // SGSR's DXVK_SEK_SGSR_SHARPNESS
        boolean hudNative;
        boolean fill;
        int fps;
        boolean aot;
        boolean uiSoftware;
        boolean wholeFrame;      // the scene size applies to the whole frame (no UI assist): output = scene
        String quality;
        boolean lowMist;         // the game's thin mist over water and buildings drawn (false: DXVK_SEK_LOW_MIST=0)
        final Map<String, String> items = new LinkedHashMap<>();
        boolean scene() { return sceneW > 0; }
    }

    static int even(double v) { int i = (int) Math.round(v); return i + (i & 1); }

    static int parseH(String wxh) {
        int x = wxh.indexOf('x');
        try { return x > 0 ? Integer.parseInt(wxh.substring(x + 1)) : 0; } catch (NumberFormatException e) { return 0; }
    }

    /** The display is 16:9 (within 1 %): nothing to fill. */
    static boolean sixteenNine(int panelW, int panelH) {
        int w = Math.max(panelW, panelH), h = Math.min(panelW, panelH);
        return h > 0 && Math.abs((double) w / h - 16.0 / 9.0) < 0.018;
    }

    /** Fill screen on Auto: the preset's value, and only on a screen wider than 16:9 (a taller one, 4:3 or an unfolded phone, was
     *  never tried: by hand only). A 16:9 screen has nothing to fill. */
    static boolean fillAuto(Values v, int panelW, int panelH) {
        return v.fill && !sixteenNine(panelW, panelH) && (long) Math.max(panelW, panelH) * 9 > (long) Math.min(panelW, panelH) * 16;
    }

    /**
     * Every row's value on this device. panelW x panelH: the display in landscape; aotAvailable: a library is installed.
     */
    static Resolved resolve(MenuSettings s, GpuClass g, int panelW, int panelH, boolean aotAvailable) {
        return resolve(s, g, panelW, panelH, aotAvailable, true, true);
    }

    static Resolved resolve(MenuSettings s, GpuClass g, int panelW, int panelH, boolean aotAvailable, boolean uiAssist) {
        return resolve(s, g, panelW, panelH, aotAvailable, uiAssist, true);
    }

    /** uiAssist: the installed DXVK can draw the HUD at the output size (without it the scene is stretched, HUD too). */
    static Resolved resolve(MenuSettings s, GpuClass g, int panelW, int panelH, boolean aotAvailable, boolean uiAssist,
                            boolean gsr2) {
        Resolved r = new Resolved();
        String p = s.get(MenuSettings.PRESET);
        r.presetAuto = "auto".equals(p);
        r.preset = r.presetAuto ? autoLevel(g, ramMiB())
            : p.equals("low") ? Level.LOW : p.equals("medium") ? Level.MEDIUM : p.equals("high") ? Level.HIGH : autoLevel(g, ramMiB());
        r.why = g.why();
        Values v = values(r.preset, g);

        int pw = Math.max(panelW, panelH), ph = Math.min(panelW, panelH);
        r.fill = s.isAuto(MenuSettings.FILL) ? fillAuto(v, pw, ph) : s.on(MenuSettings.FILL) && !sixteenNine(pw, ph);
        double aspect = r.fill && ph > 0 ? (double) pw / ph : 16.0 / 9.0;

        int picH = pictureH(pw, ph, r.fill);
        int outH = s.isAuto(MenuSettings.OUTPUT) ? autoOutputH(v, picH) : parseH(s.get(MenuSettings.OUTPUT));
        if (outH <= 0) outH = autoOutputH(v, picH);
        if (picH > 0 && outH > picH) outH = picH;        // never above the panel
        r.outH = outH;
        r.outW = even(outH * aspect);

        String sc = s.get(MenuSettings.SCENE);
        int sceneH = sc.equals("auto") ? v.sceneH : sc.equals("native") ? 0 : parseH(sc);
        if (sceneH >= outH) sceneH = 0;                                       // not below the output: native
        if (sceneH > 0 && !uiAssist) {
            // Without the DXVK UI assist (not cleared to ship yet) the whole frame renders at the scene size, HUD included:
            // the X screen itself is that size and the app's compositor scales it to the panel (the benches' setup).
            // The stub's scene / scene_ui are then never written.
            r.outH = sceneH;
            r.outW = even(sceneH * aspect);
            sceneH = 0;
            r.wholeFrame = true;
        }
        r.sceneH = sceneH;
        r.sceneW = sceneH > 0 ? even(sceneH * aspect) : 0;

        String hud = s.get(MenuSettings.HUD_NATIVE);
        r.hudNative = r.scene() && uiAssist && (hud.equals("auto") ? v.hudNative : hud.equals("1"));
        String up = s.get(MenuSettings.UPSCALER);
        r.upscaler = up.equals("auto") ? v.upscaler : up;
        if (r.upscaler.equals("gsr2") && !gsr2) r.upscaler = "sgsr";   // a DXVK without a working GSR 2
        // GSR 2 is temporal antialiasing fed by the game's TAA inputs (jitter, per-object velocity: Antialiasing=ON; the
        // game's own TAA resolve is skipped). A player who turned Antialiasing Off (in the Menu or the game's options) with
        // the upscaler on Auto gets SGSR: no temporal AA at all, as asked. An upscaler set to GSR 2 by hand keeps AA On.
        if (r.upscaler.equals("gsr2") && up.equals("auto") && s.get(MenuSettings.GFX + "Antialiasing").equals("OFF")) r.upscaler = "sgsr";
        String sh = s.get(MenuSettings.SHARPNESS);
        float pct = 50f;
        try { if (!sh.equals("auto")) pct = Float.parseFloat(sh); } catch (NumberFormatException ignored) {}
        r.sharpness = Math.max(0f, Math.min(100f, pct)) * 4f / 100f;

        String f = s.get(MenuSettings.FPS);
        int fps = v.fps;
        try { if (!f.equals("auto")) fps = Integer.parseInt(f); } catch (NumberFormatException ignored) {}
        r.fps = fps;

        String a = s.get(MenuSettings.AOT);
        r.aot = aotAvailable && !a.equals("off");

        String ui = s.get(MenuSettings.UI_SOFTWARE);
        r.uiSoftware = ui.equals("auto") ? uiSoftwareAuto(g) : ui.equals("1");

        String q = s.get(MenuSettings.QUALITY);
        r.quality = q.equals("auto") ? v.quality : q;
        String lm = s.get(MenuSettings.LOW_MIST);
        r.lowMist = lm.equals("auto") ? lowMistAuto(r.preset, q) : lm.equals("1");
        for (String item : ITEMS) {
            String iv = s.get(MenuSettings.GFX + item);
            if (iv.equals("auto")) iv = itemAuto(v, q.equals("auto"), r.quality, item);
            r.items.put(item, iv);
        }
        // GSR 2 takes its jitter and motion from the game's TAA, so Antialiasing stays On while it runs
        if (gsr2Runs(r)) r.items.put("Antialiasing", "ON");
        return r;
    }

    /**
     * DXVK_SEK_FOG_SHADOW for this launch (our DXVK 0045 in the 0.2.2 candidate; it does nothing
     * without the variable): the game's shadows off -> "empty" (the fog's shadow volume skipped), shadows on in Low or Medium ->
     * "samples4", shadows on in High -> null (not set: the game's own). Low's default is shadows off, Medium's on.
     */
    static String fogShadow(Resolved r) {
        if ("DISABLE".equals(r.items.get("ShadowQuality"))) return "empty";
        return r.preset == Level.HIGH ? null : "samples4";
    }

    /**
     * The memory switches of our DXVK (patches 0050 and 0054) for this launch, in order:
     * on phones reporting less than 10 GB (MemTotal below MEM_SWITCH_MIB; unknown memory: none), any preset and GPU, smaller DXVK memory
     * chunks and a defragment share (DXVK_SEK_CHUNK_MB=32, DXVK_SEK_DEFRAG_SHARE=32), and with patch 0055 command lists recorded
     * for one use (DXVK_SEK_ONCE_LISTS=1 2026-12-25: the same condition as CHUNK_MB, otherwise not set); small shadow maps (smallShadow) only when the
     * game's shadows are off for this start. The launch sets each only with a DXVK that has it, and a container value wins.
     */
    static final long MEM_SWITCH_MIB = 10240;

    /** Less than this free at the launch counts as little memory too, on a phone below MEM_SWITCH_MIB (an 8 GB phone full of other apps). The
     *  S10 starts with about 4.8 GB free and then has 0.6 GB left at the worst moment; with 2.8 free 0.3.4 was closed in the first load. */
    static final long LOW_FREE_MIB = 4096;

    /** The largest texture side for a phone with little memory: a 360p scene does not show more than 256 (pictures of 2027-01-01), a larger one gets 512. */
    static String textureSide(int sceneH) { return sceneH > 0 && sceneH <= 360 ? "256" : "512"; }

    /** Little memory: a phone below LOW_RAM_MIB, or one below MEM_SWITCH_MIB with less than LOW_FREE_MIB free now (0: unknown). */
    static boolean lowMemory(long ramMiB, long freeMiB) {
        return ramMiB > 0 && (ramMiB < LOW_RAM_MIB || ramMiB < MEM_SWITCH_MIB && freeMiB > 0 && freeMiB < LOW_FREE_MIB);
    }

    /** MemAvailable now, in MiB (0 when unreadable). */
    static long freeMiB() {
        try { return GameWatchRules.availableMiB(new String(java.nio.file.Files.readAllBytes(java.nio.file.Paths.get("/proc/meminfo")))); } catch (Exception e) { return 0; }
    }

    static java.util.LinkedHashMap<String, String> memoryEnv(long ramMiB, long freeMiB, int sceneH) {
        java.util.LinkedHashMap<String, String> m = new java.util.LinkedHashMap<>();
        if (ramMiB <= 0 || ramMiB >= MEM_SWITCH_MIB) return m;
        m.put("DXVK_SEK_CHUNK_MB", "32");
        m.put("DXVK_SEK_DEFRAG_SHARE", "32");
        m.put("DXVK_SEK_ONCE_LISTS", "1");
        // DXVK patch 0063: textures without their largest mips (the largest side kept); the biggest single saving there is
        // DXVK patch 0064: graphics memory taken step by step while free pages are short (Android ends the game in front when a burst outruns it).
        // Only with little memory: on the S10 with 5.4 GB free it freed nothing and made the loading screens rougher (60 frames over 100 ms a minute, not 41)
        if (lowMemory(ramMiB, freeMiB)) { m.put("DXVK_SEK_LOW_MEM", "1"); m.put("DXVK_SEK_MIP_DROP", textureSide(sceneH)); }
        return m;
    }

    /** DXVK_SEK_SMALL_SHADOW=1 for this start: a phone below 10 GB and ShadowQuality DISABLE in the GraphicsConfig.xml the launch just
     *  wrote and read back (our condition, 2026-12-25: what really stands in the file, not the preset's name nor menu.ini; the two
     *  have disagreed before). With shadows on the maps would look coarse. Turning shadows on in the Menu during play already asks for
     *  a restart (every Menu change but the FPS counter does); in the game's own options it shows until the next start. */
    static boolean smallShadow(long ramMiB, String writtenShadowQuality) {
        return ramMiB > 0 && ramMiB < MEM_SWITCH_MIB && "DISABLE".equals(writtenShadowQuality);
    }

    /** GSR 2 is this launch's upscaler: a scene below the output with the HUD at the output size (its seat is the
     *  UI assist's composite). */
    static boolean gsr2Runs(Resolved r) { return r.scene() && r.hudNative && r.upscaler.equals("gsr2"); }

    static String upscalerName(String v) { return v.equals("gsr2") ? "GSR 2" : v.equals("sgsr") ? "SGSR" : "Bilinear"; }

    /** What a quality item on Auto is: the preset's own value for it, else its quality level (Antialiasing: the preset's
     *  with the quality on Auto, else Off at Low and On above; Texture quality with the quality on Auto: by memory). */
    static String itemAuto(Values v, boolean qualityAuto, String quality, String item) {
        if (v.items.containsKey(item)) return v.items.get(item);
        if (item.equals("TextureQuality") && qualityAuto) return textureAuto();   // by memory, not GPU class
        if (item.equals("Antialiasing")) return qualityAuto ? (v.aa ? "ON" : "OFF") : quality.equals("LOW") ? "OFF" : "ON";
        return quality;
    }

    // ---- texture quality by memory: textures cost memory, little GPU time ----

    /** MemTotal from /proc/meminfo in MiB (0 when unreadable); read once. An "8 GB" phone reports ~7.3 GiB, a 12 GB one
     *  ~11 GiB, a 16 GB one ~15 GiB (the kernel keeps its own reserve). */
    static long ramMiB() {
        if (ramMiB < 0) {
            long kb = 0;
            try (java.io.BufferedReader b = new java.io.BufferedReader(new java.io.FileReader("/proc/meminfo"))) {
                for (String line; (line = b.readLine()) != null; )
                    if (line.startsWith("MemTotal:")) { kb = Long.parseLong(line.replaceAll("[^0-9]", "")); break; }
            } catch (Exception ignored) {}
            ramMiB = kb / 1024;
        }
        return ramMiB;
    }
    private static long ramMiB = -1;

    /** Below this MemTotal Auto textures are Low, below TEX_HIGH_MIB Medium, else High (thresholds from the S10's
     *  measured headroom: our notes §3). Unknown memory: Medium. */
    static final long TEX_MEDIUM_MIB = 5632, TEX_HIGH_MIB = 10240;

    static String textureAuto() { return textureFor(ramMiB()); }

    static String textureFor(long mib) {
        if (mib <= 0) return "MEDIUM";
        return mib < TEX_MEDIUM_MIB ? "LOW" : mib < TEX_HIGH_MIB ? "MEDIUM" : "HIGH";
    }

    /** For the log and the Menu: "Medium: 7.3 GB memory". */
    static String textureWhy() {
        return String.format(Locale.ROOT, "%s: %.1f GB memory", levelLabel(textureAuto()), ramMiB() / 1024.0);
    }

    /** CPU-drawn menus by default on Adreno 7xx, where GPU-drawn menus garble beside the game (03 §2). */
    static boolean uiSoftwareAuto(GpuClass g) { return g.family == GpuClass.Family.ADRENO && g.series() == 7; }

    /** Display method on Auto (2026-12-30): Winlator's DisplayX renderer hands each frame of the game straight to
     *  Android's display (its own SurfaceControl layer, on the frame timeline) in place of the classic renderer's own queue of two frames, which showed frames for one
     *  or for five refreshes at 120 Hz. Needs Android 10; tried on Adreno only, so other GPUs stay on the classic one until a phone of theirs is tested. */
    static boolean displayXAuto(GpuClass g) { return android.os.Build.VERSION.SDK_INT >= 29 && g.family == GpuClass.Family.ADRENO; }

    static boolean displayX(MenuSettings s, GpuClass g) {
        String v = s.get(MenuSettings.DISPLAY);
        return android.os.Build.VERSION.SDK_INT >= 29 && (v.equals("displayx") || v.equals("direct") || !v.equals("classic") && displayXAuto(g));
    }

    /** "Direct" on Auto (2027-01-01): DisplayX's Vulkan layer gives each finished frame to Android
     *  itself, and one frame waits in the queue in place of more: button to screen 12 to 39 ms shorter on the Thor. Tried on Adreno 7xx with our
     *  Turnip only; every other GPU, another driver and the old DXVK keep plain DisplayX until such a phone is tested. */
    static boolean directAuto(GpuClass g, boolean autoDriver, boolean oldDxvk) { return displayXAuto(g) && g.series() == 7 && autoDriver && !oldDxvk; }

    static boolean direct(MenuSettings s, GpuClass g, boolean autoDriver, boolean oldDxvk) {
        String v = s.get(MenuSettings.DISPLAY);
        return displayX(s, g) && (v.equals("direct") || !v.equals("displayx") && directAuto(g, autoDriver, oldDxvk));
    }

    /**
     * The game's main thread alone on the fastest core (CoreRules.OFF, ONE, BOTH). Auto: the core test's answer on this phone (tested, -1 = not run),
     * else ONE where it was measured (Adreno 7xx with one fastest core, the 40 and 60 caps), else off. kind: CoreLayout.kind(), 0 = no fitting cores.
     */
    static int coresAuto(GpuClass g, int fps, int kind, int tested) {
        if (kind == 0) return CoreRules.OFF;
        if (tested >= 0) return tested == CoreRules.BOTH && kind != 2 ? CoreRules.ONE : tested;
        return kind == 1 && fps >= 40 && g.family == GpuClass.Family.ADRENO && g.series() == 7 ? CoreRules.ONE : CoreRules.OFF;
    }

    static int cores(MenuSettings s, GpuClass g, int fps, int kind, int tested) {
        String v = s.get(MenuSettings.CORES);
        if (kind == 0 || v.equals("off")) return CoreRules.OFF;
        return v.equals("one") ? CoreRules.ONE : v.equals("two") ? (kind == 2 ? CoreRules.BOTH : CoreRules.ONE) : coresAuto(g, fps, kind, tested);
    }

    /** One line for the log: what Auto chose and why, and every value in effect. */
    /**
     * Low mist on Auto: follows the quality level in effect, however it was chosen. The Quality
     * settings row set by hand: LOW -> Off, MEDIUM / HIGH / MAX -> On. On Auto, the preset: Low or Safe -> Off, Medium or
     * High -> On (the Medium preset runs the game's LOW items, but it is the Medium level). Single items set by hand do not
     * count; a level that cannot be named -> On.
     */
    static boolean lowMistAuto(Level preset, String qualitySetting) {
        if (qualitySetting != null && !qualitySetting.equals("auto")) return !qualitySetting.equals("LOW");
        if (preset == null) return true;
        return preset != Level.LOW && preset != Level.SAFE;
    }

    static String describe(Resolved r) {
        return String.format(Locale.ROOT, "preset %s (%s: %s); output %dx%d, scene %s%s, fill %s, %d FPS cap, AOT %s, quality %s %s",
            levelName(r.preset).toLowerCase(Locale.ROOT), r.presetAuto ? "auto" : "set", r.why, r.outW, r.outH,
            r.scene() ? r.sceneW + "x" + r.sceneH : "native",
            r.scene() ? (r.hudNative ? " + HUD at the output size, " + upscalerName(r.upscaler) : " stretched") : r.wholeFrame ? " (whole frame, no DXVK UI assist)" : "",
            r.fill ? "on" : "off", r.fps, r.aot ? "on" : "off", r.quality, r.items) + (r.lowMist ? "" : ", low mist off");
    }
}
