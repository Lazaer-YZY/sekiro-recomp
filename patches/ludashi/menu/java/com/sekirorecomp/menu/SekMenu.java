package com.sekirorecomp.menu;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.Context;
import android.content.Intent;
import android.content.SharedPreferences;
import android.graphics.Color;
import android.graphics.drawable.GradientDrawable;
import android.net.Uri;
import android.os.Handler;
import android.os.Looper;
import android.util.Log;
import android.view.Gravity;
import android.view.KeyEvent;
import android.view.View;
import android.view.ViewGroup;
import android.widget.Button;
import android.widget.FrameLayout;
import android.widget.TextView;

import java.io.File;

/**
 * Sekiro port (Menu): the in-game Menu's entry points, for the game's activity (our hooks):
 *   menu = SekMenu.attach(activity, host)   end of onCreate (adds the on-screen Menu bubble);
 *   menu.open()                             Back, the pad's Mode button, ui_action=open-menu;
 *   menu.onKey(event)                       first in dispatchKeyEvent (Select+Start opens the Menu);
 *   SekMenu.cpuDrawn(activity)              before setContentView: false = turn the window's acceleration on.
 * Standard: our notes 02 (Menu) and 03 (app shell); design: our notes.
 * While the Menu is open the game is paused (its Wine processes stopped) and held pad input released.
 */
public final class SekMenu {
    /** What the game's activity provides. */
    public interface Host {
        /** Stops (true) or continues (false) the game's processes. */
        void setPaused(boolean paused);
        boolean isPaused();
        /** Releases every held pad key and axis to the game. */
        void releaseInput();
        /** Restarts the game with the same shortcut (the Menu's "Apply and restart", Game -> Restart game). */
        void restartGame();
        /** Quits the app: notification off, out of Recents, the game killed (03 §3). */
        void quitApp();
        /** Winlator's own drawer (keyboard, input controls, task manager). */
        void openDrawer();
        /** The folder of the player's exe (read-only: the app never writes there); null when not known. */
        File gameDir();
        /** The folder the game runs from, with our stub and steam_stub.ini (the app's C:\sek\game); null = not set up. */
        default File launchDir() { return null; }
        /** The Wine prefix's drive_c. */
        File prefixDriveC();
        /** The game process runs (so next-start settings need a restart). */
        boolean gameRunning();
        /** The app's FPS counter (live). */
        default void setFpsCounter(boolean on) {}
    }

    static final String TAG = MenuSettings.TAG;
    static final String PREFS = "sekmenu";
    static final String PAD_FACE = "pad_face";          // swapped | reported (FaceButtonCheck)
    static final String MENU_BUTTON = "menu_button";    // slides | hidden

    final Activity activity;
    final Host host;
    final SharedPreferences prefs;
    private final Handler main = new Handler(Looper.getMainLooper());
    private MenuDialog dialog;
    private TextView bubble, pausedChip;
    View bubble() { return bubble; }   // GameOnTop
    private boolean pausedByMenu, userPaused;
    int reopenTab = -1;                   // the tab the next open() shows (back from the layout editor), else the first
    private int comboFirst = -1;          // the first key of Select+Start, while it is held
    private boolean swallowComboUp;

    private SekMenu(Activity activity, Host host) {
        this.activity = activity;
        this.host = host;
        this.prefs = activity.getSharedPreferences(PREFS, Context.MODE_PRIVATE);
    }

    public static SekMenu attach(Activity activity, Host host) {
        SekMenu m = new SekMenu(activity, host);
        try {
            m.addBubble();
        } catch (Throwable t) {
            Log.e(TAG, "Menu bubble not added", t);
        }
        try {
            GameWatch.start(activity, m);   // ends the app (or shows "stopped unexpectedly") when sekiro.exe has gone; off unless switched on
            BuildNote.start(activity);      // a small line while the game's code is not wholly rebuilt
            GameOnTop.start(activity, m);   // the game's picture above our window while nothing of ours shows; off unless switched on
        } catch (Throwable t) {
            Log.w(TAG, "game watch not started: " + t);
        }
        Log.i(TAG, "Menu attached; GPU " + GpuClass.get().why() + "; menus drawn by the " + (cpuDrawn(activity) ? "CPU" : "GPU"));
        try {
            // the FPS counter row is the app's own overlay (the host's HUD); Off leaves the app's setting as it is
            if (MenuSettings.load(activity).on(MenuSettings.FPS_COUNTER)) host.setFpsCounter(true);
        } catch (Throwable t) {
            Log.w(TAG, "FPS counter not set: " + t);
        }
        return m;
    }

