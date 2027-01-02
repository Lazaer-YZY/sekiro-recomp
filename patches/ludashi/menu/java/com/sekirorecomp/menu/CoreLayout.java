package com.sekirorecomp.menu;

import android.app.Activity;
import android.content.Context;
import android.os.Build;
import android.os.PowerManager;
import android.util.Log;
import android.widget.Toast;

import java.io.BufferedReader;
import java.io.File;
import java.io.FileReader;
import java.util.ArrayList;
import java.util.List;

/**
 * Sekiro port (0098, 2027-01-01): the game's main thread alone on the phone's fastest core (or both of two), the app's other threads kept off it.
 * Thor, 40 cap: main 10 % shorter, frames more even (our notes). Which cores: CoreRules. Begins once the game has made
 * its threads (it counts its cores at the start). Once a second: new threads, and masks the game or Android changed.
 * Android may park a core (heat, battery), and then main would stand still: every LOOK_MS main is looked at, and when it waited WAIT_US for its
 * core or ran elsewhere, it gets all its cores back at once for EASE_MS. ESCAPES of these within a minute: every thread has its own cores back for
 * CoreRules.restMs: 30 s, then twice as long each time up to 4 minutes, from the start again after a good minute. Never off for good: at the title and
 * in a loading screen Android parks the core because nothing needs it (S10, 2027-01-02: three tries were used up before play began). Each one is a line in the log.
 * In a loading screen every thread has all its cores: with the layout Gyoubu's arena took 20 s on the Thor in place of 9 (2027-01-02). A load is seen by the
 * game's own file loaders (LoadProcess_*), which hardly run in play.
 * The core test (Menu, Advanced) compares the layouts in play and keeps its answer for this phone and app version; Auto follows it.
 * Started by GameWatch with the game's process; container SEK_CORES=0, 1 or 2 wins over the Menu.
 */
final class CoreLayout {
    static final int LOOK_MS = 10, WAIT_US = 3000, ESCAPES = 5, WINDOW_S = 10, ROUNDS = 3, MAX_ROUNDS = 6;
    static final long READY_MS = 10000, EASE_MS = 1000;

    private static volatile int mode, cap;          // CoreRules.OFF, ONE, BOTH for this start; the frame cap in effect
    static final double LOAD_ON = 0.05, LOAD_OFF = 0.01;   // the loaders' run time a second of time (a load: 0.02 to 0.28, running into a new area: 0.04, else 0.00): above, a load; below for LOAD_CALM_MS, play again
    static final long LOAD_CALM_MS = 1500;

    private static volatile int generation;
    private static volatile Activity testFor;       // the core test was asked for (Menu)
    private static volatile String testState = "";
    private static boolean loaded, tried;
    private static CoreRules.Layout layout = new CoreRules.Layout();

    private CoreLayout() {}

    static synchronized CoreRules.Layout layout() {
        if (!tried) {
            tried = true;
            try { System.loadLibrary("seksecond"); layout = CoreRules.layout(capacities()); loaded = true; }
            catch (Throwable t) { Log.w(SekMenu.TAG, "core layout: " + t); }
        }
        return layout;
    }

    /** 0: nothing to choose on this phone; 1: one fastest core; 2: two of them. */
    static int kind() { CoreRules.Layout l = layout(); return loaded ? l.kind : 0; }

    /** Each core's capacity as the kernel rates it, else its top speed. */
    private static long[] capacities() {
        for (String f : new String[] {"cpu_capacity", "cpufreq/cpuinfo_max_freq"}) {
            List<Long> v = new ArrayList<>(); boolean any = false;
            for (int i = 0; i < 31 && new File("/sys/devices/system/cpu/cpu" + i).isDirectory(); i++) {
                long c = 0;
                try (BufferedReader r = new BufferedReader(new FileReader("/sys/devices/system/cpu/cpu" + i + "/" + f))) { c = Long.parseLong(r.readLine().trim()); } catch (Exception ignored) {}
                v.add(c); any |= c > 0;
                if (c <= 0) { any = false; break; }   // one core without a figure: the other source, or nothing
            }
            if (any) { long[] o = new long[v.size()]; for (int i = 0; i < o.length; i++) o[i] = v.get(i); return o; }
        }
        return new long[0];
    }

