package com.sekirorecomp.menu;

import android.app.Activity;
import android.graphics.Bitmap;
import android.graphics.Typeface;
import android.os.Build;
import android.os.Handler;
import android.os.Looper;
import android.util.Log;
import android.view.Gravity;
import android.view.PixelCopy;
import android.view.SurfaceView;
import android.view.View;
import android.view.ViewGroup;
import android.widget.FrameLayout;
import android.widget.LinearLayout;
import android.widget.TextView;

import java.io.File;
import java.nio.file.Files;

/**
 * Sekiro port (Menu): our own dark loading picture from the game activity's start until the game's first real picture
 * (2026-12-24 cold start on the Thor: 31 s of black with only the small shader line before the publisher logos).
 * Own drawing only (text and a colour, no game artwork). The game's surface is sampled every POLL_MS with PixelCopy (a 96x54
 * copy of the SurfaceView's last frame, never of this cover): once a few pixels are lit twice in a row, the cover fades out.
 * Anything the game or Wine draws (a logo, the title, a Wine error box) is a lit picture, so the cover never hides an error;
 * Android dialogs (the Menu, Winlator's) are windows above it; the launcher's "Sekiro cannot start" is another activity.
 * Fails open: gone after GIVE_UP_MS, after FAILS_MAX failed copies, or without PixelCopy (API < 24).
 * The launcher (patch 0058) lays the same picture over its own start steps (launcherCover), so from the tap on the icon to the
 * game's first picture it looks like one start; the launcher drops it as soon as it needs the player (buttons, an error).
 * Switch: opt-in for now: the file files/sek/loading_cover (enabled), or the container's SEK_LOADING_COVER=1 for the game
 * activity alone. Dropping it: this file, the call in SekMenuLaunch and patch 0058.
 * While it shows, ShaderProgress's bottom line stays hidden: the cover shows the same count, larger, in the middle.
 */
public final class LoadingCover {
    static final long POLL_MS = 500, GIVE_UP_MS = 120_000;
    static final int FAILS_MAX = 6, LIT_LUMA = 48, LIT_PIXELS = 4;
    static final String SENTENCE = "First start prepares the graphics; later starts are quicker.";

    private static volatile LoadingCover current;

    private final Activity activity;
    private final File status;
    private final Handler ui = new Handler(Looper.getMainLooper());
    private final long t0 = System.currentTimeMillis();
    private final Bitmap sample = Bitmap.createBitmap(96, 54, Bitmap.Config.ARGB_8888);
    private FrameLayout root;
    private TextView sentence, count;
    private int litInRow, fails;
    private boolean gone;

    private LoadingCover(Activity a, File status) { this.activity = a; this.status = status; }

    /** At launch, on the UI thread (SekMenuLaunch.apply). status: DXVK's pipes_status.txt, or null without the pipeline list. */
    static void start(Activity a, File status) {
        if (Build.VERSION.SDK_INT < 24 || a.isFinishing()) return;
        LoadingCover c = new LoadingCover(a, status);
        current = c;
        c.build();
        c.ui.postDelayed(c::tick, POLL_MS);
    }

    /** The switch (opt-in until a Thor check passes): files/sek/loading_cover exists, or the container's value is "1". */
    public static boolean enabled(android.content.Context c, String containerValue) {
        return "1".equals(containerValue) || new File(c.getFilesDir(), "sek/loading_cover").isFile();
    }

    /** The launcher's start steps in plain words (the launcher keeps its own wording on its own screens). */
    public static String plainStep(String step) {
        if (step == null) return "";
        if (step.startsWith("Copying the port")) return "Copying the port's files";
        if (step.startsWith("Reading sekiro.exe") || step.startsWith("Linking the game folder")) return "Checking the game files";
        if (step.startsWith("Importing the AOT library")) return "Preparing the recompiled game";
        return step;
    }

    /** The same picture for the launcher (patch 0058): the step line is the view tagged "step". Not added to anything. */
    public static View launcherCover(Activity a) {
        TextView[] lines = new TextView[2];
        View v = layout(a, lines);
        lines[1].setTag("step");
        lines[1].setVisibility(View.VISIBLE);
        return v;
    }

