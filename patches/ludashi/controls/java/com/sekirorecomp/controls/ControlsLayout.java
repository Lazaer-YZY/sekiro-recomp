// Adapted from TouchControlLayout of Lost Odyssey Recomp by freefrank (GPL-3.0), through two earlier ports of ours; changed for this one in December 2026.
package com.sekirorecomp.controls;

/**
 * Sekiro port, Controls module: screen-relative positions of the fifteen movable parts of the on-screen controller, with
 * Xbox names (Sekiro shows Xbox prompts for the XInput pad it reads). Distances are in units (the stick's radius) from the
 * screen edges, so the layout keeps its shape on 16:9 and wider screens. Design: our notes §2.
 */
final class ControlsLayout {
    static final int LEFT_STICK = 0, RIGHT_STICK = 1, DPAD = 2;
    static final int A = 3, B = 4, X = 5, Y = 6, LS = 7, RS = 8;
    static final int LB = 9, LT = 10, SELECT = 11, START = 12, RT = 13, RB = 14;
    static final int COUNT = 15;
    static final String[] NAMES = {
        "LEFT STICK", "RIGHT STICK", "D-PAD", "A", "B", "X", "Y", "LS", "RS", "LB", "LT", "SELECT", "START", "RT", "RB"
    };
    /** What each control does in Sekiro with the game's default buttons (shown in the layout editor only). */
    static final String[] ACTIONS = {
        "move", "camera", "use / switch item", "jump", "dodge · sprint", "interact", "switch tool", "crouch", "lock on",
        "deflect · guard", "grapple", "", "menu", "prosthetic", "attack"
    };
    static final float MIN_SIZE = 0.60f, MAX_SIZE = 1.40f;
    /** Per-control size (Edit layout's - / +), on top of the overall size. */
    static final float MIN_SCALE = 0.60f, MAX_SCALE = 1.60f, SCALE_STEP = 0.10f;
    /**
     * The Menu bubble hangs from the top centre at a fixed size in dp (it does not follow Size), so the room kept around it
     * is in dp too: half its width and its height, with a little slack. Measured 70 x 30 dp on the S10.
     */
    static final float MENU_X = .5f, MENU_HALF_W_DP = 42f, MENU_H_DP = 36f;
    /** Screen density (px per dp), set by the controller view. */
    static float density = 3f;
    /** Top strip kept clear. */
    static final float TOP_SAFE = .04f;
    /** Face buttons' distance from the diamond's centre, in units. */
    static final float FACE_SPREAD = .91f;
    /** D-pad: the four squares' distance from its centre and their half side, in units. */
    static final float DPAD_SPREAD = .62f, DPAD_HALF = .28f;
    /**
     * The layout style (the Menu's "Layout"; prefs "style"): THUMB ("Thumb arc", the default since 2026-12-22, after the
     * look of the DS2 port) or CLASSIC (the first layout). Set by the controller view before it builds or draws a layout.
     * THUMB draws LB / RB as wide buttons like LT / RT and calls SELECT "BACK".
     */
    static final String CLASSIC = "classic", THUMB = "thumb";
    static boolean thumb = true;
    /** Thumb arc: the wide shoulder buttons' half width and half height, in units; the gap between the 2x2 block's columns. */
    static final float WIDE_HW = .76f, WIDE_HH = .34f, BLOCK_COL = .83f;

    /** The control's name as drawn (Xbox names; BACK, L3 and R3 in the Thumb arc layout, as in our picture). */
    static String name(int id) {
        if (thumb && id == SELECT) return "BACK";
        if (thumb && id == LS) return "L3";
        if (thumb && id == RS) return "R3";
        return NAMES[id];
    }

    final float[] x = new float[COUNT];
    final float[] y = new float[COUNT];
    final float[] scale = new float[COUNT];
    final boolean[] visible = new boolean[COUNT];
    float size = 1.0f;
    float opacity = 1.0f;