    /** SekMenuLaunch.apply: the Menu's answer for this start, and the container's switch (null = none). Off while Android saves battery. */
    static void launched(Context c, int how, String container, int fps) {
        boolean saver = false;
        try { saver = ((PowerManager) c.getSystemService(Context.POWER_SERVICE)).isPowerSaveMode(); } catch (Throwable ignored) {}
        if (container != null) how = container.equals("1") ? CoreRules.ONE : container.equals("2") ? CoreRules.BOTH : CoreRules.OFF;
        else if (saver) how = CoreRules.OFF;
        if (kind() == 0) how = CoreRules.OFF; else if (kind() == 1 && how == CoreRules.BOTH) how = CoreRules.ONE;
        mode = how; cap = fps;
        switchFile = new File(c.getFilesDir(), "sek/cores_now");
        log(layout().text() + "; this start: " + CoreRules.name(how) + (saver ? " (battery saver on)" : "") + ", cap " + fps);
    }

    static void start(int pid) {
        final int gen = ++generation;   // an older loop ends at its next look
        if (kind() == 0) return;
        Thread t = new Thread(() -> { synchronized (ONE_LOOP) { loop(pid, gen); } }, "SekCores");
        t.setDaemon(true);
        t.start();
    }

    private static final Object ONE_LOOP = new Object();   // the native table is shared (not this class's own lock: the Menu asks kind())

    private static void log(String s) {
        Log.i(SekMenu.TAG, "core layout: " + s);
        try { com.sekirorecomp.app.SekLog.i("core layout: " + s); } catch (Throwable ignored) {}
    }

    private static boolean goesOn(int pid, int gen) { return gen == generation && GameWatch.alive(pid); }

    /** One second of a layout. 0 well, 1 or 2 main was let go (it waited, or ran elsewhere), 3 the game is gone, -1 refused. */
    private static int refused;   // other threads that could not be moved in the last pass
    private static int second(int pid, int how, long[] us) throws InterruptedException {
        int main = layout.main(how), off = main;
        int no = nativePass(pid, main, off, layout.all);
        if (no >= 100000) { nativePass(pid, 0, off, layout.all); us[0] = 0; return 2; }   // its cores are parked this moment: like a let-go, never "not allowed"
        refused = no % 1000;
        if (no >= 1000) return -1;
        int r = nativeWatch(pid, 1000, LOOK_MS, WAIT_US, main, us);
        if (r == 1 || r == 2) nativePass(pid, 0, off, layout.all);   // main as it likes, the others still off the fast cores
        return r;
    }

    /** The loaders' share since the last call (1 = one core's whole time), or 0. */
    private static long loadRun = -1, loadAt, mainRun, mainAt;
    private static double mainShare(int pid) { long run = nativeRun(pid), t = System.nanoTime(); double s = (run - mainRun) / (double) Math.max(1, t - mainAt); mainRun = run; mainAt = t; return s; }
    private static double loaders(int pid) {
        long run = nativeLoaders(pid), t = System.nanoTime();
        double share = run < 0 || loadRun < 0 || run < loadRun ? 0 : (run - loadRun) / (double) Math.max(1, t - loadAt);
        loadRun = run; loadAt = t;
        return share;
    }

    /** Tests only (run-as): files/sek/cores_now with "off", "one" or "two" wins over the Menu from the next second on; "noload" beside it: no look at loads; "log": each second's share. */
    private static String testSwitch = "";
    private static File switchFile;
    private static String readSwitch() {
        if (switchFile == null || !switchFile.isFile()) return "";
        try (BufferedReader r = new BufferedReader(new FileReader(switchFile))) { String l = r.readLine(); return l == null ? "" : l.trim(); } catch (Exception e) { return ""; }
    }

