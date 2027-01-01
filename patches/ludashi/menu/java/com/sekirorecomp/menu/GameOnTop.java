package com.sekirorecomp.menu;

import android.app.Activity;
import android.content.Context;
import android.graphics.Rect;
import android.hardware.input.InputManager;
import android.os.Build;
import android.os.Handler;
import android.os.Looper;
import android.util.Log;
import android.view.InputDevice;
import android.view.MotionEvent;
import android.view.SurfaceControl;
import android.view.SurfaceView;
import android.view.View;
import android.view.ViewGroup;
import android.view.ViewTreeObserver;
import android.widget.FrameLayout;

import java.io.File;
import java.lang.reflect.Method;

/**
 * Sekiro port (2026-12-24, from our Thor result 7bd0518): the game's picture above our own window while nothing of
 * ours is drawn over it. Our activity window (hwui's linear 1920x1080 buffer, turned 90 degrees) lies above the game's SurfaceView;
 * HWC cannot take it, so SurfaceFlinger composes the panel with the GPU every frame and misses its deadline in about half of the
 * walk's frames (each a frame shown one refresh late). With the opaque full-screen game layer on top, the window is covered and
 * drops out of composition.
 * The rule: on top only when nothing at all has to be drawn over the game. Below on any doubt: the window without
 * focus (a dialog, the keyboard, a permission prompt), any visible view of ours on screen other than the game and empty
 * containers (the Menu, its bubble, the paused chip, the FPS counter, the shader line, the loading cover, the GameWatch screen,
 * the drawer, touch controls, anything unknown). Checked at every layout change of the window (the Menu opens within a frame) and
 * every 250 ms. Windows of their own (toasts, dialogs, the second screen) are above our window anyway and stay unaffected, as does
 * input focus: only the game layer's z-order changes.
 * The FPS counter does not count as "ours over the game": it gets a surface of its own above the game (Above), like the touch controls in the touch test.
 * The bubble: while a pad is connected it hides 5 s after it was last needed and comes back at any touch (an invisible view on top
 * that sees the touch and passes it on).
 * How: the SurfaceView's SurfaceControl, attached under the window's own surface (Android 13+), at a layer above or below the
 * window's buffer (the public setZOrderOnTop waits for a new surface with our target SDK 28; the hidden dynamic call is refused).
 * On by default with a pad (see mode()); off with files/sek/game_on_top_off or the container's SEK_GAME_ON_TOP=0.
 */
final class GameOnTop {
    static final long TICK_MS = 250, BUBBLE_MS = 5000, GUARD_MS = 5000, HUD_MS = 500;
    private volatile boolean surfaceDirty;
    private long lastApply;
    private static volatile String containerSwitch;

    private final Activity activity;
    private final SurfaceView game;
    private final View bubble;
    private final SekMenu menu;
    private final View touchSeer;
    private final Handler ui = new Handler(Looper.getMainLooper());
    private final String mode;
    private Method dyn;
    private boolean onTop, dead, bubbleHiddenByUs;
    private long bubbleNeededAt = System.currentTimeMillis(), lastChange, switches;
    private final Rect r = new Rect();
    // touch phones (a test switch, files/sek/game_on_top_touch; not on by default): the touch controls and the bubble drawn above
    // the game in surfaces of their own (Above), so the window can lie below the game as with a pad
    private final boolean touchTest;
    private View controls;          // the TouchController seen in the last check that can draw above
    private boolean bubbleSeen;     // the bubble was shown in the last check (drawn above in touch mode)
    private Above above;
    // the FPS counter (2026-12-30): drawn above the game in a surface of its own, on every phone where the game goes on top. In our window it kept the game
    // below, and the Thor's panel was then composed by the GPU: with the counter on, the slowest 1 % of frames ran at 19.6 fps in place of about 29
    private View hud;               // the counter seen in the last check
    private View note;              // BuildNote's line, drawn above in the same way

    static void containerSwitch(String v) { containerSwitch = v; }

