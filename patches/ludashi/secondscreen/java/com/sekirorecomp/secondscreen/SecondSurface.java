package com.sekirorecomp.secondscreen;

import android.content.Context;
import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.Rect;
import android.os.Handler;
import android.os.HandlerThread;
import android.os.SystemClock;
import android.util.Log;
import android.view.SurfaceHolder;
import android.view.SurfaceView;

import java.io.File;
import java.io.FileOutputStream;

/**
 * Sekiro port: the lower screen's drawing surface. Its own thread polls the state file (100 ms with a character,
 * 250 ms without) and redraws only when what is shown changes; while a bar eases or a fade runs it looks every 50 ms. With the
 * game's art only the band of the bar that moved is drawn, over a ready picture of all the rest (SecondView.drawKept). The CPU
 * canvas (lockCanvas) is used: on Adreno 7xx, GPU-sampled bitmaps garble beside the game's Vulkan (our notes 03
 * §2). Nothing runs on the UI thread or a game thread. The thread has a low priority and stays on the phone's slowest cores
 * (asked again every 2 s: Android resets it when it moves the app between its groups); only whole pictures (an item change, a
 * fade), rare and four times as slow there, are drawn on the middle ones; files/second_cpu_old, read when the HUD
 * is turned on, brings back the old way of drawing, pace, priority and cores (comparison inside one start).
 *
 * Turned buffer (on where the display lies turned on its panel, as on the AYN Thor; off with files/second_turn_off, read when the HUD is turned on):
 * without it our buffer is linear, has an alpha channel and lies across the panel, so Android puts the lower display together with the GPU on every frame
 * the game shows, also when nothing changes here. With it the buffer is opaque and drawn the way the panel scans, so the display hardware takes it as
 * it is (Thor, 12-25: 0 instead of 30 GPU pictures a second). If it cannot be made, or drawing into it fails three times, the old upright way takes
 * over for good; one log line says which way runs ("lower screen drawn ...").
 */
final class SecondSurface extends SurfaceView implements SurfaceHolder.Callback {
    static final String TAG = SecondScreen.TAG;
    private static final long STALE_MS = 3000;       // no new record for this long: the game is paused or gone
    private static final long COVER_AFTER_MS = 1200; // a gap without a character shorter than this keeps the last picture

    private final File stateFile, previewFile;
    private final boolean demo;
    private final SecondView view = new SecondView();
    private final SecondView.Shown shown = new SecondView.Shown();
    private HandlerThread thread;
    private Handler h;
    private volatile SurfaceHolder holder;
    private int w, h2;

    private SecondState state = new SecondState(), lastPlayer;
    private long lastSeq = -1, lastChange, noPlayerSince, lastDraw, drawStatAt, drawNs, draws, tops;
    private String lastSig = "", lastBelow = "";
    private boolean dirty = true;
    private long lastPreview, artCheck;
    private final File hideFile;
    private int asked;          // the parts asked to be left out on the main screen (the file's content), 0 = no file
    private boolean drawn;      // the last draw reached the screen
    private final boolean direct;       // the turned buffer is wanted
    private volatile int panelTurn;     // how the display is turned against its panel: 0, 90, 180, 270
    private volatile boolean directFailed;   // the turned buffer did not work: upright from now on
    private int bad;                         // draws that failed one after the other
    private int failAfter;                   // test: files/second_turn_fail makes the turned buffer fail after 20 draws
    private final boolean old;               // files/second_cpu_old
    private static final int PRIORITY = 5;   // below the game's threads; not 10: from there on Android moves a thread to its background group
    private static final long MOVE_MS = 50;  // a bar's step: as fast as it ran on the Thor in a fight (20 a second)
    private int cores = -1;
    private boolean little;                  // on the slowest cores now
    private long wholeAt;                    // the last whole picture
    private int[] lastLook;
    private String lastStill;                // null = the last picture was not the HUD in the new way
    private String said = "";
    private final String why;                // why the turned buffer is not wanted

