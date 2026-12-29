package com.sekirorecomp.menu;

import android.util.Log;

import java.io.File;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.util.ArrayList;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Locale;
import java.util.Map;
import java.util.regex.Matcher;
import java.util.regex.Pattern;

/**
 * Sekiro port (Menu): the game-side files the Menu writes at each launch, in the formats their owners define.
 *  - steam_stub.ini next to the exe (our Steam stub, tools/steamstub): only the [stub] keys the Menu owns (fill, scene,
 *    scene_stretch, scene_ui) are replaced; every other line and section stays as it is.
 *  - GraphicsConfig.xml (the game's own file, %APPDATA%\Sekiro\): UTF-16 with a BOM and CRLF, as the game and
 *    tools/device/sek_app.sh mode write it. The game rewrites it when the player changes its options; read() lets the
 *    launch take those changes back into menu.ini first.
 */
final class GameFiles {
    private GameFiles() {}

    static final String TAG = MenuSettings.TAG;
    static final String[] STUB_KEYS = {"fill", "scene", "scene_stretch", "scene_ui"};

    /** Sets the Menu's [stub] keys in {@code ini} (created when missing); true when the file changed. */
    static boolean writeStub(File ini, Map<String, String> keys) throws Exception { return writeSection(ini, "stub", keys); }

    /** Our keys in one [section] of steam_stub.ini (replaced in place; every other line and section kept as it is). */
    static boolean writeSection(File ini, String section, Map<String, String> keys) throws Exception {
        List<String> in = ini.isFile() ? SafeWrite.readLines(ini) : new ArrayList<>();
        List<String> out = new ArrayList<>();
        boolean inStub = false, sawStub = false, done = false;
        for (String line : in) {
            String t = line.trim();
            if (t.startsWith("[")) {
                if (inStub && !done) { trimTail(out); addKeys(out, keys); out.add(""); done = true; }   // the end of [stub]: ours go there
                inStub = t.equalsIgnoreCase("[" + section + "]");
                sawStub |= inStub;
                out.add(line);
                continue;
            }
            if (inStub) {
                int eq = t.indexOf('=');
                String k = eq > 0 ? t.substring(0, eq).trim() : "";
                if (keys.containsKey(k)) continue;    // replaced below
            }
            out.add(line);
        }
        if (inStub && !done) { trimTail(out); addKeys(out, keys); done = true; }
        if (!sawStub) { trimTail(out); if (!out.isEmpty()) out.add(""); out.add("[" + section + "]"); addKeys(out, keys); }
        if (out.equals(in)) return false;
        StringBuilder b = new StringBuilder();
        for (String l : out) b.append(l).append("\r\n");   // a Windows ini: CRLF, as the stub's own reader expects too
        SafeWrite.write(ini, b.toString());
        return true;
    }

    private static void trimTail(List<String> l) { while (!l.isEmpty() && l.get(l.size() - 1).trim().isEmpty()) l.remove(l.size() - 1); }

    private static void addKeys(List<String> out, Map<String, String> keys) {
        for (Map.Entry<String, String> e : keys.entrySet()) out.add(e.getKey() + "=" + e.getValue());
    }

    // ---- what the installed DXVK can do ----

    private static final Map<String, Boolean> markers = new java.util.HashMap<>();

    /** The DXVK in {@code dll} has our UI assist (DXVK patch 0004: it reads DXVK_SEK_UI_ASSIST). */
    /** The DXVK in {@code dll} has our low-mist switch (it reads DXVK_SEK_LOW_MIST). */
    static boolean hasLowMist(File dll) { return hasMarker(dll, "DXVK_SEK_LOW_MIST"); }

    /** The DXVK in {@code dll} has our fog shadow volume switch (DXVK patch 0045: it reads DXVK_SEK_FOG_SHADOW). */
    static boolean hasFogShadow(File dll) { return hasMarker(dll, "DXVK_SEK_FOG_SHADOW"); }

    static boolean hasUiAssist(File dll) { return hasMarker(dll, "DXVK_SEK_UI_ASSIST"); }

    /** The DXVK in {@code dll} has a working GSR 2 (DXVK patch 0005 with our fix: it reads DXVK_TUP_HIST; the 0.1.2
     *  build has an older 0005 that aborts at its first upscale and lacks that switch). */
    static boolean hasGsr2(File dll) { return hasMarker(dll, "DXVK_TUP_HIST"); }

    /** {@code dll} contains the ASCII string {@code marker}; cached by path, size, time and marker. */
    static synchronized boolean hasMarker(File dll, String marker) {
        if (dll == null || !dll.isFile()) return false;
        String key = dll.getPath() + "|" + dll.length() + "|" + dll.lastModified() + "|" + marker;
        Boolean cached = markers.get(key);
        if (cached != null) return cached;
        boolean has = false;
        byte[] want = marker.getBytes(StandardCharsets.US_ASCII);
        try (java.io.InputStream in = new java.io.BufferedInputStream(new java.io.FileInputStream(dll), 1 << 16)) {
            int matched = 0, b;
            while ((b = in.read()) >= 0) {
                if (b == (want[matched] & 0xFF)) { if (++matched == want.length) { has = true; break; } }
                else matched = b == (want[0] & 0xFF) ? 1 : 0;
            }
        } catch (Exception e) {
            Log.w(TAG, "DXVK not checked: " + e);
        }
        markers.put(key, has);
        return has;
    }

