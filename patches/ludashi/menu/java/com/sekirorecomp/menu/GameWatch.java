package com.sekirorecomp.menu;

import android.app.Activity;
import android.graphics.Color;
import android.os.Handler;
import android.os.Looper;
import android.util.Log;
import android.view.Gravity;
import android.view.KeyEvent;
import android.view.View;
import android.view.ViewGroup;
import android.widget.Button;
import android.widget.FrameLayout;
import android.widget.LinearLayout;
import android.widget.TextView;

import java.io.BufferedReader;
import java.io.File;
import java.io.FileInputStream;
import java.io.InputStreamReader;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;

/**
 * Sekiro port (2026-12-24): what happens when sekiro.exe ends by itself. The app only hears about Wine's
 * desktop process (explorer /desktop), which outlives the game: after Quit Game the app stayed on a black screen (S10).
 * This watcher sees sekiro.exe (a Linux process of the app's own uid: /proc/<pid>/cmdline, argv[0] ending in sekiro.exe) come
 * and go, then:
 *   a clean quit (the stub's exit record of this run says "ExitProcess, code 0") -> the app quits to the phone's launcher (the
 *     Menu's Quit: notification off, out of Recents, Wine ended);
 *   anything else, also no record at all -> a plain screen "The game stopped unexpectedly" with Restart, Save report and Close.
 * Safety: it acts only after the game was seen; "gone" means 3 looks in a row without it, then SETTLE_MS more before acting (the
 * game's own file writes are done once its process is gone: Wine writes files from the game process; the wait covers the stub's
 * flush), and then until the files in AppData\Roaming\Sekiro have not changed for QUIET_MS (at most QUIET_MAX_MS) before Wine is
 * cleaned up the usual way. A game seen for less than SHORT_MS that vanishes (a helper of the same name, a fast crash
 * before the title) gets REAPPEAR_MS to come back before it counts. Restart game, the Menu's Quit and a new activity stop this
 * watcher (host.gameRunning() false once the app's exit() runs; a generation number; the activity finishing). /proc unreadable -> off for this run, the app behaves as before.
 * On by default; off with files/sek/gamewatch_off or the container's SEK_GAMEWATCH=0; never on a bench start.
 */
final class GameWatch {
    static final long LOOK_MS = 1000, SCAN_MS = 2000, SETTLE_MS = 2000, SHORT_MS = 20000, REAPPEAR_MS = 30000, QUIET_MS = 2000, QUIET_MAX_MS = 15000;
    static final String EXE = "sekiro.exe";

    private static volatile int generation;
    private static volatile String containerSwitch;

    private final Activity activity;
    private final SekMenu menu;
    private final SekMenu.Host host;
    private final int gen;
    private final Handler ui = new Handler(Looper.getMainLooper());

    private GameWatch(Activity a, SekMenu m) { activity = a; menu = m; host = m.host; gen = ++generation; }

    /** The container's SEK_GAMEWATCH (SekMenuLaunch.apply). */
    static void containerSwitch(String v) { containerSwitch = v; }

    /** On by default (2026-12-24, after the Thor checks); off with the container's SEK_GAMEWATCH=0 or the file
     *  files/sek/gamewatch_off. Never on a bench start (checked in run()). */
    /** The stopped screen while it shows (GameOnTop keeps the game below then). */
    private static volatile android.app.Dialog shownDialog;
    static boolean dialogShown() { android.app.Dialog d = shownDialog; return d != null && d.isShowing(); }

    /** The game's last run (files/sek/game_run: start and end in ms, end 0 while it runs): the launch takes a changed
     *  GraphicsConfig.xml as the player's only if the game can have written it (SekMenuLaunch.takeGameChanges). */
    private void noteRun(long start, long end) {
        try { SafeWrite.write(new File(activity.getFilesDir(), "sek/game_run"), start + " " + end + "\n"); } catch (Exception ignored) {}
    }

    /** At each launch, after the launch looked at the file: the coming run is recorded only if GameWatch sees it. */
    static void clearRun(android.content.Context c) {
        try { SafeWrite.write(new File(c.getFilesDir(), "sek/game_run"), "0 0\n"); } catch (Exception ignored) {}
    }

    /** {start, end} of the last run GameWatch saw, or {0, 0}. */
    static long[] lastRun(android.content.Context c) {
        try {
            String[] p = new String(java.nio.file.Files.readAllBytes(new File(c.getFilesDir(), "sek/game_run").toPath())).trim().split("\\s+");
            return new long[] { Long.parseLong(p[0]), Long.parseLong(p[1]) };
        } catch (Exception e) { return new long[] { 0, 0 }; }
    }