    /** rotation: the lower display's, as Android gives it (Surface.ROTATION_0..270). */
    SecondSurface(Context c, int rotation, File stateFile, File previewFile, boolean demo) {
        super(c);
        this.stateFile = stateFile; this.previewFile = previewFile; this.demo = demo;
        hideFile = stateFile != null && !demo ? new File(stateFile.getPath() + ".hide") : null;
        shown.cover = 1f;
        why = new File(c.getFilesDir(), "second_turn_off").exists() ? "switched off" : rotation != 1 && rotation != 3 ? "this display is not turned" : !SecondTurn.LOADED ? "library missing" : null;
        direct = why == null;
        old = new File(c.getFilesDir(), "second_cpu_old").exists();
        view.plain = old;
        if (old) Log.i(TAG, "lower screen thread: the old way (files/second_cpu_old)");
        failAfter = new File(c.getFilesDir(), "second_turn_fail").exists() ? 20 : 0;
        // the default 16-bit surface bands the ground; opaque (RGBX): the layers below are left out
        getHolder().setFormat(direct ? android.graphics.PixelFormat.RGBX_8888 : android.graphics.PixelFormat.RGBA_8888);
        getHolder().addCallback(this);
    }

    @Override public void surfaceCreated(SurfaceHolder sh) {
        thread = new HandlerThread("SekSecond", old ? 0 : PRIORITY);
        thread.start();
        little = false;   // a new thread starts on any core
        h = new Handler(thread.getLooper());
        holder = sh;
        h.post(this::tick);
    }

    @Override public void surfaceChanged(SurfaceHolder sh, int format, int width, int height) {
        holder = sh;
        android.view.Display d = getDisplay();
        panelTurn = d == null ? 0 : d.getRotation() * 90;   // Surface.ROTATION_0..270 = 0..3
        if (h != null) h.post(() -> { w = width; h2 = height; dirty = true; });
    }

    /** Stops the thread first, then returns: nothing touches the surface after this. */
    @Override public void surfaceDestroyed(SurfaceHolder sh) {
        holder = null;
        HandlerThread t = thread;
        thread = null;
        if (t != null) { t.quitSafely(); try { t.join(500); } catch (InterruptedException ignored) {} }
        h = null;
        drawn = false;
        ask(0);   // not shown any more: the main screen gets its HUD back
    }

    private void tick() {
        Handler hh = h;
        if (hh == null) return;
        long now = SystemClock.elapsedRealtime();
        if (now - artCheck >= 2000) {   // the game's art: made once in the background (SecondArt); picked up when it appears
            artCheck = now;
            if (little) little = SecondTurn.cores(true) != 0;
            long st = SecondArt.stampTime(getContext());
            if (st != (view.art == null ? 0 : view.art.gen)) { view.art = SecondArt.load(getContext()); dirty = true; }
        }
        boolean arts = SecondScreen.isArts(getContext());
        if (arts != view.arts) { view.arts = arts; dirty = true; }
        if (!old && !little && drawn && now - wholeAt >= 500) {   // not before the first picture: loading the art would take several times as long there
            int m = SecondTurn.cores(true);
            little = m != 0;
            if (m == 0) wholeAt = now + 5000;   // not possible: asked again now and then
            if (m != cores) { cores = m; Log.i(TAG, "lower screen thread: " + (m != 0 ? "cores " + Integer.toHexString(m) : "any core") + ", priority " + PRIORITY); }
        }
        poll(now);
        boolean moving = ease(now);
        if (view.kept(shown)) {   // the HUD: draw only what can be seen to have moved
            int[] look = view.look(state, shown);
            boolean all = dirty || lastStill == null || !lastStill.equals(state.still);
            Rect moved = all ? null : SecondView.moved(lastLook, look, w, h2);
            if (all || moved != null) { draw(moved); lastLook = look; lastStill = state.still; dirty = !drawn; }
            lastSig = ""; lastBelow = "";
        } else {
            lastStill = null;
            String sig = state.signature() + "|" + Math.round(shown.dim * 20) + "|" + Math.round(shown.cover * 20);
            if (dirty || moving || !sig.equals(lastSig)) {
                if (now - lastDraw >= 30 || !moving) {
                    String below = state.below + "|" + shown.dim + "|" + shown.cover;   // unchanged: only the bars moved, a quarter of the picture
                    draw(!dirty && view.art != null && below.equals(lastBelow) ? SecondView.top(w, h2) : null);
                    lastDraw = now; lastSig = sig; lastBelow = below; dirty = !drawn;
                }
            }
        }
        ask(drawn && shown.cover == 0f && noPlayerSince == 0 && state.player && SecondScreen.isHide(getContext()) ? view.parts(state) : 0);
        preview(now);
        hh.postDelayed(this::tick, !moving ? (state.player ? 100 : 250) : old ? 33 : Math.max(5, MOVE_MS - (SystemClock.elapsedRealtime() - now)));
    }

