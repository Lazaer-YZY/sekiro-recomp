// Adapted from TouchControlsView of Lost Odyssey Recomp by freefrank (GPL-3.0), through two earlier ports of ours; changed for this one in December 2026.
package com.sekirorecomp.controls;

import android.content.Context;
import android.content.SharedPreferences;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Paint;
import android.graphics.Path;
import android.util.SparseArray;
import android.view.InputDevice;
import android.view.MotionEvent;
import android.view.View;

/**
 * Sekiro port, Controls module: the on-screen controller (another port's: its look, its layout editor, drag-to-look),
 * with Xbox names and Sekiro's layout (ControlsLayout). Its state goes to {@link SekControls}, which merges it with the
 * physical pads into the one XInput pad the game reads.
 *
 * The view covers the game area and takes every touch on it, drawn or not (02 §6.8): a touch passed on would move
 * Winlator's mouse, and a mouse switches Sekiro to keyboard prompts. Design: our notes.
 */
final class TouchController extends View {
    private static final class Pointer {
        final int element;
        float x, y;
        /** Thumb arc: this touch landed between LB and RB and presses both while it stays on the pair. */
        boolean both;
        Pointer(int element, float x, float y) { this.element = element; this.x = x; this.y = y; }
    }

    /** The PadState input each control presses (the sticks and the d-pad are handled apart). */
    private static final int[] INPUT = {
        -1, -1, -1, PadState.A, PadState.B, PadState.X, PadState.Y, PadState.LS, PadState.RS,
        PadState.LB, PadState.LT, PadState.SELECT, PadState.START, PadState.RT, PadState.RB
    };

    private final SekControls owner;
    private final SharedPreferences prefs;
    final PadState state = new PadState();
    private final SparseArray<Pointer> pointers = new SparseArray<>();
    private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Path path = new Path();
    private ControlsLayout layout, draft;
    private boolean editing;
    /** Drawn and acting (false: hidden by Show, by a pad in Auto, or while the game is paused); touches are taken anyway. */
    private boolean live = true;
    private Runnable onEditDone;
    private int dragPointer = -1, toolbarPointer = -1, selected = -1, toolbarPressed = -1;
    private float dragOffsetX, dragOffsetY, baseUnit, maxUnit;
    private final boolean[] shown = new boolean[ControlsLayout.COUNT];
    private float shownLx, shownLy, shownRx, shownRy;
    private boolean dpadUp, dpadDown, dpadLeft, dpadRight;
    /** A touch that showed the hidden controller (Auto): it presses nothing until it lifts. */
    private int wakePointer = -1;

    // Swipe camera (as in another port, from the DS2 port): a drag on the right part of the screen, away from the controls, turns
    // the camera. The finger's speed becomes a right-stick deflection, sampled once per display frame, so the camera
    // stops when the finger stops.
    /** Touches that start left of this share of the width never look (the left stick's side). */
    private static final float LOOK_MIN_X = .35f;
    /** Finger speed (units per second) that gives a full deflection at 100 % camera speed (the DS2 port's value). */
    /** Shortest press the game gets (two frames at 30 fps). */
    private static final long MIN_PRESS_MS = 70;
    private final long[] pressedSince = new long[PadState.COUNT];
    private final boolean[] wasPressed = new boolean[PadState.COUNT];
    private final Runnable republish = this::publish;
    private static final float LOOK_FULL_RATE = 8f;
    /** Slower than this (units per second) counts as a still finger. */
    private static final float LOOK_MIN_RATE = .35f;
    /** Smallest deflection sent while the finger moves: past the game's stick dead zone (DS2's value; Sekiro's is
     *  checked on the device). */
    private static final float LOOK_FLOOR = .36f;
    /** A drag axis slower than this share of the other one is left out (a sideways drag does not tilt the view). */
    private static final float LOOK_MINOR_AXIS = .35f;
    private float lookSpeed = 1f;
    private int lookPointer = -1;
    private float lookLastX, lookLastY, lookAccX, lookAccY, lookVelX, lookVelY;
    private long lookTickNanos;
    private boolean lookTickPosted;
    private final Runnable lookTick = this::onLookTick;

    TouchController(Context context, SekControls owner) {
        super(context);
        this.owner = owner;
        ControlsLayout.density = context.getResources().getDisplayMetrics().density;
        prefs = ControlsSettings.prefs(context);
        setContentDescription("On-screen controller");
        setFocusable(false);
    }

    private static float bounded(float value, float minimum, float maximum, float fallback) {
        return Float.isFinite(value) ? Math.max(minimum, Math.min(maximum, value)) : fallback;
    }

    @Override
    protected void onSizeChanged(int width, int height, int oldWidth, int oldHeight) {
        super.onSizeChanged(width, height, oldWidth, oldHeight);
        if (width <= 0 || height <= 0) return;
        baseUnit = Math.min(width * .0715f, height * .1625f);
        // The largest unit at which the default layout still fits: the d-pad clear of RS across the screen
        // (11.08 units, plus a gap) and START clear of LT down it (5.45 units in 96 % of the height). Size above it
        // (on a phone, about 115-120 %) draws no larger, so no control covers another.
        maxUnit = Math.min(width / 11.4f, height * .176f);
        load();
    }

