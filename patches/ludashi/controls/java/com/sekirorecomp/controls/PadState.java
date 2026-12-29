package com.sekirorecomp.controls;

/**
 * Sekiro port, Controls module: one input source's state (a physical pad, or the on-screen controller), by position:
 * {@link #in} holds the sixteen digital inputs in the order of {@link #NAMES} (face buttons already by position), the
 * sticks are -1..1 with y down (as Android and evdev), the triggers 0..1.
 */
final class PadState {
    static final int A = 0, B = 1, X = 2, Y = 3, LB = 4, RB = 5, SELECT = 6, START = 7, LS = 8, RS = 9, LT = 10, RT = 11;
    static final int UP = 12, RIGHT = 13, DOWN = 14, LEFT = 15, COUNT = 16;
    /** Xbox names (Sekiro's prompts with an XInput pad), used by Remap buttons and the stored map. */
    static final String[] NAMES = {
        "A", "B", "X", "Y", "LB", "RB", "SELECT", "START", "LS", "RS", "LT", "RT", "D-pad up", "D-pad right", "D-pad down", "D-pad left"
    };
    /** Stored keys (no spaces). */
    static final String[] KEYS = {
        "a", "b", "x", "y", "lb", "rb", "select", "start", "ls", "rs", "lt", "rt", "up", "right", "down", "left"
    };

    final boolean[] in = new boolean[COUNT];
    /** The hat's d-pad (some pads report it as an axis, others as keys: both count). */
    final boolean[] hat = new boolean[4];
    float lx, ly, rx, ry, lt, rt;

    void clear() {
        java.util.Arrays.fill(in, false);
        java.util.Arrays.fill(hat, false);
        lx = ly = rx = ry = lt = rt = 0f;
    }

    boolean pressed(int i) {
        if (i >= UP) return in[i] || hat[i - UP];
        if (i == LT) return in[LT] || lt > .5f;
        if (i == RT) return in[RT] || rt > .5f;
        return in[i];
    }

    /** Analog value of input i (triggers: their travel; everything else 0 or 1). */
    float value(int i) {
        if (i == LT) return Math.max(in[LT] ? 1f : 0f, lt);
        if (i == RT) return Math.max(in[RT] ? 1f : 0f, rt);
        return pressed(i) ? 1f : 0f;
    }

    static int index(String key) {
        for (int i = 0; i < COUNT; ++i) if (KEYS[i].equals(key)) return i;
        return -1;
    }
}