    /**
     * "Hide HUD on main screen": the file names the parts this screen shows right now (hex mask, SecondView.parts). Paused keeps it: the game is
     * held with its last picture, and the stub itself stops hiding when its reader stands still while the game runs.
     */
    private synchronized void ask(int parts) {
        if (holder == null) parts = 0;   // a late turn of the drawing thread must not hide the HUD again after the screen has gone
        if (hideFile == null || parts == asked) return;
        if (parts == 0) { if (!hideFile.delete() && hideFile.exists()) return; }   // again at the next tick
        else {
            File t = new File(hideFile.getPath() + ".new");
            try (FileOutputStream o = new FileOutputStream(t)) { o.write(Integer.toHexString(parts).getBytes(java.nio.charset.StandardCharsets.US_ASCII)); }
            catch (Exception e) { Log.w(TAG, "hide request: " + e); return; }
            if (!t.renameTo(hideFile)) return;
        }
        asked = parts;
        Log.i(TAG, parts == 0 ? "main screen HUD: shown" : "main screen HUD: parts " + Integer.toHexString(parts) + " hidden");
    }

    private void poll(long now) {
        long[] seq = {-1};
        String body = demo ? SecondState.DEMO : SecondState.readBody(stateFile, seq);
        if (body == null) return;
        if (demo) seq[0] = 1;
        if (seq[0] != lastSeq) {
            lastSeq = seq[0];
            lastChange = now;
            SecondState s = SecondState.parse(body);
            if (s.player) {
                if (lastPlayer != null && lastPlayer.serial != s.serial) Log.i(TAG, "a new character object (serial " + s.serial + ")");
                lastPlayer = s; noPlayerSince = 0;
            } else if (noPlayerSince == 0) {
                noPlayerSince = now;
            }
            state = s.player ? s : (lastPlayer != null ? lastPlayer : s);
        }
    }

    /** Eases the shown values toward the state; true while anything still moves. */
    private boolean ease(long now) {
        SecondState s = state;
        boolean stale = !demo && (lastChange == 0 || now - lastChange > STALE_MS);
        boolean coverWanted = lastPlayer == null || (noPlayerSince != 0 && now - noPlayerSince > COVER_AFTER_MS);
        if (lastChange == 0) stale = false;   // never read: the cover, not "Paused"
        boolean m = false;
        // a step is meant for 50 ms; when the last picture took longer (a fade on a slow core), the next one makes up for it
        float n = old || !easing ? 1f : Math.max(1f, Math.min(3f, (now - lastEase) / (float) MOVE_MS));
        lastEase = now;
        m |= approachBars(n);
        float dimT = stale && !coverWanted ? 1f : 0f, coverT = coverWanted ? 1f : 0f;
        float nd = step(shown.dim, dimT, n * (dimT > shown.dim ? 0.06f : 0.15f)), nc = step(shown.cover, coverT, n * 0.08f);
        m |= nd != shown.dim || nc != shown.cover;
        shown.dim = nd; shown.cover = nc;
        easing = m;
        return m;
    }

    private boolean easing;   // something moved at the last look
    private long lastEase;

    private boolean approachBars(float n) {
        SecondState s = state;
        boolean m = false;
        float[] t = {s.hp, s.hpMax, s.post, s.postMax};
        float[] cur = {shown.hp, shown.hpMax, shown.post, shown.postMax};
        for (int i = 0; i < 4; i++) {
            if (t[i] < 0) continue;
            float d = t[i] - cur[i];
            if (Math.abs(d) < 0.5f || cur[i] == 0) cur[i] = t[i];
            else { cur[i] += d * (n == 1f ? 0.3f : 1f - (float) Math.pow(0.7, n)); m = true; }
        }
        shown.hp = cur[0]; shown.hpMax = cur[1]; shown.post = cur[2]; shown.postMax = cur[3];
        return m;
    }

