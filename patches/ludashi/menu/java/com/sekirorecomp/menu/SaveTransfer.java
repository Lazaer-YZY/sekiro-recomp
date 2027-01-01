package com.sekirorecomp.menu;

import android.app.Activity;
import android.app.AlertDialog;
import android.net.Uri;
import android.text.InputType;
import android.util.Log;
import android.widget.EditText;
import android.widget.FrameLayout;
import android.widget.Toast;

import androidx.activity.ComponentActivity;
import androidx.activity.result.ActivityResultLauncher;
import androidx.activity.result.contract.ActivityResultContracts;

import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.nio.file.Files;

/**
 * Sekiro port (2027-01-01, our wish): Menu > Game > "Import a save", "Export the save", "Export for the PC", through the phone's file picker.
 * Import: any S0000.sl2, from the PC or a copy made here. It is checked, gets this app's Steam number (SaveFile) and goes to saves/import; our stub
 * puts it in place at the next start and keeps the save before it in saves/backup. So the game's own files are never written while it runs.
 * Export: the game's save as it is now. For the PC it gets the player's own Steam number: the one of the last save imported from a PC, or typed in
 * (the name of the save's folder there). That number is kept in the app's private storage only (prefs "sekmenu").
 */
final class SaveTransfer {
    static final String PC_ID = "save_pc_id", NAME = "S0000.sl2";
    static final long STUB_ID = 76561197960265729L;   // steam_stub.c's default, when steam_stub.ini has no steamid=

    private final SekMenu m;
    private final Activity activity;
    private final Runnable closeMenu;

    SaveTransfer(SekMenu m, Runnable closeMenu) { this.m = m; activity = m.activity; this.closeMenu = closeMenu; }

    // ---- places ----

    /** steam_stub.ini's value of a [stub] key (also above any section), or null. */
    private String stub(String key) {
        try {
            String sec = "stub";
            for (String l : SafeWrite.readLines(new File(m.host.launchDir(), "steam_stub.ini"))) {
                String t = l.trim();
                if (t.startsWith("[") && t.endsWith("]")) { sec = t.substring(1, t.length() - 1).trim(); continue; }
                int e = t.indexOf('=');
                if (e > 0 && sec.equalsIgnoreCase("stub") && t.substring(0, e).trim().equals(key)) return t.substring(e + 1).trim();
            }
        } catch (Exception e) { Log.w(SekMenu.TAG, "steam_stub.ini: " + e); }
        return null;
    }

    private long appId() { long v = SaveFile.parseId(stub("steamid")); return v != 0 ? v : STUB_ID; }

    private File liveSave() { return new File(m.host.prefixDriveC(), "users/xuser/AppData/Roaming/Sekiro/" + appId() + "/" + NAME); }

    /** The saves folder (save_dir=F:\...\saves) through the container's drive links; null when save transfer is off. */
    private File savesDir() {
        String d = stub("save_dir");
        if (d == null || d.length() < 3 || d.charAt(1) != ':') return null;
        File drive = new File(m.host.prefixDriveC().getParentFile(), "dosdevices/" + Character.toLowerCase(d.charAt(0)) + ":");
        return new File(drive, d.substring(2).replace('\\', '/'));
    }

    // ---- import ----

    void pickImport() {
        launch("sek_save_in", new ActivityResultContracts.OpenDocument(), new String[] {"*/*"}, uri -> work(() -> {
            byte[] d = read(uri);
            final String bad = SaveFile.problem(d);
            if (bad != null) { say(bad); return; }
            final File dir = savesDir();
            if (dir == null) { say("The saves folder is not available: the game folder is neither on the phone's storage nor on an SD card."); return; }
            final long from = SaveFile.id(d), here = appId();
            final byte[] mine = from == here ? d : SaveFile.forId(d, here);
            ui(() -> m.confirm("Use this save?", "The game restarts with it." + (liveSave().isFile() ? " Your save from here is kept in saves/backup." : ""),
                "Import and restart", () -> work(() -> {
                    File f = new File(dir, "import/" + NAME);
                    f.getParentFile().mkdirs();
                    SafeWrite.write(f, mine);
                    if (!java.util.Arrays.equals(Files.readAllBytes(f.toPath()), mine)) throw new IOException("the copy differs");
                    if (from != here) m.prefs.edit().putString(PC_ID, String.valueOf(from)).apply();
                    log("import: " + mine.length + " bytes" + (from != here ? ", made to fit this app" : ""));
                    ui(() -> { closeMenu.run(); m.host.restartGame(); });
                })));
        }));
    }

    // ---- export ----

    void export() { create(0); }

