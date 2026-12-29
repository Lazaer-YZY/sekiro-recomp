package com.sekirorecomp.secondscreen;

import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.Path;
import java.util.HashMap;
import java.util.Map;

/**
 * Sekiro port: the game's own text face for the second screen (font/<lang>_std/font.gfx from the player's
 * archives: a Scaleform font library, one DefineFont3 tag with vector glyphs, advances and kerning; engus is
 * "FOT-Matisse ProN DB", 881 glyphs). Used in place, never exported or converted (the face is a commercial font). Taken
 * from another port's HudFont; glyph outlines are made into Paths when a character is first drawn
 * (quadratic curves, even-odd fill). Not thread-safe: the surface's thread.
 */
final class SecondFont {
    private final byte[] d;
    private final int table, n, codeTable;
    private final boolean wideOffsets;
    private final Map<Integer, Integer> index = new HashMap<>();
    private final Map<Integer, Path> glyphs = new HashMap<>();
    private final short[] advance;
    private final Map<Long, Float> kern = new HashMap<>();
    final float ascent, descent;

    /** null when the file is missing or is not what is expected (the caller keeps the fallback face). */
    static SecondFont load(java.io.File f) {
        if (f == null || !f.isFile()) return null;
        try { return new SecondFont(ArtArchive.readAll(f)); } catch (Exception e) { return null; }
    }

    private SecondFont(byte[] data) throws java.io.IOException {
        d = data;
        if (!(d[0] == 'G' && d[1] == 'F' && d[2] == 'X') && !(d[0] == 'F' && d[1] == 'W' && d[2] == 'S'))
            throw new java.io.IOException("not an uncompressed GFX");
        int nb = (d[8] & 0xff) >> 3;
        int o = 8 + (5 + 4 * nb + 7) / 8 + 4;
        int font = -1;
        while (o + 2 <= d.length) {
            int h = u16(o); o += 2;
            int code = h >> 6, len = h & 63;
            if (len == 63) { len = s32(o); o += 4; }
            if (code == 75) { font = o; break; }
            if (code == 0) break;
            o += len;
        }
        if (font < 0) throw new java.io.IOException("no DefineFont3");
        int flags = d[font + 2] & 0xff;
        if ((flags & 0x80) == 0 || (flags & 0x04) == 0) throw new java.io.IOException("no layout or wide codes");
        wideOffsets = (flags & 0x08) != 0;
        int nl = d[font + 4] & 0xff;
        int p = font + 5 + nl;
        n = u16(p); p += 2;
        table = p;
        int sz = wideOffsets ? 4 : 2;
        int codeOff = wideOffsets ? s32(table + n * sz) : u16(table + n * sz);
        codeTable = table + codeOff;
        for (int i = 0; i < n; ++i) index.put(u16(codeTable + 2 * i), i);
        p = codeTable + 2 * n;
        ascent = (short) u16(p) / 20f; descent = (short) u16(p + 2) / 20f;
        p += 6;
        advance = new short[n];
        for (int i = 0; i < n; ++i) advance[i] = (short) u16(p + 2 * i);
        p += 2 * n;
        Bits bits = new Bits(d, p);
        for (int i = 0; i < n; ++i) bits.rect();
        p = bits.o;
        int nk = u16(p); p += 2;
        for (int i = 0; i < nk; ++i, p += 6) kern.put(((long) u16(p) << 16) | u16(p + 2), (short) u16(p + 4) / 20f);
    }

    private int u16(int o) { return (d[o] & 0xff) | (d[o + 1] & 0xff) << 8; }
    private int s32(int o) { return u16(o) | u16(o + 2) << 16; }

    /** The width of a string at `size` px per EM. */
    float measure(String s, float size) {
        float w = 0, k = size / 1024f;
        int prev = -1;
        for (int i = 0; i < s.length(); ++i) {
            int c = s.charAt(i);
            Integer g = index.get(c);
            if (g == null) continue;
            if (prev >= 0) { Float kk = kern.get(((long) prev << 16) | c); if (kk != null) w += kk; }
            w += advance[g] / 20f;
            prev = c;
        }
        return w * k;
    }

