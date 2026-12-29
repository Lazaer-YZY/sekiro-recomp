package com.sekirorecomp.menu;

import android.content.Context;
import android.graphics.Color;
import android.graphics.drawable.ColorDrawable;
import android.graphics.drawable.GradientDrawable;
import android.graphics.drawable.StateListDrawable;
import android.os.Handler;
import android.os.Looper;
import android.text.TextUtils;
import android.util.TypedValue;
import android.view.Gravity;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.View;
import android.widget.LinearLayout;
import android.widget.TextView;

/**
 * Sekiro port (Menu): the Menu's rows, taken from another port's CtrlRows (its rows and choose-then-
 * change look). Every row is one line, its name left and its value right, the same with a game pad and by touch:
 *   Choice  a value from a list: ◀ value ▶; by touch the arrows (held: repeat) or a tap step it; with a game pad it
 *           changes only while chosen with X (setEditing: an amber fill, its arrows amber), MenuDialog moves and chooses;
 *   Toggle  a Choice of Off / On;
 *   Slider  a Choice over 0..max with a formatter (does not wrap);
 *   Action  a button: name, a value or "›".
 */
final class MenuRows {
    private MenuRows() {}

    static final int AMBER = 0xFFE8B04A;
    static final int ROW_TEXT = 0xFFDDDDDD;
    static final int ARROW_IDLE = 0xFF8C8C8C;   // a Choice's arrows while it is not chosen

    static int dp(Context c, float v) { return Math.round(v * c.getResources().getDisplayMetrics().density); }

    /** The row's background: an amber outline and a lighter fill when focused, a lighter fill when pressed. */
    static StateListDrawable rowBackground(Context c) {
        StateListDrawable s = new StateListDrawable();
        GradientDrawable focused = new GradientDrawable();
        focused.setColor(0xFF4A4A4A);
        focused.setStroke(dp(c, 2), AMBER);
        focused.setCornerRadius(dp(c, 6));
        GradientDrawable pressed = new GradientDrawable();
        pressed.setColor(0xFF484848);
        pressed.setCornerRadius(dp(c, 6));
        s.addState(new int[] {android.R.attr.state_focused}, focused);
        s.addState(new int[] {android.R.attr.state_pressed}, pressed);
        s.addState(new int[] {}, new ColorDrawable(Color.TRANSPARENT));
        return s;
    }

    /** The background of the row chosen with X (its value changes with left and right). */
    static GradientDrawable editingBackground(Context c) {
        GradientDrawable d = new GradientDrawable();
        d.setColor(0xFF5C4A26);
        d.setStroke(dp(c, 2), AMBER);
        d.setCornerRadius(dp(c, 6));
        return d;
    }

    static TextView text(Context c, String s, float sp, int color) {
        TextView t = new TextView(c);
        t.setText(s);
        t.setTextSize(TypedValue.COMPLEX_UNIT_SP, sp);
        t.setTextColor(color);
        t.setSingleLine(true);
        t.setEllipsize(TextUtils.TruncateAt.END);
        return t;
    }

    /** What the dialog does when a row is focused or used: its help line. */
    interface Activated { void activated(View row); }

    /** Something to run when a row's value changes. */
    interface Changed { void changed(); }

    /** A row of the Menu: one line, focusable, with the shared background. */
    static class Row extends LinearLayout {
        String help = "";
        Activated activated;
        boolean editing;

        Row(Context c) {
            super(c);
            setOrientation(HORIZONTAL);
            setGravity(Gravity.CENTER_VERTICAL);
            setFocusable(true);
            setClickable(true);
            setBackground(rowBackground(c));
            setPadding(dp(c, 10), 0, dp(c, 6), 0);
            setMinimumHeight(dp(c, 38));
            setOnFocusChangeListener((v, has) -> { if (has && activated != null) activated.activated(this); });
        }

        void used() { if (activated != null) activated.activated(this); }

        void setEditing(boolean on) {
            if (on == editing) return;
            editing = on;
            setBackground(on ? editingBackground(getContext()) : rowBackground(getContext()));
        }

        @Override public void setEnabled(boolean on) {
            super.setEnabled(on);
            setAlpha(on ? 1f : 0.4f);
        }
    }

    static class Choice extends Row {
        final TextView label, value, left, right;
        String[] items;
        int pos;
        boolean wraps = true;
        private Changed listener;
        private final Handler repeat = new Handler(Looper.getMainLooper());

