package com.sekirorecomp.menu;

import android.app.Activity;
import android.app.Dialog;
import android.content.Context;
import android.graphics.drawable.ColorDrawable;
import android.text.method.LinkMovementMethod;
import android.text.util.Linkify;
import android.util.Log;
import android.util.TypedValue;
import android.view.KeyEvent;
import android.view.View;
import android.view.Window;
import android.view.WindowManager;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;

import java.io.ByteArrayOutputStream;
import java.io.InputStream;
import java.util.ArrayList;
import java.util.List;

/**
 * "About and licences": who made what this app is built on, and where the source code is. Opened from the launcher (before anything is
 * downloaded, too) and from Menu > Advanced. The texts are plain files in assets/licenses (tools/android/sek_app_assets.sh puts them there)
 * and assets/aot/licenses (the Rebuild Tool's own). The first page is about.txt with a row per text; each opens on a page of its own.
 * Pad: up and down scroll and reach the rows, L1 / R1 a screen at a time, X opens a row, Circle (by position) or Back goes back.
 */
public final class AboutPage {
    private AboutPage() {}

    private static final String ABOUT = "licenses/about.txt";
    private static final String[][] TEXTS = {
        {"Notices", "licenses/notices.txt"},
        {"Winlator-Ludashi and its parts", "licenses/winlator-ludashi.txt"},
        {"Rebuild Tool and its parts", "aot/licenses/NOTICES.txt"},
        {"GNU GPL 3.0", "licenses/GPL-3.0.txt"},
        {"GNU LGPL 2.1", "licenses/LGPL-2.1.txt"},
        {"Apache License 2.0", "licenses/Apache-2.0.txt"},
    };

    /** The page's text is in this APK. */
    public static boolean available(Context c) {
        try (InputStream in = c.getAssets().open(ABOUT)) { return true; } catch (Exception e) { return false; }
    }

    /** Opens the page; the dialog, so that the caller can close it with its own screen (null when it could not be shown). */
    public static Dialog show(Activity a) {
        try { return page(a, "About and licences", ABOUT, true); }
        catch (Throwable t) { Log.e(MenuSettings.TAG, "About and licences not shown", t); return null; }
    }

    private static String read(Context c, String asset) {
        try (InputStream in = c.getAssets().open(asset)) {
            ByteArrayOutputStream o = new ByteArrayOutputStream();
            byte[] b = new byte[16384];
            for (int n; (n = in.read(b)) > 0; ) o.write(b, 0, n);
            return o.toString("UTF-8").replace("\r\n", "\n");
        } catch (Exception e) {
            Log.w(MenuSettings.TAG, asset + ": " + e);
            return null;
        }
    }

    private static boolean swap(Context c, KeyEvent e) {
        int k = FaceButtonCheck.knownOrder(e.getDevice());
        return k >= 0 ? k == 1 : "swapped".equals(c.getSharedPreferences(SekMenu.PREFS, Context.MODE_PRIVATE).getString(SekMenu.PAD_FACE, ""));
    }