    /**
     * Sekiro's default layout. Left thumb: move stick bottom-left, LS (crouch) beside it, the d-pad (items) to its right.
     * Right thumb: the A B X Y diamond bottom-right; RB (attack) and LB (deflect), the two most used, as big round buttons
     * on an arc left of the diamond; RT (prosthetic) and LT (grapple) above; RS (lock on) at the bottom left of RB. SELECT
     * and START either side of the Menu bubble. No right stick: the camera turns by a swipe on the free right part of the
     * screen (the editor's SHOW brings the stick back).
     */
    static ControlsLayout defaults(int width, int height, float unit) {
        return thumb ? thumbArc(width, height, unit) : classic(width, height, unit);
    }

    /**
     * Thumb arc (approved 2026-12-22, previews out/laneB_touch/preview_thumbarc_*.png): the left stick, the d-pad
     * and the A B X Y diamond on one horizontal line at 64.5 % of the height (A just above Sekiro's item panel on 16:9); a
     * 2x2 block of wide LT RT / LB RB at the top right, centred on the diamond's vertical line; L3 and R3 level with Y at
     * the two edges; BACK and START mirrored either side of the Menu bubble, level with the block's top row.
     */
    static ControlsLayout thumbArc(int width, int height, float unit) {
        ControlsLayout r = new ControlsLayout();
        float w = Math.max(1, width), h = Math.max(1, height);
        float cx = w - 1.90f * unit, cy = .645f * h, s = FACE_SPREAD * unit;
        r.set(A, cx / w, (cy + s) / h);
        r.set(B, (cx + s) / w, cy / h);
        r.set(X, (cx - s) / w, cy / h);
        r.set(Y, cx / w, (cy - s) / h);
        float row1 = h * TOP_SAFE + .72f * unit, row2 = row1 + .86f * unit, col = BLOCK_COL * unit;
        r.set(LT, (cx - col) / w, row1 / h);
        r.set(RT, (cx + col) / w, row1 / h);
        r.set(LB, (cx - col) / w, row2 / h);
        r.set(RB, (cx + col) / w, row2 / h);
        r.set(RS, (w - .62f * unit) / w, (cy - s) / h);
        r.set(LS, .62f * unit / w, (cy - s) / h);
        r.set(LEFT_STICK, 1.85f * unit / w, cy / h);
        r.set(DPAD, 4.05f * unit / w, cy / h);
        float beside = MENU_HALF_W_DP * density + 1.10f * unit;
        r.set(SELECT, (MENU_X * w - beside) / w, row1 / h);
        r.set(START, (MENU_X * w + beside) / w, row1 / h);
        r.set(RIGHT_STICK, (cx - 4.60f * unit) / w, cy / h);
        r.visible[RIGHT_STICK] = false;
        r.clampAll(width, height, unit);
        return r;
    }

    /** The first layout (Menu: Layout Classic). */
    static ControlsLayout classic(int width, int height, float unit) {
        ControlsLayout r = new ControlsLayout();
        float w = Math.max(1, width), h = Math.max(1, height);
        float topRow = height * TOP_SAFE + .45f * unit;
        float beside = MENU_HALF_W_DP * density + .60f * unit;
        r.set(SELECT, (MENU_X * w - beside) / w, topRow / h);
        r.set(START, (MENU_X * w + beside) / w, topRow / h);
        r.set(LEFT_STICK, 1.80f * unit / w, 1 - 1.85f * unit / h);
        r.set(LS, 3.05f * unit / w, 1 - .55f * unit / h);
        r.set(DPAD, 4.40f * unit / w, 1 - 1.30f * unit / h);
        float cx = w - 1.90f * unit, cy = h - 1.90f * unit, s = FACE_SPREAD * unit;
        r.set(A, cx / w, (cy + s) / h);
        r.set(B, (cx + s) / w, cy / h);
        r.set(X, (cx - s) / w, cy / h);
        r.set(Y, cx / w, (cy - s) / h);
        r.set(RB, (cx - 2.15f * unit) / w, (cy + .50f * unit) / h);
        r.set(LB, (cx - 1.85f * unit) / w, (cy - .85f * unit) / h);
        r.set(RT, (cx + .20f * unit) / w, (cy - 2.25f * unit) / h);
        r.set(LT, (cx - 2.00f * unit) / w, (cy - 2.25f * unit) / h);
        r.set(RS, (cx - 3.30f * unit) / w, (cy + 1.00f * unit) / h);
        r.set(RIGHT_STICK, (cx - 4.60f * unit) / w, (cy + .55f * unit) / h);
        r.visible[RIGHT_STICK] = false;
        r.clampAll(width, height, unit);
        return r;
    }

