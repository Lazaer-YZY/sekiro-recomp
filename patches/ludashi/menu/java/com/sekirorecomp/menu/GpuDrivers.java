package com.sekirorecomp.menu;

import android.content.Context;
import android.net.Uri;
import android.util.Log;

import com.winlator.cmod.contents.AdrenotoolsManager;

import org.json.JSONObject;

import java.io.File;
import java.io.InputStream;
import java.nio.file.Files;
import java.util.ArrayList;
import java.util.Collections;
import java.util.List;

/**
 * Sekiro port (0094): GPU drivers the player adds (AdrenoTools zips), beside the ones of the app. The Menu adds and removes them
 * (Advanced); Winlator's AdrenotoolsManager unpacks and checks the zip into files/contents/adrenotools/<id>. The launcher applies the
 * choice (gpu.driver) at the next start.
 * A wrong driver can end the app before the Menu can be reached. So a start with an added driver leaves a note (files/sek/driver_try), which
 * goes once the game has run for PROVEN_MS (GameWatch); a launcher that still finds it asks before it uses that driver again.
 */
public final class GpuDrivers {
    private GpuDrivers() {}

    static final long PROVEN_MS = 60000;

    /** The added drivers' ids, by name. */
    static List<String> added(Context c) {
        List<String> l = new ArrayList<>();
        try {
            for (String id : new AdrenotoolsManager(c).enumarateInstalledDrivers()) if (!DriverRules.reserved(id)) l.add(id);
        } catch (Throwable t) { Log.w(SekMenu.TAG, "added GPU drivers not listed: " + t); }
        Collections.sort(l, String.CASE_INSENSITIVE_ORDER);
        return l;
    }

    /** An added driver's id (not Auto and none of the app's own). */
    public static boolean isAdded(String id) { return id != null && !id.isEmpty() && !DriverRules.reserved(id); }

    /** An added driver whose files are all there. */
    public static boolean usable(Context c, String id) {
        try { return isAdded(id) && !new AdrenotoolsManager(c).ensureDriverLibrary(id).isEmpty(); } catch (Throwable t) { return false; }
    }

    /** Opens the driver in this process, as the game will: null when it works, else what is wrong (for the log). */
    public static String problem(Context c, String id) {
        try {
            if (!usable(c, id)) return "its files are missing";
            String v = com.winlator.cmod.core.GPUInformation.getVulkanVersion(id, c);
            if (v == null || v.isEmpty() || "Unknown".equals(v)) return "it does not open Vulkan";
            String name = com.winlator.cmod.core.GPUInformation.getRenderer(id, c), own = com.winlator.cmod.core.GPUInformation.getRenderer("System", c);
            String maps = new String(Files.readAllBytes(new File("/proc/self/maps").toPath()), java.nio.charset.StandardCharsets.UTF_8);
            if (!DriverRules.loaded(maps, id, new AdrenotoolsManager(c).ensureDriverLibrary(id), name, own)) return "it did not load, the phone's own driver answered (" + own + ")";
            log(id + ": Vulkan " + v + ", " + name);
            return null;
        } catch (Throwable t) { return t.toString(); }
    }

    /** What add() did: the driver to select (null: none), and what to tell the player. */
    static final class Added {
        final String id, text;
        Added(String id, String text) { this.id = id; this.text = text; }
    }

    /** Unpacks a picked zip (not on the UI thread). */
    static Added add(Context c, Uri zip) {
        try {
            String meta;
            try (InputStream in = c.getContentResolver().openInputStream(zip)) {
                if (in == null) return new Added(null, "The file could not be read.");
                meta = DriverRules.meta(in);
            }
            if (meta == null) return new Added(null, "Not a GPU driver: the zip has no meta.json (AdrenoTools format).");
            JSONObject j = new JSONObject(meta.startsWith("\uFEFF") ? meta.substring(1) : meta);
            String name = j.optString("name", "").trim(), id = DriverRules.id(name);
            if (id == null) return new Added(null, "Not a GPU driver this app can use: it has no name.");
            int min = j.optInt("minApi", 0);
            if (min > android.os.Build.VERSION.SDK_INT) return new Added(null, "This driver needs a newer Android version.");
            AdrenotoolsManager m = new AdrenotoolsManager(c);
            File to = new File(m.getDriverPath(id));
            if (to.exists()) return new Added(usable(c, id) ? id : null, "A driver with this name is already added. Remove it first to replace it.");
            // the installer uses the driver's own name as its folder: a name of the app's own drivers would take their place
            if (DriverRules.reserved(name) || m.isFromResources(name)) return new Added(null, "This driver has the name of one the app already has.");
            String got = m.installDriver(zip);
            if (got.isEmpty()) return new Added(null, "The driver could not be added: the zip is damaged or not complete.");
            if (!got.equals(id) && !new File(m.getDriverPath(got)).renameTo(to)) {
                m.removeDriver(got);
                return new Added(null, "The driver could not be added.");
            }
            byte[] head = new byte[20];
            int n = 0;
            try (InputStream in = Files.newInputStream(new File(to, m.ensureDriverLibrary(id)).toPath())) {
                for (int r; n < 20 && (r = in.read(head, n, 20 - n)) > 0; ) n += r;
            }
            if (n < 20 || !DriverRules.arm64(head)) {
                m.removeDriver(id);
                return new Added(null, "This driver is not for 64-bit ARM phones.");
            }
            if (!added(c).contains(id)) return new Added(null, "The driver could not be added.");
            log("added " + id);
            return new Added(id, "Driver added. Apply, then quit and start the game again to use it.");
        } catch (Throwable t) {
            Log.w(SekMenu.TAG, "GPU driver not added", t);
            return new Added(null, "The driver could not be added: the file is not a usable zip.");
        }
    }

    static void remove(Context c, String id) {
        if (!isAdded(id)) return;
        new AdrenotoolsManager(c).removeDriver(id);
        log("removed " + id);
    }

    // ---- the note of a start with an added driver ----

    private static File note(Context c) { return new File(c.getFilesDir(), "sek/driver_try"); }

    /** The launcher, just before an added driver is used for the first time in this start. */
    public static void trying(Context c, String id) {
        try { SafeWrite.write(note(c), id + "\n"); } catch (Exception e) { Log.w(SekMenu.TAG, "driver note not written: " + e); }
    }

    /** The driver works, or the player has been asked. */
    public static void settled(Context c) {
        File f = note(c);
        if (f.isFile() && !f.delete()) Log.w(SekMenu.TAG, f + " not removed");
    }

    /** The last start with this (still chosen) driver never got far. */
    public static boolean unproven(Context c, String chosen) {
        File f = note(c);
        if (!isAdded(chosen) || !f.isFile()) return false;
        try { return DriverRules.unproven(new String(Files.readAllBytes(f.toPath()), java.nio.charset.StandardCharsets.UTF_8), chosen); }
        catch (Exception e) { return false; }
    }

    private static void log(String s) {
        Log.i(SekMenu.TAG, "GPU driver: " + s);
        try { com.sekirorecomp.app.SekLog.i("GPU driver: " + s); } catch (Throwable ignored) {}
    }
}
