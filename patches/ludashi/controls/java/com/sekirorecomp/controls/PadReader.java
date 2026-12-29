package com.sekirorecomp.controls;

import android.view.InputDevice;
import android.view.KeyEvent;
import android.view.MotionEvent;

/**
 * Sekiro port, Controls module: reads a physical pad's key and motion events into a {@link PadState}, with the face
 * buttons by position (02 §6.1: with the Menu's face-button check saying "swapped", the reported A/B and X/Y are swapped,
 * so the bottom button is always the game's A). Remapping happens later, when the sources are merged.
 */
final class PadReader {
    private PadReader() {}

    /** A physical game pad (not a virtual device, not a mouse that also claims a joystick source). */
    static boolean isPad(InputDevice d) {
        if (d == null || d.isVirtual()) return false;
        int s = d.getSources();
        boolean gamepad = (s & InputDevice.SOURCE_GAMEPAD) == InputDevice.SOURCE_GAMEPAD;
        boolean joystick = (s & InputDevice.SOURCE_JOYSTICK) == InputDevice.SOURCE_JOYSTICK && (s & InputDevice.SOURCE_MOUSE) == 0;
        return gamepad || joystick;
    }

    /** The PadState input a key code stands for, or -1 (not a pad input we pass on). */
    static int input(int code, boolean swap) {
        switch (code) {
            case KeyEvent.KEYCODE_BUTTON_A: return swap ? PadState.B : PadState.A;
            case KeyEvent.KEYCODE_BUTTON_B: return swap ? PadState.A : PadState.B;
            case KeyEvent.KEYCODE_BUTTON_X: return swap ? PadState.Y : PadState.X;
            case KeyEvent.KEYCODE_BUTTON_Y: return swap ? PadState.X : PadState.Y;
            case KeyEvent.KEYCODE_BUTTON_L1: return PadState.LB;
            case KeyEvent.KEYCODE_BUTTON_R1: return PadState.RB;
            case KeyEvent.KEYCODE_BUTTON_L2: return PadState.LT;
            case KeyEvent.KEYCODE_BUTTON_R2: return PadState.RT;
            case KeyEvent.KEYCODE_BUTTON_THUMBL: return PadState.LS;
            case KeyEvent.KEYCODE_BUTTON_THUMBR: return PadState.RS;
            case KeyEvent.KEYCODE_BUTTON_SELECT: return PadState.SELECT;
            case KeyEvent.KEYCODE_BUTTON_START: return PadState.START;
            case KeyEvent.KEYCODE_DPAD_UP: return PadState.UP;
            case KeyEvent.KEYCODE_DPAD_RIGHT: return PadState.RIGHT;
            case KeyEvent.KEYCODE_DPAD_DOWN: return PadState.DOWN;
            case KeyEvent.KEYCODE_DPAD_LEFT: return PadState.LEFT;
            default: return -1;
        }
    }

    /** The event comes from a pad (d-pad keys only when the device is a pad and the key is not a keyboard's). */
    static boolean fromPad(KeyEvent e) {
        int code = e.getKeyCode();
        InputDevice d = e.getDevice();
        if (KeyEvent.isGamepadButton(code)) return d == null || !d.isVirtual() || e.isFromSource(InputDevice.SOURCE_GAMEPAD);
        if (code < KeyEvent.KEYCODE_DPAD_UP || code > KeyEvent.KEYCODE_DPAD_RIGHT) return false;
        if (!isPad(d)) return false;
        return !e.isFromSource(InputDevice.SOURCE_KEYBOARD) || d.getKeyboardType() != InputDevice.KEYBOARD_TYPE_ALPHABETIC
            || e.isFromSource(InputDevice.SOURCE_GAMEPAD) || e.isFromSource(InputDevice.SOURCE_JOYSTICK);
    }

    /** Applies a key event; returns the input it changed, or -1. Repeats change nothing. */
    static int key(PadState p, KeyEvent e, boolean swap) {
        int i = input(e.getKeyCode(), swap);
        if (i < 0) return -1;
        if (e.getAction() == KeyEvent.ACTION_DOWN) p.in[i] = true;
        else if (e.getAction() == KeyEvent.ACTION_UP) p.in[i] = false;
        return i;
    }

    static boolean isPadMotion(MotionEvent e) {
        return (e.isFromSource(InputDevice.SOURCE_JOYSTICK) || e.isFromSource(InputDevice.SOURCE_GAMEPAD))
            && e.getActionMasked() == MotionEvent.ACTION_MOVE && isPad(e.getDevice());
    }

    /** Applies a joystick motion event (the latest sample; history only matters for drawing). */
    static void motion(PadState p, MotionEvent e) {
        InputDevice d = e.getDevice();
        p.lx = centered(e, d, MotionEvent.AXIS_X);
        p.ly = centered(e, d, MotionEvent.AXIS_Y);
        boolean z = d != null && d.getMotionRange(MotionEvent.AXIS_Z, e.getSource()) != null;
        p.rx = centered(e, d, z ? MotionEvent.AXIS_Z : MotionEvent.AXIS_RX);
        p.ry = centered(e, d, z ? MotionEvent.AXIS_RZ : MotionEvent.AXIS_RY);
        float l = e.getAxisValue(MotionEvent.AXIS_LTRIGGER), r = e.getAxisValue(MotionEvent.AXIS_RTRIGGER);
        p.lt = clamp01(Math.max(l, e.getAxisValue(MotionEvent.AXIS_BRAKE)));
        p.rt = clamp01(Math.max(r, e.getAxisValue(MotionEvent.AXIS_GAS)));
        float hx = e.getAxisValue(MotionEvent.AXIS_HAT_X), hy = e.getAxisValue(MotionEvent.AXIS_HAT_Y);
        p.hat[0] = hy < -.5f; p.hat[1] = hx > .5f; p.hat[2] = hy > .5f; p.hat[3] = hx < -.5f;
    }

    private static float clamp01(float v) { return Float.isFinite(v) ? Math.max(0f, Math.min(1f, v)) : 0f; }

    private static float centered(MotionEvent e, InputDevice d, int axis) {
        float v = e.getAxisValue(axis);
        float flat = .08f;
        if (d != null) {
            InputDevice.MotionRange range = d.getMotionRange(axis, e.getSource());
            if (range == null) return 0f;
            flat = Math.max(flat, range.getFlat());
        }
        if (!Float.isFinite(v) || Math.abs(v) <= flat) return 0f;
        return Math.max(-1f, Math.min(1f, v));
    }
}
