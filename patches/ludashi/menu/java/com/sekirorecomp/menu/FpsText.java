package com.sekirorecomp.menu;

import java.util.Locale;

/** Sekiro port (2027-01-01, our wish): what the FPS counter says, in one line as in another port: "30 FPS  33.3 ms  GSR 2". */
public final class FpsText {
    /** The upscaler of this start, as another port names it; set when the game is launched ("" = not known yet). */
    private static volatile String upscaler = "";

    static void launched(MenuPresets.Resolved r) {
        upscaler = !r.scene() ? "Native" : MenuPresets.gsr2Runs(r) ? "GSR 2"
            : !r.hudNative || r.upscaler.equals("gsr2") ? "" : MenuPresets.upscalerName(r.upscaler);
    }

    public static String text(float fps) {
        return String.format(Locale.ROOT, "%.0f FPS  %.1f ms", fps, fps > 0 ? Math.min(1000f / fps, 9999f) : 0f) + (upscaler.isEmpty() ? "" : "  " + upscaler);
    }

    /** The usual widest line: the counter keeps this width, so the numbers do not push it about. */
    public static String widest() { return text(60).replace("60 FPS  16.7", "00 FPS  00.0"); }
}