    static boolean enabled(Activity a) {
        if ("0".equals(containerSwitch)) return false;
        return !new File(a.getFilesDir(), "sek/gamewatch_off").isFile();
    }

    /** From SekMenu.attach (every game activity, Restart included): a new watcher; an older one stops at its next look. */
    /** When this launch began (GameWatch starts with the activity, before Wine): an older sekiro.exe is a left-over. */
    private static volatile long launchAt;

    static void start(Activity a, SekMenu m) {
        launchAt = android.os.SystemClock.elapsedRealtime();   // ms since boot, sleep included, as startMs
        GameWatch w = new GameWatch(a, m);
        Thread t = new Thread(w::run, "SekGameWatch");
        t.setDaemon(true);
        t.start();
    }

    private boolean current() { return gen == generation && !activity.isFinishing() && !activity.isDestroyed(); }

    /** The app is not ending the game itself (Restart game, the Menu's Quit, a swipe: exit() runs before the activity finishes). */
    private boolean appKeepsGame() { try { return host.gameRunning(); } catch (Throwable t) { return false; } }

    private static void log(String s) {
        Log.i(SekMenu.TAG, "game watch: " + s);
        try { com.sekirorecomp.app.SekLog.i("game watch: " + s); } catch (Throwable ignored) {}
    }

    private void run() {
        try {
            // the switch is read once the launch has applied the container (SekMenuLaunch.apply), up to a minute
            long t0 = System.currentTimeMillis();
            while (current() && containerSwitch == null && System.currentTimeMillis() - t0 < 60000) Thread.sleep(1000);
            if (!current()) return;
            // 0094: without this watch nothing can tell that an added GPU driver works: then the launcher does not ask about it either
            if (!enabled(activity)) { GpuDrivers.settled(activity); log("switched off"); return; }
            if (SekMenuLaunch.benchLaunch(activity)) { log("bench start: off"); return; }
            if (!procReadable()) { GpuDrivers.settled(activity); log("the process list is not readable: off for this run (the app behaves as before)"); return; }
            log("on");
            long seenAt = 0; int pid = 0; boolean proven = false;
            while (current()) {
                if (pid == 0) {
                    pid = find();
                    if (pid != 0) { if (seenAt == 0) { seenAt = System.currentTimeMillis(); noteRun(seenAt, 0); } log(EXE + " pid " + pid + " running, started " + (startMs(pid) - launchAt) + " ms after this launch"); CoreLayout.start(pid); }
                    else { Thread.sleep(SCAN_MS); continue; }
                }
                Thread.sleep(LOOK_MS);
                if (alive(pid)) {
                    noteMemory();
                    if (!proven && System.currentTimeMillis() - seenAt >= GpuDrivers.PROVEN_MS) { proven = true; GpuDrivers.settled(activity); }   // 0094
                    continue;
                }
                if (!appKeepsGame()) { log("the app is ending the game itself: off"); return; }
                // gone? three looks in a row (a slow phone: no hurry)
                int missing = 1;
                while (missing < 3 && current()) { Thread.sleep(LOOK_MS); if (alive(pid)) break; missing++; }
                if (missing < 3) continue;
                long lived = System.currentTimeMillis() - seenAt;
                noteRun(seenAt, System.currentTimeMillis());
                log(EXE + " pid " + pid + " gone after " + lived / 1000 + " s");
                if (lived < SHORT_MS) {   // a helper of the same name, or a very early end: give the game time to come (back)
                    long w0 = System.currentTimeMillis(); int again = 0;
                    while (current() && System.currentTimeMillis() - w0 < REAPPEAR_MS && (again = find()) == 0) Thread.sleep(SCAN_MS);
                    if (again != 0) { pid = again; seenAt = System.currentTimeMillis(); log(EXE + " back as pid " + pid); CoreLayout.start(pid); continue; }
                }
                PanelRate.gameEnded();   // gone for good (not back as a new pid): the 120 Hz guard names 60 (off unless files/sek/panel120)
                Thread.sleep(SETTLE_MS);
                savesQuiet();   // never close while saves may still be written
                if (!current() || !appKeepsGame()) { log("the app is ending the game itself: off"); return; }
                String record = exitRecord(seenAt);
                boolean clean = GameWatchRules.clean(record);
                if (clean) GpuDrivers.settled(activity);   // 0094: a quit by the player within the first minute
                log(clean ? "a clean quit: closing the app (" + record + ")" : "an unexpected end: " + (record != null ? record : "no exit record of this run"));
                final boolean noMemory = !clean && GameWatchRules.outOfMemory(record, lowestMemory());
                if (noMemory) log("free memory was down to " + lowestMemory() + " MiB right before: most likely ended by Android for memory");
                final String why = record;
                ui.post(() -> { if (!current() || !appKeepsGame()) return; if (clean) host.quitApp(); else showStopped(why, noMemory); });
                return;
            }
        } catch (InterruptedException ignored) {
        } catch (Throwable t) {
            log("stopped: " + t);
        }
    }

