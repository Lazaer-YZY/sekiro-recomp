package com.sekirorecomp.menu;

import java.security.MessageDigest;
import java.util.Arrays;

/**
 * Sekiro port (2027-01-01): a save of the game (S0000.sl2) as bytes: is it whole, whose is it, and the same save for another Steam number. Plain
 * Java, tried on the PC with real saves (tools/menu_test/SaveFileTest.java).
 * The file: a BND4 container, not encrypted. 12 entries: 0 to 9 the ten slots, 10 the settings, 11 the rest; each begins with the MD5 of what
 * follows. our 64-bit Steam number stands at +0x34 in entry 10 and at +0x33e64 in every used slot; left-over copies of it can lie anywhere.
 * The game refuses a save whose number is not that of the account it runs under ("Failed to load save data"), so a save changes its number when
 * it comes from the PC or goes there. Another player's number (from messages) stays as it is.
 */
final class SaveFile {
    private SaveFile() {}

    static final int MAX_BYTES = 64 << 20, ENTRIES = 12, SLOTS = 10, SETTINGS = 10, ID_IN_SETTINGS = 0x34, ID_IN_SLOT = 0x33e64;

    /** Why this is no save the game can load, in the player's words, or null. */
    static String problem(byte[] d) {
        try {
            if (d == null || d.length < 0x400 || d[0] != 'B' || d[1] != 'N' || d[2] != 'D' || d[3] != '4') return "This is not a Sekiro save (S0000.sl2).";
            int[][] e = entries(d);
            if (e == null || !isId(num(d, e[SETTINGS][0] + ID_IN_SETTINGS))) return "This is not a Sekiro save (S0000.sl2).";
            for (int[] x : e) if (!Arrays.equals(md5(d, x), Arrays.copyOfRange(d, x[0], x[0] + 16))) return "This save is damaged: its checksum is wrong. Copy it again.";
            return null;
        } catch (RuntimeException x) { return "This is not a Sekiro save (S0000.sl2)."; }
    }

    /** The Steam number of the save's owner (only after problem() was null). */
    static long id(byte[] d) { return num(d, entries(d)[SETTINGS][0] + ID_IN_SETTINGS); }

    /** The same save for another Steam number (only after problem() was null); the given bytes stay as they are. */
    static byte[] forId(byte[] src, long id) {
        byte[] d = src.clone();
        int[][] e = entries(d);
        long old = id(d);
        for (int[] x : e)
            for (int o = x[0] + 16; o + 8 <= x[0] + x[1]; o++)
                if (d[o + 7] == 0x01 && d[o + 6] == 0x10 && num(d, o) == old) put(d, o, id);
        for (int s = 0; s < SLOTS; s++) {   // a slot that came from another account before
            int o = e[s][0] + ID_IN_SLOT;
            if (ID_IN_SLOT + 8 <= e[s][1] && isId(num(d, o))) put(d, o, id);
        }
        for (int[] x : e) System.arraycopy(md5(d, x), 0, d, x[0], 16);
        return d;
    }

    /** A personal Steam account's 64-bit number: 7656119 and ten digits more. */
    static boolean isId(long v) { return v >>> 32 == 0x01100001L && (v & 0xffffffffL) != 0; }

    /** The number as a player types it (the folder's name on the PC), or 0. */
    static long parseId(String s) {
        String t = s == null ? "" : s.trim();
        if (!t.matches("7656119[0-9]{10}")) return 0;
        long v = Long.parseLong(t);
        return isId(v) ? v : 0;
    }

    private static int[][] entries(byte[] d) {
        long n = num(d, 12) & 0xffffffffL, head = num(d, 0x20);
        if (n != ENTRIES || head < 0x18 || head > 0x100) return null;
        int[][] e = new int[ENTRIES][];
        for (int i = 0; i < ENTRIES; i++) {
            int o = 0x40 + (int) head * i;
            long size = num(d, o + 8), at = num(d, o + 16) & 0xffffffffL;
            if (size < 32 || at < 0x40 || size > d.length || at + size > d.length) return null;
            e[i] = new int[] {(int) at, (int) size};
        }
        return e;
    }

    private static byte[] md5(byte[] d, int[] x) {
        try { MessageDigest m = MessageDigest.getInstance("MD5"); m.update(d, x[0] + 16, x[1] - 16); return m.digest(); }
        catch (java.security.NoSuchAlgorithmException e) { throw new IllegalStateException(e); }
    }

    private static long num(byte[] d, int o) { long v = 0; for (int i = 7; i >= 0; i--) v = v << 8 | (d[o + i] & 0xff); return v; }
    private static void put(byte[] d, int o, long v) { for (int i = 0; i < 8; i++) d[o + i] = (byte) (v >>> (8 * i)); }
}
