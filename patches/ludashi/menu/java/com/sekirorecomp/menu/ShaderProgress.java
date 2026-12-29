package com.sekirorecomp.menu;

import android.app.Activity;
import android.graphics.drawable.GradientDrawable;
import android.os.Handler;
import android.os.Looper;
import android.util.Log;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.widget.FrameLayout;
import android.widget.TextView;

import java.io.File;
import java.nio.file.Files;

/**
 * Sekiro port (Menu): a small line at the bottom of the screen while DXVK compiles the port's pipeline list at the start
 * (DXVK_SEK_PIPE_STATUS: "<done> <queued> <listed>", optionally "<libs done> <libs total>" after them: DXVK 0047, the shader libraries
 * of a 7xx / 8xx first start, 150-170 s on the Thor while the title already runs; "0 0" on 6xx). Honest numbers only:
 * shown once it has taken more than SHOW_AFTER_MS, gone when the list is done, when the numbers stop moving (DXVK pauses during
 * play) or after GIVE_UP_MS. A later start with the driver's cache warm is done before the line would show.
 */
final class ShaderProgress {
    static final long SHOW_AFTER_MS = 3000, STILL_MS = 8000, GIVE_UP_MS = 6 * 60 * 1000;

    // the numbers' rules live in ShaderCount (plain Java, tested on the PC: tools/menu_test/ShaderCountTest.java)
    static long[] parse(String text) { return ShaderCount.parse(text); }
    static boolean finished(long[] v) { return ShaderCount.finished(v); }
    static String countText(long[] v) { return ShaderCount.countText(v); }
    static String line(long[] v) { return ShaderCount.line(v); }

    private final Activity activity;
    private final File status;
    private final Handler ui = new Handler(Looper.getMainLooper());
    private final long t0 = System.currentTimeMillis();
    private TextView view;
    private String last = "";
    private long lastChange = t0;

    private ShaderProgress(Activity a, File status) { this.activity = a; this.status = status; }

    /** Called at launch (SekMenuLaunch.apply) after the old status file was removed. */
    static void start(Activity a, File status) {
        ShaderProgress p = new ShaderProgress(a, status);
        p.ui.postDelayed(p::tick, 1000);
    }

    private void tick() {
        if (activity.isFinishing()) return;
        long now = System.currentTimeMillis();
        String text = null;
        try { if (status.isFile()) text = new String(Files.readAllBytes(status.toPath()), "UTF-8"); } catch (Exception ignored) {}
        long[] v = parse(text);
        if (text != null && !text.equals(last)) { last = text; lastChange = now; }
        boolean done = v != null && finished(v);
        if (done || now - t0 > GIVE_UP_MS || (v != null && now - lastChange > STILL_MS)) {
            hide();
            if (done) Log.i(SekMenu.TAG, "shader list done after " + (now - t0) / 1000 + " s: " + text.trim());
            if (done || now - t0 > GIVE_UP_MS) return;   // still: DXVK paused for play; it may go on in a loading screen
        } else if (LoadingCover.showing()) {
            hide();   // the loading cover shows the count itself, in the middle
        } else if (v != null && now - t0 > SHOW_AFTER_MS) {
            show(line(v));
        }
        ui.postDelayed(this::tick, 1000);
    }

    private void show(String s) {
        if (view == null) {
            view = MenuRows.text(activity, s, 13, 0xFFFFFFFF);
            int p = MenuRows.dp(activity, 6);
            view.setPadding(p * 2, p, p * 2, p);
            GradientDrawable bg = new GradientDrawable();
            bg.setColor(0xB0202124);
            bg.setCornerRadius(p * 2);
            view.setBackground(bg);
            view.setFocusable(false);
            view.setClickable(false);
            FrameLayout.LayoutParams lp = new FrameLayout.LayoutParams(ViewGroup.LayoutParams.WRAP_CONTENT,
                ViewGroup.LayoutParams.WRAP_CONTENT, Gravity.BOTTOM | Gravity.CENTER_HORIZONTAL);
            lp.bottomMargin = p * 3;
            activity.addContentView(view, lp);
        }
        view.setText(s);
        view.setVisibility(View.VISIBLE);
    }

    private void hide() { if (view != null) view.setVisibility(View.GONE); }
}
