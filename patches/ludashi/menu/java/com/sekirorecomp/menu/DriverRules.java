package com.sekirorecomp.menu;

import java.io.ByteArrayOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.util.Arrays;
import java.util.HashSet;
import java.util.Locale;
import java.util.Set;
import java.util.zip.ZipEntry;
import java.util.zip.ZipInputStream;

/** Sekiro port (0094): the rules for GPU drivers the player adds, without Android (PC test: tools/menu_test/DriverRulesTest.java). */
final class DriverRules {
    private DriverRules() {}

    /** Ids the app itself uses: an added driver never takes one. */
    private static final Set<String> RESERVED = new HashSet<>(Arrays.asList("auto", "custom", "system", "turnip27.0.0", "turnip-gen8-v39p"));

    static boolean reserved(String id) { return RESERVED.contains(id.toLowerCase(Locale.ROOT)); }

    /** The folder name and id for a driver's own name. The container keeps it in a "key=value;key=value" line, so only plain characters stay;
     *  null when nothing usable is left. */
    static String id(String name) {
        if (name == null) return null;
        String s = name.trim().replaceAll("[^A-Za-z0-9._ +()-]", "_").replaceAll("^\\.+", "").trim();
        if (s.length() > 80) s = s.substring(0, 80).trim();
        if (s.isEmpty()) return null;
        return reserved(s) ? s + " (added)" : s;
    }

    /** meta.json of an AdrenoTools zip: at its top, or in the one folder at its top. Null when there is none. */
    static String meta(InputStream zip) throws IOException {
        try (ZipInputStream z = new ZipInputStream(zip)) {
            ZipEntry e;
            int n = 0;
            while ((e = z.getNextEntry()) != null && ++n <= 4096) {
                if (e.isDirectory() || !e.getName().matches("([^/\\\\]+/)?meta\\.json")) continue;
                ByteArrayOutputStream b = new ByteArrayOutputStream();
                byte[] buf = new byte[4096];
                int r;
                while ((r = z.read(buf)) > 0) {
                    b.write(buf, 0, r);
                    if (b.size() > 65536) throw new IOException("meta.json is too large");
                }
                return b.toString("UTF-8");
            }
        }
        return null;
    }

    /** The first bytes of a library: a 64-bit ARM ELF file. */
    static boolean arm64(byte[] b) {
        return b != null && b.length >= 20 && b[0] == 0x7f && b[1] == 'E' && b[2] == 'L' && b[3] == 'F' && b[4] == 2 && (b[18] & 0xff) == 0xb7 && b[19] == 0;
    }

    /** Did the driver itself load? When it cannot, the loader silently opens the phone's own driver instead and everything looks fine (Thor,
     *  2027-01-01). maps: the app's /proc/self/maps after the driver was opened; a loaded library stays there. One that is not there counts as
     *  loaded only if it calls itself something else than the phone's own. */
    static boolean loaded(String maps, String id, String library, String name, String ownName) {
        if (maps != null && maps.contains("/adrenotools/" + id + "/" + library)) return true;
        return name != null && !name.isEmpty() && !name.toLowerCase(Locale.ROOT).contains("unknown") && !name.equals(ownName);
    }

    /** Does the last start's note ("id" of the driver it tried) stand against the driver chosen now? */
    static boolean unproven(String note, String chosen) { return note != null && !note.trim().isEmpty() && note.trim().equals(chosen); }
}