    /** The FPS counter (Winlator's FrameRating) came, went or moved: its lower edge in pixels, 0 = not shown. The build note goes below it. */
    public static void counterBottom(int px) { BuildNote.below = px; BuildNote.refresh(); }

    /** CPU-drawn menus (03 §2): Auto on Adreno 7xx; the activity keeps its window unaccelerated when true. */
    public static boolean cpuDrawn(Context c) {
        try {
            MenuSettings s = MenuSettings.load(c);
            String v = s.get(MenuSettings.UI_SOFTWARE);
            return v.equals("auto") ? MenuPresets.uiSoftwareAuto(GpuClass.get()) : v.equals("1");
        } catch (Throwable t) {
            return false;
        }
    }

    /** The window's acceleration is off (the manifest's flag, not turned on in onCreate). */
    boolean windowSoftware() {
        return (activity.getWindow().getAttributes().flags & android.view.WindowManager.LayoutParams.FLAG_HARDWARE_ACCELERATED) == 0;
    }

    boolean faceSwap() { return "swapped".equals(prefs.getString(PAD_FACE, "")); }

    /** The order for this key's pad: the pad's own when it tells it (the Thor's, both modes), else the check's. */
    boolean faceSwap(KeyEvent e) {
        int k = FaceButtonCheck.knownOrder(e.getDevice());
        return k >= 0 ? k == 1 : faceSwap();
    }

    /** The face-button order changed: the running game's pad reads it again (the Controls module, when built in). */
    void controlsChanged() {
        try {
            Object c = Class.forName("com.sekirorecomp.controls.SekControls").getMethod("current").invoke(null);
            if (c != null) { java.lang.reflect.Method r = c.getClass().getDeclaredMethod("reload"); r.setAccessible(true); r.invoke(c); }
        } catch (Throwable t) {
            Log.w(TAG, "controls not reloaded: " + t);
        }
    }

    /** The first press of a pad whose order is unknown: the check, once (02 §6.1), with the game's input released. */
    private void offerFaceCheck() {
        prefs.edit().putBoolean(FaceButtonCheck.ASKED, true).apply();
        try {
            host.releaseInput();
            FaceButtonCheck.show(this, () -> {});
            Log.i(TAG, "Controller check offered at the first press of an unknown pad");
        } catch (Throwable t) {
            Log.e(TAG, "Controller check not shown", t);
        }
    }

    public boolean isOpen() { return dialog != null && dialog.isShowing(); }

    /** Opens the Menu (no-op while open). */
    public void open() {
        if (isOpen() || activity.isFinishing()) return;
        try {
            host.releaseInput();
            if (!host.isPaused()) { host.setPaused(true); pausedByMenu = true; }
            hideChip();
            dialog = new MenuDialog(this);
            dialog.show();
        } catch (Throwable t) {
            Log.e(TAG, "Menu not opened", t);
            closed();
        }
    }

    /** The Menu closed: the game continues unless the player paused it. */
    void closed() {
        dialog = null;
        comboFirst = -1;          // the combo's key-ups went to the Menu's window
        swallowComboUp = false;
        if (userPaused) showChip();
        else if (pausedByMenu) host.setPaused(false);
        pausedByMenu = false;
        immersive(activity);
        showBubble();
    }

    /** The Menu's Pause / Resume. */
    void togglePause() {
        userPaused = !userPaused;
        if (userPaused) { host.releaseInput(); if (!host.isPaused()) { host.setPaused(true); pausedByMenu = true; } }
    }

    boolean userPaused() { return userPaused; }