    /** The picture: dark, "SEKIRO / Starting", then two lines (out[0]: the first-start sentence, out[1]: a count or a step), hidden. */
    static FrameLayout layout(Activity activity, TextView[] out) {
        FrameLayout root = new FrameLayout(activity);
        root.setBackgroundColor(0xFF101113);
        root.setClickable(false);
        root.setFocusable(false);
        LinearLayout col = new LinearLayout(activity);
        col.setOrientation(LinearLayout.VERTICAL);
        col.setGravity(Gravity.CENTER_HORIZONTAL);
        TextView title = MenuRows.text(activity, "SEKIRO", 30, 0xFFEDEDED);
        title.setTypeface(Typeface.SERIF);
        title.setLetterSpacing(0.25f);
        TextView sub = MenuRows.text(activity, "Starting", 14, MenuRows.AMBER);
        out[0] = MenuRows.text(activity, SENTENCE, 15, MenuRows.ROW_TEXT);
        out[1] = MenuRows.text(activity, "", 18, 0xFFFFFFFF);
        int gap = MenuRows.dp(activity, 14);
        col.addView(title);
        addBelow(col, sub, MenuRows.dp(activity, 4));
        addBelow(col, out[0], gap * 2);
        addBelow(col, out[1], gap);
        out[0].setVisibility(View.GONE);
        out[1].setVisibility(View.GONE);
        root.addView(col, new FrameLayout.LayoutParams(ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT, Gravity.CENTER));
        return root;
    }

    /** True while the cover is up (ShaderProgress keeps its own line hidden then). */
    static boolean showing() { LoadingCover c = current; return c != null && !c.gone; }

    private void build() {
        TextView[] lines = new TextView[2];
        root = layout(activity, lines);
        sentence = lines[0];
        count = lines[1];
        activity.addContentView(root, new FrameLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT));
        Log.i(SekMenu.TAG, "loading cover shown");
    }

    private static void addBelow(LinearLayout col, View v, int top) {
        LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        lp.topMargin = top;
        col.addView(v, lp);
    }

    private void tick() {
        if (gone) return;
        if (activity.isFinishing()) { remove("activity finishing"); return; }
        long now = System.currentTimeMillis();
        if (now - t0 > GIVE_UP_MS) { remove("no game picture after " + GIVE_UP_MS / 1000 + " s"); return; }
        showCount();
        SurfaceView sv = surface(activity.getWindow().getDecorView());
        if (sv == null || sv.getHolder().getSurface() == null || !sv.getHolder().getSurface().isValid()) {
            ui.postDelayed(this::tick, POLL_MS);
            return;
        }
        try {
            PixelCopy.request(sv, sample, result -> {
                if (gone) return;
                if (result != PixelCopy.SUCCESS) {
                    if (++fails >= FAILS_MAX) { remove("surface copy failed " + fails + " times (" + result + ")"); return; }
                } else {
                    litInRow = lit(sample) ? litInRow + 1 : 0;
                    if (litInRow >= 2) { remove("first game picture after " + (System.currentTimeMillis() - t0) / 1000 + " s"); return; }
                }
                ui.postDelayed(this::tick, POLL_MS);
            }, ui);
        } catch (RuntimeException e) {
            remove("surface copy not possible: " + e);
        }
    }

    /** The shader count while DXVK reports work, with the sentence; nothing on a warm start. */
    private void showCount() {
        long[] v = null;
        try { if (status != null && status.isFile()) v = ShaderProgress.parse(new String(Files.readAllBytes(status.toPath()), "UTF-8")); }
        catch (Exception ignored) {}
        boolean work = v != null && !ShaderProgress.finished(v);
        sentence.setVisibility(work ? View.VISIBLE : View.GONE);
        count.setVisibility(work ? View.VISIBLE : View.GONE);
        if (work) count.setText(ShaderProgress.countText(v));
    }

    /** A few pixels clearly lit: the game (or Wine) drew something other than black. */
    static boolean lit(Bitmap b) {   // also PanelRate
        int n = 0, w = b.getWidth(), h = b.getHeight();
        int[] px = new int[w * h];
        b.getPixels(px, 0, w, 0, 0, w, h);
        for (int p : px) {
            int luma = (((p >> 16) & 0xFF) * 3 + ((p >> 8) & 0xFF) * 6 + (p & 0xFF)) / 10;
            if (luma > LIT_LUMA && ++n >= LIT_PIXELS) return true;
        }
        return false;
    }

    /** The largest SurfaceView in the activity: the game's (the second screen is another window). */
    static SurfaceView surface(View v) {   // also PanelRate
        if (v instanceof SurfaceView) return (SurfaceView) v;
        if (!(v instanceof ViewGroup)) return null;
        SurfaceView best = null;
        ViewGroup g = (ViewGroup) v;
        for (int i = 0; i < g.getChildCount(); i++) {
            SurfaceView s = surface(g.getChildAt(i));
            if (s != null && (best == null || (long) s.getWidth() * s.getHeight() > (long) best.getWidth() * best.getHeight())) best = s;
        }
        return best;
    }

    private void remove(String why) {
        if (gone) return;
        gone = true;
        Log.i(SekMenu.TAG, "loading cover gone: " + why);
        final View r = root;
        if (r == null) return;
        r.animate().alpha(0f).setDuration(250).withEndAction(() -> {
            ViewGroup p = (ViewGroup) r.getParent();
            if (p != null) p.removeView(r);
        }).start();
    }
}
