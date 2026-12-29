package com.sekirorecomp.secondscreen;

import android.app.Activity;
import android.app.Presentation;
import android.content.Context;
import android.content.SharedPreferences;
import android.hardware.display.DisplayManager;
import android.os.Build;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.util.Log;
import android.view.Display;
import android.view.View;
import android.view.Window;
import android.view.WindowManager;

import java.io.File;

/**
 * Sekiro port: the second screen (AYN Thor's lower panel and similar). our notes.
 *
 * Hooks (patch 0030, XServerDisplayActivity): attach() in onCreate, onResume() / onPause() / onDestroy(), and launchEnv()
 * just before the game's environment is handed to the launcher. Everything is off on a phone with one screen: launchEnv sets
 * nothing (the stub's reader never starts), attach shows nothing.
 *
 * The view lives in a Presentation on the first presentation display other than the game's, only while the game is on the
 * device's own screen (display 0; in DeX the game itself is on a presentation display). The window is FLAG_NOT_FOCUSABLE:
 * a touch there must never take key focus (the pad would stop reaching the game).
 *
 * Setting (app preferences "sek_second", key "on", default on): setOn() applies at once. The Menu can show it as
 * a row through available() / isOn() / setOn().
 *
 * "Hide HUD on main screen" (key "hide", default on since 0.3.0; isHide() / setHide(), live): while this screen shows live values the game
 * leaves out the same HUD parts on the main screen. The surface writes the request (drive_c/sek/second.state.hide, SecondView.parts)
 * and takes it away as soon as it does not show them; the stub does the hiding (tools/steamstub/sek_second_hide.c).
 */
public final class SecondScreen implements DisplayManager.DisplayListener {
    static final String TAG = "SekSecond";
    static final String PREFS = "sek_second", KEY_ON = "on", KEY_HIDE = "hide", KEY_ARTS = "arts";
    /** The state file in the prefix (the stub writes it through Wine's C: drive). */
    static final String WIN_PATH = "C:\\sek\\second.state";

    private static SecondScreen current;

    private final Activity activity;
    private final File driveC;
    private final DisplayManager dm;
    private final Handler ui = new Handler(Looper.getMainLooper());
    private Screen screen;
    private boolean resumed;
    private final boolean demo;

    private SecondScreen(Activity a, File driveC) {
        activity = a; this.driveC = driveC;
        dm = (DisplayManager) a.getSystemService(Context.DISPLAY_SERVICE);
        demo = new File(a.getFilesDir(), "second_demo").exists();
    }

    /** onCreate: the controller (null-safe to call the others on it). */
    public static SecondScreen attach(Activity a, File driveC) {
        SecondScreen s = new SecondScreen(a, driveC);
        if (s.dm != null) s.dm.registerDisplayListener(s, s.ui);
        current = s;
        Log.i(TAG, "second display: " + (s.target() != null ? describe(s.target()) : "none") + ", setting " + (isOn(a) ? "on" : "off"));
        return s;
    }

    public void onResume() { resumed = true; tries = 0; resumedAt = android.os.SystemClock.uptimeMillis(); update(); ui.postDelayed(topCheck, 800); }
    public void onPause() {
        long now = android.os.SystemClock.uptimeMillis();
        if (lostAt != 0) Log.i(TAG, "paused " + (now - lostAt) + " ms after losing the top");
        if (lastTake != 0 && now - lastTake < 1000) leftAt = now;   // the player was leaving (Home) and we took the top back over it: see onTop
        lostAt = 0;
        resumed = false; top = false; ui.removeCallbacks(topCheck); update();
    }

    // ---- the system's top activity ----
    // Two displays, two resumed activities, one of them on top: that one gets the pad, and only its app has the best priority. The lower
    // screen's own app (the Thor's launcher there) can come out on top after Home and back, or when Android restarts it; the pad then no longer
    // reaches the game (Thor, 2026-12-24), and our app is the first in line at a memory shortage (as in another port). While our window covers
    // the lower screen nobody uses that app, so the game's task takes the top back. With the HUD off it does so only in the first seconds after
    // the game came to the front (the player just opened it); later a touch on the lower screen's app is the player's choice.
    // At a memory shortage (all three kills on the Thor, 2026-12-22 to 12-25): Android ends the lower screen's launcher and starts it again at once, the new one
    // takes the top, and 30 to 230 ms later our app, no longer on top, is ended with the game. So with our HUD there the wait is short: just long enough for
    // onPause to come first when the player pressed Home. With the HUD off nothing tells this from the player's own touch (our notes).

    private boolean top;
    private int tries;
    private long resumedAt, lostAt, lastTake, leftAt, topAt;
    private final Runnable topCheck = this::takeTop;

