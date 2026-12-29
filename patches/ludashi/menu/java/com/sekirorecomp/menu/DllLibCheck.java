package com.sekirorecomp.menu;

import java.io.File;
import java.io.RandomAccessFile;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.util.ArrayList;
import java.util.Collections;
import java.util.HashMap;
import java.util.HashSet;
import java.util.List;
import java.util.Map;
import java.util.Set;

/**
 * Sekiro port: do this FEX DLL and this recompiled-code library belong together? The launcher asks at every start
 * (patch 0042) and runs the JIT for that start when they do not. A Java copy of our reference tools/aot/sek_dll_lib_check.py
 * (2026-12-22): it goes by what the library needs, not by hashes, so a newer DLL or library needs no change here.
 *   1. the DLL can run recompiled code: it contains "bbr_abi_version\0";
 *   2. every undefined bbr_* symbol of the library (its imports) is a name the DLL contains;
 *   3. a library that exports bbr_inline_pair with a non-zero bbr_inline_pair_count needs a DLL that contains "bbr_inline_pair"
 *      (functions copied into their callers: a DLL that does not know the table would run an old copy after a patch).
 * A library that cannot be read (cut short, not ELF) fails too. The runtime itself still refuses a wrong ABI, flags or image base.
 */
public final class DllLibCheck {
    private DllLibCheck() {}

    /** The names in MUST, each with the symbol that counts its entries. */
    static final String[][] MUST = { { "bbr_inline_pair", "bbr_inline_pair_count" } };

    /** "" when they belong together, else the reason (for the log and the Menu's row). */
    public static String check(File dll, File lib) {
        byte[] d;
        try { d = Files.readAllBytes(dll.toPath()); } catch (Exception e) { return "the FEX DLL cannot be read (" + e.getMessage() + ")"; }
        if (!has(d, "bbr_abi_version")) return "this FEX DLL cannot run recompiled code";
        Set<String> imp = new HashSet<>();
        Map<String, Long> exp = new HashMap<>();
        Map<String, Long> need = new HashMap<>();
        try {
            symbols(lib, imp, exp, need);
        } catch (Exception e) {
            return "the library cannot be read (" + e.getClass().getSimpleName() + (e.getMessage() != null ? ": " + e.getMessage() : "") + ")";
        }
        if (!exp.containsKey("bbr_abi_version")) return "not a unit library";
        List<String> miss = new ArrayList<>();
        for (String n : imp) if (!has(d, n)) miss.add(n);
        Collections.sort(miss);
        List<String> must = new ArrayList<>();
        for (Map.Entry<String, Long> e : need.entrySet()) if (e.getValue() != 0 && !has(d, e.getKey())) must.add(e.getKey());
        Collections.sort(must);
        miss.addAll(must);
        return miss.isEmpty() ? "" : "the FEX DLL does not know " + String.join(", ", miss);
    }

    /** The name followed by its zero byte occurs in the DLL's bytes. */
    static boolean has(byte[] d, String name) {
        byte[] n = (name + "\0").getBytes(StandardCharsets.US_ASCII);
        outer:
        for (int i = 0, end = d.length - n.length; i <= end; i++) {
            if (d[i] != n[0]) continue;
            for (int k = 1; k < n.length; k++) if (d[i + k] != n[k]) continue outer;
            return true;
        }
        return false;
    }

    /** The library's bbr_* imports and exports from .dynsym, and the counts of the MUST names it exports. */
    static void symbols(File lib, Set<String> imp, Map<String, Long> exp, Map<String, Long> need) throws Exception {
        try (RandomAccessFile f = new RandomAccessFile(lib, "r")) {
            ByteBuffer h = read(f, 0, 64);
            if (h.get(0) != 0x7f || h.get(1) != 'E' || h.get(2) != 'L' || h.get(3) != 'F' || h.get(4) != 2 || h.get(5) != 1)
                throw new IllegalArgumentException("not a 64-bit ELF file");
            long shoff = h.getLong(0x28);
            int n = h.getShort(0x3C) & 0xffff;
            if (n == 0 || n > 4096) throw new IllegalArgumentException("section count " + n);
            ByteBuffer sh = read(f, shoff, 64L * n);
            long[][] s = new long[n][];   // type, addr, offset, size, link
            for (int i = 0; i < n; i++) {
                int b = i * 64;
                s[i] = new long[]{ sh.getInt(b + 4) & 0xffffffffL, sh.getLong(b + 16), sh.getLong(b + 24), sh.getLong(b + 32), sh.getInt(b + 40) & 0xffffffffL };
            }
            int dyn = -1;
            for (int i = 0; i < n; i++) if (s[i][0] == 11) { dyn = i; break; }   // SHT_DYNSYM
            if (dyn < 0) throw new IllegalArgumentException("no .dynsym");
            int link = (int) s[dyn][4];
            if (link >= n) throw new IllegalArgumentException("bad string table");
            ByteBuffer str = read(f, s[link][2], s[link][3]);
            ByteBuffer t = read(f, s[dyn][2], s[dyn][3]);
            for (int i = 0; i + 24 <= t.capacity(); i += 24) {
                int nm = t.getInt(i);
                int sx = t.getShort(i + 6) & 0xffff;
                long v = t.getLong(i + 8);
                String name = cstr(str, nm);
                if (!name.startsWith("bbr_")) continue;
                if (sx == 0) imp.add(name); else exp.put(name, v);
            }
            for (String[] m : MUST) {
                if (!exp.containsKey(m[0])) continue;
                long count = 1;   // exported without a count: treated as needed
                Long v = exp.get(m[1]);
                if (v != null) {
                    count = 0;
                    for (long[] x : s) {
                        if (x[1] != 0 && x[0] != 8 && x[1] <= v && v < x[1] + x[3]) {   // not SHT_NOBITS (.bss reads as 0)
                            count = read(f, x[2] + v - x[1], 8).getLong(0);
                            break;
                        }
                    }
                }
                need.put(m[0], count);
            }
        }
    }

    static ByteBuffer read(RandomAccessFile f, long off, long len) throws Exception {
        if (off < 0 || len < 0 || len > (64L << 20) || off + len > f.length()) throw new IllegalArgumentException("cut short");
        byte[] b = new byte[(int) len];
        f.seek(off);
        f.readFully(b);
        return ByteBuffer.wrap(b).order(ByteOrder.LITTLE_ENDIAN);
    }

    static String cstr(ByteBuffer b, int off) {
        if (off < 0 || off >= b.capacity()) return "";
        int e = off;
        while (e < b.capacity() && b.get(e) != 0) e++;
        byte[] x = new byte[e - off];
        for (int i = 0; i < x.length; i++) x[i] = b.get(off + i);
        return new String(x, StandardCharsets.UTF_8);
    }

    /** For the PC test: java DllLibCheck <dll> <lib> prints ok or the reason (exit 0 / 1), like the Python reference. */
    public static void main(String[] a) {
        String r = check(new File(a[0]), new File(a[1]));
        System.out.println(r.isEmpty() ? "ok: the DLL and the library belong together" : r);
        System.exit(r.isEmpty() ? 0 : 1);
    }
}
