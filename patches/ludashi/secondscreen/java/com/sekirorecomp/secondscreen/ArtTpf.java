package com.sekirorecomp.secondscreen;

import java.io.File;
import java.io.IOException;
import java.io.RandomAccessFile;
import java.nio.charset.StandardCharsets;
import java.util.LinkedHashMap;
import java.util.Map;

/**
 * Sekiro port: a PC TPF texture pack (plain Java, shared with the desk tool). Each entry is a DDS file; the
 * top mip of BC1/BC3/BC7 textures is decoded on request (ArtBc). Over a file only the header and the textures asked for
 * are read (the menu pack is 94 MB; one 4096x1024 BC7 atlas is 4 MB).
 */
final class ArtTpf implements AutoCloseable {
    static final class Tex {
        String name; int off, size, w, h, dxgi, dataOff;
    }

    private final byte[] all;              // whole pack in memory (desk), or null
    private final RandomAccessFile raf;    // or read from the file
    private String cachedName; private byte[] cached;
    final Map<String, Tex> tex = new LinkedHashMap<>();

    ArtTpf(byte[] b) throws IOException { all = b; raf = null; parse(); }

    ArtTpf(File f) throws IOException { all = null; raf = new RandomAccessFile(f, "r"); parse(); }

    private byte[] at(long off, int len) throws IOException {
        byte[] o = new byte[len];
        if (all != null) System.arraycopy(all, (int) off, o, 0, Math.min(len, all.length - (int) off));
        else { raf.seek(off); raf.readFully(o, 0, (int) Math.min(len, raf.length() - off)); }
        return o;
    }

    private void parse() throws IOException {
        byte[] h = at(0, 16);
        if (h[0] != 'T' || h[1] != 'P' || h[2] != 'F') throw new IOException("not a TPF");
        int n = i32(h, 8);
        byte[] e = at(0x10, 20 * n);
        int nameEnd = 0;
        for (int i = 0; i < n; i++) nameEnd = Math.max(nameEnd, i32(e, 20 * i + 12));
        byte[] names = at(0, nameEnd + 512);
        for (int i = 0; i < n; i++) {
            Tex t = new Tex();
            t.off = i32(e, 20 * i); t.size = i32(e, 20 * i + 4);
            int no = i32(e, 20 * i + 12), z = no;
            while (z + 1 < names.length && (names[z] != 0 || names[z + 1] != 0)) z += 2;
            t.name = new String(names, no, z - no, StandardCharsets.UTF_16LE);
            byte[] d = at(t.off, 148);
            t.h = i32(d, 12); t.w = i32(d, 16);
            int cc = i32(d, 84);
            if (cc == 0x30315844) { t.dxgi = i32(d, 128); t.dataOff = t.off + 148; }       // "DX10"
            else { t.dxgi = cc == 0x31545844 ? 71 : cc == 0x35545844 ? 77 : 0; t.dataOff = t.off + 128; }   // DXT1 / DXT5
            tex.put(t.name, t);
        }
    }

    /** ARGB pixels of a rectangle of a texture's top mip. */
    int[] pixels(String name, int x, int y, int w, int h) throws IOException {
        Tex t = tex.get(name);
        if (t == null) return null;
        if (all != null) return ArtBc.decode(all, t.dataOff, t.w, t.h, t.dxgi, x, y, w, h);
        if (!name.equals(cachedName)) { cached = null; cached = at(t.dataOff, t.size - (t.dataOff - t.off)); cachedName = name; }
        return ArtBc.decode(cached, 0, t.w, t.h, t.dxgi, x, y, w, h);
    }

    @Override public void close() throws IOException { if (raf != null) raf.close(); }

    private static int i32(byte[] b, int p) { return (b[p] & 255) | (b[p + 1] & 255) << 8 | (b[p + 2] & 255) << 16 | (b[p + 3] & 255) << 24; }
}