    /** (Re)reads the layout and the look from the settings: at start and after the Menu's Apply. */
    void load() {
        int width = getWidth(), height = getHeight();
        if (width <= 0 || height <= 0) return;
        ControlsSettings s = ControlsSettings.load(getContext());
        ControlsLayout.thumb = ControlsLayout.THUMB.equals(ControlsSettings.style(getContext()));
        float size = bounded(s.size / 100f, ControlsLayout.MIN_SIZE, ControlsLayout.MAX_SIZE, 1f);
        ControlsLayout fresh = ControlsLayout.defaults(width, height, unitFor(size));
        fresh.size = size;
        fresh.opacity = bounded(s.opacity / 100f, .25f, 1f, 1f);
        lookSpeed = bounded(s.camera / 100f, .25f, 3f, 1f);
        if (prefs.getInt("layout_version", 0) == 1) {
            for (int id = 0; id < ControlsLayout.COUNT; ++id) {
                float storedX = prefs.getFloat("x_" + id, fresh.x[id]), storedY = prefs.getFloat("y_" + id, fresh.y[id]);
                if (Float.isFinite(storedX)) fresh.x[id] = storedX;
                if (Float.isFinite(storedY)) fresh.y[id] = storedY;
                fresh.scale[id] = ControlsLayout.clampScale(prefs.getFloat("scale_" + id, 1f));
                fresh.visible[id] = prefs.getBoolean("visible_" + id, fresh.visible[id]);
            }
        }
        layout = fresh;
        layout.clampAll(width, height, unitFor(layout.size));
        if (draft != null) { draft.size = layout.size; draft.opacity = layout.opacity; draft.clampAll(width, height, unitFor(draft.size)); }
        release();
    }

    // ---- what SekControls uses ----

    /** Every finger lifted, as far as the game is concerned. */
    void release() {
        pointers.clear();
        dragPointer = toolbarPointer = toolbarPressed = -1;
        endLook();
        publish();
    }

    /** Shown and acting (false: drawn empty, every touch still taken). */
    void setLive(boolean on) {
        if (live == on) return;
        live = on;
        if (!on) release(); else invalidate();
    }

    boolean live() { return live; }

    void edit(Runnable done) {
        if (layout == null) { if (done != null) done.run(); return; }
        release();
        onEditDone = done;
        draft = layout.copy();
        draft.clampAll(getWidth(), getHeight(), unitFor(draft.size));
        editing = true;
        selected = -1;
        invalidate();
    }

    boolean isEditing() { return editing; }

    // ---- geometry ----

    private ControlsLayout active() { return editing ? draft : layout; }
    private float unit() { return unitFor(active().size); }
    private float unitFor(float size) { return Math.min(baseUnit * size, maxUnit); }
    private float px(int id) { return active().pixelX(id, getWidth()); }
    private float py(int id) { return active().pixelY(id, getHeight()); }
    private float elementUnit(int id) { return unit() * active().scale[id]; }

    /** How far (x, y) is into control {@code id}'s touch area: below 1 inside, 0 at its centre. */
    private float hitDistance(int id, float x, float y) {
        float unit = elementUnit(id);
        float dx = (x - px(id)) / (ControlsLayout.hitHalfWidth(id) * unit);
        float dy = (y - py(id)) / (ControlsLayout.hitHalfHeight(id) * unit);
        if (ControlsLayout.isRect(id)) { float edge = Math.max(Math.abs(dx), Math.abs(dy)); return edge * edge; }
        return dx * dx + dy * dy;
    }

    private boolean hit(int id, float x, float y) { return hitDistance(id, x, y) <= 1f; }

    // ---- Thumb arc: LB and RB as one pair (both visible, side by side on one row, as the default puts them) ----

    /** Room into each button from the gap that still counts as "between", in units. */
    private static final float BETWEEN = .12f;

    private boolean shoulderPair() {
        ControlsLayout l = active();
        if (!ControlsLayout.thumb || !l.visible[ControlsLayout.LB] || !l.visible[ControlsLayout.RB]) return false;
        float unit = unit();
        float dy = Math.abs(py(ControlsLayout.LB) - py(ControlsLayout.RB));
        float edges = Math.abs(px(ControlsLayout.RB) - px(ControlsLayout.LB))
            - (elementUnit(ControlsLayout.LB) + elementUnit(ControlsLayout.RB)) * ControlsLayout.WIDE_HW;
        return dy < .30f * unit && edges < .40f * unit;
    }

    /** In the strip from the gap's middle .. BETWEEN units into each button, at the buttons' height. */
    private boolean betweenShoulders(float x, float y) {
        float l = px(ControlsLayout.LB), r = px(ControlsLayout.RB);
        float lu = elementUnit(ControlsLayout.LB), ru = elementUnit(ControlsLayout.RB);
        float lEdge = Math.min(l, r) + (l < r ? lu : ru) * ControlsLayout.WIDE_HW;   // inner edge of the left one
        float rEdge = Math.max(l, r) - (l < r ? ru : lu) * ControlsLayout.WIDE_HW;   // inner edge of the right one
        float room = BETWEEN * unit(), half = Math.max(lu, ru) * ControlsLayout.hitHalfHeight(ControlsLayout.LB);
        float midY = (py(ControlsLayout.LB) + py(ControlsLayout.RB)) * .5f;
        return x >= lEdge - room && x <= rEdge + room && Math.abs(y - midY) <= half;
    }