    private static float step(float v, float target, float by) {
        if (Math.abs(target - v) <= by) return target;
        return v + Math.signum(target - v) * by;
    }

    /** part = the upright pixels that changed, null = all of them. */
    private void draw(Rect part) {
        SurfaceHolder sh = holder;
        if (sh == null || w <= 0 || h2 <= 0) return;
        if (part == null && !old) {   // a whole picture: about 35 ms on a middle core of the Thor, 150 on a little one
            wholeAt = SystemClock.elapsedRealtime();
            if (little) { SecondTurn.cores(false); little = false; }
        }
        long t0 = System.nanoTime();
        Canvas c = null;
        drawn = false;
        try {
            int turn = direct && !directFailed && (panelTurn == 90 || panelTurn == 270) ? panelTurn : 0;
            if (turn != 0 && !SecondTurn.set(sh.getSurface(), h2, w, turn)) { turn = 0; directFailed = true; }
            if (turn != 0 && failAfter > 0 && --failAfter == 0) { turn = 0; directFailed = true; SecondTurn.reset(sh.getSurface()); }
            String now = turn != 0 ? "turned " + turn + ", opaque" : "upright (" + (why != null ? why : directFailed ? "the turned buffer could not be made" : "this display is not turned") + ")";
            if (!now.equals(said)) { said = now; Log.i(TAG, "lower screen drawn " + now); com.sekirorecomp.app.SekLog.i("lower screen drawn " + now); }   // app.log too: it stays, and the Save report reads it
            if (turn != view.turn) { view.turn = turn; part = null; }
            // the canvas is clipped to what has to be drawn
            c = part != null ? sh.lockCanvas(SecondView.turned(part, w, h2, turn)) : sh.lockCanvas();
            if (c != null) { view.draw(c, w, h2, state, shown); drawn = true; }
        } catch (Exception e) {
            Log.w(TAG, "draw failed: " + e);
        } finally {
            if (c != null) try { sh.unlockCanvasAndPost(c); } catch (Exception e) { drawn = false; }
        }
        if (drawn) bad = 0;
        else {
            if (++bad >= 3 && view.turn != 0 && !directFailed) { directFailed = true; SecondTurn.reset(sh.getSurface()); dirty = true; }
            return;
        }
        drawNs += System.nanoTime() - t0; draws++; if (part != null) tops++;
        long now = SystemClock.elapsedRealtime();
        if (now - drawStatAt >= 10000) {
            if (draws > 0) Log.i(TAG, String.format(java.util.Locale.US, "draws %d (%d top only) in %.0f s, %.1f ms each", draws, tops,
                    (now - drawStatAt) / 1000f, drawNs / 1e6 / draws));
            drawStatAt = now; drawNs = 0; draws = 0; tops = 0;
        }
    }

    /** files/second_preview present: the view is rendered to second_preview.png every 2 s (layout checks on any phone). */
    private void preview(long now) {
        if (previewFile == null || now - lastPreview < 2000 || !new File(previewFile.getPath().replace(".png", "")).exists()) return;
        lastPreview = now;
        renderPng(previewFile, state, shown, view.art, view.arts);
    }

    static void renderPng(File out, SecondState s, SecondView.Shown v, SecondArt.Set art, boolean arts) {
        Bitmap b = Bitmap.createBitmap(SecondView.BW, SecondView.BH, Bitmap.Config.ARGB_8888);
        SecondView sv = new SecondView();
        sv.art = art; sv.arts = arts; sv.plain = true;
        sv.draw(new Canvas(b), b.getWidth(), b.getHeight(), s, v);
        try (FileOutputStream o = new FileOutputStream(out)) {
            b.compress(Bitmap.CompressFormat.PNG, 100, o);
        } catch (Exception e) {
            Log.w(TAG, "preview failed: " + e);
        }
        b.recycle();
    }
}