        Choice(Context c, String name, String[] items, int selected) {
            super(c);
            this.items = items;
            label = text(c, name, 15, ROW_TEXT);
            addView(label, new LayoutParams(0, LayoutParams.WRAP_CONTENT, 1f));
            left = arrow(c, "◀", -1);
            value = text(c, "", 15, Color.WHITE);
            value.setGravity(Gravity.CENTER);
            value.setMinWidth(dp(c, 64));
            value.setMaxWidth(dp(c, 170)); // a long value is cut, never the row's name
            right = arrow(c, "▶", +1);
            addView(left);
            addView(value);
            addView(right);
            pos = Math.max(0, Math.min(selected, items.length - 1));
            show();
            setOnClickListener(v -> step(+1));
        }

        /** An arrow: a tap steps once, held it repeats (400 ms, then every 70 ms). */
        private TextView arrow(Context c, String s, int d) {
            TextView a = text(c, s, 14, ARROW_IDLE);
            a.setPadding(dp(c, 8), dp(c, 8), dp(c, 8), dp(c, 8));
            final Runnable[] again = new Runnable[1];
            again[0] = () -> { step(d); repeat.postDelayed(again[0], 70); };
            a.setOnTouchListener((v, e) -> {
                switch (e.getActionMasked()) {
                    case MotionEvent.ACTION_DOWN:
                        step(d);
                        repeat.postDelayed(again[0], 400);
                        return true;
                    case MotionEvent.ACTION_UP:
                    case MotionEvent.ACTION_CANCEL:
                        repeat.removeCallbacks(again[0]);
                        return true;
                    default:
                        return true;
                }
            });
            return a;
        }

        String format(int p) { return items[p]; }

        void show() {
            value.setText(items.length == 0 ? "" : format(pos));
            boolean more = items.length > 1;
            left.setVisibility(more && (wraps || pos > 0) ? VISIBLE : INVISIBLE);
            right.setVisibility(more && (wraps || pos < items.length - 1) ? VISIBLE : INVISIBLE);
        }

        void step(int d) {
            used();
            if (!isEnabled() || items.length < 2) return;
            int n = items.length, p = pos + d;
            p = wraps ? ((p % n) + n) % n : Math.max(0, Math.min(n - 1, p));
            setSelection(p);
        }

        @Override void setEditing(boolean on) {
            super.setEditing(on);
            left.setTextColor(on ? AMBER : ARROW_IDLE);
            right.setTextColor(on ? AMBER : ARROW_IDLE);
        }

        @Override public boolean onKeyDown(int code, KeyEvent e) {
            // only a chosen row changes (MenuDialog's key listener handles the d-pad before this)
            if (editing && code == KeyEvent.KEYCODE_DPAD_LEFT) { step(-1); return true; }
            if (editing && code == KeyEvent.KEYCODE_DPAD_RIGHT) { step(+1); return true; }
            return super.onKeyDown(code, e);
        }

        int getSelectedItemPosition() { return pos; }

        void setSelection(int p) {
            p = Math.max(0, Math.min(p, items.length - 1));
            if (p == pos) return;
            pos = p;
            show();
            fire();
        }

        void setOnChanged(Changed l) { listener = l; }

        void fire() { if (listener != null) listener.changed(); }

        /** Names entry {@code i} {@code text} in place (an Auto entry naming its pick); no change event. */
        void relabel(int i, String text) {
            if (i < 0 || i >= items.length || text.equals(items[i])) return;
            items[i] = text;
            if (i == pos) show();
        }
    }

    static final class Toggle extends Choice {
        Toggle(Context c, String name, boolean on) {
            super(c, name, new String[] {"Off", "On"}, on ? 1 : 0);
        }

        boolean isChecked() { return pos == 1; }

        void setChecked(boolean on) { setSelection(on ? 1 : 0); }
    }

    interface Format { String of(int progress); }

    static final class Slider extends Choice {
        private final Format format;

        Slider(Context c, String name, int max, int progress, Format format) {
            super(c, name, new String[max + 1], Math.max(0, Math.min(max, progress)));
            this.format = format;
            wraps = false;
            show();
        }

        @Override String format(int p) { return format == null ? String.valueOf(p) : format.of(p); }

        int getProgress() { return pos; }

        void setProgress(int p) { setSelection(p); }
    }

    static final class Action extends Row {
        final TextView label, value;

        Action(Context c, String name, String shown) {
            super(c);
            label = text(c, name, 15, ROW_TEXT);
            addView(label, new LayoutParams(0, LayoutParams.WRAP_CONTENT, 1f));
            value = text(c, "", 15, Color.WHITE);
            value.setPadding(0, 0, dp(c, 8), 0);
            value.setMaxWidth(dp(c, 220));
            addView(value);
            setValue(shown);
        }

        void setValue(String shown) { value.setText(shown == null || shown.isEmpty() ? "›" : shown + "  ›"); }

        @Override public boolean performClick() {
            used();
            return super.performClick();
        }
    }
}