    /** On the pair: inside either button's touch box, or between them. */
    private boolean onShoulderPair(float x, float y) {
        return hit(ControlsLayout.LB, x, y) || hit(ControlsLayout.RB, x, y) || betweenShoulders(x, y);
    }

    private int elementAt(float x, float y, boolean includeHidden) {
        int best = -1;
        float bestDistance = Float.POSITIVE_INFINITY;
        for (int id = 0; id < ControlsLayout.COUNT; ++id) {
            if (!includeHidden && !active().visible[id]) continue;
            float distance = hitDistance(id, x, y);
            if (distance <= 1f && distance < bestDistance) { best = id; bestDistance = distance; }
        }
        return best;
    }

    // ---- the pad state ----

    private void publish() {
        if (owner == null) return; // a View call from the super constructor
        state.clear();
        java.util.Arrays.fill(shown, false);
        float lx = 0, ly = 0, rx = 0, ry = 0;
        boolean left = false, right = false;
        dpadUp = dpadDown = dpadLeft = dpadRight = false;
        if (!editing && live && layout != null && baseUnit > 0f) {
            for (int i = 0; i < pointers.size(); ++i) {
                Pointer pointer = pointers.valueAt(i);
                int id = pointer.element;
                if (!layout.visible[id]) continue;
                float unit = elementUnit(id);
                if ((id == ControlsLayout.LEFT_STICK && !left) || (id == ControlsLayout.RIGHT_STICK && !right)) {
                    float dx = (pointer.x - px(id)) / unit, dy = (pointer.y - py(id)) / unit;
                    float length = (float) Math.hypot(dx, dy);
                    if (length > 1f) { dx /= length; dy /= length; }
                    if (Math.abs(dx) < .12f && Math.abs(dy) < .12f) { dx = 0; dy = 0; } // DS2's small dead zone
                    if (id == ControlsLayout.LEFT_STICK) { lx = dx; ly = dy; left = true; }
                    else { rx = dx; ry = dy; right = true; }
                } else if (id == ControlsLayout.DPAD) {
                    // One direction at a time, the one the finger is furthest towards (DS2: a press between two
                    // squares must not cycle two items).
                    float dx = (pointer.x - px(id)) / unit, dy = (pointer.y - py(id)) / unit;
                    if (Math.max(Math.abs(dx), Math.abs(dy)) >= .25f) {
                        if (Math.abs(dx) > Math.abs(dy)) { if (dx < 0f) dpadLeft = true; else dpadRight = true; }
                        else if (dy < 0f) dpadUp = true; else dpadDown = true;
                    }
                } else if ((id == ControlsLayout.LB || id == ControlsLayout.RB) && shoulderPair()) {
                    // Thumb arc: guard (LB) and attack (RB) sit side by side under one thumb. The button a touch started
                    // on stays held while the finger stays on the pair; the other one is pressed while the finger is on
                    // it or between the two; a touch that started between them holds both.
                    boolean onPair = onShoulderPair(pointer.x, pointer.y), between = betweenShoulders(pointer.x, pointer.y);
                    int other = id == ControlsLayout.LB ? ControlsLayout.RB : ControlsLayout.LB;
                    boolean first = onPair, second = pointer.both ? onPair : hit(other, pointer.x, pointer.y) || between;
                    if (first) { shown[id] = true; state.in[INPUT[id]] = true; }
                    if (second) { shown[other] = true; state.in[INPUT[other]] = true; }
                } else if (INPUT[id] >= 0 && hit(id, pointer.x, pointer.y)) {
                    shown[id] = true;
                    state.in[INPUT[id]] = true;
                }
            }
            if (!right && lookPointer != -1) {
                // Like a mouse: a drag to the right turns right, a drag up looks up (y is down here). Per axis, as a
                // game's dead zone is per axis; a much slower second axis is dropped so a sideways drag stays level.
                float speedX = Math.abs(lookVelX), speedY = Math.abs(lookVelY);
                if (speedY < speedX * LOOK_MINOR_AXIS) speedY = 0f;
                if (speedX < speedY * LOOK_MINOR_AXIS) speedX = 0f;
                rx = Math.signum(lookVelX) * lookDeflection(speedX);
                ry = Math.signum(lookVelY) * lookDeflection(speedY);
            }
        }
        state.in[PadState.UP] = dpadUp; state.in[PadState.DOWN] = dpadDown;
        state.in[PadState.LEFT] = dpadLeft; state.in[PadState.RIGHT] = dpadRight;
        // A quick tap can press and lift inside one game frame, which the game never sees: every press lasts at least
        // MIN_PRESS_MS. Not while hidden, editing or released for the Menu: those let go at once.
        boolean holdShort = !editing && live;
        long now = android.os.SystemClock.uptimeMillis(), wait = 0;
        for (int i = 0; i < PadState.COUNT; ++i) {
            if (state.in[i]) {
                if (!wasPressed[i]) pressedSince[i] = now;
            } else if (holdShort && wasPressed[i] && now - pressedSince[i] < MIN_PRESS_MS) {
                state.in[i] = true;
                wait = Math.max(wait, MIN_PRESS_MS - (now - pressedSince[i]));
            }
            wasPressed[i] = state.in[i];
        }
        removeCallbacks(republish);
        if (wait > 0) postDelayed(republish, wait);
        state.lx = lx; state.ly = ly; state.rx = rx; state.ry = ry;
        shownLx = lx; shownLy = ly; shownRx = rx; shownRy = ry;
        owner.touchChanged();
        invalidate();
    }

