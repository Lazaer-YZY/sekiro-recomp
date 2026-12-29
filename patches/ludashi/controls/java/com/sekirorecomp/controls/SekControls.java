package com.sekirorecomp.controls;

import android.app.Activity;
import android.content.Context;
import android.hardware.input.InputManager;
import android.os.Build;
import android.os.Handler;
import android.os.Looper;
import android.os.VibrationEffect;
import android.os.Vibrator;
import android.os.VibratorManager;
import android.util.Log;
import android.util.SparseArray;
import android.view.InputDevice;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.ViewGroup;

import com.winlator.cmod.inputcontrols.GamepadState;

/**
 * Sekiro port, Controls module: the on-screen controller and the physical pads, merged into the one XInput pad
 * the game reads; positional face buttons, Remap buttons, vibration strength, and no input while the Menu or pause is up.
 *
 * Hooks (our patch): {@link #attach} after Winlator's own overlay is added; {@link #onKey} / {@link #onMotion} early in
 * the activity's key / generic-motion dispatch; {@link #release} when the Menu opens, on pause, onPause and focus loss;
 * {@link #destroy} in onDestroy; {@link #rumble} first in WinHandler.triggerVibration. The Menu shows the
 * settings through {@link ControlsSettings}, {@link #editLayout} and {@link #remapButtons}.
 * Standard: our notes 02 §4, §6, §6.7, §6.8. Design: our notes.
 */
public final class SekControls {
    static final String TAG = "SekControls";

    /** What the game's activity provides. */
    public interface Host {
        /** Writes the player's pad state to the game (one XInput controller). */
        void writePad(GamepadState state);
        /** The game is paused (by the Menu or the app): nothing may reach it. */
        boolean inputBlocked();
    }

    private static volatile SekControls current;

    final Activity activity;
    private final Host host;
    private final TouchController touch;
    private final SparseArray<PadState> pads = new SparseArray<>();
    private final Handler main = new Handler(Looper.getMainLooper());
    private final InputManager inputManager;
    private final InputManager.InputDeviceListener deviceListener;
    private int[] remap = ControlsSettings.identity();
    private boolean faceSwap;
    private String show = ControlsSettings.SHOW_AUTO;
    private volatile int vibration = 100;
    /** Auto: a pad is in use (the controller hides); a touch on the screen clears it. */
    private boolean padMode;
    private boolean blocked, editingLayout;
    private volatile int lastPad = -1;
    private volatile boolean lastWasTouch = true;
    private final GamepadState out = new GamepadState();
    private int rumbleLogs, blockedKeyLogs, blockedMouseLogs;