    /** Patch 0054, onTopResumedActivityChanged. */
    public void onTop(boolean on) {
        top = on;
        long now = android.os.SystemClock.uptimeMillis();
        ui.removeCallbacks(topCheck);
        if (on) topAt = now;
        if (on) { if (lostAt != 0) Log.i(TAG, "on top again after " + (now - lostAt) + " ms, kill order " + adj()); lostAt = 0; return; }
        lostAt = now;
        if (topAt != 0 && now - topAt > 3000) tries = 0;   // the limit is for a quarrel within seconds; after 3 s on top it is a new case
        Log.i(TAG, "another app took the top, kill order " + adj());
        // Home: the pause comes a little after the top is lost, on a busy moment perhaps after our 40 ms; the game then comes back over it once. For the next
        // 10 s the wait is the longer one, so a second press always works.
        if (resumed) ui.postDelayed(topCheck, screen != null && (leftAt == 0 || now - leftAt > 10000) ? 40 : 400);
    }

    /** Our process's oom_score_adj: 0 = the top app, taken last at a memory shortage. */
    private static String adj() {
        try (java.io.BufferedReader r = new java.io.BufferedReader(new java.io.FileReader("/proc/self/oom_score_adj"))) { return r.readLine(); }
        catch (java.io.IOException e) { return "?"; }
    }

    private void takeTop() {
        if (top || !resumed || Build.VERSION.SDK_INT < 29) return;
        if (activity.isFinishing()) return;   // our own leaving: the Menu's restart, the launcher after a lost GPU, GameWatch's close
        if (screen == null && (target() == null || android.os.SystemClock.uptimeMillis() - resumedAt > 6000)) return;
        if (++tries > 4) {   // under our window nobody can use that app: keep trying, but slowly; without it, it may be the player's choice
            if (tries == 5) Log.w(TAG, "another app keeps the top, kill order " + adj() + (screen != null ? ": tried again every 5 s" : ": left alone until the game is opened again"));
            if (screen == null) return;
        }
        lastTake = android.os.SystemClock.uptimeMillis();
        try {
            // our own task's moveToFront: back within 14 and 26 ms on the Thor, without a pause (test app, 12-25). ActivityManager.moveTaskToFront, used up to 0.2.2,
            // does nothing there: the task is the front one of its display already. Starting the activity again works too, but pauses it, and that pauses the game
            android.app.ActivityManager.AppTask own = null;
            for (android.app.ActivityManager.AppTask t : ((android.app.ActivityManager) activity.getSystemService(Context.ACTIVITY_SERVICE)).getAppTasks()) {
                android.app.ActivityManager.RecentTaskInfo i = t.getTaskInfo();
                if (i != null && (Build.VERSION.SDK_INT >= 29 ? i.taskId : i.id) == activity.getTaskId()) own = t;   // taskId: from Android 10 on
            }
            if (own == null) { Log.w(TAG, "top: our own task is not listed"); return; }
            own.moveToFront();
            if (tries <= 4) Log.i(TAG, "the lower screen's app was on top: asked for it back (" + tries + ")");
        } catch (RuntimeException e) { Log.w(TAG, "top: " + e); return; }
        ui.postDelayed(topCheck, tries > 4 ? 5000 : 1500);
    }
    public void onDestroy() {
        resumed = false; update();
        if (dm != null) dm.unregisterDisplayListener(this);
        if (current == this) current = null;
    }

    /** Before the launch: SEK_SECOND for the stub when a second display exists. With the setting off the reader is there but
     *  idle (mark()), so turning it on in play shows the values within a second. One screen: no reader at all. Never overrides a
     *  value already in the environment (tests). */
    public static void launchEnv(Activity a, com.winlator.cmod.core.EnvVars env, File driveC) {
        if (env == null) return;
        String have = env.get("SEK_SECOND");
        if (have != null && !have.isEmpty()) { Log.i(TAG, "SEK_SECOND kept from the environment: " + have); return; }
        boolean test = new File(a.getFilesDir(), "second_test").exists();
        if (target(a) == null && !test) { Log.i(TAG, "one screen: the second-screen reader stays off"); return; }
        if (driveC != null) new File(driveC, "sek").mkdirs();
        if (driveC != null) new File(driveC, "sek/second.state").delete();   // a new game process starts a new file
        if (driveC != null) hideFile(driveC).delete();   // a request left by a killed app: never at a start
        mark(driveC, isOn(a));
        env.put("SEK_SECOND", WIN_PATH);
        Log.i(TAG, "SEK_SECOND=" + WIN_PATH + (test ? " (second_test: no second display)" : ""));
        if (!isOn(a)) { Log.i(TAG, "setting off: the reader waits, idle"); return; }
        SecondArt.prepare(a, driveC);   // the game's art, once (background; the stub's step runs in this game start)
    }

    // ---- setting ----

    // Defaults: with a second screen all three are on. A switch the player has set is stored and stays; without a second screen
    // none of them does anything (no reader, no surface, no Menu tab), so nothing changes there.
    public static boolean available(Activity a) { return target(a) != null; }
    public static boolean isOn(Context c) { return c.getSharedPreferences(PREFS, Context.MODE_PRIVATE).getBoolean(KEY_ON, true); }
    public static void setOn(Context c, boolean on) {
        c.getSharedPreferences(PREFS, Context.MODE_PRIVATE).edit().putBoolean(KEY_ON, on).apply();
        Log.i(TAG, "setting " + (on ? "on" : "off"));
        SecondScreen s = current;
        if (s != null) { mark(s.driveC, on); s.ui.post(s::update); }
    }