    /** "" when on, null when off. On by default (2026-12-24, after the Thor A/B), where it was tested: the rule in
     *  doubt() keeps the game below without a pad (touch phones) and whenever anything of ours is drawn. Off: the container's
     *  SEK_GAME_ON_TOP=0 or the file files/sek/game_on_top_off. A bench start (our measurements) keeps today's behaviour unless
     *  the file files/sek/game_on_top or SEK_GAME_ON_TOP=1 asks for it. */
    static String mode(Context c) {
        if ("0".equals(containerSwitch)) return null;
        if (new File(c.getFilesDir(), "sek/game_on_top_off").isFile()) return null;
        if ("1".equals(containerSwitch) || new File(c.getFilesDir(), "sek/game_on_top").isFile()) return "";
        if (SekMenuLaunch.benchLaunch(c)) return null;
        return "";
    }

    /** From SekMenu.attach (the bubble is SekMenu's); waits for the launch's environment and the game's SurfaceView. */
    static void start(Activity a, SekMenu menu) {
        View bubble = menu != null ? menu.bubble() : null;
        if (Build.VERSION.SDK_INT < 33) return;   // buildReparentTransaction (Android 13+): below that, the app stays as it is
        Handler h = new Handler(Looper.getMainLooper());
        long t0 = System.currentTimeMillis();
        Runnable[] look = new Runnable[1];
        look[0] = () -> {
            if (a.isFinishing() || a.isDestroyed()) return;
            if (containerSwitch == null && System.currentTimeMillis() - t0 < 15000) { h.postDelayed(look[0], 1000); return; }   // the launch's environment first
            String m = mode(a);
            SurfaceView sv = m != null ? largestSurfaceView(a.getWindow().getDecorView()) : null;
            if (m != null && sv != null && sv.getWidth() > 0) { new GameOnTop(a, sv, bubble, menu, m).run(); return; }
            if (System.currentTimeMillis() - t0 < 120000) h.postDelayed(look[0], 1000);
            else if (m != null) log("no game picture found: off");
        };
        h.postDelayed(look[0], 1000);
    }

    private GameOnTop(Activity a, SurfaceView sv, View b, SekMenu mn, String m) {
        activity = a; game = sv; bubble = b; menu = mn; mode = m;
        touchTest = new File(a.getFilesDir(), "sek/game_on_top_touch").isFile();
        touchSeer = new View(a) {
            @Override public boolean onTouchEvent(MotionEvent e) { return false; }
            @Override public boolean dispatchTouchEvent(MotionEvent e) {
                if (e.getActionMasked() == MotionEvent.ACTION_DOWN) touched();
                return false;   // passed on to the views below
            }
        };
    }

    private static void log(String s) {
        Log.i(SekMenu.TAG, "game on top: " + s);
        try { com.sekirorecomp.app.SekLog.i("game on top: " + s); } catch (Throwable ignored) {}
    }