    private SekControls(Activity activity, ViewGroup parent, Host host) {
        this.activity = activity;
        this.host = host;
        touch = new TouchController(activity, this);
        parent.addView(touch, new ViewGroup.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT));
        inputManager = (InputManager) activity.getSystemService(Context.INPUT_SERVICE);
        deviceListener = new InputManager.InputDeviceListener() {
            @Override public void onInputDeviceAdded(int id) { if (PadReader.isPad(InputDevice.getDevice(id))) { padMode = true; updateLive(); } }
            @Override public void onInputDeviceRemoved(int id) {
                if (pads.get(id) != null) { pads.remove(id); write(); }
                if (!ControlsSettings.padConnected()) { padMode = false; updateLive(); }
            }
            @Override public void onInputDeviceChanged(int id) {}
        };
        if (inputManager != null) inputManager.registerInputDeviceListener(deviceListener, main);
    }

    /** Adds the on-screen controller to {@code parent} (above Winlator's touchpad, below the Menu bubble). */
    public static SekControls attach(Activity activity, ViewGroup parent, Host host) {
        SekControls m = new SekControls(activity, parent, host);
        m.padMode = ControlsSettings.padConnected();
        m.reload();
        current = m;
        m.write(); // the neutral pad: the player's XInput slot exists from the start (slot 0)
        m.main.post(m.tick);
        Log.i(TAG, "attached: show " + m.show + ", pad connected " + m.padMode + ", face buttons " + (m.faceSwap ? "swapped" : "as reported")
            + ", remap " + ControlsSettings.remapSummary(activity) + ", vibration " + m.vibration + "%");
        return m;
    }

    /** The running game's controls, or null. */
    public static SekControls current() { return current; }

    public void destroy() {
        release();
        main.removeCallbacks(tick);
        if (inputManager != null) inputManager.unregisterInputDeviceListener(deviceListener);
        if (current == this) current = null;
    }

    /** Settings changed (the Menu's Apply, Remap buttons): re-read them and redraw. */
    void reload() {
        ControlsSettings s = ControlsSettings.load(activity);
        show = s.show;
        vibration = s.vibration;
        remap = ControlsSettings.remap(activity);
        faceSwap = ControlsSettings.faceSwap(activity);
        touch.load();
        updateLive();
    }

    // ---- the Menu's actions ----

    /** Edit layout: the controller's editor (drawn whatever Show says); {@code done} runs after SAVE or CANCEL. */
    public void editLayout(Runnable done) {
        editingLayout = true;
        touch.edit(done);
    }

    /** Remap buttons: a dialog that takes the pad (02 §6.6); {@code done} runs when it closes. */
    public void remapButtons(Activity a, Runnable done) {
        release();
        new RemapDialog(a != null ? a : activity, done).show();
    }

    void editorClosed() { editingLayout = false; updateLive(); }

    // ---- input ----

    /** A key event from the activity; true when it was a pad's (it goes to the game through this module only). */
    public boolean onKey(KeyEvent e) {
        if (!PadReader.fromPad(e)) return blockBuiltInKey(e);
        boolean swap = faceSwapFor(e.getDevice());
        if (PadReader.input(e.getKeyCode(), swap) < 0) return false;
        PadState p = pad(e.getDeviceId());
        int i = PadReader.key(p, e, swap);
        if (e.getAction() == KeyEvent.ACTION_DOWN && e.getRepeatCount() == 0) padUsed(e.getDeviceId());
        if (i >= 0 && e.getRepeatCount() == 0) write();
        return true;
    }

    /** The face-button order for a device: its own when known (the Thor's pad, both modes), else the Menu's check. */
    private boolean faceSwapFor(InputDevice d) {
        int k = ControlsSettings.knownFaceOrder(d);
        return k >= 0 ? k == 1 : faceSwap;
    }

    // ---- no keyboard or mouse input the player did not make (prompts) ----
    // Sekiro shows keyboard and mouse prompts after any keyboard or mouse input. A handheld has built-in devices that are
    // neither: the AYN Thor's "ODIN Station Virtual Mouse", its side keys (gpio-keys), the pad's own Back key. Their events
    // must not reach Wine as a keyboard or mouse. A real keyboard or mouse (external, or alphabetic) still works, and then
    // keyboard prompts are right. Design: our notes §5.

    /** A real keyboard or mouse the player can use: external (USB, Bluetooth), not virtual. */
    static boolean playerDevice(InputDevice d) {
        if (d == null || d.isVirtual() || PadReader.isPad(d)) return false;   // a pad's touchpad or extra keys are the pad's
        if (Build.VERSION.SDK_INT >= 29 && !d.isExternal()) return d.getKeyboardType() == InputDevice.KEYBOARD_TYPE_ALPHABETIC
            && (d.getSources() & InputDevice.SOURCE_KEYBOARD) == InputDevice.SOURCE_KEYBOARD && !PadReader.isPad(d);
        return true;
    }

    /** A key from a built-in, non-keyboard device (side keys, a pad's extra keys): kept from Wine. System keys go on. */
    private boolean blockBuiltInKey(KeyEvent e) {
        InputDevice d = e.getDevice();
        if (d == null || d.isVirtual() || playerDevice(d) || e.isSystem() || isSystemKey(e.getKeyCode())) return false;
        if (blockedKeyLogs < 5) { blockedKeyLogs++; Log.i(TAG, "kept from the game: " + KeyEvent.keyCodeToString(e.getKeyCode()) + " from '" + d.getName() + "'"); }
        return true;
    }

    private static boolean isSystemKey(int code) {
        switch (code) {
            case KeyEvent.KEYCODE_VOLUME_UP: case KeyEvent.KEYCODE_VOLUME_DOWN: case KeyEvent.KEYCODE_VOLUME_MUTE:
            case KeyEvent.KEYCODE_POWER: case KeyEvent.KEYCODE_HOME: case KeyEvent.KEYCODE_BACK: case KeyEvent.KEYCODE_APP_SWITCH:
            case KeyEvent.KEYCODE_MENU: case KeyEvent.KEYCODE_SLEEP: case KeyEvent.KEYCODE_WAKEUP: case KeyEvent.KEYCODE_CAMERA:
            case KeyEvent.KEYCODE_BUTTON_MODE:
                return true;
            default:
                return false;
        }
    }

    /** Mouse motion from a built-in pointer (the Thor's virtual mouse): taken here, so Winlator never moves Wine's cursor. */
    private boolean blockBuiltInMouse(MotionEvent e) {
        if (!e.isFromSource(InputDevice.SOURCE_MOUSE) && !e.isFromSource(InputDevice.SOURCE_MOUSE_RELATIVE)
            && !e.isFromSource(InputDevice.SOURCE_TOUCHPAD)) return false;
        InputDevice d = e.getDevice();
        if (d == null || playerDevice(d)) return false;
        if (blockedMouseLogs < 3) { blockedMouseLogs++; Log.i(TAG, "kept from the game: pointer input from '" + d.getName() + "'"); }
        return true;
    }

    /**
     * Pointer capture (Winlator's cursor lock) only with a mouse the player can use: captured events bypass the activity's
     * dispatch, so a built-in pointer would reach Wine through it. Called by the activity before requestPointerCapture.
     */
    public static boolean allowPointerCapture() {
        for (int id : InputDevice.getDeviceIds()) {
            InputDevice d = InputDevice.getDevice(id);
            if (d != null && (d.getSources() & InputDevice.SOURCE_MOUSE) == InputDevice.SOURCE_MOUSE && playerDevice(d)) return true;
        }
        return false;
    }

    /** A generic motion event; true when it was a pad's sticks, triggers or hat, or a built-in pointer's (kept away). */
    public boolean onMotion(MotionEvent e) {
        if (blockBuiltInMouse(e)) return true;
        if (!PadReader.isPadMotion(e)) return false;
        PadState p = pad(e.getDeviceId());
        PadReader.motion(p, e);
        if (Math.abs(p.lx) > .5f || Math.abs(p.ly) > .5f || Math.abs(p.rx) > .5f || Math.abs(p.ry) > .5f || p.lt > .5f || p.rt > .5f
            || p.hat[0] || p.hat[1] || p.hat[2] || p.hat[3]) padUsed(e.getDeviceId());
        write();
        return true;
    }

    private PadState pad(int deviceId) {
        PadState p = pads.get(deviceId);
        if (p == null) { p = new PadState(); pads.put(deviceId, p); }
        return p;
    }

    private void padUsed(int deviceId) {
        lastPad = deviceId;
        lastWasTouch = false;
        if (!padMode) { padMode = true; updateLive(); }
    }

    /** The on-screen controller's state changed. */
    void touchChanged() {
        if (touch != null && touch.live()) lastWasTouch = true;
        write();
    }

    /** A touch on the hidden controller: with Show = Auto it comes back (until the next pad input). */
    boolean touchWhileHidden() {
        if (blocked || !ControlsSettings.SHOW_AUTO.equals(show) || !padMode) return false;
        padMode = false;
        lastWasTouch = true;
        updateLive();
        return true;
    }

    /** Every held input released to the game (the Menu opens, pause, focus loss): 02 §6.7. */
    public void release() {
        for (int i = 0; i < pads.size(); ++i) pads.valueAt(i).clear();
        touch.release();
        write();
    }

    private void updateLive() {
        boolean on = !blocked && (ControlsSettings.SHOW_ON.equals(show) || (ControlsSettings.SHOW_AUTO.equals(show) && !padMode));
        touch.setLive(on);
    }

    /** Watches the pause (the Menu's or the app's): while paused the controller hides and nothing is written. */
    private final Runnable tick = new Runnable() {
        @Override public void run() {
            boolean b;
            try { b = host.inputBlocked(); } catch (Throwable t) { b = false; }
            if (b != blocked) {
                blocked = b;
                if (b) release();
                updateLive();
                if (!b) write();
            }
            main.postDelayed(this, 200);
        }
    };

    /** Merges the controller and every pad (remap applied to the pads) into the one pad the game reads. */
    private void write() {
        boolean[] b = new boolean[PadState.COUNT];
        float lt = 0, rt = 0, lx = 0, ly = 0, rx = 0, ry = 0;
        if (!blocked) {
            for (int n = -1; n < pads.size(); ++n) {
                PadState s = n < 0 ? touch.state : pads.valueAt(n);
                int[] to = n < 0 ? null : remap;
                for (int i = 0; i < PadState.COUNT; ++i) {
                    int dest = to == null ? i : to[i];
                    float v = s.value(i);
                    if (v <= 0f) continue;
                    boolean trigger = i == PadState.LT || i == PadState.RT;
                    if (dest == PadState.LT) lt = Math.max(lt, trigger ? v : 1f);
                    else if (dest == PadState.RT) rt = Math.max(rt, trigger ? v : 1f);
                    else if (!trigger || v > .5f) b[dest] = true;
                }
                if (s.lx * s.lx + s.ly * s.ly > lx * lx + ly * ly) { lx = s.lx; ly = s.ly; }
                if (s.rx * s.rx + s.ry * s.ry > rx * rx + ry * ry) { rx = s.rx; ry = s.ry; }
            }
        }
        synchronized (out) {
            out.buttons = 0;
            for (int i = 0; i <= PadState.RS; ++i) out.setPressed(i, b[i]);
            out.setPressed(PadState.LT, lt >= 1f);
            out.setPressed(PadState.RT, rt >= 1f);
            out.triggerL = lt; out.triggerR = rt;
            out.thumbLX = lx; out.thumbLY = ly; out.thumbRX = rx; out.thumbRY = ry;
            out.dpad[0] = b[PadState.UP]; out.dpad[1] = b[PadState.RIGHT]; out.dpad[2] = b[PadState.DOWN]; out.dpad[3] = b[PadState.LEFT];
            try { host.writePad(out); } catch (Throwable t) { Log.w(TAG, "pad write failed: " + t); }
        }
    }

    // ---- vibration ----

    /**
     * The game's rumble (Wine → Winlator's fake evdev → WinHandler.triggerVibration), first: scaled by the Vibration
     * setting and played on the pad last used, or on the phone after touch input or when that pad has no motor.
     * Returns false when no game activity runs (Winlator's own handling then).
     */
    public static boolean rumble(int strong, int weak, int durationMs, int slot) {
        SekControls m = current;
        if (m == null) return false;
        try { m.playRumble(strong, weak, durationMs); } catch (Throwable t) { Log.w(TAG, "rumble failed: " + t); }
        return true;
    }

    private void playRumble(int strong, int weak, int durationMs) {
        if (rumbleLogs < 8) { ++rumbleLogs; Log.i(TAG, "rumble strong " + strong + " weak " + weak + " for " + durationMs + " ms"); }
        int pct = vibration;
        boolean stop = pct <= 0 || blocked || (strong <= 0 && weak <= 0);
        // Wine asks for "until stopped" as a long effect (or 0 ms); a stop follows, so cap it, never drop it.
        int ms = durationMs <= 0 ? 1000 : Math.min(durationMs, 5000);
        InputDevice dev = !lastWasTouch && lastPad >= 0 ? InputDevice.getDevice(lastPad) : null;
        if (dev != null && Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
            VibratorManager vm = dev.getVibratorManager();
            int[] ids = vm != null ? vm.getVibratorIds() : new int[0];
            if (ids.length >= 2) {
                play(vm.getVibrator(ids[0]), stop ? 0 : strong, pct, ms);
                play(vm.getVibrator(ids[1]), stop ? 0 : weak, pct, ms);
                return;
            }
            if (ids.length == 1) { play(vm.getVibrator(ids[0]), stop ? 0 : Math.max(strong, weak), pct, ms); return; }
        } else if (dev != null) {
            Vibrator v = dev.getVibrator();
            if (v != null && v.hasVibrator()) { play(v, stop ? 0 : Math.max(strong, weak), pct, ms); return; }
        }
        play((Vibrator) activity.getSystemService(Context.VIBRATOR_SERVICE), stop ? 0 : Math.max(strong, weak), pct, ms);
    }

    private static void play(Vibrator v, int magnitude, int pct, int ms) {
        if (v == null || !v.hasVibrator()) return;
        if (magnitude <= 0) { v.cancel(); return; }
        int amplitude = Math.max(1, Math.min(255, Math.round(magnitude / 65535f * 255f * pct / 100f)));
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) v.vibrate(VibrationEffect.createOneShot(ms, amplitude));
        else v.vibrate(ms);
    }

    boolean editingLayout() { return editingLayout; }
}