    /** Stick deflection (0..1) for a finger speed along one axis, in units per second. */
    private float lookDeflection(float speed) {
        if (speed < LOOK_MIN_RATE) return 0f;
        return LOOK_FLOOR + (1f - LOOK_FLOOR) * Math.min(1f, speed * lookSpeed / LOOK_FULL_RATE);
    }

    /** Once per display frame while a look drag is down: the finger's movement since the last frame becomes its speed
     *  (units per second, smoothed over about two frames), which publish() turns into a right-stick deflection. */
    private void onLookTick() {
        lookTickPosted = false;
        if (lookPointer == -1) { lookVelX = lookVelY = 0f; return; }
        long now = System.nanoTime();
        float seconds = Math.max(1e-3f, (now - lookTickNanos) / 1e9f);
        lookTickNanos = now;
        float unit = Math.max(1f, unit());
        float rateX = lookAccX / unit / seconds, rateY = lookAccY / unit / seconds;
        lookAccX = lookAccY = 0f;
        lookVelX = lookVelX * .5f + rateX * .5f;
        lookVelY = lookVelY * .5f + rateY * .5f;
        publish();
        postLookTick();
    }

    private void postLookTick() {
        if (lookTickPosted || lookPointer == -1) return;
        lookTickPosted = true;
        postOnAnimation(lookTick);
    }

    private void endLook() {
        lookPointer = -1;
        lookAccX = lookAccY = lookVelX = lookVelY = 0f;
    }

    // ---- touches ----

    @Override
    public boolean onTouchEvent(MotionEvent event) {
        if (!event.isFromSource(InputDevice.SOURCE_TOUCHSCREEN) && !event.isFromSource(InputDevice.SOURCE_STYLUS)) return false;
        if (layout == null) return true;
        int action = event.getActionMasked(), index = event.getActionIndex(), id = event.getPointerId(index);
        if (editing) return onEditorTouch(event, action, index, id);
        if (!live) {
            // Hidden: a touch shows the controller again when Show is Auto (SekControls decides); it presses nothing.
            if (action == MotionEvent.ACTION_DOWN && owner.touchWhileHidden()) wakePointer = id;
            return true;
        }
        if (action == MotionEvent.ACTION_DOWN || action == MotionEvent.ACTION_POINTER_DOWN) {
            if (id == wakePointer) return true;
            float x = event.getX(index), y = event.getY(index);
            int element = elementAt(x, y, false);
            // Thumb arc: the gap between LB and RB is the pair's (both), not a camera swipe.
            if (element < 0 && shoulderPair() && betweenShoulders(x, y)) element = ControlsLayout.LB;
            if (element < 0) {
                if (lookPointer == -1 && x >= getWidth() * LOOK_MIN_X) { // a camera swipe starts
                    lookPointer = id;
                    lookLastX = x;
                    lookLastY = y;
                    lookAccX = lookAccY = lookVelX = lookVelY = 0f;
                    lookTickNanos = System.nanoTime();
                    postLookTick();
                }
                return true;
            }
            Pointer pointer = new Pointer(element, x, y);
            if ((element == ControlsLayout.LB || element == ControlsLayout.RB) && shoulderPair() && betweenShoulders(x, y)) pointer.both = true;
            pointers.put(id, pointer);
            publish();
            return true;
        }
        if (action == MotionEvent.ACTION_MOVE) {
            for (int i = 0; i < event.getPointerCount(); ++i) {
                int pointerId = event.getPointerId(i);
                if (pointerId == lookPointer) {
                    float x = event.getX(i), y = event.getY(i);
                    lookAccX += x - lookLastX;
                    lookAccY += y - lookLastY;
                    lookLastX = x;
                    lookLastY = y;
                    continue;
                }
                Pointer pointer = pointers.get(pointerId);
                if (pointer != null) { pointer.x = event.getX(i); pointer.y = event.getY(i); }
            }
            publish();
            return true;
        }
        if (action == MotionEvent.ACTION_UP || action == MotionEvent.ACTION_POINTER_UP) {
            if (id == wakePointer) wakePointer = -1;
            if (id == lookPointer) endLook();
            pointers.remove(id);
            publish();
            return true;
        }
        if (action == MotionEvent.ACTION_CANCEL) { wakePointer = -1; release(); return true; }
        return true;
    }

    // ---- the layout editor (DS2's: drag a control, tap to select; SAVE, CANCEL, RESET, HIDE / SHOW, SIZE - / +) ----

    // Top left: the one area no default control uses at any Size (the triggers reach the middle at 100 %, S10 test).
    private static final float TOOLBAR_Y = .30f, TOOLBAR_LABEL_Y = .215f, TOOLBAR_LABEL_X = .285f;
    private static final int TOOLBAR_BUTTONS = 6;
    private static float toolbarCenter(int i) { return .075f + i * .084f; }

