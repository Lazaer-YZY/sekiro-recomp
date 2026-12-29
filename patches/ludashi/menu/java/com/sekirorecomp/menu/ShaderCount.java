package com.sekirorecomp.menu;

import java.util.Locale;

/** Sekiro port: the rules for DXVK's pipes_status.txt numbers (ShaderProgress's line, LoadingCover's count). Plain Java. */
final class ShaderCount {
    /** our hybrid (DXVK 0049, DXVK_SEK_PIPE_LAZYLIB=1): the libraries are built on first use and the rest by a background filler
     *  that raises the total as it goes, so the 4th and 5th numbers are left out and only the list counts (set at launch). */
    static volatile boolean listOnly;

    /** One reading of the status file; null when it is missing or not numbers. */
    static long[] parse(String text) {
        if (text == null) return null;
        String[] w = text.trim().split("\\s+");
        if (w.length < 3) return null;
        try {
            long[] v = new long[w.length >= 5 && !listOnly ? 5 : 3];
            for (int i = 0; i < v.length; i++) v[i] = Long.parseLong(w[i]);
            return v;
        } catch (NumberFormatException e) { return null; }
    }

    /** All finished: the list (done >= listed) and, when given, the libraries. */
    static boolean finished(long[] v) { return v[0] >= v[2] && (v.length < 5 || v[3] >= v[4]); }

    /** The count for a reading: the libraries when DXVK gives them (the long part on 7xx / 8xx), else the list. */
    static String countText(long[] v) {
        if (v.length >= 5 && v[3] < v[4])
            // a count, not a percentage: the total grows during the first 25-30 s while the game creates its shaders (DXVK 0047)
            return String.format(Locale.US, "Preparing shaders for this phone: %,d of %,d", v[3], v[4]);
        return String.format(Locale.US, "Preparing shaders for this phone: %,d of %,d", Math.min(v[0], v[2]), v[2]);
    }

    /** The bottom line over the game. "You can play now" stays out until a cold run shows play during the count is smooth. */
    static String line(long[] v) {
        if (v.length >= 5 && v[3] < v[4])
            return String.format(Locale.US, "Preparing shaders for this phone (first start only): %,d of %,d", v[3], v[4]);
        return countText(v);
    }
}
