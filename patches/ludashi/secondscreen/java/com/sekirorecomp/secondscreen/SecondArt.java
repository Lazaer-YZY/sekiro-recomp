package com.sekirorecomp.secondscreen;

import android.content.Context;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.os.Process;
import android.util.Log;

import java.io.File;
import java.io.FileOutputStream;
import java.nio.charset.StandardCharsets;
import java.util.HashMap;
import java.util.LinkedHashMap;
import java.util.Map;

/**
 * Sekiro port: the second screen's art, made once from the player's own game files and kept in app storage
 * (our notes, "Art"). Nothing from the game is in the APK or the repository.
 *  1. prepare() (game launch, second screen on, art missing): copies the files as stored out of the archives
 *     (ArtArchive) into drive_c/sek/second_art/in/, then writes in/ready.
 *  2. The game process (stub, sek_second_art.c) decompresses them with the game's own Oodle into out/ and writes out/done.
 *  3. build() (same background thread, once out/done is there): decodes only the pieces used (BC7, ArtBc), writes them
 *     as PNG into files/second/art/ with a stamp (art version, exe path, size, time), deletes drive_c/sek/second_art/.
 * Until then, or if any step fails, the view keeps its drawn look. The next game start retries a failed step.
 */
final class SecondArt {
    static final String TAG = "SekSecond";
    static final int VERSION = 6;   // 6: combat arts; 2: the title logo turned upright; 3: resurrection nodes, prosthetic tools, names; 5: the posture bar and its glow
    /** The pieces used (sprite name in the game's layouts). */
    static final String[] PIECES = {
            "MENU_HP_bar", "MENU_HP_base_2", "MENU_Taikan_bar", "MENU_Taikan_Arrow_2", "MENU_Taikan_Arrow", "MENU_Taikan_base_03",
            "MENU_Money", "MENU_ST_Skill", "MENU_ST_Vitality", "MENU_IconBase_02", "MENU_Cursor_02", "MENU_Caption_02",
            "MENU_ME_Line", "MENU_Revive_Window_2", "MENU_Revive_Gauge", "MENU_Revive_GaugeMax", "MENU_Revive_Temp", "MENU_SkillPoint", "MENU_Title_SEKIRO", "MENU_Shadows", "MENU_DieTwice", "MENU_ItemIcon_00001"};
    static final String[] FILES = {"/menu/hi/01_common.tpf.dcx", "/menu/hi/01_common.sblytbnd.dcx",
            "/param/gameparam/gameparam.parambnd.dcx", "/font/engus_std/font.gfx", "/msg/engus/item.msgbnd.dcx"};
    static final int ICON = 252;   // the game's own size: the active item and tool are drawn large

    private static volatile boolean running;

    static File dir(Context c) { return new File(c.getFilesDir(), "second/art"); }

    private static String stamp(File exe) {
        return "v" + VERSION + " " + exe.getPath() + " " + exe.length() + " " + exe.lastModified();
    }

    static long stampTime(Context c) { return new File(dir(c), "stamp").lastModified(); }

    static boolean ready(Context c) {
        File s = new File(dir(c), "stamp");
        return s.isFile() && s.length() > 0;
    }

    /** The player's sekiro.exe: the one picked at setup, else the usual folders. */
    private static File gameExe(Context c, File driveC) {
        String p = com.sekirorecomp.app.SekSettings.get(c, com.sekirorecomp.app.SekSettings.EXE_PATH, "");
        for (File f : new File[]{p.isEmpty() ? null : new File(p), new File(driveC, "sek/game/sekiro.exe"),
                com.sekirorecomp.app.SekStorage.find(c)}) {   // every volume, the SD card included (patch 0076)
            if (f != null && f.isFile() && new File(f.getParentFile(), "Data1.bhd").isFile()) return f;
        }
        return null;
    }