    private static Dialog page(final Activity a, String name, String asset, boolean first) {
        final int p = MenuRows.dp(a, 16);
        LinearLayout column = new LinearLayout(a);
        column.setOrientation(LinearLayout.VERTICAL);
        column.setPadding(p, p / 2, p, p);
        String s = read(a, asset);
        TextView text = new TextView(a);
        text.setTextSize(TypedValue.COMPLEX_UNIT_SP, first ? 14 : 13);
        text.setTextColor(MenuRows.ROW_TEXT);
        text.setText(s == null ? "This text is not in this build of the app." : s);
        if (first) {   // the web addresses can be tapped; without a browser nothing happens (URLSpan catches it)
            Linkify.addLinks(text, Linkify.WEB_URLS);
            text.setLinkTextColor(MenuRows.AMBER);
            text.setMovementMethod(LinkMovementMethod.getInstance());
        }
        text.setFocusable(false);   // the rows take the focus; the d-pad scrolls (below)
        column.addView(text);
        final List<View> rows = new ArrayList<>();
        if (first) for (String[] t : TEXTS) {
            try (InputStream in = a.getAssets().open(t[1])) { } catch (Exception e) { Log.w(MenuSettings.TAG, "no " + t[1]); continue; }
            MenuRows.Action r = new MenuRows.Action(a, t[0], "");
            r.setOnClickListener(v -> page(a, t[0], t[1], false));
            rows.add(r);
            column.addView(r, new LinearLayout.LayoutParams(-1, -2));
        }
        final ScrollView scroll = new ScrollView(a);
        scroll.setFocusable(false);
        scroll.addView(column);

        LinearLayout root = new LinearLayout(a);
        root.setOrientation(LinearLayout.VERTICAL);
        root.setBackgroundColor(0xFF202124);
        TextView title = MenuRows.text(a, name, 18, MenuRows.AMBER);
        title.setPadding(p, p / 2, p, p / 2);
        root.addView(title);
        root.addView(scroll, new LinearLayout.LayoutParams(-1, 0, 1f));
        MenuRows.Action back = new MenuRows.Action(a, "Back", "");
        root.addView(back, new LinearLayout.LayoutParams(-1, -2));

        final Dialog d = new Dialog(a, android.R.style.Theme_DeviceDefault_NoActionBar);
        d.setContentView(root);
        back.setOnClickListener(v -> d.dismiss());
        Window w = d.getWindow();
        if (w != null) {
            w.setBackgroundDrawable(new ColorDrawable(0xFF202124));
            w.setLayout(WindowManager.LayoutParams.MATCH_PARENT, WindowManager.LayoutParams.MATCH_PARENT);
            // CPU-drawn like the Menu where the phone needs it (SekMenu.softwareIfNeeded)
            if (SekMenu.cpuDrawn(a) && (a.getWindow().getAttributes().flags & WindowManager.LayoutParams.FLAG_HARDWARE_ACCELERATED) != 0)
                w.getDecorView().setLayerType(View.LAYER_TYPE_SOFTWARE, null);
        }
        d.setOnKeyListener((di, code, e) -> {
            final boolean sw = swap(a, e);
            final int confirmKey = sw ? KeyEvent.KEYCODE_BUTTON_B : KeyEvent.KEYCODE_BUTTON_A;
            final int backKey = sw ? KeyEvent.KEYCODE_BUTTON_A : KeyEvent.KEYCODE_BUTTON_B;
            int dy = code == KeyEvent.KEYCODE_DPAD_DOWN ? 1 : code == KeyEvent.KEYCODE_DPAD_UP ? -1 : 0;
            int screen = code == KeyEvent.KEYCODE_BUTTON_R1 || code == KeyEvent.KEYCODE_PAGE_DOWN ? 1
                : code == KeyEvent.KEYCODE_BUTTON_L1 || code == KeyEvent.KEYCODE_PAGE_UP ? -1 : 0;
            if (dy == 0 && screen == 0 && code != confirmKey && code != backKey) return KeyEvent.isGamepadButton(code);
            if (e.getAction() != KeyEvent.ACTION_DOWN) return true;
            if (dy != 0) { step(scroll, rows, back, d.getCurrentFocus(), dy); return true; }
            if (screen != 0) { scroll.smoothScrollBy(0, screen * scroll.getHeight() * 9 / 10); return true; }
            if (e.getRepeatCount() != 0) return true;
            if (code == backKey) { d.dismiss(); return true; }
            View f = d.getCurrentFocus();
            if (f != null && (f == back || seen(scroll, f))) f.performClick();
            return true;
        });
        d.setOnDismissListener(x -> SekMenu.immersive(a));
        SekMenu.showImmersive(d);
        back.requestFocus();
        return d;
    }

    /** The row is on the screen, whole. */
    private static boolean seen(ScrollView s, View row) {
        return row.getTop() >= s.getScrollY() && row.getBottom() <= s.getScrollY() + s.getHeight();
    }

    /** One d-pad step: to the next row when it is on the screen, else the text scrolls by a third of the screen; past the end, Back. */
    private static void step(ScrollView s, List<View> rows, View back, View focus, int dy) {
        int i = rows.indexOf(focus);
        if (i >= 0 && !seen(s, focus)) i = -1;
        View to = null;
        if (dy > 0) {
            if (i >= 0) to = i + 1 < rows.size() ? rows.get(i + 1) : null;
            else for (View r : rows) if (seen(s, r)) { to = r; break; }
            if (focus == back && !s.canScrollVertically(1)) return;
        } else {
            if (i > 0) to = rows.get(i - 1);
            else if (i < 0 && focus == back && !s.canScrollVertically(1))
                for (View r : rows) if (seen(s, r)) to = r;   // from Back up: the lowest row on the screen
        }
        if (to != null) {
            to.requestFocus();   // the ScrollView brings it into view
            return;
        }
        if (s.canScrollVertically(dy)) { back.requestFocus(); s.smoothScrollBy(0, dy * s.getHeight() / 3); }
        else if (dy > 0) back.requestFocus();
    }
}
