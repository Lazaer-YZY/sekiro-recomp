package com.sekirorecomp.menu;

import java.io.BufferedReader;
import java.util.ArrayDeque;
import java.util.Locale;

/** Sekiro port: the Save report's key lines (plain Java, tested on the PC: tools/menu_test/ReportKeysTest.java). */
final class ReportKeys {
    /** Lines that name a cause and must be in every report however far back they lie (2026-12-25: DXVK 0055's
     *  "a command list ran twice" with DXVK_SEK_ONCE_LISTS=1, a part of the picture missing). Matched case-insensitively. */
    static final String[] KEY_LINES = { "a command list ran twice" };

    /** Collects the KEY_LINES matches of one source: per phrase the first 5 and the last 5, with a count. */
    static void keys(BufferedReader r, String source, java.util.List<String> out) throws java.io.IOException {
        int k = KEY_LINES.length;
        int[] count = new int[k];
        java.util.List<java.util.List<String>> first = new java.util.ArrayList<>();
        java.util.List<ArrayDeque<String>> last = new java.util.ArrayList<>();
        for (int i = 0; i < k; i++) { first.add(new java.util.ArrayList<>()); last.add(new ArrayDeque<>()); }
        for (String l; (l = r.readLine()) != null; ) {
            String low = l.toLowerCase(Locale.ROOT);
            for (int i = 0; i < k; i++) {
                if (!low.contains(KEY_LINES[i])) continue;
                count[i]++;
                if (first.get(i).size() < 5) first.get(i).add(l);
                else { last.get(i).add(l); if (last.get(i).size() > 5) last.get(i).poll(); }
            }
        }
        for (int i = 0; i < k; i++) {
            if (count[i] == 0) continue;
            out.add(source + ": \"" + KEY_LINES[i] + "\" " + count[i] + " times" + (count[i] > 10 ? " (first 5, last 5)" : ""));
            for (String l : first.get(i)) out.add("  " + l);
            if (count[i] > 10) out.add("  ...");
            for (String l : last.get(i)) out.add("  " + l);
        }
    }
}