    // ---- free memory at the last looks (for the words on the stopped screen) ----

    private final long[] memory = new long[8];
    private int memoryAt;

    private void noteMemory() {
        try { memory[memoryAt++ % memory.length] = GameWatchRules.availableMiB(new String(Files.readAllBytes(new File("/proc/meminfo").toPath()))); } catch (Exception ignored) {}
    }

    private long lowestMemory() {
        long low = 0;
        for (long m : memory) if (m > 0 && (low == 0 || m < low)) low = m;
        return low;
    }

    // ---- the game's process ----

    /** /proc lists our own uid's processes (Android hides the others): readable when our own pid is listed and its cmdline reads.
     *  (Thor, 2026-12-24: the first version wanted 5 entries and switched itself off at the start, when the app has 2 or 3.) */
    private static boolean procReadable() {
        String[] l = new File("/proc").list();
        if (l == null) return false;
        String me = String.valueOf(android.os.Process.myPid());
        boolean listed = false;
        for (String s : l) if (s.equals(me)) { listed = true; break; }
        return listed && isGamePidReadable(android.os.Process.myPid());
    }

    private static boolean isGamePidReadable(int pid) {
        try { return Files.readAllBytes(new File("/proc/" + pid + "/cmdline").toPath()).length > 0; } catch (Exception e) { return false; }
    }

    private static int find() {
        String[] l = new File("/proc").list();
        if (l == null) return 0;
        for (String s : l) {
            if (s.isEmpty() || !Character.isDigit(s.charAt(0))) continue;
            try {
                int p = Integer.parseInt(s);
                if (!isGame(p)) continue;
                long st = startMs(p);
                if (GameWatchRules.startedThisLaunch(st, launchAt)) return p;
                if (!oldSeen.contains(p)) { oldSeen.add(p); log(EXE + " pid " + p + " started before this launch (" + st + " < " + launchAt + "): a left-over, not this game"); }
            } catch (NumberFormatException ignored) {}
        }
        return 0;
    }

    private static final java.util.Set<Integer> oldSeen = java.util.Collections.synchronizedSet(new java.util.HashSet<>());

    /** A process's start in ms since the phone's boot, sleep included (the clock of SystemClock.elapsedRealtime), or 0. Never by the date: it
     *  can jump, and the boot's date (/proc/stat) is closed to apps on most phones (Galaxy S10, 2026-12-28: the watch never knew the game). */
    private static long startMs(int pid) {
        try { return GameWatchRules.startMs(GameWatchRules.statStartTicks(new String(Files.readAllBytes(new File("/proc/" + pid + "/stat").toPath())))); }
        catch (Exception e) { return 0; }
    }

    static boolean alive(int pid) { return new File("/proc/" + pid).isDirectory() && isGame(pid); }

    /** argv[0] (Wine sets it to the Windows path, e.g. C:\sek\game\sekiro.exe) ends in sekiro.exe; Wine's explorer does not. */
    static boolean isGame(int pid) {
        byte[] b;
        try { b = Files.readAllBytes(new File("/proc/" + pid + "/cmdline").toPath()); } catch (Exception e) { return false; }
        int end = 0;
        while (end < b.length && b[end] != 0) end++;
        return GameWatchRules.isExe(new String(b, 0, end, StandardCharsets.UTF_8), EXE);
    }