    private static void loop(int pid, int gen) {
        int escapes = 0, rests = 0, all = 0, allRests = 0, good = 0;
        long held = 0, minute = 0, waited = 0;
        long[] us = new long[1];
        boolean touched = false, said = false;
        int loads = 0;
        loadRun = -1;
        try {
            while (goesOn(pid, gen) && !nativeReady(pid)) Thread.sleep(1000);
            for (long t = 0; t < READY_MS && goesOn(pid, gen); t += 1000) Thread.sleep(1000);
            while (goesOn(pid, gen)) {
                if (testFor != null) { Activity a = testFor; touched = true; test(pid, gen, a); testFor = null; said = false; continue; }
                int how = mode;
                testSwitch = readSwitch();
                if (testSwitch.contains("off")) how = CoreRules.OFF; else if (testSwitch.contains("one")) how = CoreRules.ONE; else if (testSwitch.contains("two") && layout.kind == 2) how = CoreRules.BOTH;
                double share = loaders(pid);
                if (testSwitch.contains("log")) log(String.format(java.util.Locale.ROOT, "loaders %.3f main %.2f, %s", share, mainShare(pid), CoreRules.name(how)));
                if (share > LOAD_ON && how != CoreRules.OFF && !testSwitch.contains("noload")) {
                    nativePass(pid, 0, 0, layout.all);
                    long from = System.nanoTime(), calm = from;
                    while (goesOn(pid, gen) && System.nanoTime() - calm < LOAD_CALM_MS * 1000000L) { Thread.sleep(250); if (loaders(pid) > LOAD_OFF) calm = System.nanoTime(); }
                    if (++loads <= 20) log(String.format(java.util.Locale.ROOT, "a load: every thread had its own cores for %.1f s", (System.nanoTime() - from) / 1e9));
                    continue;
                }
                if (how == CoreRules.OFF) { if (touched) { nativePass(pid, 0, 0, layout.all); touched = false; } Thread.sleep(1000); continue; }
                touched = true;
                int r = second(pid, how, us);
                if (r < 0) { log("refused by Android for main, and for " + refused + " other threads: off"); mode = CoreRules.OFF; continue; }
                if (!said) { said = true; log("main on " + CoreRules.name(how) + String.format(" (mask %x), %d other threads refused", layout.main(how), refused)); }
                held++; waited += us[0];
                if (r == 0) { if (++good >= 60) rests = 0; continue; }
                good = 0;
                if (r == 3) break;
                long now = System.nanoTime() / 1000000L;
                if (escapes == 0 || now - minute > 60000) { minute = now; escapes = 0; }
                escapes++; all++;
                log("main let go " + (r == 1 ? "after a wait (" + us[0] + " us)" : "(its core is parked)") + ", " + escapes + " within a minute");
                if (escapes < ESCAPES) { Thread.sleep(EASE_MS); continue; }
                nativePass(pid, 0, 0, layout.all);
                escapes = 0;
                final long rest = CoreRules.restMs(rests++);
                allRests++;
                log("every thread has its own cores back for " + rest / 1000 + " s");
                for (long t = 0; t < rest && goesOn(pid, gen) && testFor == null; t += 1000) Thread.sleep(1000);
            }
        } catch (InterruptedException ignored) {
        } catch (Throwable t) {
            log("stopped: " + t);
        } finally {
            if (touched) try { nativePass(pid, 0, 0, layout.all); } catch (Throwable ignored) {}   // the app's own threads too
            if (held > 0) log("end: held " + held + " s, main waited " + waited / 1000 + " ms in all, let go " + all + " times, rests " + allRests + ", loads " + loads);
        }
    }

    // ---- the core test ----

    private static File answerFile(Context c) { return new File(c.getFilesDir(), "sek/cores_test.txt"); }

    /** What an answer is for: this chip, its cores and this version of the app. */
    private static String key(Context c) {
        String v = "?";
        try { v = String.valueOf(c.getPackageManager().getPackageInfo(c.getPackageName(), 0).versionCode); } catch (Exception ignored) {}
        StringBuilder b = new StringBuilder(Build.VERSION.SDK_INT >= 31 ? Build.SOC_MODEL : Build.HARDWARE);
        for (long x : layout().capacity) b.append('-').append(x);
        return b.append(" app ").append(v).toString().replace('\n', ' ');
    }

    /** The core test's answer for this phone and version, or -1. */
    static int tested(Context c) {
        try (BufferedReader r = new BufferedReader(new FileReader(answerFile(c)))) {
            if (!key(c).equals(r.readLine())) return -1;
            int a = Integer.parseInt(r.readLine().trim());
            return a >= 0 && a <= 2 ? a : -1;
        } catch (Exception e) { return -1; }
    }

    /** One line for the Menu's row. */
    static String testText(Context c) {
        if (testFor != null) return testState;
        int a = tested(c);
        return a < 0 ? "" : a == CoreRules.OFF ? "Best: off" : "Best: " + CoreRules.name(a);
    }

    /** The Menu's "Core test": begins once the player is back in the game. False: no game, or one runs already. */
    static boolean askTest(Activity a) {
        if (kind() == 0 || generation == 0 || testFor != null) return false;
        testState = "Waiting for play"; testFor = a;
        return true;
    }

    private static void say(Activity a, String s) { a.runOnUiThread(() -> { try { Toast.makeText(a, s, Toast.LENGTH_LONG).show(); } catch (Throwable ignored) {} }); }

    private static long now() { return System.nanoTime() / 1000L; }   // CLOCK_MONOTONIC, as the frames' times

