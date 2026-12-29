package com.sekirorecomp.controls;

import android.app.Activity;
import android.app.Dialog;
import android.graphics.Color;
import android.graphics.drawable.GradientDrawable;
import android.util.TypedValue;
import android.view.Gravity;
import android.view.KeyEvent;
import android.view.View;
import android.view.ViewGroup;
import android.view.Window;
import android.view.WindowManager;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;

/**
 * Sekiro port, Controls module: Remap buttons (Menu → Controls → Controller). One row per pad input (by position: the
 * face buttons are where an Xbox pad has them, whatever is printed on them), each sending one of the game's inputs. It
 * takes the pad as the Menu does (02 §6.1-6.3, §6.6): X (bottom) chooses a row, ◀ ▶ change it, Circle (right) leaves the
 * row and then closes without saving, Start saves; touch works on every part.
 */
final class RemapDialog {
    private static final int BG = 0xFF202124, AMBER = 0xFFE8B04A, CHOSEN = 0xFF5C4A26, GREY = 0xFF8C8C8C;
    private static final String[] WHERE = {
        "A (bottom)", "B (right)", "X (left)", "Y (top)", "LB", "RB", "SELECT", "START", "LS (press)", "RS (press)", "LT", "RT",
        "D-pad up", "D-pad right", "D-pad down", "D-pad left"
    };

    private final Activity activity;
    private final Runnable done;
    private final Dialog dialog;
    private final int[] to;
    private final LinearLayout[] rows = new LinearLayout[PadState.COUNT];
    private final TextView[] values = new TextView[PadState.COUNT];
    private final TextView[] arrows = new TextView[PadState.COUNT * 2];
    private final TextView[] buttons = new TextView[3]; // Reset, Cancel, Save
    private final TextView keys;
    private final ScrollView scroll;
    private int focus = 0;           // 0..15 rows, 16..18 buttons
    private boolean chosen;

    RemapDialog(Activity activity, Runnable done) {
        this.activity = activity;
        this.done = done;
        to = ControlsSettings.remap(activity);
        dialog = new Dialog(activity, android.R.style.Theme_DeviceDefault_Dialog_NoActionBar);
        LinearLayout root = new LinearLayout(activity);
        root.setOrientation(LinearLayout.VERTICAL);
        root.setPadding(dp(16), dp(12), dp(16), dp(10));
        GradientDrawable bg = new GradientDrawable();
        bg.setColor(BG);
        bg.setCornerRadius(dp(12));
        root.setBackground(bg);

        root.addView(text("Remap buttons", 18, Color.WHITE));
        TextView help = text("Which of the game's buttons each pad button presses. Face buttons go by position.", 12, GREY);
        help.setPadding(0, dp(2), 0, dp(8));
        root.addView(help);

        LinearLayout list = new LinearLayout(activity);
        list.setOrientation(LinearLayout.VERTICAL);
        for (int i = 0; i < PadState.COUNT; ++i) list.addView(row(i));
        scroll = new ScrollView(activity);
        scroll.addView(list);
        root.addView(scroll, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, 0, 1f));