    /** Waits until no file in the game's save folder changed for QUIET_MS (sizes and times), QUIET_MAX_MS at most. */
    private void savesQuiet() throws InterruptedException {
        File drive = host.prefixDriveC();
        if (drive == null) return;
        File dir = new File(drive, "users/xuser/AppData/Roaming/Sekiro");
        long t0 = System.currentTimeMillis(), last = state(dir), stableSince = t0;
        while (System.currentTimeMillis() - t0 < QUIET_MAX_MS) {
            Thread.sleep(500);
            long now = state(dir);
            if (now != last) { last = now; stableSince = System.currentTimeMillis(); }
            else if (System.currentTimeMillis() - stableSince >= QUIET_MS) { log("saves quiet after " + (System.currentTimeMillis() - t0) + " ms"); return; }
        }
        log("saves still changing after " + QUIET_MAX_MS / 1000 + " s: going on");
    }

    /** A fingerprint of the folder (two levels: Sekiro\<id>\files): names, sizes, change times. */
    static long state(File dir) {
        long h = 17;
        File[] l = dir.listFiles();
        if (l == null) return 0;
        for (File f : l) {
            h = h * 31 + f.getName().hashCode();
            if (f.isDirectory()) { File[] k = f.listFiles(); if (k != null) for (File g : k) h = h * 31 + g.getName().hashCode() * 7 + g.length() * 13 + g.lastModified(); }
            else h = h * 31 + f.length() * 13 + f.lastModified();
        }
        return h;
    }

    // ---- the stub's exit record (our sek_exit.c: "exit: <date> <time> thread N: ExitProcess, code 0, called from ...") ----

    /** The last end record written by this run (a file changed after the game was seen), or null. */
    private String exitRecord(long seenAt) {
        File dir = host.launchDir();
        if (dir == null) dir = new File(host.prefixDriveC(), "sek/game");
        String found = null; long foundTime = 0;
        for (String name : new String[] {"steam_stub.log", "steam_stub_exit.log"}) {
            File f = new File(dir, name);
            if (!f.isFile() || f.lastModified() < seenAt - 5000 || f.lastModified() < foundTime) continue;
            String last = null;
            try (BufferedReader r = new BufferedReader(new InputStreamReader(new FileInputStream(f), StandardCharsets.UTF_8))) {
                for (String l; (l = r.readLine()) != null; ) {
                    if (GameWatchRules.isEndRecord(l)) last = l.trim();
                }
            } catch (Exception ignored) {}
            if (last != null) { found = last; foundTime = f.lastModified(); }
        }
        if (found == null) {   // no stub record (an older stub, exit_log off): the exit waiter's line, when it runs (tools/exitwait)
            File w = new File(host.prefixDriveC(), "sek/sek_exitwait.log");
            if (w.isFile() && w.lastModified() >= seenAt - 5000) {
                try (BufferedReader r = new BufferedReader(new InputStreamReader(new FileInputStream(w), StandardCharsets.UTF_8))) {
                    for (String l; (l = r.readLine()) != null; ) if (GameWatchRules.isWaiterEnd(l)) found = l.trim();
                } catch (Exception ignored) {}
            }
        }
        return found;
    }

    // ---- the screen ----