    private void set(int id, float px, float py) {
        x[id] = px;
        y[id] = py;
        scale[id] = 1f;
        visible[id] = true;
    }

    ControlsLayout copy() {
        ControlsLayout r = new ControlsLayout();
        System.arraycopy(x, 0, r.x, 0, COUNT);
        System.arraycopy(y, 0, r.y, 0, COUNT);
        System.arraycopy(scale, 0, r.scale, 0, COUNT);
        System.arraycopy(visible, 0, r.visible, 0, COUNT);
        r.size = size;
        r.opacity = opacity;
        return r;
    }

    float pixelX(int id, int width) { return x[id] * width; }
    float pixelY(int id, int height) { return y[id] * height; }

    static float clampScale(float value) {
        return Float.isFinite(value) ? Math.max(MIN_SCALE, Math.min(MAX_SCALE, value)) : 1f;
    }

    /** The triggers (and in the Thumb arc LB / RB) are wide rounded rectangles; everything else is round. */
    static boolean isRect(int id) { return id == LT || id == RT || (thumb && (id == LB || id == RB)); }

    /** Keeps the entire touch target on screen, below the top strip and clear of the Menu bubble. */
    void move(int id, float px, float py, int width, int height, float unit) {
        float elementUnit = unit * scale[id];
        float marginX = Math.min(hitHalfWidth(id) * elementUnit, width * .45f);
        float marginY = Math.min(hitHalfHeight(id) * elementUnit, height * .45f);
        float maxY = Math.max(marginY, height - marginY);
        px = Math.max(marginX, Math.min(width - marginX, px));
        float minY = Math.min(maxY, marginY + height * TOP_SAFE);
        py = Math.max(minY, Math.min(maxY, py));
        // The Menu bubble stays reachable: a control dragged into it takes the nearest free spot beside or below it.
        float menuX = MENU_X * width;
        float clearX = marginX + MENU_HALF_W_DP * density, below = marginY + MENU_H_DP * density;
        float dx = px - menuX;
        if (Math.abs(dx) < clearX && py < below) {
            float side = menuX + (dx < 0f ? -clearX : clearX);
            float best = Float.POSITIVE_INFINITY, bestX = px, bestY = Math.min(maxY, below);
            if (below <= maxY) { best = Math.abs(below - py); bestY = below; }
            if (side >= marginX && side <= width - marginX && Math.abs(side - px) < best) { bestX = side; bestY = py; }
            px = Math.max(marginX, Math.min(width - marginX, bestX));
            py = bestY;
        }
        x[id] = px / width;
        y[id] = py / height;
    }

    void clampAll(int width, int height, float unit) {
        for (int id = 0; id < COUNT; ++id) move(id, pixelX(id, width), pixelY(id, height), width, height, unit);
    }

    /** Drawn radius of a round control, in units (before its scale). */
    static float radius(int id) {
        if (id == LEFT_STICK || id == RIGHT_STICK) return 1f;
        if (id == RB) return .60f;
        if (id == LB) return .55f;
        if (id == SELECT || id == START) return .30f;
        if (id == LS || id == RS) return .38f;
        return .45f;
    }

    /** Touch radius of a round control, in units (before its scale). */
    static float hitRadius(int id) {
        if (id == LEFT_STICK || id == RIGHT_STICK) return 1.04f;
        if (id == DPAD) return DPAD_SPREAD + DPAD_HALF + .12f;
        if (id == SELECT || id == START) return .45f;
        if (id == LS || id == RS) return .46f;
        return radius(id) + .06f;
    }

    /** Half the touch box of a control, in units (round controls: their radius). */
    static float hitHalfWidth(int id) { return isRect(id) ? .82f : hitRadius(id); }
    static float hitHalfHeight(int id) { return isRect(id) ? .40f : hitRadius(id); }
    /** SELECT / START: the drawn pill's half width (wider in the Thumb arc, as previewed). */
    static float pillHalfWidth() { return thumb ? .50f : .42f; }
}