    /** True when every character of s has a glyph (the title face has no digits). */
    boolean covers(String s) {
        for (int i = 0; i < s.length(); ++i) if (s.charAt(i) != ' ' && !index.containsKey((int) s.charAt(i))) return false;
        return true;
    }

    /** Draws s with its baseline at y; align: Paint.Align. */
    void draw(Canvas c, String s, float x, float y, float size, Paint paint, Paint.Align align) {
        float k = size / 1024f;
        float w = measure(s, size);
        if (align == Paint.Align.CENTER) x -= w / 2; else if (align == Paint.Align.RIGHT) x -= w;
        c.save();
        c.translate(x, y);
        c.scale(k, k);
        float pen = 0;
        int prev = -1;
        for (int i = 0; i < s.length(); ++i) {
            int ch = s.charAt(i);
            Integer g = index.get(ch);
            if (g == null) continue;
            if (prev >= 0) { Float kk = kern.get(((long) prev << 16) | ch); if (kk != null) pen += kk; }
            Path p = glyph(g);
            if (p != null) {
                c.save();
                c.translate(pen, 0);
                c.drawPath(p, paint);
                c.restore();
            }
            pen += advance[g] / 20f;
            prev = ch;
        }
        c.restore();
    }

    /** A glyph's outline in EM units (1024), baseline at 0 (DefineFont3's SHAPE records, twips / 20). */
    private Path glyph(int g) {
        Path p = glyphs.get(g);
        if (p != null || glyphs.containsKey(g)) return p;
        try {
            int off = wideOffsets ? s32(table + 4 * g) : u16(table + 2 * g);
            Bits b = new Bits(d, table + off);
            int nf = b.ub(4), nl = b.ub(4);
            float x = 0, y = 0;
            p = new Path();
            p.setFillType(Path.FillType.EVEN_ODD);
            boolean open = false;
            while (true) {
                if (b.ub(1) == 0) {
                    int fl = b.ub(5);
                    if (fl == 0) break;
                    if ((fl & 1) != 0) {
                        int nn = b.ub(5);
                        x = b.sb(nn); y = b.sb(nn);
                        if (open) p.close();
                        p.moveTo(x / 20f, y / 20f);
                        open = true;
                    }
                    if ((fl & 2) != 0) b.ub(nf);
                    if ((fl & 4) != 0) b.ub(nf);
                    if ((fl & 8) != 0) b.ub(nl);
                    if ((fl & 16) != 0) break; // new styles: not in a glyph
                } else if (b.ub(1) == 1) {
                    int nn = b.ub(4) + 2;
                    if (b.ub(1) == 1) { x += b.sb(nn); y += b.sb(nn); }
                    else if (b.ub(1) == 1) y += b.sb(nn);
                    else x += b.sb(nn);
                    p.lineTo(x / 20f, y / 20f);
                } else {
                    int nn = b.ub(4) + 2;
                    float cx = x + b.sb(nn), cy = y + b.sb(nn);
                    float ax = cx + b.sb(nn), ay = cy + b.sb(nn);
                    p.quadTo(cx / 20f, cy / 20f, ax / 20f, ay / 20f);
                    x = ax; y = ay;
                }
            }
            if (open) p.close();
        } catch (RuntimeException e) {
            p = null;
        }
        glyphs.put(g, p);
        return p;
    }

    private static final class Bits {
        final byte[] b;
        int o, bit;
        Bits(byte[] b, int o) { this.b = b; this.o = o; }
        int ub(int n) {
            int v = 0;
            for (int i = 0; i < n; ++i) {
                v = (v << 1) | (((b[o] & 0xff) >> (7 - bit)) & 1);
                if (++bit == 8) { bit = 0; ++o; }
            }
            return v;
        }
        int sb(int n) {
            int v = ub(n);
            return n > 0 && (v >> (n - 1)) != 0 ? v - (1 << n) : v;
        }
        void rect() {
            int nn = ub(5);
            for (int i = 0; i < 4; ++i) ub(nn);
            if (bit != 0) { bit = 0; ++o; }
        }
    }
}