    private int toolbarAt(float x, float y) {
        if (Math.abs(y - getHeight() * TOOLBAR_Y) > getHeight() * .052f) return -1;
        for (int i = 0; i < TOOLBAR_BUTTONS; ++i)
            if (Math.abs(x - getWidth() * toolbarCenter(i)) <= getWidth() * .041f) return i;
        return -1;
    }

    /** Leaves the editor (SAVE or CANCEL, or the Menu taking over). */
    void leaveEditor(boolean save) {
        if (!editing) return;
        if (save) {
            layout = draft.copy();
            layout.clampAll(getWidth(), getHeight(), unitFor(layout.size));
            SharedPreferences.Editor editor = prefs.edit().putInt("layout_version", 1);
            for (int id = 0; id < ControlsLayout.COUNT; ++id) {
                editor.putFloat("x_" + id, layout.x[id]).putFloat("y_" + id, layout.y[id])
                    .putFloat("scale_" + id, layout.scale[id]).putBoolean("visible_" + id, layout.visible[id]);
            }
            editor.apply();
        }
        editing = false;
        draft = null;
        selected = -1;
        release();
        Runnable done = onEditDone;
        onEditDone = null;
        owner.editorClosed();
        if (done != null) done.run();
    }

    private void resetDraft() {
        dragPointer = -1;
        float size = draft.size, opacity = draft.opacity;
        draft = ControlsLayout.defaults(getWidth(), getHeight(), unitFor(size));
        draft.size = size;
        draft.opacity = opacity;
        selected = -1;
        invalidate();
    }

    private void scaleSelected(int direction) {
        if (selected < 0) return;
        float next = Math.round((draft.scale[selected] + direction * ControlsLayout.SCALE_STEP) * 10f) / 10f;
        draft.scale[selected] = ControlsLayout.clampScale(next);
        draft.move(selected, px(selected), py(selected), getWidth(), getHeight(), unit());
        invalidate();
    }

    private boolean onEditorTouch(MotionEvent event, int action, int index, int id) {
        if (action == MotionEvent.ACTION_DOWN || action == MotionEvent.ACTION_POINTER_DOWN) {
            float x = event.getX(index), y = event.getY(index);
            int toolbar = toolbarAt(x, y);
            if (toolbar >= 0) {
                if (toolbarPointer == -1) { toolbarPointer = id; toolbarPressed = toolbar; }
            } else if (dragPointer == -1) {
                int element = elementAt(x, y, true);
                selected = element;
                if (element >= 0) { dragPointer = id; dragOffsetX = px(element) - x; dragOffsetY = py(element) - y; }
            }
            invalidate();
            return true;
        }
        if (action == MotionEvent.ACTION_MOVE) {
            if (dragPointer != -1) {
                for (int i = 0; i < event.getPointerCount(); ++i) {
                    if (event.getPointerId(i) != dragPointer) continue;
                    draft.move(selected, event.getX(i) + dragOffsetX, event.getY(i) + dragOffsetY, getWidth(), getHeight(), unit());
                    invalidate();
                    break;
                }
            }
            return true;
        }
        if (action == MotionEvent.ACTION_UP || action == MotionEvent.ACTION_POINTER_UP) {
            if (id == dragPointer) dragPointer = -1;
            if (id == toolbarPointer) {
                int pressed = toolbarPressed;
                toolbarPointer = toolbarPressed = -1;
                if (pressed == toolbarAt(event.getX(index), event.getY(index))) {
                    if (pressed == 0) leaveEditor(true);
                    else if (pressed == 1) leaveEditor(false);
                    else if (pressed == 2) resetDraft();
                    else if (pressed == 3 && selected >= 0) { dragPointer = -1; draft.visible[selected] = !draft.visible[selected]; }
                    else if (pressed == 4) scaleSelected(-1);
                    else if (pressed == 5) scaleSelected(1);
                }
                invalidate();
            }
            return true;
        }
        if (action == MotionEvent.ACTION_CANCEL) { dragPointer = toolbarPointer = toolbarPressed = -1; return true; }
        return true;
    }

    // ---- drawing (the DS2 port's look, Xbox colours) ----

    private static final int FILL_IDLE = Color.argb(90, 0, 0, 0);
    private static final int FILL_ACTIVE = Color.argb(190, 70, 159, 214);
    private static final int OUTLINE = Color.argb(210, 222, 239, 249);

    /** The Xbox face buttons' colours, a little softened so they read on the dark fill. */
    private static int letterColor(int id) {
        switch (id) {
            case ControlsLayout.A: return Color.rgb(110, 200, 90);
            case ControlsLayout.B: return Color.rgb(240, 95, 85);
            case ControlsLayout.X: return Color.rgb(90, 150, 240);
            case ControlsLayout.Y: return Color.rgb(245, 200, 60);
            default: return Color.WHITE;
        }
    }

    private void color(int value, float opacity) {
        paint.setColor(Color.argb(Math.round(Color.alpha(value) * opacity), Color.red(value), Color.green(value), Color.blue(value)));
    }