    /** Game launch (UI thread): starts the one-time work when the art is missing or was made from another exe. */
    static void prepare(Context ctx, File driveC) {
        final Context app = ctx.getApplicationContext();
        if (driveC == null || running) return;
        final File exe = gameExe(app, driveC);
        if (exe == null) { Log.i(TAG, "art: no sekiro.exe found"); return; }
        final File game = exe.getParentFile();
        final String want = stamp(exe);
        File st = new File(dir(app), "stamp");
        try {
            if (st.isFile() && new String(ArtArchive.readAll(st), StandardCharsets.UTF_8).trim().equals(want)) return;
        } catch (Exception ignored) {}
        final File work = new File(driveC, "sek/second_art"), in = new File(work, "in"), out = new File(work, "out");
        final boolean decompressed = new File(out, "done").isFile();
        if (!decompressed) in.mkdirs();   // before the game starts: the stub looks for in/ once, at SteamAPI_Init
        running = true;
        Thread t = new Thread(() -> {
            Process.setThreadPriority(Process.THREAD_PRIORITY_BACKGROUND);
            try {
                if (!decompressed) {
                    long t0 = System.currentTimeMillis();
                    ArtArchive a = new ArtArchive(game);
                    for (String f : FILES) {
                        if (!a.extract(f, new File(in, f.substring(f.lastIndexOf('/') + 1))))
                            throw new IllegalStateException("not in the archives: " + f);
                    }
                    write(new File(in, "ready"), "ok\n");
                    Log.i(TAG, "art: files copied for the game in " + (System.currentTimeMillis() - t0) + " ms");
                    for (int i = 0; i < 1200 && !new File(out, "done").isFile(); i++) Thread.sleep(500);
                }
                File done = new File(out, "done");
                if (!done.isFile()) { Log.i(TAG, "art: the game did not decompress (yet); next start"); return; }
                if (!new String(ArtArchive.readAll(done), StandardCharsets.UTF_8).startsWith("ok"))
                    throw new IllegalStateException("the game's step failed");
                build(app, out, want);
                delete(work);
            } catch (Throwable e) {
                Log.w(TAG, "art: " + e);
            } finally {
                running = false;
            }
        }, "SekSecondArt");
        t.start();
    }

    static void build(Context c, File out, String stamp) throws Exception {
        long t0 = System.currentTimeMillis();
        File d = dir(c), tmp = new File(d.getPath() + ".new");
        delete(tmp);
        tmp.mkdirs();
        ArtLayout lay = new ArtLayout(ArtArchive.readAll(new File(out, "01_common.sblytbnd")));
        byte[] param = ArtArchive.readAll(new File(out, "gameparam.parambnd"));
        Map<Integer, Integer> icons = icons(param, "EquipParamGoods", 44);
        for (Map.Entry<Integer, Integer> e : icons(param, "EquipParamWeapon", 186).entrySet())
            if (isTool(e.getKey())) icons.put(e.getKey(), e.getValue());   // prosthetic tools; no id is in both tables
            else if (isCombatArt(e.getKey())) icons.put(ART + e.getKey(), e.getValue());   // some goods have the same numbers
        write(new File(tmp, "names.txt"), names(ArtArchive.readAll(new File(out, "item.msgbnd")), icons.keySet()));
        try (ArtTpf tpf = new ArtTpf(new File(out, "01_common.tpf"))) {
            for (String n : PIECES) png(lay, tpf, n, new File(tmp, n + ".png"), 0, 0);
            // the red glow over a nearly full posture bar, as the HUD movie sets it up: 70 darker, at 0.6 (drawn additively)
            ArtLayout.Sprite g = lay.sprites.get("MENU_Taikan_Effect");
            int[] gp = g == null ? null : lay.pixels(tpf, "MENU_Taikan_Effect");
            if (gp != null) {
                for (int i = 0; i < gp.length; i++) {
                    int v = gp[i], o = Math.round((v >>> 24) * 0.6f) << 24;
                    for (int k = 0; k <= 16; k += 8) o |= Math.max(0, (v >> k & 255) - 70) << k;
                    gp[i] = o;
                }
                Bitmap b = Bitmap.createBitmap(gp, g.w, g.h, Bitmap.Config.ARGB_8888);
                try (FileOutputStream o = new FileOutputStream(new File(tmp, "posture_glow.png"))) { b.compress(Bitmap.CompressFormat.PNG, 100, o); }
                b.recycle();
            }
            // the in-game menu board, cut to the lower screen's shape
            ArtLayout.Sprite b = lay.sprites.get("MENU_Base_00");
            if (b != null) {
                int cw = Math.min(b.w, b.h * SecondView.BW / SecondView.BH);
                ArtLayout.Sprite s = new ArtLayout.Sprite();
                s.atlas = b.atlas; s.x = b.x + (b.w - cw) / 2; s.y = b.y; s.w = cw; s.h = b.h;
                lay.sprites.put("ground", s);
                png(lay, tpf, "ground", new File(tmp, "ground.png"), SecondView.BW, SecondView.BH);
            }
            // every item and tool icon (the slots change all the time); id -> icon id in icons.txt
            StringBuilder m = new StringBuilder();
            for (Map.Entry<Integer, Integer> e : icons.entrySet()) m.append(e.getKey()).append('=').append(e.getValue()).append('\n');
            write(new File(tmp, "icons.txt"), m.toString());
            java.util.List<Integer> ids = new java.util.ArrayList<>(new java.util.TreeSet<>(icons.values()));
            java.util.Collections.sort(ids, (x, y) -> atlas(lay, x).compareTo(atlas(lay, y)));   // one atlas read at a time
            for (int id : ids) png(lay, tpf, iconName(id), new File(tmp, "icon_" + id + ".png"), ICON, ICON);
        }
        copy(new File(out, "font.gfx"), new File(tmp, "font.gfx"));
        write(new File(tmp, "stamp"), stamp + "\n");
        delete(d);
        if (!tmp.renameTo(d)) throw new IllegalStateException("cannot move the art into place");
        Log.i(TAG, "art: made in " + (System.currentTimeMillis() - t0) + " ms");
    }