    public static boolean isHide(Context c) { return c.getSharedPreferences(PREFS, Context.MODE_PRIVATE).getBoolean(KEY_HIDE, true); }
    /** Live: the surface sees it at its next look (100 ms), the game a third of a second later. */
    public static void setHide(Context c, boolean on) {
        c.getSharedPreferences(PREFS, Context.MODE_PRIVATE).edit().putBoolean(KEY_HIDE, on).apply();
        Log.i(TAG, "hide HUD on main screen " + (on ? "on" : "off"));
    }

    /** "Combat art and ninjutsu" on this screen (default on since 0.3.0), live; with "Hide HUD on main screen" on, their two tiles go there as well. */
    public static boolean isArts(Context c) { return c.getSharedPreferences(PREFS, Context.MODE_PRIVATE).getBoolean(KEY_ARTS, true); }
    public static void setArts(Context c, boolean on) {
        c.getSharedPreferences(PREFS, Context.MODE_PRIVATE).edit().putBoolean(KEY_ARTS, on).apply();
        Log.i(TAG, "combat art and ninjutsu " + (on ? "on" : "off"));
    }
    static File hideFile(File driveC) { return new File(driveC, "sek/second.state.hide"); }

    /** The reader's live switch: while drive_c/sek/second.state.off exists it reads nothing (a look at that file once a second). */
    private static void mark(File driveC, boolean on) {
        if (driveC == null) return;
        File f = new File(driveC, "sek/second.state.off");
        try { if (on) f.delete(); else f.createNewFile(); } catch (Exception e) { Log.w(TAG, "off mark: " + e); }
    }

    // ---- display choice ----

    private Display target() { return target(activity); }

    /** The first presentation display other than the game's, only while the game is on display 0. */
    static Display target(Activity a) {
        DisplayManager dm = (DisplayManager) a.getSystemService(Context.DISPLAY_SERVICE);
        if (dm == null) return null;
        Display own;
        try { own = Build.VERSION.SDK_INT >= 30 ? a.getDisplay() : a.getWindowManager().getDefaultDisplay(); }
        catch (Exception e) { own = null; }
        int ownId = own != null ? own.getDisplayId() : Display.DEFAULT_DISPLAY;
        if (ownId != Display.DEFAULT_DISPLAY) return null;
        for (Display d : dm.getDisplays(DisplayManager.DISPLAY_CATEGORY_PRESENTATION))
            if (d.getDisplayId() != ownId && d.getState() != Display.STATE_OFF) return d;
        return null;
    }

    static String describe(Display d) {
        return "display " + d.getDisplayId() + " \"" + d.getName() + "\" " + d.getMode().getPhysicalWidth() + "x" + d.getMode().getPhysicalHeight();
    }

    @Override public void onDisplayAdded(int id) { update(); }
    @Override public void onDisplayRemoved(int id) { update(); }
    @Override public void onDisplayChanged(int id) { update(); }

    private void update() {
        Display d = resumed && isOn(activity) ? target() : null;
        if (screen != null && (d == null || screen.getDisplay().getDisplayId() != d.getDisplayId())) {
            try { screen.dismiss(); } catch (Exception ignored) {}
            screen = null;
            Log.i(TAG, "dismissed");
        }
        if (d != null && screen == null) {
            File state = driveC != null ? new File(driveC, "sek/second.state") : null;
            Screen s = new Screen(activity, d, new SecondSurface(activity, d.getRotation(), state, new File(activity.getFilesDir(), "second_preview.png"), demo));
            try {
                s.show();
                screen = s;
                Log.i(TAG, "shown on " + describe(d) + (demo ? " (demo)" : ""));
            } catch (WindowManager.InvalidDisplayException | IllegalStateException e) {
                Log.w(TAG, "show failed: " + e);
            }
        }
    }

    /** The lower screen's window: never focusable, full screen, the display's own mode up to 60 Hz. */
    static final class Screen extends Presentation {
        private final View content;

        Screen(Activity owner, Display d, View content) { super(owner, d); this.content = content; }

        @Override protected void onCreate(Bundle b) {
            super.onCreate(b);
            Window w = getWindow();
            if (w != null) {
                w.addFlags(WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE | WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON
                        | WindowManager.LayoutParams.FLAG_LAYOUT_IN_SCREEN | WindowManager.LayoutParams.FLAG_FULLSCREEN);
                w.getDecorView().setSystemUiVisibility(View.SYSTEM_UI_FLAG_FULLSCREEN | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION
                        | View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN
                        | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION);
                WindowManager.LayoutParams lp = w.getAttributes();
                Display d = getDisplay();
                Display.Mode best = null;
                for (Display.Mode m : d.getSupportedModes()) {
                    if (m.getPhysicalWidth() != d.getMode().getPhysicalWidth() || m.getRefreshRate() > 61f) continue;
                    if (best == null || m.getRefreshRate() > best.getRefreshRate()) best = m;
                }
                if (best != null) { lp.preferredDisplayModeId = best.getModeId(); w.setAttributes(lp); }
            }
            setContentView(content);
        }
    }
}