    private static CoreRules.Window window(int pid, int gen, int arm, long[] us) throws InterruptedException {
        int escapes = 0, looks = 0;
        long mhz = 0;
        if (arm == CoreRules.OFF) nativePass(pid, 0, 0, layout.all);
        for (int i = 0; i < 2; i++) if (arm == CoreRules.OFF) Thread.sleep(1000); else second(pid, arm, us);   // settle
        long t0 = now(), m0 = nativeRun(pid);
        for (int i = 0; i < WINDOW_S && goesOn(pid, gen); i++) {
            int z = nativeMhz(layout.top); if (z > 0) { mhz += z; looks++; }
            if (arm == CoreRules.OFF) { Thread.sleep(1000); continue; }
            int r = second(pid, arm, us);
            if (r == 1 || r == 2) { escapes++; Thread.sleep(200); } else if (r != 0) break;
        }
        long m1 = nativeRun(pid);
        long[] f = nativeFrames(t0);
        double[] g = new double[Math.max(0, f.length - 1)];
        for (int i = 0; i < g.length; i++) g[i] = (f[i + 1] - f[i]) / 1000.0;
        return new CoreRules.Window(arm, g, (m1 - m0) / 1e6, escapes, looks == 0 ? 0 : (int) (mhz / looks));
    }

    private static void test(int pid, int gen, Activity a) throws InterruptedException {
        long[] us = new long[1];
        try {
            // back in play: frames for five seconds on end, without a hole
            int calm = 0;
            for (int i = 0; i < 180 && calm < 5 && goesOn(pid, gen); i++) { long t = now(); Thread.sleep(1000); calm = nativeFrames(t).length >= 10 ? calm + 1 : 0; }
            if (calm < 5) { log("core test: no play within three minutes: not run"); return; }
            int no = nativePass(pid, layout.main(CoreRules.ONE), layout.main(CoreRules.ONE), layout.all);
            if (no >= 1000 && no < 100000) {   // some phones may not let an app choose its cores
                say(a, "Core test: this phone does not allow it.");
                log("core test: refused by Android (" + no + ")");
                try { SafeWrite.write(answerFile(a), key(a) + "\n" + CoreRules.OFF + "\n" + layout.text() + "\nrefused by Android\n"); } catch (Exception ignored) {}
                mode = CoreRules.OFF;
                return;
            }
            log("core test: cores may be chosen here" + (no > 0 && no < 1000 ? ", but not for " + no + " other threads" : " for every thread"));
            int[] order = CoreRules.round(layout.kind);
            say(a, "Core test: keep playing for about " + (layout.kind == 2 ? "4" : "3") + " minutes, without menus or loading.");
            log("core test: " + layout.text());
            List<CoreRules.Window[]> good = new ArrayList<>();
            for (int k = 1; k <= MAX_ROUNDS && good.size() < ROUNDS && goesOn(pid, gen); k++) {
                testState = "Running, round " + (good.size() + 1) + " of " + ROUNDS;
                CoreRules.Window[] r = new CoreRules.Window[order.length]; boolean ok = true;
                for (int i = 0; i < order.length && ok && goesOn(pid, gen); i++) { r[i] = window(pid, gen, order[i], us); ok = r[i].good(); }
                if (ok && r[order.length - 1] != null) good.add(r); else log("core test: round " + k + " does not count (a menu, a loading screen or a pause in it)");
            }
            if (good.size() < ROUNDS) { say(a, "Core test: not finished. Too many menus or loading screens in between."); log("core test: not finished"); return; }
            int best = CoreRules.decide(good, cap);
            String table = CoreRules.table(good, cap);
            for (String l : table.split("\n")) log("core test: " + l);
            log("core test: answer " + CoreRules.name(best));
            try { SafeWrite.write(answerFile(a), key(a) + "\n" + best + "\n" + layout.text() + "\n" + table); } catch (Exception e) { log("core test: answer not kept: " + e); }
            MenuSettings s = MenuSettings.load(a);
            if (s.isAuto(MenuSettings.CORES)) mode = best;
            say(a, "Core test: done. " + (best == CoreRules.OFF ? "This phone does best without it." : "Best: " + CoreRules.name(best) + "."));
        } finally {
            nativePass(pid, 0, 0, layout.all);
        }
    }

    private static native boolean nativeReady(int game);
    private static native int nativePass(int game, int main, int off, int all);
    private static native int nativeWatch(int game, int ms, int step, int limitUs, int main, long[] waitUs);
    private static native long nativeRun(int game);
    private static native long nativeLoaders(int game);
    private static native int nativeMhz(int cores);
    /** The game's frames since this time (microseconds, CLOCK_MONOTONIC), as the app got them; at most the last 4096 (in libludashix11.so). */
    private static native long[] nativeFrames(long since);
}
