package com.sekirorecomp.secondscreen;

import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileOutputStream;
import java.io.RandomAccessFile;
import java.math.BigInteger;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.Base64;
import java.util.HashMap;
import java.util.List;
import java.util.Map;
import javax.crypto.Cipher;
import javax.crypto.spec.SecretKeySpec;

/**
 * Sekiro port: reads single files out of the player's own DataN.bhd/bdt archives (plain Java, shared with the
 * desk tool; reference tools/steamstub/sek_second_art.py). The headers are RSA-encrypted with public keys that the
 * player's sekiro.exe carries (PEM); entries are AES-128-ECB in the ranges the header lists. Output is the file as stored
 * (DCX: the game process decompresses it with the game's own Oodle, sek_second_art.c).
 */
final class ArtArchive {
    private static final class Entry { int arc; long off, size, padded, aes; byte[] hdr; }

    private final File game;
    private final Map<Integer, Entry> idx = new HashMap<>();

    ArtArchive(File game) throws Exception {
        this.game = game;
        List<BigInteger[]> keys = exeKeys(new File(game, "sekiro.exe"));
        for (int i = 1; i <= 5; i++) {
            File f = new File(game, "Data" + i + ".bhd");
            if (!f.isFile()) continue;
            byte[] c = readAll(f), d = null;
            for (BigInteger[] k : keys) {
                byte[] first = rsa(c, 256, k);
                if (indexOf(first, "BHD5") >= 0) { d = rsa(c, c.length, k); break; }
            }
            if (d == null) continue;
            int s = indexOf(d, "BHD5");
            if (s > 0) d = java.util.Arrays.copyOfRange(d, s, d.length);
            int nb = i32(d, 0x10), bo = i32(d, 0x14);
            for (int b = 0; b < nb; b++) {
                int cnt = i32(d, bo + 8 * b), eo = i32(d, bo + 8 * b + 4);
                for (int j = 0; j < cnt; j++) {
                    int p = eo + 40 * j;
                    Entry e = new Entry();
                    e.arc = i; e.hdr = d;
                    e.padded = i32(d, p + 4) & 0xFFFFFFFFL; e.off = i64(d, p + 8); e.aes = i64(d, p + 24); e.size = i64(d, p + 32);
                    idx.put(i32(d, p), e);
                }
            }
        }
        if (idx.isEmpty()) throw new IllegalStateException("no archive could be read");
    }

    static int hash(String path) {
        int h = 0;
        for (char ch : path.toLowerCase(java.util.Locale.ROOT).replace('\\', '/').toCharArray()) h = h * 37 + ch;
        return h;
    }

    boolean has(String path) { return idx.containsKey(hash(path)); }

    /** The file as stored (decrypted, still DCX), or null. */
    byte[] get(String path) throws Exception {
        Entry e = idx.get(hash(path));
        if (e == null) return null;
        byte[] data = new byte[(int) e.padded];
        try (RandomAccessFile f = new RandomAccessFile(new File(game, "Data" + e.arc + ".bdt"), "r")) {
            f.seek(e.off); f.readFully(data);
        }
        if (e.aes != 0) {
            int a = (int) e.aes;
            Cipher c = Cipher.getInstance("AES/ECB/NoPadding");
            c.init(Cipher.DECRYPT_MODE, new SecretKeySpec(e.hdr, a, 16, "AES"));
            int n = i32(e.hdr, a + 16);
            for (int k = 0; k < n; k++) {
                long s = i64(e.hdr, a + 20 + 16 * k), t = i64(e.hdr, a + 28 + 16 * k);
                if (s < 0 || t > data.length || s >= t) continue;
                int len = (int) ((t - s) & ~15L);
                if (len > 0) c.doFinal(data, (int) s, len, data, (int) s);
            }
        }
        long size = e.size > 0 ? e.size : e.padded;
        return size == data.length ? data : java.util.Arrays.copyOf(data, (int) size);
    }

    /** Writes the file (as stored) to out; false when the archives do not have it. */
    boolean extract(String path, File out) throws Exception {
        byte[] b = get(path);
        if (b == null) return false;
        File tmp = new File(out.getPath() + ".tmp");
        try (FileOutputStream o = new FileOutputStream(tmp)) { o.write(b); }
        return tmp.renameTo(out);
    }

    // ---- RSA (textbook, 256-byte blocks -> 255 bytes) and the exe's PEM keys

    static List<BigInteger[]> exeKeys(File exe) throws Exception {
        byte[] d = readAll(exe);
        String head = "-----BEGIN RSA PUBLIC KEY-----", tail = "-----END RSA PUBLIC KEY-----";
        List<BigInteger[]> out = new ArrayList<>();
        int p = 0;
        while ((p = indexOf(d, head, p)) >= 0) {
            int q = indexOf(d, tail, p);
            if (q < 0) break;
            String b64 = new String(d, p + head.length(), q - p - head.length(), StandardCharsets.US_ASCII).replaceAll("\\s", "");
            byte[] der = Base64.getDecoder().decode(b64);
            int[] at = {0};
            byte[] seq = der(der, at);
            int[] in = {0};
            BigInteger n = new BigInteger(1, der(seq, in)), e = new BigInteger(1, der(seq, in));
            out.add(new BigInteger[]{n, e});
            p = q;
        }
        return out;
    }

    private static byte[] der(byte[] b, int[] at) {
        int i = at[0] + 1, l = b[i++] & 255;
        if ((l & 0x80) != 0) { int n = l & 0x7F; l = 0; while (n-- > 0) l = l << 8 | (b[i++] & 255); }
        at[0] = i + l;
        return java.util.Arrays.copyOfRange(b, i, i + l);
    }

    private static byte[] rsa(byte[] c, int len, BigInteger[] k) {
        ByteArrayOutputStream o = new ByteArrayOutputStream(len);
        for (int i = 0; i + 256 <= len; i += 256) {
            byte[] m = new BigInteger(1, java.util.Arrays.copyOfRange(c, i, i + 256)).modPow(k[1], k[0]).toByteArray();
            byte[] blk = new byte[255];   // the 256-byte block without its leading byte, left-padded
            int n = Math.min(m.length, 255);
            System.arraycopy(m, m.length - n, blk, 255 - n, n);
            o.write(blk, 0, 255);
        }
        return o.toByteArray();
    }

    // ---- helpers

    static byte[] readAll(File f) throws Exception {
        try (RandomAccessFile r = new RandomAccessFile(f, "r")) {
            byte[] b = new byte[(int) r.length()];
            r.readFully(b);
            return b;
        }
    }

    private static int indexOf(byte[] d, String s) { return indexOf(d, s, 0); }

    private static int indexOf(byte[] d, String s, int from) {
        byte[] n = s.getBytes(StandardCharsets.US_ASCII);
        outer:
        for (int i = Math.max(0, from); i + n.length <= d.length; i++) {
            for (int j = 0; j < n.length; j++) if (d[i + j] != n[j]) continue outer;
            return i;
        }
        return -1;
    }

    static int i32(byte[] b, int p) { return (b[p] & 255) | (b[p + 1] & 255) << 8 | (b[p + 2] & 255) << 16 | (b[p + 3] & 255) << 24; }

    static long i64(byte[] b, int p) { return (i32(b, p) & 0xFFFFFFFFL) | (long) i32(b, p + 4) << 32; }
}