    private void drawLabel(Canvas canvas, float x, float y, String label, float textSize, int textColor, float opacity) {
        paint.setStyle(Paint.Style.FILL);
        paint.setTextAlign(Paint.Align.CENTER);
        paint.setTextSize(textSize);
        paint.setFakeBoldText(true);
        color(textColor, opacity);
        canvas.drawText(label, x, y - (paint.ascent() + paint.descent()) * .5f, paint);
        paint.setFakeBoldText(false);
    }

    private void disc(Canvas canvas, float x, float y, float radius, boolean active, float opacity) {
        paint.setStyle(Paint.Style.FILL);
        color(active ? FILL_ACTIVE : FILL_IDLE, opacity);
        canvas.drawCircle(x, y, radius, paint);
        paint.setStyle(Paint.Style.STROKE);
        paint.setStrokeWidth(Math.max(2f, unit() * .015f));
        color(OUTLINE, opacity);
        canvas.drawCircle(x, y, radius, paint);
    }

    private void drawRoundRect(Canvas canvas, float x, float y, float halfWidth, float halfHeight, float corner,
                               String label, float textSize, boolean active, float opacity) {
        paint.setStyle(Paint.Style.FILL);
        color(active ? FILL_ACTIVE : FILL_IDLE, opacity);
        canvas.drawRoundRect(x - halfWidth, y - halfHeight, x + halfWidth, y + halfHeight, corner, corner, paint);
        paint.setStyle(Paint.Style.STROKE);
        paint.setStrokeWidth(Math.max(2f, unit() * .015f));
        color(OUTLINE, opacity);
        canvas.drawRoundRect(x - halfWidth, y - halfHeight, x + halfWidth, y + halfHeight, corner, corner, paint);
        if (!label.isEmpty()) drawLabel(canvas, x, y, label, textSize, Color.WHITE, opacity);
    }

    /** One d-pad square with a triangle pointing away from the centre (dirX, dirY: -1, 0 or 1). */
    private void drawDpadSquare(Canvas canvas, float x, float y, float half, int dirX, int dirY, boolean active, float opacity) {
        drawRoundRect(canvas, x, y, half, half, half * .3f, "", 1f, active, opacity);
        float size = half * .48f;
        path.reset();
        path.moveTo(x + dirX * size, y + dirY * size);
        path.lineTo(x - dirX * size * .6f + dirY * size, y - dirY * size * .6f + dirX * size);
        path.lineTo(x - dirX * size * .6f - dirY * size, y - dirY * size * .6f - dirX * size);
        path.close();
        paint.setStyle(Paint.Style.FILL);
        color(Color.WHITE, opacity);
        canvas.drawPath(path, paint);
    }

    private void drawStick(Canvas canvas, float x, float y, float unit, float axisX, float axisY, float opacity) {
        paint.setStyle(Paint.Style.FILL);
        color(Color.argb(72, 0, 0, 0), opacity);
        canvas.drawCircle(x, y, unit, paint);
        paint.setStyle(Paint.Style.STROKE);
        paint.setStrokeWidth(Math.max(2f, unit * .015f));
        color(OUTLINE, opacity);
        canvas.drawCircle(x, y, unit, paint);
        color(Color.argb(92, 222, 239, 249), opacity);
        canvas.drawCircle(x, y, unit * .68f, paint);
        paint.setStyle(Paint.Style.FILL);
        boolean moved = Math.abs(axisX) >= .12f || Math.abs(axisY) >= .12f;
        color(moved ? Color.argb(220, 70, 159, 214) : Color.argb(180, 175, 185, 191), opacity);
        canvas.drawCircle(x + axisX * unit * .55f, y + axisY * unit * .55f, unit * .40f, paint);
    }

