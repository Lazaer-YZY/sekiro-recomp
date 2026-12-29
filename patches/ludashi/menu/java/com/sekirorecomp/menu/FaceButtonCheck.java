package com.sekirorecomp.menu;

import android.app.AlertDialog;
import android.os.Build;
import android.view.InputDevice;
import android.view.KeyEvent;
import android.widget.TextView;

import java.util.Locale;

/**
 * Sekiro port (Menu): which way the game pad reports its face buttons, decided once from the bottom one (taken
 * from another port's FaceButtonCheck). The Menu confirms with the bottom face button and goes back with the right one,
 * by position, whatever is printed on them. Handhelds with Nintendo labels (the AYN Thor) have a system mode that decides
 * what the pad reports; neither the key code nor the scancode tells the two apart, so the player presses the bottom button
 * once: if it reports BUTTON_B, A/B and X/Y are swapped (prefs "pad_face" = swapped), else as reported.
 * Menu -> Controls -> Face buttons. A pad whose order the device itself tells (the Thor's, {@link #knownOrder}) needs no
 * check and follows its system tile live; for another pad the check is offered once, at its first button press.
 */
final class FaceButtonCheck {
    private FaceButtonCheck() {}

    interface Done { void done(); }

    static final String ASKED = "pad_face_asked";   // the first-start check was offered (once)

    /**
     * Pads whose face-button order the device itself tells: 1 = swapped (Nintendo order), 0 = as reported, -1 = unknown.
     * The AYN Thor's "Odin Controller" is 0x2020:0x0111 in its Nintendo mode (the buttons send their printed letters:
     * bottom B, right A) and 0x2020:0x0112 in its Xbox mode (system tile Controller Style, setting flip_button_layout);
     * changing the tile re-registers the pad under the other id, so deciding per key follows the tile, also mid-game.
     * Source: RetroArch's autoconfig android/Odin_Controller.cfg; notes of the LR port ("Face buttons").
     * Same table as com.sekirorecomp.controls.ControlsSettings.knownFaceOrder: change both together.
     */
    static int knownOrder(InputDevice d) {
        if (d == null || d.getVendorId() != 0x2020) return -1;
        if (d.getProductId() == 0x0111) return 1;
        if (d.getProductId() == 0x0112) return 0;
        return -1;
    }

    /** A physical game pad (not virtual). */
    static boolean isPad(InputDevice d) {
        return d != null && !d.isVirtual() && (d.getSources() & InputDevice.SOURCE_GAMEPAD) == InputDevice.SOURCE_GAMEPAD;
    }

    /** A connected pad whose order is known, or null. */
    static InputDevice knownPad() {
        for (int id : InputDevice.getDeviceIds()) {
            InputDevice d = InputDevice.getDevice(id);
            if (isPad(d) && knownOrder(d) >= 0) return d;
        }
        return null;
    }

    /** The first press of a pad whose order is not known, before any check: offer the check (once). */
    static boolean wanted(SekMenu m, KeyEvent e) {
        if (e.getAction() != KeyEvent.ACTION_DOWN || e.getRepeatCount() != 0 || !KeyEvent.isGamepadButton(e.getKeyCode())) return false;
        InputDevice d = e.getDevice();
        if (!isPad(d) || knownOrder(d) >= 0) return false;
        return m.prefs.getString(SekMenu.PAD_FACE, "").isEmpty() && !m.prefs.getBoolean(ASKED, false);
    }

    static String summary(SekMenu m) {
        InputDevice k = knownPad();
        if (k != null) return knownOrder(k) == 1 ? "By the controller (Nintendo layout: swapped)" : "By the controller (Xbox layout)";
        String v = m.prefs.getString(SekMenu.PAD_FACE, "");
        return v.equals("swapped") ? "A/B and X/Y swapped" : v.equals("reported") ? "As reported" : "Not checked yet";
    }

    static String describe(KeyEvent e) {
        InputDevice d = e.getDevice();
        String device = d == null ? "an unknown device" : String.format(Locale.ROOT, "'%s' %04x:%04x%s", d.getName(), d.getVendorId(),
            d.getProductId(), Build.VERSION.SDK_INT >= 29 ? (d.isExternal() ? " (external)" : " (built in)") : "");
        return "scancode " + e.getScanCode() + ", key code " + KeyEvent.keyCodeToString(e.getKeyCode()) + ", from " + device;
    }

    /** The check: the first of A / B pressed decides; Skip (or Back) leaves it as it was. */
    static AlertDialog show(SekMenu m, Done done) {
        float density = m.activity.getResources().getDisplayMetrics().density;
        TextView text = new TextView(m.activity);
        int p = Math.round(20 * density);
        text.setPadding(p, Math.round(12 * density), p, 0);
        text.setTextSize(16);
        InputDevice k = knownPad();
        text.setText((k != null ? "This controller tells its order itself; the check is for another controller.\n\n" : "")
            + "Press the BOTTOM face button of your controller: the lowest of the four buttons on the right, "
            + "whatever is printed on it.\n\nThe game and the Menu then take that button as A (jump, confirm). "
            + "Menu → Controls → Face buttons asks again.");
        final AlertDialog dialog = new AlertDialog.Builder(m.activity, android.R.style.Theme_DeviceDefault_Dialog_Alert)
            .setTitle("Controller check")
            .setView(text)
            .setNegativeButton("Skip", null)
            .create();
        dialog.setCanceledOnTouchOutside(false);
        dialog.setOnKeyListener((d, code, e) -> {
            if (code == KeyEvent.KEYCODE_BACK && !e.isFromSource(InputDevice.SOURCE_GAMEPAD)) return false; // as Skip
            boolean gamepad = KeyEvent.isGamepadButton(code) || e.isFromSource(InputDevice.SOURCE_GAMEPAD);
            if (!gamepad) return false;
            if (e.getAction() != KeyEvent.ACTION_DOWN || e.getRepeatCount() != 0) return true; // never a click on Skip
            if (knownOrder(e.getDevice()) >= 0) {   // a pad that tells its order: nothing to store for it
                text.setText("This controller's order is set by the controller itself (" + (knownOrder(e.getDevice()) == 1
                    ? "Nintendo layout" : "Xbox layout") + "). Press the bottom button on the other controller, or Skip.");
                return true;
            }
            if (code == KeyEvent.KEYCODE_BUTTON_A || code == KeyEvent.KEYCODE_BUTTON_B) {
                boolean swap = code == KeyEvent.KEYCODE_BUTTON_B;
                m.prefs.edit().putString(SekMenu.PAD_FACE, swap ? "swapped" : "reported").apply();
                m.controlsChanged();   // the game's pad follows at once
                android.util.Log.i(SekMenu.TAG, "Controller check: the bottom face button reported " + KeyEvent.keyCodeToString(code)
                    + " (" + describe(e) + "): face buttons " + (swap ? "swapped (A/B and X/Y)" : "as reported"));
                dialog.dismiss();
                done.done();
            } else if (code == KeyEvent.KEYCODE_BUTTON_X || code == KeyEvent.KEYCODE_BUTTON_Y) {
                text.setText("That was not the bottom button. Press the lowest of the four face buttons on the right.");
            }
            return true;
        });
        dialog.setOnDismissListener(x -> SekMenu.immersive(m.activity));
        m.softwareIfNeeded(dialog.getWindow());
        SekMenu.showImmersive(dialog);
        return dialog;
    }
}
