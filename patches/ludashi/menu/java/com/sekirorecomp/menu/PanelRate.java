package com.sekirorecomp.menu;

import android.app.Activity;
import android.app.Application;
import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;
import android.content.IntentFilter;
import android.graphics.Bitmap;
import android.hardware.display.DisplayManager;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.os.PowerManager;
import android.os.SystemClock;
import android.util.Log;
import android.view.Display;
import android.view.PixelCopy;
import android.view.SurfaceView;
import android.view.WindowManager;

import java.io.File;

/**
 * The 120 Hz guard in the app (our design, our notes, 2026-12-24): the Android layer of
 * PanelRules. It sets the game window's preferredDisplayModeId (120 by name while playing at the 40 cap, 60 by name otherwise),
 * reads the display's active mode back, and feeds the lifecycle, screen, first picture and game end to the rules.
 * Off unless files/sek/panel120 exists (test builds; nothing in the Menu until the phone test has passed).
 * It never changes a system setting: if Android keeps 60 (our peak rate), the rules log "refused" and the app stays at 60.
 */
public final class PanelRate implements PanelRules.Out {
    static final String TAG = "SekiroRecomp";
    static final long TICK_MS = 250, PICTURE_POLL_MS = 1000;
    static final long STOP_WAIT_MS = 2000;   // after the stop, the poll stays until 60 is confirmed, this long at most

    private static PanelRate current;   // UI thread only

    private final Activity activity;
    private final Handler ui = new Handler(Looper.getMainLooper());
    private final PanelRules rules = new PanelRules(this);
    private final File dir, badFile, askedFile;
    private Display.Mode mode60, mode120;
    private boolean stopped, finished, pictureSeen;   // stopped: no more events; finished: listeners gone
    private long stoppedAt;
    private int litInRow;
    private final Bitmap sample = Bitmap.createBitmap(96, 54, Bitmap.Config.ARGB_8888);
    private Application.ActivityLifecycleCallbacks life;
    private BroadcastReceiver screenRx;
    private DisplayManager.DisplayListener displayRx;

    /** From SekMenuLaunch, once the frame cap in effect is known (the container's DXVK_FRAME_RATE, else the Menu's). Any thread. */
    public static void launched(Activity a, String capValue) {
        if (a == null) return;
        if (!new File(a.getFilesDir(), "sek/panel120").isFile()) { clearOwnAsked(a); return; }   // off: nothing registered, no mode named
        int cap;
        try { cap = Integer.parseInt(capValue == null ? "" : capValue.trim()); } catch (NumberFormatException e) { cap = 0; }
        final int c = cap;
        a.runOnUiThread(() -> {
            if (current != null) current.stop("a new launch");
            current = new PanelRate(a);
            current.begin(c);
        });
    }

    /** Guard off: an asked file of this boot is ours from an earlier start (an app killed at 120); with the panel at 60 it is
     *  removed, so a phone restart days later does not lock the option off (our review). Another boot's file stays. */
    private static void clearOwnAsked(Activity a) {
        File f = new File(a.getFilesDir(), "sek/panel120_asked");
        if (!f.isFile()) return;
        try {
            Display d = ((WindowManager) a.getSystemService(Context.WINDOW_SERVICE)).getDefaultDisplay();
            if (SafeWrite.readText(f).trim().equals(bootId()) && hz(d) <= 61 && f.delete()) say("asked file of this boot removed (guard off, panel at 60)");
        } catch (Exception ignored) {}
    }

    /** From GameWatch: sekiro.exe has gone. Any thread. */
    static void gameEnded() {
        new Handler(Looper.getMainLooper()).post(() -> { if (current != null) current.rules.gameEnded(now()); });
    }

    /** From the activity (0068): onUserLeaveHint (Home, recents) and picture-in-picture, before anything else there. UI thread. */
    public static void leaving(Activity a, String why) {
        if (current != null && current.activity == a) current.rules.paused(now(), why);
    }

    private PanelRate(Activity a) {
        activity = a;
        dir = new File(a.getFilesDir(), "sek");
        badFile = new File(dir, "panel120_bad"); askedFile = new File(dir, "panel120_asked");
    }