    /** Pieces the game draws as a mask (white on opaque black): brightness becomes alpha, the colour white. */
    static final java.util.Set<String> MASKS = new java.util.HashSet<>(java.util.Arrays.asList("MENU_Title_SEKIRO"));

    static void mask(int[] px) {
        for (int i = 0; i < px.length; i++) {
            int c = px[i], l = Math.max((c >> 16) & 255, Math.max((c >> 8) & 255, c & 255)) * (c >>> 24) / 255;
            px[i] = l << 24 | 0xFFFFFF;
        }
    }

    /** Pieces stored turned 90 degrees clockwise in the atlas. */
    static final java.util.Set<String> TURNED = new java.util.HashSet<>(java.util.Arrays.asList("MENU_Title_SEKIRO"));

    /** Turns w x h pixels 90 degrees counter-clockwise (the result is h x w). */
    static int[] turn(int[] px, int w, int h) {
        int[] o = new int[px.length];
        for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) o[(w - 1 - x) * h + y] = px[y * w + x];
        return o;
    }

    static String iconName(int id) { return String.format(java.util.Locale.US, "MENU_ItemIcon_%05d", id); }

    private static String atlas(ArtLayout lay, int id) {
        ArtLayout.Sprite s = lay.sprites.get(iconName(id));
        return s == null ? "" : s.atlas;
    }

    private static void png(ArtLayout lay, ArtTpf tpf, String name, File f, int w, int h) throws Exception {
        ArtLayout.Sprite s = lay.sprites.get(name);
        if (s == null) return;
        int[] px = lay.pixels(tpf, name);
        if (px == null) return;
        if (MASKS.contains(name)) mask(px);
        int sw = s.w, sh = s.h;
        if (TURNED.contains(name)) { px = turn(px, sw, sh); sw = s.h; sh = s.w; }
        Bitmap b = Bitmap.createBitmap(px, sw, sh, Bitmap.Config.ARGB_8888);
        if (w > 0 && (w != sw || h != sh)) { Bitmap r = Bitmap.createScaledBitmap(b, w, h, true); b.recycle(); b = r; }
        try (FileOutputStream o = new FileOutputStream(f)) { b.compress(Bitmap.CompressFormat.PNG, 100, o); }
        b.recycle();
    }

    /** The prosthetic tools' rows in EquipParamWeapon (70000-79999: ten families, their upgrades in the hundreds). */
    static boolean isTool(int id) { return id >= 70000 && id < 80000; }
    /** The combat arts' rows (5000 = none); kept under ART + id, because goods use 5100.. as well. */
    static boolean isCombatArt(int id) { return id > 5000 && id < 8000; }
    static final int ART = 10000000;

    /** item.msgbnd (a BND4 of FMG text tables): "id=name" lines for the ids wanted; goods names are table 10, weapon (tool)
     *  names table 11. */
    static String names(byte[] d, java.util.Set<Integer> want) {
        StringBuilder o = new StringBuilder();
        int n = ArtArchive.i32(d, 0xC), es = (int) ArtArchive.i64(d, 0x20);
        for (int i = 0; i < n; i++) {
            int e = 0x40 + es * i, b = ArtArchive.i32(d, e + 24), table = ArtArchive.i32(d, e + 28);
            if (table != 10 && table != 11) continue;
            int groups = ArtArchive.i32(d, b + 0xC), so = b + (int) ArtArchive.i64(d, b + 0x18);
            for (int g = 0; g < groups; g++) {
                int p = b + 0x28 + 16 * g, ix = ArtArchive.i32(d, p), first = ArtArchive.i32(d, p + 4), last = ArtArchive.i32(d, p + 8);
                for (int row = first; row <= last; row++) {
                    int t = (int) ArtArchive.i64(d, so + 8 * (ix + row - first)), id = table == 11 && isCombatArt(row) ? ART + row : row;
                    if (t == 0 || !want.contains(id) || (isTool(row) || id >= ART) != (table == 11)) continue;
                    int s = b + t, z = s;
                    while (z + 1 < d.length && (d[z] != 0 || d[z + 1] != 0)) z += 2;
                    o.append(id).append('=').append(new String(d, s, z - s, StandardCharsets.UTF_16LE).replace('\n', ' ')).append('\n');
                }
            }
        }
        return o.toString();
    }

    /** A param's id -> icon id (a u16 in the row). gameparam.parambnd is a BND4 of PARAM files. */
    static Map<Integer, Integer> icons(byte[] d, String param, int field) {
        Map<Integer, Integer> m = new HashMap<>();
        int n = ArtArchive.i32(d, 0xC), es = (int) ArtArchive.i64(d, 0x20);
        for (int i = 0; i < n; i++) {
            int o = 0x40 + es * i, size = (int) ArtArchive.i64(d, o + 8), off = ArtArchive.i32(d, o + 24), no = ArtArchive.i32(d, o + 32);
            int z = no;
            while (z + 1 < d.length && (d[z] != 0 || d[z + 1] != 0)) z += 2;
            if (!new String(d, no, z - no, StandardCharsets.UTF_16LE).endsWith("\\" + param + ".param")) continue;
            int rows = (d[off + 0xA] & 255) | (d[off + 0xB] & 255) << 8;
            for (int r = 0; r < rows; r++) {
                int ro = off + 0x40 + 24 * r, id = ArtArchive.i32(d, ro), data = off + (int) ArtArchive.i64(d, ro + 8);
                if (data + field + 2 > off + size) continue;
                m.put(id, (d[data + field] & 255) | (d[data + field + 1] & 255) << 8);
            }
        }
        return m;
    }

    // ---- what the view uses

    /** The art for drawing (made on the surface's thread). */
    static final class Set {
        final long gen;   // the stamp's time: the surface reloads when it changes
        final Map<String, Bitmap> piece = new HashMap<>();
        final Map<Integer, Integer> icon = new HashMap<>();
        final Map<Integer, String> name = new HashMap<>();
        final SecondFont font;
        private final File d;
        private final Map<Integer, Bitmap> icons = new LinkedHashMap<Integer, Bitmap>(16, 0.75f, true) {
            @Override protected boolean removeEldestEntry(Map.Entry<Integer, Bitmap> e) { return size() > 24; }
        };

        Set(File d, long gen) {
            this.d = d; this.gen = gen;
            for (String n : PIECES) put(n);
            put("ground");
            put("posture_glow");
            try {
                for (String l : new String(ArtArchive.readAll(new File(d, "icons.txt")), StandardCharsets.UTF_8).split("\n")) {
                    int e = l.indexOf('=');
                    if (e > 0) icon.put(Integer.parseInt(l.substring(0, e).trim()), Integer.parseInt(l.substring(e + 1).trim()));
                }
            } catch (Exception ignored) {}
            try {
                for (String l : new String(ArtArchive.readAll(new File(d, "names.txt")), StandardCharsets.UTF_8).split("\n")) {
                    int e = l.indexOf('=');
                    if (e > 0) name.put(Integer.parseInt(l.substring(0, e)), l.substring(e + 1));
                }
            } catch (Exception ignored) {}
            font = SecondFont.load(new File(d, "font.gfx"));
        }

        private void put(String n) {
            Bitmap b = BitmapFactory.decodeFile(new File(d, n + ".png").getPath());
            if (b != null) piece.put(n, b);
        }

        Bitmap get(String n) { return piece.get(n); }

        /** The icon of a goods or prosthetic tool id, or null. */
        Bitmap goods(int id) {
            Integer ic = icon.get(id);
            if (ic == null) return null;
            Bitmap b = icons.get(ic);
            if (b == null && !icons.containsKey(ic)) {
                b = BitmapFactory.decodeFile(new File(d, "icon_" + ic + ".png").getPath());
                icons.put(ic, b);
            }
            return b;
        }
    }

    /** null while there is no art (the view draws its own look). */
    static Set load(Context c) {
        if (!ready(c)) return null;
        try { return new Set(dir(c), stampTime(c)); } catch (Throwable e) { Log.w(TAG, "art: " + e); return null; }
    }

    // ---- files

    private static void write(File f, String s) throws Exception {
        try (FileOutputStream o = new FileOutputStream(f)) { o.write(s.getBytes(StandardCharsets.UTF_8)); }
    }

    private static void copy(File a, File b) throws Exception {
        try (FileOutputStream o = new FileOutputStream(b)) { o.write(ArtArchive.readAll(a)); }
    }

    static void delete(File f) {
        File[] l = f.listFiles();
        if (l != null) for (File x : l) delete(x);
        f.delete();
    }
}