    /** A web page, opened as any link is on this phone (its default browser), as its own task: the game stays paused with the Menu open
     *  behind it, and nothing is applied. No selector for "the browser": makeMainSelectorActivity gives an intent for any app with a
     *  launcher icon, and as a selector it opened the Gallery on the S10 (2026-12-29). */
    void openPage(String url) {
        try {
            activity.startActivity(new Intent(Intent.ACTION_VIEW, Uri.parse(url)).addCategory(Intent.CATEGORY_BROWSABLE)
                .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK));
        } catch (Exception e) {
            Log.w(TAG, "page not opened: " + e);
            android.widget.Toast.makeText(activity, "No browser: " + url, android.widget.Toast.LENGTH_LONG).show();
        }
    }

    /**
     * Keys before the game sees them. Select+Start (either order) opens the Menu: the first key already reached the game,
     * so all input is released to it; the second key's down and up are swallowed (02 §6.5).
     */
    public boolean onKey(KeyEvent e) {
        if (isOpen()) return false;
        if (FaceButtonCheck.wanted(this, e)) { main.post(this::offerFaceCheck); return true; }
        int code = e.getKeyCode();
        // while the player's pause holds the game, its pad keys are dropped (02 §6.7): queued, they would reach the game
        // as stale presses when it runs again; Mode (opens the Menu) and system keys (volume, Back) go on as usual
        boolean held = userPaused && code != KeyEvent.KEYCODE_BUTTON_MODE && (KeyEvent.isGamepadButton(code)
            || (e.getSource() & (android.view.InputDevice.SOURCE_GAMEPAD | android.view.InputDevice.SOURCE_JOYSTICK)) != 0);
        boolean combo = code == KeyEvent.KEYCODE_BUTTON_SELECT || code == KeyEvent.KEYCODE_BUTTON_START;
        if (!combo) return held;
        if (e.getAction() == KeyEvent.ACTION_DOWN) {
            if (comboFirst >= 0 && comboFirst != code && e.getRepeatCount() == 0) {
                comboFirst = -1;
                swallowComboUp = true;
                open();
                return true;
            }
            if (comboFirst < 0) comboFirst = code;
            return held || (swallowComboUp && e.getRepeatCount() > 0);
        }
        if (e.getAction() == KeyEvent.ACTION_UP) {
            if (comboFirst == code) comboFirst = -1;
            if (swallowComboUp) { if (comboFirst < 0) swallowComboUp = false; return true; }
        }
        return held;
    }

    // ---- the on-screen Menu bubble (02 §2): top centre, slides into a small tab after 4 s ----

    private final Runnable slide = this::slideAway;

    private void slideAway() {
        if (bubble != null && bubble.getVisibility() == View.VISIBLE)
            bubble.animate().translationY(-(bubble.getHeight() - MenuRows.dp(activity, 6))).setDuration(250).start();
    }

    private void addBubble() {
        bubble = MenuRows.text(activity, "Menu", 14, Color.WHITE);
        int p = MenuRows.dp(activity, 6);
        bubble.setPadding(p * 3, p, p * 3, p);
        GradientDrawable bg = new GradientDrawable();
        bg.setColor(0xB0202124);
        bg.setStroke(Math.max(1, MenuRows.dp(activity, 1)), 0x66E8B04A);
        bg.setCornerRadii(new float[] {0, 0, 0, 0, p * 2, p * 2, p * 2, p * 2});
        bubble.setBackground(bg);
        bubble.setFocusable(false);
        bubble.setOnClickListener(v -> {
            if (bubble.getTranslationY() < 0) { showBubble(); return; } // first tap on the tab brings it back
            open();
        });
        FrameLayout.LayoutParams lp = new FrameLayout.LayoutParams(ViewGroup.LayoutParams.WRAP_CONTENT,
            ViewGroup.LayoutParams.WRAP_CONTENT, Gravity.TOP | Gravity.CENTER_HORIZONTAL);
        activity.addContentView(bubble, lp);
        showBubble();
    }

    void showBubble() {
        if (bubble == null) return;
        boolean hidden = "hidden".equals(prefs.getString(MENU_BUTTON, "slides"));
        bubble.setVisibility(hidden ? View.GONE : View.VISIBLE);
        bubble.bringToFront();
        bubble.animate().cancel();
        bubble.setTranslationY(0);
        main.removeCallbacks(slide);
        if (!hidden) main.postDelayed(slide, 4000);
    }

    private void showChip() {
        if (pausedChip == null) {
            pausedChip = MenuRows.text(activity, "Paused · tap to play", 16, 0xFF202124);
            int p = MenuRows.dp(activity, 10);
            pausedChip.setPadding(p * 2, p, p * 2, p);
            GradientDrawable bg = new GradientDrawable();
            bg.setColor(0xFFFFB300);
            bg.setCornerRadius(p * 2);
            pausedChip.setBackground(bg);
            pausedChip.setOnClickListener(v -> { userPaused = false; hideChip(); host.setPaused(false); });
            activity.addContentView(pausedChip, new FrameLayout.LayoutParams(ViewGroup.LayoutParams.WRAP_CONTENT,
                ViewGroup.LayoutParams.WRAP_CONTENT, Gravity.CENTER));
        }
        pausedChip.setVisibility(View.VISIBLE);
        pausedChip.bringToFront();
    }

    private void hideChip() { if (pausedChip != null) pausedChip.setVisibility(View.GONE); }

    // ---- shared by every dialog (02 §6.6, 03 §5) ----

    /** The game's full screen again (after every dialog). */
    static void immersive(Activity a) {
        try {
            a.getWindow().getDecorView().setSystemUiVisibility(IMMERSIVE);
        } catch (Throwable ignored) {}
    }

    static final int IMMERSIVE = View.SYSTEM_UI_FLAG_FULLSCREEN | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION
        | View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY | View.SYSTEM_UI_FLAG_LAYOUT_STABLE
        | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN;

    /** Shows a dialog without bringing the system bars back: the window is not focusable while it is added, so it takes
     *  the immersive flags before the bars can show, then it takes focus (and the pad) as usual. */
    static void showImmersive(android.app.Dialog d) {
        android.view.Window w = d.getWindow();
        if (w == null) { d.show(); return; }
        w.setFlags(android.view.WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE, android.view.WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE);
        d.show();
        try { w.getDecorView().setSystemUiVisibility(IMMERSIVE); } catch (Throwable ignored) {}
        w.clearFlags(android.view.WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE);
    }

    /** A yes/no dialog that takes the Menu's keys: X (by position) presses the positive button, Circle cancels, each
     *  only on its first ACTION_DOWN; the immersive mode comes back when it closes. */
    AlertDialog confirm(String title, String text, String yes, Runnable onYes) {
        AlertDialog d = new AlertDialog.Builder(activity, android.R.style.Theme_DeviceDefault_Dialog_Alert)
            .setTitle(title).setMessage(text)
            .setPositiveButton(yes, (di, w) -> onYes.run())
            .setNegativeButton("Cancel", null)
            .create();
        padConfirm(d);
        showImmersive(d);
        Button b = d.getButton(AlertDialog.BUTTON_POSITIVE);
        if (b != null) { b.setFocusableInTouchMode(true); b.requestFocus(); }
        return d;
    }

    void padConfirm(AlertDialog d) {
        d.setOnKeyListener((di, code, e) -> {
            final boolean swap = faceSwap(e);
            final int confirmKey = swap ? KeyEvent.KEYCODE_BUTTON_B : KeyEvent.KEYCODE_BUTTON_A;
            final int backKey = swap ? KeyEvent.KEYCODE_BUTTON_A : KeyEvent.KEYCODE_BUTTON_B;
            if (code != confirmKey && code != backKey) return false;
            if (e.getAction() == KeyEvent.ACTION_DOWN && e.getRepeatCount() == 0) {
                if (code == confirmKey) { Button b = d.getButton(AlertDialog.BUTTON_POSITIVE); if (b != null) b.performClick(); }
                else d.cancel();
            }
            return true;   // the matching ACTION_UP too
        });
        d.setOnDismissListener(x -> immersive(activity));
        softwareIfNeeded(d.getWindow());
    }

    /** On a GPU-drawn window, a dialog keeps a software layer while CPU-drawn menus are on (03 §2). */
    void softwareIfNeeded(android.view.Window w) {
        if (w != null && cpuDrawn(activity) && !windowSoftware()) w.getDecorView().setLayerType(View.LAYER_TYPE_SOFTWARE, null);
    }
}
