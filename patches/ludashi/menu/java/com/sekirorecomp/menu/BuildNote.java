package com.sekirorecomp.menu;

import android.app.Activity;
import android.os.Handler;
import android.os.Looper;
import android.util.Log;
import android.view.DisplayCutout;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.widget.FrameLayout;
import android.widget.TextView;

/**
 * Sekiro port (2027-01-01, our wish): one small line at the top right while the game's code is not wholly rebuilt, so that players know why the
 * game can still be slower and that the rest goes on after they quit. Above the touch controls (they begin about 35 dp below the edge), left of a camera
 * hole. Takes no touches. With a pad it is drawn above the game in a surface of its own (GameOnTop), so it does not keep the game's picture below our window.
 * The build writes its state to files/sek/aot_build.ini; during play it stands still, so a look every 10 s is enough. Off: Menu > Game.
 */
final class BuildNote {
    static final long LOOK_MS = 10000, FIRST_MS = 4000;
    private static volatile BuildNote current;
    static volatile int below;        // the FPS counter's lower edge (it has the corner), 0 = no counter

    private final Activity activity;
    private final Handler ui = new Handler(Looper.getMainLooper());
    private TextView view;
    private String text = "";

    private BuildNote(Activity a) { activity = a; }

    static void start(Activity a) {
        if (SekMenuLaunch.benchLaunch(a)) return;
        BuildNote n = new BuildNote(a);
        current = n;
        n.ui.postDelayed(n::tick, FIRST_MS);
    }

    /** The Menu's switch: at once. */
    static void refresh() { BuildNote n = current; if (n != null) n.ui.post(n::look); }

    /** Is this the note's view (GameOnTop draws it above the game)? */
    static boolean is(View v) { BuildNote n = current; return n != null && v == n.view; }

    private void tick() {
        if (current != this || activity.isFinishing() || activity.isDestroyed()) return;
        look();
        ui.postDelayed(this::tick, LOOK_MS);
    }

    private void look() {
        if (activity.isFinishing() || activity.isDestroyed()) return;
        String s = null;
        try { if (MenuSettings.load(activity).buildNote()) s = AotBuild.load(activity).note(); }
        catch (Throwable t) { Log.w(SekMenu.TAG, "build note: " + t); }
        if (s == null) { if (view != null) view.setVisibility(View.GONE); text = ""; return; }
        if (view == null) add();
        if (!s.equals(text)) { text = s; view.setText(s); Log.i(SekMenu.TAG, "build note: " + s); }
        FrameLayout.LayoutParams lp = (FrameLayout.LayoutParams) view.getLayoutParams();
        int top = Math.max(MenuRows.dp(activity, 3), below);
        if (lp.topMargin != top) { lp.topMargin = top; view.setLayoutParams(lp); }
        view.setVisibility(View.VISIBLE);
    }

    private void add() {
        view = MenuRows.text(activity, "", 10, 0xD9FFFFFF);
        view.setShadowLayer(MenuRows.dp(activity, 2), 0, 0, 0xFF000000);   // readable on snow as well, without a box
        int p = MenuRows.dp(activity, 2);
        view.setPadding(p, p, p, p);
        view.setFocusable(false);
        view.setClickable(false);
        FrameLayout.LayoutParams lp = new FrameLayout.LayoutParams(ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT,
            Gravity.TOP | Gravity.RIGHT);
        int hole = 0;
        if (android.os.Build.VERSION.SDK_INT >= 28 && activity.getWindow().getDecorView().getRootWindowInsets() != null) {
            DisplayCutout c = activity.getWindow().getDecorView().getRootWindowInsets().getDisplayCutout();
            if (c != null) hole = c.getSafeInsetRight();
        }
        lp.topMargin = MenuRows.dp(activity, 3);
        lp.rightMargin = Math.max(MenuRows.dp(activity, 20), hole + MenuRows.dp(activity, 4));   // rounded corners
        activity.addContentView(view, lp);
    }
}
