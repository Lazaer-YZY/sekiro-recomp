package com.sekirorecomp.menu;

import java.util.Locale;

/**
 * Sekiro port (0098, 2027-01-01): which cores the game's main thread could have to itself, and what the core test makes of its figures.
 * Plain sums, no Android: tools/menu_test/CoreRulesTest.java runs them for the shapes of many chips. By the kernel's own capacity of each core,
 * never by the phone's name or a core's number.
 */
final class CoreRules {
    static final int OFF = 0, ONE = 1, BOTH = 2;   // what main gets: its own cores | one fastest core alone | both fastest cores

    /** kind: 0 no fitting layout, 1 one fastest core, 2 two of them. one: the core for ONE (a mask); top: all fastest cores; all: every core. */
    static final class Layout {
        int kind, one, top, all;
        long[] capacity = {};

        /** The cores main may use in this arm. */
        int main(int how) { return how == ONE ? one : how == BOTH ? top : all; }

        String text() {
            StringBuilder b = new StringBuilder("cores by capacity");
            for (long c : capacity) b.append(' ').append(c);
            return b.append(kind == 0 ? ": no layout fits" : String.format(Locale.ROOT, ": %s, main's core %x of %x", kind == 1 ? "one fastest" : "two fastest", one, all)).toString();
        }
    }

    /**
     * Fastest: at least 95 % of the highest capacity. Strong: at least 55 %. One fastest core, the next at most 91 % and three strong others (measured on
     * the Thor), or two fastest and four strong others (Snapdragon 8 Elite: not measured by us). Anything else: none, since the other threads would land on
     * slow cores, or the fastest one is not worth waiting for.
     */
    static Layout layout(long[] cap) {
        Layout l = new Layout();
        l.capacity = cap;
        long hi = 0, next = 0;
        for (long c : cap) hi = Math.max(hi, c);
        if (hi <= 0 || cap.length > 31) return l;
        int top = 0, strong = 0;
        for (int i = 0; i < cap.length; i++) {
            if (cap[i] <= 0) continue;
            l.all |= 1 << i;
            if (cap[i] * 100 >= hi * 95) { top++; l.top |= 1 << i; l.one = 1 << i; }   // of two, the one with the higher number: core 0 serves the phone's interrupts
            else { next = Math.max(next, cap[i]); if (cap[i] * 100 >= hi * 55) strong++; }
        }
        if (top == 1 && strong >= 3 && next * 100 <= hi * 91) l.kind = 1;
        else if (top == 2 && strong >= 4) l.kind = 2;
        return l;
    }

    /** How long every thread keeps its own cores after the core was parked too often: 30 s, 1, 2, then 4 minutes. before: the rests so far without a good minute between. */
    static long restMs(int before) { return 30000L << Math.min(Math.max(before, 0), 3); }

    // ---- the core test ----

    /** One window of the test: the arm, the gaps between frames (ms), main's run time (ms), and how often main had to be let go. */
    static final class Window {
        final int arm, escapes, mhz; final double[] gaps; final double mainMs;
        double late;   // share of late frames in %, once the limit is known
        Window(int arm, double[] gaps, double mainMs, int escapes, int mhz) { this.mhz = mhz; this.arm = arm; this.gaps = gaps; this.mainMs = mainMs; this.escapes = escapes; }
        double sum() { double s = 0; for (double g : gaps) s += g; return s; }
        double fps() { return gaps.length == 0 ? 0 : 1000 * gaps.length / sum(); }
        double main() { return gaps.length == 0 ? 0 : mainMs / gaps.length; }
        double spread() { double m = sum() / Math.max(1, gaps.length), s = 0; for (double g : gaps) s += (g - m) * (g - m); return Math.sqrt(s / Math.max(1, gaps.length)); }
        /** A loading screen, a pause or a menu in it: it does not count. */
        boolean good() { if (gaps.length < 60) return false; for (double g : gaps) if (g > 100) return false; return true; }
    }

    /** The order of one round: mirrored, so that a phone that warms up or a scene that changes hits every arm alike. */
    static int[] round(int kind) { return kind == 2 ? new int[] {OFF, ONE, BOTH, BOTH, ONE, OFF} : new int[] {OFF, ONE, ONE, OFF}; }