    private void drawElement(Canvas canvas, int id) {
        ControlsLayout controls = active();
        if (!editing && !controls.visible[id]) return;
        float opacity = editing ? (controls.visible[id] ? Math.max(.70f, controls.opacity) : .40f) : controls.opacity;
        float x = px(id), y = py(id), unit = elementUnit(id);
        switch (id) {
            case ControlsLayout.LEFT_STICK: drawStick(canvas, x, y, unit, shownLx, shownLy, opacity); break;
            case ControlsLayout.RIGHT_STICK: drawStick(canvas, x, y, unit, shownRx, shownRy, opacity); break;
            case ControlsLayout.DPAD: {
                float spread = ControlsLayout.DPAD_SPREAD * unit, half = ControlsLayout.DPAD_HALF * unit;
                drawDpadSquare(canvas, x, y - spread, half, 0, -1, dpadUp, opacity);
                drawDpadSquare(canvas, x, y + spread, half, 0, 1, dpadDown, opacity);
                drawDpadSquare(canvas, x - spread, y, half, -1, 0, dpadLeft, opacity);
                drawDpadSquare(canvas, x + spread, y, half, 1, 0, dpadRight, opacity);
                break;
            }
            case ControlsLayout.SELECT:
            case ControlsLayout.START:
                drawRoundRect(canvas, x, y, unit * ControlsLayout.pillHalfWidth(), unit * .22f, unit * .22f, ControlsLayout.name(id),
                    unit * (ControlsLayout.thumb ? .17f : .15f), shown[id], opacity);
                break;
            case ControlsLayout.LT: case ControlsLayout.RT:
                drawRoundRect(canvas, x, y, unit * .76f, unit * .34f, unit * .16f, ControlsLayout.NAMES[id], unit * .30f, shown[id], opacity);
                break;
            case ControlsLayout.LB: case ControlsLayout.RB:
                if (ControlsLayout.thumb) {
                    drawRoundRect(canvas, x, y, unit * ControlsLayout.WIDE_HW, unit * ControlsLayout.WIDE_HH, unit * .16f, ControlsLayout.NAMES[id], unit * .30f, shown[id], opacity);
                    break;
                }
                // fall through: round in the classic layout
            case ControlsLayout.LS: case ControlsLayout.RS: {
                float r = ControlsLayout.radius(id) * unit;
                disc(canvas, x, y, r, shown[id], opacity);
                drawLabel(canvas, x, editing ? y - r * .20f : y, ControlsLayout.name(id), r * (editing ? .50f : .62f), Color.WHITE, opacity);
                break;
            }
            default: { // A B X Y: the letter in its Xbox colour
                float r = ControlsLayout.radius(id) * unit;
                disc(canvas, x, y, r, shown[id], opacity);
                drawLabel(canvas, x, editing ? y - r * .22f : y, ControlsLayout.NAMES[id], r * (editing ? .70f : .95f), shown[id] ? Color.WHITE : letterColor(id), opacity);
            }
        }
        if (editing) {
            String what = ControlsLayout.ACTIONS[id];
            if (!what.isEmpty()) {
                // Buttons sit too close for captions beside them (S10: below, above or beside, each covered a
                // neighbour or its caption), so a button's caption goes inside it, in its lower part, shrunk to fit.
                // The sticks keep theirs below, the d-pad above, SELECT / START below (nothing is there).
                float density = getResources().getDisplayMetrics().density;
                float cx = x, base, text;
                boolean inside = id != ControlsLayout.LEFT_STICK && id != ControlsLayout.RIGHT_STICK
                    && id != ControlsLayout.DPAD && id != ControlsLayout.SELECT && id != ControlsLayout.START;
                if (inside) {
                    // LT / RT: the drawn box is .76 x .34 units (half sizes), as drawn above.
                    float r = ControlsLayout.isRect(id) ? .34f * unit : ControlsLayout.radius(id) * unit;
                    float room = ControlsLayout.isRect(id) ? .76f * unit * 1.7f : r * 1.40f;
                    paint.setTextSize(100f);
                    float fit = room * 100f / Math.max(1f, paint.measureText(what));
                    paint.setTextSize(Math.max(7f * density, Math.min(r * .30f, fit)));
                    text = paint.getTextSize();
                    base = y + r * (ControlsLayout.isRect(id) ? .90f : .72f);
                } else {
                    paint.setTextSize(Math.max(10f * density, unit() * .14f));
                    text = paint.getTextSize();
                    float reach = (id == ControlsLayout.DPAD ? ControlsLayout.DPAD_SPREAD + ControlsLayout.DPAD_HALF : ControlsLayout.hitRadius(id)) * unit;
                    base = id == ControlsLayout.DPAD ? y - reach - text * .4f : y + reach + text;
                }
                float gap = text * .3f, half = paint.measureText(what) * .5f;
                cx = Math.max(half + 4f, Math.min(getWidth() - half - 4f, cx));
                base = Math.max(text + 4f, Math.min(getHeight() - text * .3f, base));
                paint.setStyle(Paint.Style.FILL);
                color(Color.argb(170, 0, 0, 0), 1f);
                canvas.drawRoundRect(cx - half - gap, base - text * .95f, cx + half + gap, base + text * .3f, text * .4f, text * .4f, paint);
                paint.setTextAlign(Paint.Align.CENTER);
                color(Color.argb(235, 255, 255, 255), 1f);
                canvas.drawText(what, cx, base, paint);
            }
        }
        if (editing && id == selected) {
            paint.setStyle(Paint.Style.STROKE);
            paint.setStrokeWidth(Math.max(3f, unit * .025f));
            color(Color.argb(230, 255, 195, 67), 1f);
            if (ControlsLayout.isRect(id)) {
                float halfWidth = ControlsLayout.hitHalfWidth(id) * unit * 1.08f, halfHeight = ControlsLayout.hitHalfHeight(id) * unit * 1.15f;
                canvas.drawRoundRect(x - halfWidth, y - halfHeight, x + halfWidth, y + halfHeight, unit * .2f, unit * .2f, paint);
            } else {
                canvas.drawCircle(x, y, ControlsLayout.hitRadius(id) * unit * 1.08f, paint);
            }
        }
    }