    private static long now() { return SystemClock.elapsedRealtime(); }   // counts while the phone sleeps

    private Display display() {
        return ((WindowManager) activity.getSystemService(Context.WINDOW_SERVICE)).getDefaultDisplay();
    }

    private void begin(int cap) {
        Display d = display();
        Display.Mode cur = d.getMode();
        for (Display.Mode m : d.getSupportedModes()) {
            if (m.getPhysicalWidth() != cur.getPhysicalWidth() || m.getPhysicalHeight() != cur.getPhysicalHeight()) continue;
            if (Math.abs(m.getRefreshRate() - 60f) < 1.5f) mode60 = m;
            if (Math.abs(m.getRefreshRate() - 120f) < 1.5f) mode120 = m;
        }
        String asked = null;
        try { if (askedFile.isFile()) asked = SafeWrite.readText(askedFile).trim(); } catch (Exception ignored) {}
        rules.screen(now(), screenOn(), "screen " + (screenOn() ? "on" : "off"));
        boolean resumed = activity.hasWindowFocus();
        try {
            if (activity instanceof androidx.lifecycle.LifecycleOwner)
                resumed = ((androidx.lifecycle.LifecycleOwner) activity).getLifecycle().getCurrentState()
                    .isAtLeast(androidx.lifecycle.Lifecycle.State.RESUMED);
        } catch (Throwable ignored) {}
        boolean upper = d.getDisplayId() == Display.DEFAULT_DISPLAY;
        if (!upper) say("the game's window is on display " + d.getDisplayId() + ", not the main screen: never asks for 120");
        rules.start(now(), true, badFile.isFile(), asked, bootId(), cap, upper && mode120 != null && mode60 != null);
        rules.mode(now(), hz(d));
        if (resumed) rules.resumed(now());
        listen();
        ui.post(this::tick);
        ui.postDelayed(this::lookForPicture, PICTURE_POLL_MS);
    }

    private void listen() {
        life = new Application.ActivityLifecycleCallbacks() {
            @Override public void onActivityPrePaused(Activity a) { if (a == activity && !stopped) rules.paused(now(), "pause"); }   // API 29+: earlier
            @Override public void onActivityPaused(Activity a)    { if (a == activity && !stopped) rules.paused(now(), "pause"); }
            @Override public void onActivityResumed(Activity a)   { if (a == activity && !stopped) rules.resumed(now()); }
            @Override public void onActivityDestroyed(Activity a) { if (a == activity) stop("destroy"); }
            @Override public void onActivityCreated(Activity a, Bundle b) {}
            @Override public void onActivityStarted(Activity a) {}
            @Override public void onActivityStopped(Activity a) {}
            @Override public void onActivitySaveInstanceState(Activity a, Bundle b) {}
        };
        activity.getApplication().registerActivityLifecycleCallbacks(life);
        screenRx = new BroadcastReceiver() {
            @Override public void onReceive(Context c, Intent i) {
                if (stopped) return;
                boolean off = Intent.ACTION_SCREEN_OFF.equals(i.getAction());
                rules.screen(now(), !off && screenOn(), off ? "screen off" : "screen on");
            }
        };
        IntentFilter f = new IntentFilter(Intent.ACTION_SCREEN_OFF);
        f.addAction(Intent.ACTION_SCREEN_ON);
        activity.registerReceiver(screenRx, f);
        displayRx = new DisplayManager.DisplayListener() {
            @Override public void onDisplayChanged(int id) {
                if (id != Display.DEFAULT_DISPLAY || finished) return;
                long t = now();
                rules.mode(t, hz(display()));
                if (!stopped) rules.screen(t, screenOn(), "display state " + display().getState());
            }
            @Override public void onDisplayAdded(int id) {}
            @Override public void onDisplayRemoved(int id) {}
        };
        ((DisplayManager) activity.getSystemService(Context.DISPLAY_SERVICE)).registerDisplayListener(displayRx, ui);
    }