    /** As a dialog like the Menu: its own window gets the pad's keys (Thor, 2026-12-24: drawn in the activity's window, the pad's
     *  A went to Winlator and did nothing). Left / right move between the buttons, confirm presses the one in focus (the Menu's
     *  face-button setting), the other keys are swallowed: the game has ended, nothing should reach Wine. */
    private void showStopped(String record, boolean noMemory) {
        FrameLayout root = new FrameLayout(activity);
        root.setBackgroundColor(0xFF101113);
        root.setClickable(true);   // nothing reaches the black picture behind
        // a clickable view is focusable by default (Android 8+): the whole screen took the focus with a grey highlight (Thor, 2026-12-24)
        root.setFocusable(false);
        if (android.os.Build.VERSION.SDK_INT >= 26) root.setDefaultFocusHighlightEnabled(false);
        LinearLayout col = new LinearLayout(activity);
        col.setOrientation(LinearLayout.VERTICAL);
        col.setGravity(Gravity.CENTER_HORIZONTAL);
        int pad = MenuRows.dp(activity, 12);
        TextView title = MenuRows.text(activity, noMemory ? "The phone ran out of memory" : "The game stopped unexpectedly", 22, 0xFFEDEDED);
        TextView detail = MenuRows.text(activity, (noMemory ? "Android closed the game. Close other apps before you go on. " : "") + "Restart starts it again from your last save. Save report writes a text file you can send with a problem report.", 14, MenuRows.ROW_TEXT);
        detail.setSingleLine(false);
        detail.setMaxLines(3);
        detail.setGravity(Gravity.CENTER_HORIZONTAL);
        TextView result = MenuRows.text(activity, "", 13, MenuRows.AMBER);
        add(col, title, 0);
        add(col, detail, pad);
        LinearLayout row = new LinearLayout(activity);
        row.setOrientation(LinearLayout.HORIZONTAL);
        Button restart = button("Restart", v -> host.restartGame());
        Button report = button("Save report", v -> saveReport(result, record));
        Button close = button("Close", v -> host.quitApp());
        row.addView(restart); row.addView(report); row.addView(close);
        add(col, row, pad * 2);
        add(col, result, pad);
        root.addView(col, new FrameLayout.LayoutParams(ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT, Gravity.CENTER));
        final android.app.Dialog d = new android.app.Dialog(activity, android.R.style.Theme_Black_NoTitleBar_Fullscreen);
        shownDialog = d;
        d.setContentView(root);
        d.setCancelable(false);
        restart.setOnClickListener(v -> { d.dismiss(); host.restartGame(); });
        close.setOnClickListener(v -> { d.dismiss(); host.quitApp(); });
        final Button[] order = {restart, report, close};
        d.setOnKeyListener((di, code, e) -> {
            boolean swap = menu.faceSwap(e);
            int confirm = swap ? KeyEvent.KEYCODE_BUTTON_B : KeyEvent.KEYCODE_BUTTON_A;
            if (code == KeyEvent.KEYCODE_VOLUME_UP || code == KeyEvent.KEYCODE_VOLUME_DOWN || code == KeyEvent.KEYCODE_VOLUME_MUTE) return false;
            if (e.getAction() != KeyEvent.ACTION_DOWN || e.getRepeatCount() > 0) return true;
            int at = 0;
            for (int i = 0; i < order.length; i++) if (order[i].isFocused()) at = i;
            if (code == KeyEvent.KEYCODE_DPAD_LEFT || code == KeyEvent.KEYCODE_DPAD_RIGHT) {
                int n = (at + (code == KeyEvent.KEYCODE_DPAD_LEFT ? -1 : 1) + order.length) % order.length;
                order[n].requestFocusFromTouch();
            } else if (code == confirm || code == KeyEvent.KEYCODE_DPAD_CENTER || code == KeyEvent.KEYCODE_ENTER) {
                order[at].performClick();
            }
            return true;
        });
        try { menu.softwareIfNeeded(d.getWindow()); } catch (Throwable ignored) {}
        SekMenu.showImmersive(d);
        restart.requestFocusFromTouch();   // the pad: Restart first, drawn with the focus ring
        if (d.getWindow() != null) {   // again once the dialog's window has the focus (as the Menu does): before that it does not stick
            final android.view.View decor = d.getWindow().getDecorView();
            final android.view.ViewTreeObserver.OnWindowFocusChangeListener[] once = {null};
            once[0] = has -> {
                if (!has) return;
                decor.getViewTreeObserver().removeOnWindowFocusChangeListener(once[0]);
                boolean any = false;
                for (Button b : order) any |= b.isFocused();
                if (!any) restart.requestFocusFromTouch();
            };
            decor.getViewTreeObserver().addOnWindowFocusChangeListener(once[0]);
        }
    }

    private static void add(LinearLayout col, View v, int top) {
        LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        lp.topMargin = top;
        lp.gravity = Gravity.CENTER_HORIZONTAL;   // the Thor shot: the title stood at the left of the wider text
        col.addView(v, lp);
    }

    private Button button(String label, View.OnClickListener l) {
        Button b = new Button(activity);
        b.setText(label);
        b.setAllCaps(false);
        b.setTextColor(Color.WHITE);
        b.setBackground(MenuRows.rowBackground(activity));
        b.setFocusable(true);
        int p = MenuRows.dp(activity, 16);
        b.setPadding(p, p / 2, p, p / 2);
        b.setOnClickListener(l);
        return b;
    }

    private void saveReport(TextView result, String record) {
        result.setText("Saving a report...");
        new Thread(() -> {
            String shown;
            try { shown = "Saved: reports/" + SekReport.write(activity, "game stopped unexpectedly: " + (record != null ? record : "no exit record")).getName(); }
            catch (Exception e) { shown = "Not saved: " + e.getMessage(); }
            final String s = shown;
            ui.post(() -> result.setText(s));
        }).start();
    }
}