    // ---- GraphicsConfig.xml ----

    /** The game's file as its key -> value map (QualitySetting, the items, ...); empty when missing or unreadable. */
    static Map<String, String> readGraphics(File xml) {
        Map<String, String> out = new LinkedHashMap<>();
        try {
            if (!xml.isFile()) return out;
            byte[] data = Files.readAllBytes(xml.toPath());
            String text;
            if (data.length >= 2 && (data[0] & 0xFF) == 0xFF && (data[1] & 0xFF) == 0xFE) text = new String(data, 2, data.length - 2, StandardCharsets.UTF_16LE);
            else if (data.length >= 2 && (data[0] & 0xFF) == 0xFE && (data[1] & 0xFF) == 0xFF) text = new String(data, 2, data.length - 2, StandardCharsets.UTF_16BE);
            // the game itself writes UTF-16LE without a BOM ("<\0?\0x\0..."): seen on the S10, 2026-12-21
            else if (data.length >= 2 && data[0] != 0 && data[1] == 0) text = new String(data, StandardCharsets.UTF_16LE);
            else if (data.length >= 2 && data[0] == 0 && data[1] != 0) text = new String(data, StandardCharsets.UTF_16BE);
            else text = new String(data, StandardCharsets.UTF_8);
            Matcher m = Pattern.compile("<([A-Za-z0-9_-]+)>([^<]*)</\\1>").matcher(text);
            while (m.find()) out.put(m.group(1), m.group(2).trim());
        } catch (Exception e) {
            Log.w(TAG, "GraphicsConfig.xml not read: " + e);
        }
        return out;
    }

    /** The file the launch writes: the output size as the game's full-screen resolution, the quality level and items. */
    static String graphicsText(int w, int h, String quality, Map<String, String> items) {
        StringBuilder x = new StringBuilder();
        x.append("<?xml version=\"1.0\" encoding=\"UTF-16\" ?>\r\n<config><ScreenMode>FULLSCREEN</ScreenMode>\r\n");
        x.append(String.format(Locale.ROOT, "<Resolution-WindowScreenWidth>%d</Resolution-WindowScreenWidth>\r\n<Resolution-WindowScreenHeight>%d</Resolution-WindowScreenHeight>\r\n", w, h));
        x.append(String.format(Locale.ROOT, "<Resolution-FullScreenWidth>%d</Resolution-FullScreenWidth>\r\n<Resolution-FullScreenHeight>%d</Resolution-FullScreenHeight>\r\n", w, h));
        x.append("<Auto-detectBestRenderingSettings>OFF</Auto-detectBestRenderingSettings>\r\n");
        x.append("<QualitySetting>").append(quality).append("</QualitySetting>\r\n");
        for (Map.Entry<String, String> e : items.entrySet())
            x.append('<').append(e.getKey()).append('>').append(e.getValue()).append("</").append(e.getKey()).append(">\r\n");
        x.append("</config>\r\n");
        return x.toString();
    }

    static byte[] utf16(String text) {
        byte[] body = text.getBytes(StandardCharsets.UTF_16LE);
        byte[] out = new byte[body.length + 2];
        out[0] = (byte) 0xFF; out[1] = (byte) 0xFE;
        System.arraycopy(body, 0, out, 2, body.length);
        return out;
    }

    /**
     * The values the game's own options list offers for an item (seen on the S10, game 1.06, 2026-12-21). Its label
     * "Low" is DISABLE for Reflections and Water surface; SSAO has no Low and Shadow no Off. A value outside its list is
     * shown as the list's first entry and saved as HIGH when the player leaves the options. Unchecked items: any value.
     */
    static boolean inGameList(String item, String v) {
        switch (item) {
            case "Antialiasing": return v.equals("ON") || v.equals("OFF");
            case "SSAO": return v.equals("DISABLE") || v.equals("MEDIUM") || v.equals("HIGH") || v.equals("MAX");
            case "ShadowQuality": case "TextureQuality":
                return v.equals("LOW") || v.equals("MEDIUM") || v.equals("HIGH") || v.equals("MAX");
            case "ReflectionQuality": return v.equals("DISABLE") || v.equals("HIGH") || v.equals("MAX");
            case "WaterSurfaceQuality": return v.equals("DISABLE") || v.equals("HIGH");
            default: return true;
        }
    }

    /** A short hash of the quality part of the file (what the Menu owns), to see whether the game changed it. */
    static String qualityHash(Map<String, String> g) {
        StringBuilder b = new StringBuilder(String.valueOf(g.get("QualitySetting")));
        for (String item : MenuPresets.ITEMS) b.append(',').append(g.get(item));
        return Integer.toHexString(b.toString().hashCode());
    }
}