    private void run() {
        // SurfaceView.setZOrderedOnTop(on, dynamic) is hidden from apps (Thor, 2026-12-24: NoSuchMethodException): only the
        // SurfaceControl way is used now. The "z" text of the switch is ignored.
        activity.addContentView(touchSeer, new FrameLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT));
        View decor = activity.getWindow().getDecorView();
        decor.getViewTreeObserver().addOnGlobalLayoutListener(() -> { surfaceDirty = true; check(); });   // a layout pass may move the SurfaceView: re-apply at the check
        log("on (SurfaceControl under the window), game " + game.getClass().getSimpleName() + " " + game.getWidth() + "x" + game.getHeight()
            + (touchTest ? "; touch test: controls and bubble drawn above the game" : ""));
        // a new or changed game surface: SurfaceView sets its own layer again, so ours is applied anew at the next check
        game.getHolder().addCallback(new android.view.SurfaceHolder.Callback() {
            @Override public void surfaceCreated(android.view.SurfaceHolder h) { surfaceDirty = true; }
            @Override public void surfaceChanged(android.view.SurfaceHolder h, int f, int w, int hh) { surfaceDirty = true; }
            @Override public void surfaceDestroyed(android.view.SurfaceHolder h) { surfaceDirty = true; }
        });
        ui.post(this::tick);
    }

    private void tick() {
        if (dead) return;
        if (activity.isFinishing() || activity.isDestroyed()) { dead = true; return; }
        bubbleRule();
        check();
        ui.postDelayed(this::tick, TICK_MS);
    }

    private void touched() {
        bubbleNeededAt = System.currentTimeMillis();
        if (bubbleHiddenByUs && bubble != null) { bubbleHiddenByUs = false; bubble.setVisibility(View.VISIBLE); }
        check();
    }

    private void bubbleRule() {
        if (bubble == null) return;
        // the Menu shows its bubble again when it closes (Thor, 2026-12-24: our flag stayed set and the bubble kept the game below)
        if (bubbleHiddenByUs && bubble.getVisibility() == View.VISIBLE) { bubbleHiddenByUs = false; bubbleNeededAt = System.currentTimeMillis(); }
        if (bubbleHiddenByUs || bubble.getVisibility() != View.VISIBLE) return;
        if (System.currentTimeMillis() - bubbleNeededAt < BUBBLE_MS || !padConnected()) return;
        bubbleHiddenByUs = true;
        bubble.setVisibility(View.GONE);
    }

    private long holdCheckedAt;
    private boolean holdLast;

    /** our power steps within one start (2026-12-24): while files/sek/game_on_top says "below", the game stays below; any
     *  other text, or no file, as before. Read at most once a second. Players never have the file. */
    private boolean heldBySwitch() {
        long now = System.currentTimeMillis();
        if (now - holdCheckedAt > 1000) {
            holdCheckedAt = now;
            File f = new File(activity.getFilesDir(), "sek/game_on_top");
            String t = "";
            if (f.isFile()) { try { t = new String(java.nio.file.Files.readAllBytes(f.toPath())).trim(); } catch (Exception ignored) {} }
            holdLast = t.equalsIgnoreCase("below");
        }
        return holdLast;
    }

    private long padCheckedAt;
    private boolean padLast;

    /** padConnected(), asked at most every 2 s (the check runs every 250 ms). */
    private boolean padSeen() {
        long now = System.currentTimeMillis();
        if (now - padCheckedAt > 2000) { padLast = padConnected(); padCheckedAt = now; }
        return padLast;
    }

    private boolean padConnected() {
        try {
            InputManager im = (InputManager) activity.getSystemService(Context.INPUT_SERVICE);
            for (int id : im.getInputDeviceIds()) {
                InputDevice d = im.getInputDevice(id);
                if (d != null && !d.isVirtual() && ((d.getSources() & InputDevice.SOURCE_GAMEPAD) == InputDevice.SOURCE_GAMEPAD
                        || (d.getSources() & InputDevice.SOURCE_JOYSTICK) == InputDevice.SOURCE_JOYSTICK)) return true;
            }
        } catch (Throwable ignored) {}
        return false;
    }

    private void check() {
        if (dead) return;
        String why = doubt();
        set(why == null, why);
    }

    /** Why the game must stay below, or null when nothing of ours is on screen over it. */
    private String doubt() {
        if (!activity.hasWindowFocus()) return "the window has no focus";
        // our dialogs are windows of their own (drawn above ours anyway), and the window may keep its focus while one opens
        // (2026-12-24 candidate run: the Menu opened without a switch): asked directly
        if (menu != null && menu.isOpen()) return "the Menu is open";
        if (GameWatch.dialogShown()) return "the stopped screen is shown";
        if (!game.isShown() || game.getWidth() <= 0) return "the game picture is not shown";
        boolean touch = !padSeen();
        if (touch && !touchTest) return "no pad connected (touch use: the default stays below)";
        if (heldBySwitch()) return "held below by the switch file";
        controls = null; bubbleSeen = false; hud = null; note = null;
        return visibleOver(activity.getWindow().getDecorView());
    }

    private String visibleOver(View v) {
        if (v == game || v == touchSeer || v.getVisibility() != View.VISIBLE || v.getWidth() <= 0 || v.getHeight() <= 0) return null;
        if (touchTest && v == bubble) { bubbleSeen = true; return null; }   // drawn above (its alpha is ours while it is)
        if (v.getAlpha() <= 0f) return null;
        if (!v.getGlobalVisibleRect(r)) return null;   // off screen (a closed drawer) or clipped away
        if (v.getClass().getName().equals("com.winlator.cmod.widget.FrameRating")) { hud = v; return null; }   // drawn above
        if (BuildNote.is(v)) { note = v; return null; }
        if (touchTest && canDrawAbove(v)) { controls = v; return null; }
        boolean holdsGame = holds(v, game);
        if (v instanceof ViewGroup) {
            // a container is fine when it draws nothing itself (or lies under the game: an ancestor of it) and its children are fine
            if (!holdsGame && v.getBackground() != null && !transparent(v)) return v.getClass().getSimpleName() + " with a background";
            ViewGroup g = (ViewGroup) v;
            for (int i = 0; i < g.getChildCount(); i++) { String w = visibleOver(g.getChildAt(i)); if (w != null) return w; }
            return null;
        }
        if (drawsNothing(v)) return null;
        return v.getClass().getSimpleName() + (v.getId() != View.NO_ID ? " #" + Integer.toHexString(v.getId()) : "") + " shown";
    }

    /** Full-screen input views that draw nothing: Winlator's TouchpadView (a transparent background, no drawing of its own; the
     *  cursor is the renderer's) and any view of ours with drawsNothing() true (the touch controls while hidden). Thor, 2026-12-24:
     *  both lay over the game in every start and kept it below. */
    private static boolean drawsNothing(View v) {
        String n = v.getClass().getName();
        if (n.equals("com.winlator.cmod.widget.TouchpadView")) return true;
        if (n.startsWith("com.sekirorecomp.")) {
            try { Method m = v.getClass().getMethod("drawsNothing"); return Boolean.TRUE.equals(m.invoke(v)); } catch (Throwable ignored) {}
        }
        return false;
    }

    private static boolean holds(View parent, View child) {
        for (Object p = child.getParent(); p instanceof View; p = ((View) p).getParent()) if (p == parent) return true;
        return false;
    }

    private static boolean transparent(View v) {
        android.graphics.drawable.Drawable d = v.getBackground();
        return d instanceof android.graphics.drawable.ColorDrawable && (((android.graphics.drawable.ColorDrawable) d).getColor() >>> 24) == 0;
    }

    private String lastWhy = "";
    private int whyLogs;

    private void set(boolean top, String why) {
        if (!top && !why.equals(lastWhy) && whyLogs < 40) { whyLogs++; log("below: " + why); }   // every new reason, also while it stays below
        lastWhy = top ? "" : why;
        if (top == onTop) {
            if (top) refreshAbove();   // controls or bubble that came or went while on top
            // re-applied only when SurfaceView may have put its own layer back (a new or changed surface: surfaceDirty) and as a
            // guard every GUARD_MS, 2026-12-24: re-applying every 250 ms made SurfaceFlinger compose ~2 extra frames a second
            long now = System.currentTimeMillis();
            if (top && (surfaceDirty || now - lastApply > GUARD_MS)) { surfaceDirty = false; if (apply(true)) lastApply = now; }
            return;
        }
        if (top) showAbove();                 // the controls above first, then the game: no frame without them
        if (!apply(top)) { if (top) hideAbove(); return; }
        if (!top) hideAbove();                // the game below first, then the controls back in our window
        onTop = top; switches++; lastApply = System.currentTimeMillis(); surfaceDirty = false;
        long now = System.currentTimeMillis();
        if (switches <= 40 || now - lastChange > 60000) log((top ? "on top" : "switched below") + " (switch " + switches + ")");
        lastChange = now;
    }

    /** The game layer under the window's own surface (Android 13: AttachedSurfaceControl.buildReparentTransaction), then above
     *  its buffer (a high layer) or below it (-2, where SurfaceView keeps a media surface). Thor, 2026-12-24: setLayer alone left
     *  the layer inside SurfaceView's bounds layer, which lies above the window's buffer, so "below" did not come back. */
    private boolean apply(boolean top) {
        try {
            if (dyn != null) { dyn.invoke(game, top, true); return true; }
            SurfaceControl sc = game.getSurfaceControl();
            android.view.AttachedSurfaceControl root = game.getRootSurfaceControl();
            if (sc == null || !sc.isValid() || root == null) return false;
            SurfaceControl.Transaction t = root.buildReparentTransaction(sc);
            if (t == null) return false;
            t.setLayer(sc, top ? 1 << 20 : -2).apply();
            return true;
        } catch (Throwable t) {
            log("stopped: " + t);
            dead = true;
            if (onTop) { try { if (dyn != null) dyn.invoke(game, false, true); } catch (Throwable ignored) {} }
            return false;
        }
    }

    private static boolean canDrawAbove(View v) {
        if (!v.getClass().getName().startsWith("com.sekirorecomp.")) return false;
        try { Method m = v.getClass().getMethod("canDrawAbove"); return Boolean.TRUE.equals(m.invoke(v)); } catch (Throwable ignored) { return false; }
    }

    private void showAbove() {
        if (controls == null && !bubbleSeen && hud == null && note == null) return;   // controls and bubble only with the touch test
        if (above == null) above = new Above();
        above.attach(controls, bubbleSeen ? bubble : null, hud, note);
    }

    /** While on top: the pieces drawn above follow what the last check saw (a bubble shown again, controls switched on). Drawn
     *  anew only when something changed: the controls ask for it themselves (setAbove's callback). */
    private void refreshAbove() {
        View b = bubbleSeen ? bubble : null;
        if (above == null) { if (controls == null && b == null && hud == null && note == null) return; above = new Above(); }
        if (above.ctl != controls || above.bub != b || above.hud != hud || above.note != note) { above.detach(); above.attach(controls, b, hud, note); }
        else if (hud != null && System.currentTimeMillis() - above.hudDrawn >= HUD_MS) above.sync();   // its numbers change twice a second
        else if (note != null && note.getGlobalVisibleRect(r) && !r.equals(above.noteRect)) above.sync();   // other words: another width
        else if (b != null && b.getGlobalVisibleRect(r) && !r.equals(above.bubRect)) above.sync();
    }

    private void hideAbove() { if (above != null) above.detach(); }

    /** Surfaces of our own under the window's root, above the game layer: the touch controls (one per half of the screen, only
     *  as large as the controls there) and the bubble. Redrawn only when they change (a touch, the bubble), not every frame. */
    private final class Above {
        static final int LAYER = (1 << 20) + 1;
        private final SurfaceControl[] sc = new SurfaceControl[5];
        private final android.view.Surface[] surface = new android.view.Surface[5];
        private final int[][] size = new int[5][2];
        private View ctl, bub, hud, note;
        private long hudDrawn;
        private final Rect bubRect = new Rect(), hudRect = new Rect(), noteRect = new Rect();
        private final Runnable redraw = this::sync;

        void attach(View c, View b, View h, View n) {
            ctl = c; bub = b; hud = h; note = n;
            bubRect.setEmpty();
            if (ctl != null) { try { ctl.getClass().getMethod("setAbove", Runnable.class).invoke(ctl, redraw); } catch (Throwable t) { log("controls above: " + t); ctl = null; } }
            if (bub != null) bub.setAlpha(0f);   // still takes its touches; drawn above instead
            sync();
        }

        void detach() {
            if (ctl != null) { try { ctl.getClass().getMethod("setAbove", Runnable.class).invoke(ctl, (Object) null); } catch (Throwable ignored) {} }
            if (bub != null) bub.setAlpha(1f);
            ctl = null; bub = null; hud = null; note = null;
            // taken down for good, not only hidden: after Home our window has a new surface, and a layer made under the old one never showed again
            // (Thor, 2026-12-30: the FPS counter was gone after Home and back)
            for (int i = 0; i < sc.length; i++) drop(i);
        }

        /** The pieces' places and pictures now. */
        void sync() {
            if (ctl == null && bub == null && hud == null && note == null) return;
            try {
                float[] box = new float[20];
                if (ctl != null) { float[] b = (float[]) ctl.getClass().getMethod("aboveBoxes").invoke(ctl); System.arraycopy(b, 0, box, 0, 8); }
                bubRect.setEmpty();
                if (bub != null && bub.getVisibility() == View.VISIBLE && bub.getGlobalVisibleRect(bubRect)) { box[8] = bubRect.left; box[9] = bubRect.top; box[10] = bubRect.right; box[11] = bubRect.bottom; }
                if (hud != null && hud.getVisibility() == View.VISIBLE && hud.getGlobalVisibleRect(hudRect)) { box[12] = hudRect.left; box[13] = hudRect.top; box[14] = hudRect.right; box[15] = hudRect.bottom; }
                noteRect.setEmpty();
                if (note != null && note.getVisibility() == View.VISIBLE && note.getGlobalVisibleRect(noteRect)) { box[16] = noteRect.left; box[17] = noteRect.top; box[18] = noteRect.right; box[19] = noteRect.bottom; }
                hudDrawn = System.currentTimeMillis();
                int[] loc = new int[2];
                if (ctl != null) ctl.getLocationInWindow(loc);
                SurfaceControl.Transaction t = new SurfaceControl.Transaction();
                for (int i = 0; i < sc.length; i++) {
                    int l = (int) Math.floor(box[i * 4]), tp = (int) Math.floor(box[i * 4 + 1]), w = (int) Math.ceil(box[i * 4 + 2]) - l, h = (int) Math.ceil(box[i * 4 + 3]) - tp;
                    if (w <= 0 || h <= 0) { if (sc[i] != null) t.setVisibility(sc[i], false); continue; }
                    if (i == 3) { w = Math.max(size[i][0], (w + 63) & ~63); h = Math.max(size[i][1], (h + 63) & ~63); }   // the counter's width follows its digits: a new surface each time would blink
                    if (sc[i] == null || size[i][0] != w || size[i][1] != h) make(i, w, h);
                    if (sc[i] == null) continue;
                    android.graphics.Canvas c = surface[i].lockHardwareCanvas();
                    try {
                        c.drawColor(0, android.graphics.PorterDuff.Mode.CLEAR);
                        if (i < 2) { c.translate(-l, -tp); ctl.getClass().getMethod("drawAbove", android.graphics.Canvas.class).invoke(ctl, c); }
                        else (i == 2 ? bub : i == 3 ? hud : note).draw(c);
                    } finally { surface[i].unlockCanvasAndPost(c); }
                    // the controls' boxes are in the controls view's pixels (offset by its place in the window); the bubble's in the window's
                    t.setPosition(sc[i], i < 2 ? loc[0] + l : l, i < 2 ? loc[1] + tp : tp).setLayer(sc[i], LAYER).setVisibility(sc[i], true);
                }
                t.apply();
            } catch (Throwable e) { log("controls above stopped: " + e); detach(); dead = true; set(false, "controls above failed"); }
        }

        private void drop(int i) {
            if (sc[i] == null) return;
            surface[i].release(); new SurfaceControl.Transaction().reparent(sc[i], null).apply(); sc[i].release();
            sc[i] = null; surface[i] = null; size[i][0] = size[i][1] = 0;
        }

        private void make(int i, int w, int h) {
            drop(i);
            SurfaceControl c = new SurfaceControl.Builder().setName("sek above " + i).setBufferSize(w, h)
                .setFormat(android.graphics.PixelFormat.RGBA_8888).setOpaque(false).setHidden(true).build();
            SurfaceControl.Transaction t = game.getRootSurfaceControl().buildReparentTransaction(c);
            if (t == null) { c.release(); return; }
            t.apply();
            sc[i] = c; surface[i] = new android.view.Surface(c); size[i][0] = w; size[i][1] = h;
        }
    }

    static SurfaceView largestSurfaceView(View v) {
        if (v instanceof SurfaceView) return (SurfaceView) v;
        SurfaceView best = null;
        if (v instanceof ViewGroup) {
            ViewGroup g = (ViewGroup) v;
            for (int i = 0; i < g.getChildCount(); i++) {
                SurfaceView s = largestSurfaceView(g.getChildAt(i));
                if (s != null && (best == null || (long) s.getWidth() * s.getHeight() > (long) best.getWidth() * best.getHeight())) best = s;
            }
        }
        return best;
    }
}