    private void drawEditorToolbar(Canvas canvas) {
        String description = selected < 0 ? "Drag a control · tap to select"
            : ControlsLayout.name(selected) + (draft.visible[selected] ? " · visible" : " · hidden")
                + " · size " + Math.round(draft.scale[selected] * 100f) + "%";
        paint.setStyle(Paint.Style.FILL);
        paint.setTextAlign(Paint.Align.CENTER);
        paint.setTextSize(Math.max(18f, unit() * .16f));
        paint.setFakeBoldText(true);
        color(Color.argb(240, 255, 255, 255), 1f);
        canvas.drawText(description, getWidth() * TOOLBAR_LABEL_X, getHeight() * TOOLBAR_LABEL_Y, paint);
        for (int i = 0; i < TOOLBAR_BUTTONS; ++i) {
            float x = getWidth() * toolbarCenter(i), y = getHeight() * TOOLBAR_Y;
            float halfWidth = getWidth() * .041f, halfHeight = getHeight() * .045f;
            paint.setStyle(Paint.Style.FILL);
            color(Color.argb(i == toolbarPressed ? 220 : 185, 22, 33, 43), 1f);
            canvas.drawRoundRect(x - halfWidth, y - halfHeight, x + halfWidth, y + halfHeight, halfHeight * .45f, halfHeight * .45f, paint);
            paint.setStyle(Paint.Style.STROKE);
            paint.setStrokeWidth(Math.max(2f, unit() * .012f));
            color(Color.argb(220, 222, 239, 249), 1f);
            canvas.drawRoundRect(x - halfWidth, y - halfHeight, x + halfWidth, y + halfHeight, halfHeight * .45f, halfHeight * .45f, paint);
            paint.setStyle(Paint.Style.FILL);
            paint.setTextSize(Math.max(11f * getResources().getDisplayMetrics().density, Math.min(unit() * .18f, getWidth() * .019f)));
            color(Color.WHITE, i >= 3 && selected < 0 ? .45f : 1f);
            String label = i == 0 ? "SAVE" : i == 1 ? "CANCEL" : i == 2 ? "RESET" : i == 4 ? "SIZE −" : i == 5 ? "SIZE +"
                : selected >= 0 && !draft.visible[selected] ? "SHOW" : "HIDE";
            canvas.drawText(label, x, y - (paint.ascent() + paint.descent()) * .5f, paint);
        }
        paint.setFakeBoldText(false);
    }

    @Override
    protected void onDraw(Canvas canvas) {
        super.onDraw(canvas);
        if (baseUnit <= 0f || active() == null) return;
        if (above != null && !editing) { post(above); return; }   // drawn above the game by our GameOnTop, not in our window
        if (editing) {
            canvas.drawColor(Color.argb(110, 0, 0, 0));
            for (int id = 0; id < ControlsLayout.COUNT; ++id) drawElement(canvas, id);
            drawEditorToolbar(canvas);
            return;
        }
        if (!live) return;
        for (int id = 0; id < ControlsLayout.COUNT; ++id) drawElement(canvas, id);
    }

    /** Nothing drawn now (hidden, not laid out, no layout, or drawn above the game instead): our GameOnTop may put the
     *  game's picture above our window. */
    public boolean drawsNothing() { return !editing && (!live || baseUnit <= 0f || active() == null || above != null); }

    // --- Drawn above the game (our GameOnTop on touch phones, 2026-12-24, a test switch): the live controls go into small
    // surfaces of their own above the game's picture instead of our full-screen window, so the window can lie below the game.
    // Touches still come to this view. The editor always draws here (its dimmed background covers the screen).
    private Runnable above;

    /** The live controls could be drawn above the game now (not editing, laid out, shown). */
    public boolean canDrawAbove() { return !editing && live && baseUnit > 0f && active() != null; }

    /** On: onDraw draws nothing here and runs {@code changed} (posted) whenever the controls change; null: drawn here again. */
    public void setAbove(Runnable changed) { above = changed; invalidate(); }

    /** Where the shown controls are, in this view's pixels: one box for the left half and one for the right (l, t, r, b each;
     *  an empty box is all zero). Generous: a stick's ring, the d-pad's arms and the labels fit. */
    public float[] aboveBoxes() {
        float[] b = new float[8];
        ControlsLayout c = active();
        if (c == null || baseUnit <= 0f) return b;
        boolean[] any = new boolean[2];
        for (int id = 0; id < ControlsLayout.COUNT; ++id) {
            if (!c.visible[id]) continue;
            float x = px(id), y = py(id), e = 2.4f * elementUnit(id);
            int k = x < getWidth() * .5f ? 0 : 4;
            float l = Math.max(0f, x - e), t = Math.max(0f, y - e), r = Math.min(getWidth(), x + e), bo = Math.min(getHeight(), y + e);
            if (!any[k / 4]) { b[k] = l; b[k + 1] = t; b[k + 2] = r; b[k + 3] = bo; any[k / 4] = true; }
            else { b[k] = Math.min(b[k], l); b[k + 1] = Math.min(b[k + 1], t); b[k + 2] = Math.max(b[k + 2], r); b[k + 3] = Math.max(b[k + 3], bo); }
        }
        return b;
    }

    /** The live controls as onDraw draws them, in this view's pixels (the caller translates and clips). */
    public void drawAbove(Canvas canvas) {
        if (!canDrawAbove()) return;
        for (int id = 0; id < ControlsLayout.COUNT; ++id) drawElement(canvas, id);
    }

    /** A dialog, the Menu or Recents took the focus: every held input released to the game (02 §6.7). */
    @Override
    public void onWindowFocusChanged(boolean hasWindowFocus) {
        super.onWindowFocusChanged(hasWindowFocus);
        if (!hasWindowFocus && owner != null) owner.release();
    }

    @Override
    protected void onDetachedFromWindow() {
        release();
        super.onDetachedFromWindow();
    }
}