    void exportForPc() {
        final EditText in = new EditText(activity);
        in.setInputType(InputType.TYPE_CLASS_NUMBER);
        in.setSingleLine(true);
        in.setHint("7656119...");
        in.setText(m.prefs.getString(PC_ID, ""));
        FrameLayout box = new FrameLayout(activity);
        int p = MenuRows.dp(activity, 20);
        box.setPadding(p, 0, p, 0);
        box.addView(in);
        AlertDialog d = new AlertDialog.Builder(activity, android.R.style.Theme_DeviceDefault_Dialog_Alert)
            .setTitle("Your Steam number (17 digits)")
            .setMessage("The name of the folder in %APPDATA%\\Sekiro on your PC. Put the file there, and keep a copy of the old one.")
            .setView(box).setPositiveButton("Export", null).setNegativeButton("Cancel", null).create();
        m.padConfirm(d);
        SekMenu.showImmersive(d);
        // the keyboard: SekMenu's immersive dialogs are shown without the focus the keyboard needs
        if (d.getWindow() != null) d.getWindow().clearFlags(android.view.WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE | android.view.WindowManager.LayoutParams.FLAG_ALT_FOCUSABLE_IM);
        d.getButton(AlertDialog.BUTTON_POSITIVE).setOnClickListener(v -> {
            long id = SaveFile.parseId(in.getText().toString());
            if (id == 0) { in.setError("17 digits, beginning with 7656119"); return; }
            m.prefs.edit().putString(PC_ID, String.valueOf(id)).apply();
            d.dismiss();
            create(id);
        });
    }

    /** id 0: as it is. */
    private void create(long id) {
        work(() -> {
            byte[] d = liveSave().isFile() ? Files.readAllBytes(liveSave().toPath()) : null;
            if (d == null) { say("There is no save yet."); return; }
            if (SaveFile.problem(d) != null) { say("The game is writing the save right now. Close the Menu for a moment and try again."); return; }
            final byte[] out = id == 0 ? d : SaveFile.forId(d, id);
            ui(() -> launch("sek_save_out", new ActivityResultContracts.CreateDocument("application/octet-stream"), NAME, uri -> work(() -> {
                try (OutputStream o = activity.getContentResolver().openOutputStream(uri, "wt")) {
                    if (o == null) throw new IOException("the file cannot be written");
                    o.write(out);
                }
                if (!java.util.Arrays.equals(read(uri), out)) throw new IOException("the copy differs");
                log("export: " + out.length + " bytes" + (id != 0 ? ", for the PC" : ""));
                say(id == 0 ? "Save exported." : "Save exported for the PC.");
            })));
        });
    }

    // ---- small things ----

    private interface Job { void run() throws Exception; }
    private interface Got { void uri(Uri u); }

    private <I> void launch(String key, androidx.activity.result.contract.ActivityResultContract<I, Uri> how, I arg, Got got) {
        try {
            final ActivityResultLauncher<?>[] l = new ActivityResultLauncher<?>[1];
            ActivityResultLauncher<I> pick = ((ComponentActivity) activity).getActivityResultRegistry().register(key, how, uri -> {
                l[0].unregister();
                SekMenu.immersive(activity);
                if (uri != null) got.uri(uri);
            });
            l[0] = pick;
            try { pick.launch(arg); } catch (RuntimeException e) { pick.unregister(); throw e; }
        } catch (Exception e) { Log.w(SekMenu.TAG, "no file picker: " + e); say("No file picker on this phone."); }
    }

    private byte[] read(Uri uri) throws IOException {
        try (InputStream in = activity.getContentResolver().openInputStream(uri)) {
            if (in == null) throw new IOException("the file cannot be read");
            ByteArrayOutputStream o = new ByteArrayOutputStream(12 << 20);
            byte[] b = new byte[1 << 16];
            for (int n; (n = in.read(b)) > 0; ) { o.write(b, 0, n); if (o.size() > SaveFile.MAX_BYTES) break; }
            return o.toByteArray();
        }
    }

    private void work(Job j) {
        new Thread(() -> {
            try { j.run(); }
            catch (Throwable t) { Log.e(SekMenu.TAG, "save transfer", t); say("It did not work: " + (t.getMessage() != null ? t.getMessage() : t.getClass().getSimpleName())); }
        }, "sek-save").start();
    }

    private void ui(Runnable r) { activity.runOnUiThread(() -> { if (!activity.isFinishing() && !activity.isDestroyed()) r.run(); }); }
    private void say(String s) { ui(() -> Toast.makeText(activity, s, Toast.LENGTH_LONG).show()); }
    private static void log(String s) { Log.i(SekMenu.TAG, "save " + s); try { com.sekirorecomp.app.SekLog.i("save " + s); } catch (Throwable ignored) {} }
}
