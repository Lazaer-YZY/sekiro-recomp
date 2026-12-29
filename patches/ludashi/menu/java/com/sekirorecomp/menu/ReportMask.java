package com.sekirorecomp.menu;

import java.io.Writer;

/** Sekiro port (Menu): what Save report (SekReport) masks in every line it writes; plain Java for the PC test. */
final class ReportMask {
    private ReportMask() {}

    /** Masks personal data line by line (mask(): the rules; PC test tools/menu_test/ReportMaskTest.java). */
    static final class Masked extends java.io.FilterWriter {
        private final String game; private final StringBuilder line = new StringBuilder();
        Masked(Writer out, String game) { super(out); this.game = game; }
        @Override public void write(int ch) throws java.io.IOException {
            line.append((char) ch); if (ch == '\n') { out.write(mask(line.toString(), game)); line.setLength(0); }
        }
        @Override public void write(char[] b, int off, int len) throws java.io.IOException { for (int i = 0; i < len; ++i) write(b[off + i]); }
        @Override public void write(String s, int off, int len) throws java.io.IOException { for (int i = 0; i < len; ++i) write(s.charAt(off + i)); }
        @Override public void close() throws java.io.IOException { if (line.length() > 0) out.write(mask(line.toString(), game)); line.setLength(0); super.close(); }
    }

    private static final java.util.regex.Pattern STEAM_ID = java.util.regex.Pattern.compile("7656119\\d{10}"),
        EMAIL = java.util.regex.Pattern.compile("[A-Za-z0-9._%+-]+@[A-Za-z0-9.-]+\\.[A-Za-z]{2,}"),
        MAC = java.util.regex.Pattern.compile("\\b[0-9A-Fa-f]{2}(?::[0-9A-Fa-f]{2}){5}\\b"),
        // an address, not a version: not inside a dotted name (driver branches), first number 10 or more (the game's "1.6.0.0" stays)
        IPV4 = java.util.regex.Pattern.compile("(?<![\\w.\\-])(?!127\\.0\\.0\\.1(?![\\w.]))[1-9]\\d{1,2}(?:\\.\\d{1,3}){3}(?![\\w.])"),
        AUDIT_HEX = java.util.regex.Pattern.compile("(path|name|comm)=([0-9A-F]{8,})(?![0-9A-Za-z])"),
        STORAGE = java.util.regex.Pattern.compile("/(?:storage/emulated/\\d+|sdcard|storage/[0-9A-F]{4}-[0-9A-F]{4})(/[^\"'\\n]*)?");   // to the end of the line or a quote: folder names may hold spaces

    /** One line with the personal parts replaced: the game folder becomes <game folder>, other shared-storage paths <storage>,
     *  Steam IDs (and so the save folder numbers) <steam id>, e-mail, MAC and IPv4 addresses <e-mail> / <mac> / <ip>. */
    static String mask(String l, String game) {
        // SELinux audit lines write a path with spaces or other odd characters as hex: decode it, so the rules below see it
        java.util.regex.Matcher h = AUDIT_HEX.matcher(l);
        if (h.find()) {
            StringBuffer sb = new StringBuffer();
            do {
                String hex = h.group(2); byte[] b = new byte[hex.length() / 2];
                for (int i = 0; i < b.length; i++) b[i] = (byte) Integer.parseInt(hex.substring(2 * i, 2 * i + 2), 16);
                String dec = new String(b, java.nio.charset.StandardCharsets.UTF_8);
                h.appendReplacement(sb, java.util.regex.Matcher.quoteReplacement(h.group(1) + "=\"" + dec + "\""));
            } while (h.find());
            h.appendTail(sb); l = sb.toString();
        }
        if (game != null && !game.isEmpty()) {
            l = l.replace(game, "<game folder>");
            String alt = game.replaceFirst("^/storage/emulated/0", "/sdcard");
            if (!alt.equals(game)) l = l.replace(alt, "<game folder>");
        }
        l = STORAGE.matcher(l).replaceAll("<storage>");
        l = STEAM_ID.matcher(l).replaceAll("<steam id>");
        l = EMAIL.matcher(l).replaceAll("<e-mail>");
        l = MAC.matcher(l).replaceAll("<mac>");
        l = IPV4.matcher(l).replaceAll("<ip>");
        return l;
    }

}
