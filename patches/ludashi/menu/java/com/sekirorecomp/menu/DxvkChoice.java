package com.sekirorecomp.menu;

import android.content.Context;
import android.util.Log;

import com.winlator.cmod.container.Container;

import java.io.File;

/**
 * Sekiro port (0092, GitHub issue 5): which DXVK the game runs on. "new" is ours (2.7.1, C:\sek\dxvk): it asks a lot of the phone's Vulkan
 * driver. "old" is Winlator's 1.10.3, which asks less. Auto: old on Mali, ours everywhere else. Until 0.3.4 the app meant to keep 1.10.3 on
 * Mali, but copied ours over it at every start.
 * The old one has none of our additions: no upscaling inside DXVK (the whole frame, HUD included, is rendered small and stretched), no shader list.
 * prepare() runs at the very start of the game's activity, also after the Menu's "Apply and restart". Where ours is wanted and the old one
 * never ran it touches nothing. Never run on a Mali phone by us.
 */
public final class DxvkChoice {
    private DxvkChoice() {}

    static final String OLD_VERSION = "1.10.3";
    /** In C:\sek while the old one is in use: the Menu then knows that our DXVK's switches are not there. */
    private static final String MARK = "sek/dxvk_old";

    private static volatile String renderer;
    /** The driver's own name for the GPU, asked once (it opens Vulkan). */
    static String renderer(Context c) { String r = renderer; if (r == null) renderer = r = SekMenuLaunch.gpuRenderer(c); return r; }

    static boolean oldAuto(GpuClass g, String renderer) {
        // by the driver's own name too: /dev/mali0 may be hidden from apps, and a MediaTek chip then counts as PowerVR
        return g.family == GpuClass.Family.MALI || (renderer != null && renderer.toLowerCase(java.util.Locale.ROOT).contains("mali"));
    }

    static boolean oldWanted(String setting, GpuClass g, String renderer) {
        return "old".equals(setting) || (!"new".equals(setting) && oldAuto(g, renderer));
    }

    /** The old DXVK is the one in system32 (or is put there by this start). */
    static boolean old(File driveC) { return driveC != null && new File(driveC, MARK).isFile(); }

    /** The container's environment for that DXVK: SEK_DXVK=0 keeps SekLaunch.applyDxvk from copying ours; the shader list is ours only. */
    static String env(String env, boolean old) {
        StringBuilder b = new StringBuilder();
        for (String e : env.trim().split("\\s+")) {
            if (e.isEmpty() || e.startsWith("SEK_DXVK=") || (old && e.startsWith("DXVK_SEK_PIPE_"))) continue;
            b.append(e).append(' ');
        }
        return b.append(old ? "SEK_DXVK=0" : "SEK_DXVK=1").toString();
    }

    /** "version=2.3.1,framerate=0,..." with another version. */
    static String config(String cfg, String version) {
        String s = cfg == null ? "" : cfg;
        if (s.matches("(^|.*,)version=.*")) return s.replaceFirst("(^|,)version=[^,]*", "$1version=" + version);
        return "version=" + version + (s.isEmpty() ? "" : "," + s);
    }

    public static void prepare(Context c, Container k) {
        if (k == null || SekMenuLaunch.benchLaunch(c)) return;
        try {
            File driveC = new File(k.getRootDir(), ".wine/drive_c"), mark = new File(driveC, MARK);
            MenuSettings s = MenuSettings.load(c);
            boolean old = oldWanted(s.get(MenuSettings.DXVK), GpuClass.get(), renderer(c)), was = mark.isFile();
            if (!old && !was) return;
            if (old != was) {
                k.putExtra("dxwrapper", null);   // the launch unpacks the container's DXVK again, over ours; the other way ours goes over it
                if (old) { mark.getParentFile().mkdirs(); SafeWrite.write(mark, OLD_VERSION + "\n"); }
                else if (!mark.delete()) Log.w(SekMenu.TAG, mark + " not removed");
            }
            if (old) k.setDXWrapperConfig(config(k.getDXWrapperConfig(), OLD_VERSION));
            k.setEnvVars(env(k.getEnvVars(), old));
            k.saveData();
            String line = "DXVK: " + (old ? OLD_VERSION + " (Winlator's)" : "ours") + (s.isAuto(MenuSettings.DXVK) ? ", auto" : ", set in the Menu");
            Log.i(SekMenu.TAG, line);
            com.sekirorecomp.app.SekLog.i(line);
        } catch (Throwable t) { Log.e(SekMenu.TAG, "DXVK choice: " + t); }
    }
}