        LinearLayout bottom = new LinearLayout(activity);
        bottom.setGravity(Gravity.CENTER_VERTICAL);
        bottom.setPadding(0, dp(8), 0, 0);
        keys = text("", 12, GREY);
        bottom.addView(keys, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));
        String[] names = {"Reset", "Cancel", "Save"};
        for (int b = 0; b < 3; ++b) {
            final int index = PadState.COUNT + b;
            TextView t = text(names[b], 15, Color.WHITE);
            t.setPadding(dp(16), dp(8), dp(16), dp(8));
            t.setOnClickListener(v -> { focus = index; chosen = false; press(index); });
            buttons[b] = t;
            bottom.addView(t);
        }
        root.addView(bottom);

        dialog.setContentView(root);
        dialog.setOnKeyListener((d, code, e) -> onKey(code, e));
        dialog.setOnDismissListener(d -> { if (this.done != null) this.done.run(); });
        refresh();
    }

    void show() {
        Window w = dialog.getWindow();
        if (w != null) {
            // Shown unfocusable first, so the system bars stay hidden (the activity's immersive flags copied over).
            w.setFlags(WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE, WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE);
            w.setBackgroundDrawableResource(android.R.color.transparent);
            // Opaque over the Menu, which is dimmed behind it (its rows showed through on the S10).
            w.addFlags(WindowManager.LayoutParams.FLAG_DIM_BEHIND);
            w.setDimAmount(.55f);
        }
        dialog.show();
        if (w != null) {
            android.util.DisplayMetrics m = activity.getResources().getDisplayMetrics();
            w.setLayout(Math.round(m.widthPixels * .62f), Math.round(m.heightPixels * .92f));
            w.getDecorView().setSystemUiVisibility(activity.getWindow().getDecorView().getSystemUiVisibility());
            w.clearFlags(WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE);
        }
    }

    private LinearLayout row(int i) {
        LinearLayout r = new LinearLayout(activity);
        r.setGravity(Gravity.CENTER_VERTICAL);
        r.setPadding(dp(10), dp(5), dp(10), dp(5));
        r.addView(text(WHERE[i], 15, Color.WHITE), new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));
        TextView left = text("◀", 15, GREY), value = text("", 15, Color.WHITE), right = text("▶", 15, GREY);
        value.setGravity(Gravity.CENTER);
        left.setPadding(dp(12), 0, dp(8), 0);
        right.setPadding(dp(8), 0, dp(12), 0);
        left.setOnClickListener(v -> { focus = i; chosen = true; change(-1); });
        right.setOnClickListener(v -> { focus = i; chosen = true; change(1); });
        r.setOnClickListener(v -> { if (focus == i) chosen = !chosen; else { focus = i; chosen = true; } refresh(); });
        r.setFocusable(false); // our own d-pad navigation (02 §6.3), not Android's focus search
        r.addView(left);
        r.addView(value, new LinearLayout.LayoutParams(dp(120), ViewGroup.LayoutParams.WRAP_CONTENT));
        r.addView(right);
        rows[i] = r;
        values[i] = value;
        arrows[i * 2] = left;
        arrows[i * 2 + 1] = right;
        return r;
    }

    private boolean onKey(int code, KeyEvent e) {
        boolean swap = ControlsSettings.faceSwap(activity, e.getDevice());
        int confirm = swap ? KeyEvent.KEYCODE_BUTTON_B : KeyEvent.KEYCODE_BUTTON_A;
        int back = swap ? KeyEvent.KEYCODE_BUTTON_A : KeyEvent.KEYCODE_BUTTON_B;
        boolean ours = code == confirm || code == back || code == KeyEvent.KEYCODE_BACK || code == KeyEvent.KEYCODE_BUTTON_START
            || code == KeyEvent.KEYCODE_DPAD_UP || code == KeyEvent.KEYCODE_DPAD_DOWN || code == KeyEvent.KEYCODE_DPAD_LEFT
            || code == KeyEvent.KEYCODE_DPAD_RIGHT || code == KeyEvent.KEYCODE_DPAD_CENTER || code == KeyEvent.KEYCODE_ENTER;
        if (!ours) return KeyEvent.isGamepadButton(code); // other pad keys do nothing here
        if (e.getAction() != KeyEvent.ACTION_DOWN) return true;
        boolean first = e.getRepeatCount() == 0;
        if (code == confirm || code == KeyEvent.KEYCODE_DPAD_CENTER || code == KeyEvent.KEYCODE_ENTER) {
            if (!first) return true;
            if (focus < PadState.COUNT) { chosen = !chosen; refresh(); } else press(focus);
        } else if (code == back || code == KeyEvent.KEYCODE_BACK) {
            if (!first) return true;
            if (chosen) { chosen = false; refresh(); } else dialog.dismiss();
        } else if (code == KeyEvent.KEYCODE_BUTTON_START) {
            if (first) press(PadState.COUNT + 2);
        } else if (code == KeyEvent.KEYCODE_DPAD_UP || code == KeyEvent.KEYCODE_DPAD_DOWN) {
            int step = code == KeyEvent.KEYCODE_DPAD_UP ? -1 : 1;
            chosen = false;
            if (focus >= PadState.COUNT) focus = step < 0 ? PadState.COUNT - 1 : focus;
            else focus = Math.max(0, Math.min(PadState.COUNT + 2, focus + step));
            refresh();
        } else { // left / right
            int step = code == KeyEvent.KEYCODE_DPAD_LEFT ? -1 : 1;
            if (focus < PadState.COUNT) { if (chosen) change(step); }
            else { focus = Math.max(PadState.COUNT, Math.min(PadState.COUNT + 2, focus + step)); refresh(); }
        }
        return true;
    }

    private void change(int step) {
        if (focus >= PadState.COUNT) return;
        to[focus] = (to[focus] + step + PadState.COUNT) % PadState.COUNT;
        refresh();
    }

    private void press(int index) {
        if (index == PadState.COUNT) { // Reset
            int[] id = ControlsSettings.identity();
            System.arraycopy(id, 0, to, 0, id.length);
            chosen = false;
            refresh();
        } else if (index == PadState.COUNT + 1) {
            dialog.dismiss();
        } else if (index == PadState.COUNT + 2) {
            ControlsSettings.setRemap(activity, to);
            dialog.dismiss();
        }
    }

    private void refresh() {
        for (int i = 0; i < PadState.COUNT; ++i) {
            boolean f = i == focus, c = f && chosen;
            values[i].setText(PadState.NAMES[to[i]]);
            values[i].setTextColor(to[i] == i ? Color.WHITE : AMBER);
            arrows[i * 2].setTextColor(c ? AMBER : GREY);
            arrows[i * 2 + 1].setTextColor(c ? AMBER : GREY);
            GradientDrawable d = new GradientDrawable();
            d.setCornerRadius(dp(6));
            d.setColor(c ? CHOSEN : Color.TRANSPARENT);
            if (f) d.setStroke(dp(2), AMBER);
            rows[i].setBackground(d);
        }
        for (int b = 0; b < 3; ++b) {
            GradientDrawable d = new GradientDrawable();
            d.setCornerRadius(dp(6));
            d.setColor(0xFF34363A);
            if (focus == PadState.COUNT + b) d.setStroke(dp(2), AMBER);
            buttons[b].setBackground(d);
        }
        keys.setText(chosen ? "◀ ▶ change   ✕ ◯ done" : "✕ choose   ◯ close   Start save");
        if (focus < PadState.COUNT) {
            final View r = rows[focus];
            scroll.post(() -> {
                int top = r.getTop(), bottom = r.getBottom(), y = scroll.getScrollY(), h = scroll.getHeight();
                if (top < y) scroll.smoothScrollTo(0, top);
                else if (bottom > y + h) scroll.smoothScrollTo(0, bottom - h);
            });
        }
    }

    private TextView text(String s, int sp, int color) {
        TextView t = new TextView(activity);
        t.setText(s);
        t.setTextSize(TypedValue.COMPLEX_UNIT_SP, sp);
        t.setTextColor(color);
        t.setFocusable(false);
        return t;
    }

    private int dp(int v) { return Math.round(v * activity.getResources().getDisplayMetrics().density); }
}