    /** Names 60 (if 120 was asked) at once; the mode is still read until 60 is confirmed (the asked file then goes), 2 s at most. */
    private void stop(String why) {
        if (stopped) return;
        rules.destroyed(now());
        stopped = true; stoppedAt = now();
        try { activity.getApplication().unregisterActivityLifecycleCallbacks(life); } catch (Exception ignored) {}
        try { activity.unregisterReceiver(screenRx); } catch (Exception ignored) {}
        if (current == this) current = null;
        say("guard stopped (" + why + ")" + (rules.waiting60() ? ": waiting for 60" : ""));
        if (!rules.waiting60()) finish();
    }

    private void finish() {
        if (finished) return;
        finished = true;
        try { ((DisplayManager) activity.getSystemService(Context.DISPLAY_SERVICE)).unregisterDisplayListener(displayRx); } catch (Exception ignored) {}
    }

    private void tick() {
        if (finished) return;
        long t = now();
        rules.mode(t, hz(display()));
        if (!stopped) rules.screen(t, screenOn(), "poll");   // a late onPause does not delay the drop (our review)
        rules.tick(t);
        if (stopped && (!rules.waiting60() || t - stoppedAt >= STOP_WAIT_MS)) {
            if (rules.waiting60()) say("60 not confirmed " + STOP_WAIT_MS + " ms after the stop: the asked file stays");
            finish(); return;
        }
        ui.postDelayed(this::tick, TICK_MS);
    }

    /** The game's first real picture: two lit samples in a row (LoadingCover's test), as the cover may be off. */
    private void lookForPicture() {
        if (stopped || pictureSeen) return;
        SurfaceView sv = LoadingCover.surface(activity.getWindow().getDecorView());
        if (sv == null || sv.getHolder().getSurface() == null || !sv.getHolder().getSurface().isValid()) {
            ui.postDelayed(this::lookForPicture, PICTURE_POLL_MS); return;
        }
        try {
            PixelCopy.request(sv, sample, result -> {
                if (stopped || pictureSeen) return;
                litInRow = result == PixelCopy.SUCCESS && LoadingCover.lit(sample) ? litInRow + 1 : 0;
                if (litInRow >= 2) { pictureSeen = true; say("first game picture"); rules.firstPicture(now()); return; }
                ui.postDelayed(this::lookForPicture, PICTURE_POLL_MS);
            }, ui);
        } catch (RuntimeException e) {
            ui.postDelayed(this::lookForPicture, PICTURE_POLL_MS);
        }
    }

    private boolean screenOn() {
        PowerManager pm = (PowerManager) activity.getSystemService(Context.POWER_SERVICE);
        return display().getState() == Display.STATE_ON && pm != null && pm.isInteractive();
    }

    private static int hz(Display d) { return Math.round(d.getMode().getRefreshRate()); }

    private void setMode(Display.Mode m) {
        if (m == null || finished) return;
        try {
            WindowManager.LayoutParams lp = activity.getWindow().getAttributes();
            lp.preferredDisplayModeId = m.getModeId();
            activity.getWindow().setAttributes(lp);
        } catch (RuntimeException e) { say("mode not set: " + e); }
    }

    private static String bootId() {
        try { return SafeWrite.readText(new File("/proc/sys/kernel/random/boot_id")).trim(); } catch (Exception e) { return "unknown"; }
    }

    private static void say(String s) {
        Log.i(TAG, "panel: " + s);
        try { com.sekirorecomp.app.SekLog.i("panel: " + s); } catch (Throwable ignored) {}
    }

    // ---- PanelRules.Out ----
    @Override public void ask120(String why) { setMode(mode120); }
    @Override public void name60(String why) { setMode(mode60); }
    @Override public void log(String line)   { say(line); }
    @Override public void writeAsked() {
        try { dir.mkdirs(); SafeWrite.write(askedFile, bootId() + "\n"); } catch (Exception e) { say("asked file not written: " + e); }
    }
    @Override public void clearAsked() { if (askedFile.isFile() && !askedFile.delete()) say("asked file not removed"); }
    @Override public void writeBad() {
        try { dir.mkdirs(); SafeWrite.write(badFile, "60 not confirmed or the phone restarted while holding 120 Hz\n"); }
        catch (Exception e) { say("bad file not written: " + e); }
    }
}