    static String name(int arm) { return arm == ONE ? "one core" : arm == BOTH ? "two cores" : "off"; }

    /** A frame is late from here (ms): 18 % over the cap's time, or over the phone's own usual time when it does not reach the cap. */
    static double lateFrom(java.util.List<Window[]> rounds, int cap) {
        java.util.List<Double> all = new java.util.ArrayList<>();
        for (Window[] r : rounds) for (Window w : r) if (w.arm == OFF) for (double g : w.gaps) all.add(g);
        java.util.Collections.sort(all);
        double usual = all.isEmpty() ? 0 : all.get(all.size() / 2);
        return 1.18 * Math.max(cap > 0 ? 1000.0 / cap : 0, usual);
    }

    private static double mean(java.util.List<Window[]> rounds, int arm, int what) {
        double s = 0; int n = 0;
        for (Window[] r : rounds) for (Window w : r) if (w.arm == arm) { s += what == 0 ? w.late : what == 1 ? w.main() : what == 2 ? w.fps() : what == 3 ? w.escapes : what == 5 ? w.mhz : w.spread(); n++; }
        return n == 0 ? Double.NaN : s / n;
    }

    /**
     * The arm to keep. It must have 20 % fewer late frames than "off" in two of three rounds (and "off" at least half a percent of them), by more than twice
     * what "off" itself varies (the standard error of its windows), or make main 5 % shorter without more late frames; never with 1 % less fps, and never when main had to be let go. Of two, the one with fewer late frames.
     */
    static int decide(java.util.List<Window[]> rounds, int cap) {
        double from = lateFrom(rounds, cap);
        for (Window[] r : rounds) for (Window w : r) { int n = 0; for (double g : w.gaps) if (g > from) n++; w.late = 100.0 * n / Math.max(1, w.gaps.length); }
        int best = OFF; double bestLate = 0;
        for (int arm = ONE; arm <= BOTH; arm++) {
            double late = mean(rounds, arm, 0), off = mean(rounds, OFF, 0);
            if (Double.isNaN(late) || rounds.size() < 3 || mean(rounds, arm, 3) > 0 || mean(rounds, arm, 2) < .99 * mean(rounds, OFF, 2)) continue;
            int won = 0;
            for (Window[] r : rounds) { java.util.List<Window[]> one = java.util.Collections.singletonList(r); double a = mean(one, OFF, 0); if (a >= .5 && mean(one, arm, 0) <= .8 * a) won++; }
            double var = 0; int n = 0;
            for (Window[] r : rounds) for (Window w : r) if (w.arm == OFF) { var += (w.late - off) * (w.late - off); n++; }
            double noise = Math.sqrt(var / Math.max(1, n - 1) / Math.max(1, n));
            boolean steadier = won * 3 >= rounds.size() * 2 && off - late > 2 * noise, shorter = mean(rounds, arm, 1) <= .95 * mean(rounds, OFF, 1) && late <= off + .2;
            if ((steadier || shorter) && (best == OFF || late < bestLate)) { best = arm; bestLate = late; }
        }
        return best;
    }

    /** The table for the log and the report, one line an arm. */
    static String table(java.util.List<Window[]> rounds, int cap) {
        StringBuilder b = new StringBuilder(String.format(Locale.ROOT, "cap %d, %d rounds, late from %.1f ms\n", cap, rounds.size(), lateFrom(rounds, cap)));
        for (int arm = OFF; arm <= BOTH; arm++) {
            if (Double.isNaN(mean(rounds, arm, 2))) continue;
            b.append(String.format(Locale.ROOT, "%-9s %5.1f fps, late %5.2f %%, spread %5.2f ms, main %5.2f ms a frame at %.0f MHz, let go %.1f times a window; late by round", name(arm),
                mean(rounds, arm, 2), mean(rounds, arm, 0), mean(rounds, arm, 4), mean(rounds, arm, 1), mean(rounds, arm, 5), mean(rounds, arm, 3)));
            for (Window[] r : rounds) b.append(String.format(Locale.ROOT, " %.2f", mean(java.util.Collections.singletonList(r), arm, 0)));
            b.append('\n');
        }
        return b.toString();
    }
}
