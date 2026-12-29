package com.sekirorecomp.secondscreen;

/**
 * Sekiro port: block-compressed texture decoding for the second screen's art (plain Java, no Android classes, so the
 * desk tool runs the same code). BC7 (the game's menu textures, DXGI 98/99), BC1 (71/72), BC3 (77/78). Output: ARGB ints.
 * BC7 follows the D3D11 specification (modes 0-7, partitions, anchors, index interpolation, p-bits, rotation).
 */
final class ArtBc {
    private ArtBc() {}

    /** Decodes a w x h region of a texture's top mip starting at the block (bx0, by0), size bw x bh blocks. */
    static int[] decode(byte[] src, int off, int texW, int texH, int dxgi, int x0, int y0, int w, int h) {
        int bpb = (dxgi == 71 || dxgi == 72) ? 8 : 16;
        int blocksW = Math.max(1, (texW + 3) / 4);
        int[] out = new int[w * h];
        int[] blk = new int[16];
        for (int by = y0 / 4; by <= (y0 + h - 1) / 4; by++) {
            for (int bx = x0 / 4; bx <= (x0 + w - 1) / 4; bx++) {
                int p = off + (by * blocksW + bx) * bpb;
                if (p + bpb > src.length) continue;
                if (dxgi == 98 || dxgi == 99) bc7(src, p, blk);
                else if (dxgi == 71 || dxgi == 72) bc1(src, p, blk, true);
                else bc3(src, p, blk);
                for (int y = 0; y < 4; y++) {
                    int oy = by * 4 + y - y0;
                    if (oy < 0 || oy >= h) continue;
                    for (int x = 0; x < 4; x++) {
                        int ox = bx * 4 + x - x0;
                        if (ox >= 0 && ox < w) out[oy * w + ox] = blk[y * 4 + x];
                    }
                }
            }
        }
        return out;
    }

    // ---- BC1 / BC3 ----

    static void bc1(byte[] s, int p, int[] o, boolean alpha) {
        int c0 = u16(s, p), c1 = u16(s, p + 2);
        int[] c = new int[4];
        int r0 = ((c0 >> 11) & 31) * 255 / 31, g0 = ((c0 >> 5) & 63) * 255 / 63, b0 = (c0 & 31) * 255 / 31;
        int r1 = ((c1 >> 11) & 31) * 255 / 31, g1 = ((c1 >> 5) & 63) * 255 / 63, b1 = (c1 & 31) * 255 / 31;
        c[0] = argb(255, r0, g0, b0); c[1] = argb(255, r1, g1, b1);
        if (c0 > c1 || !alpha) {
            c[2] = argb(255, (2 * r0 + r1) / 3, (2 * g0 + g1) / 3, (2 * b0 + b1) / 3);
            c[3] = argb(255, (r0 + 2 * r1) / 3, (g0 + 2 * g1) / 3, (b0 + 2 * b1) / 3);
        } else {
            c[2] = argb(255, (r0 + r1) / 2, (g0 + g1) / 2, (b0 + b1) / 2);
            c[3] = 0;
        }
        int bits = u32(s, p + 4);
        for (int i = 0; i < 16; i++) o[i] = c[(bits >>> (2 * i)) & 3];
    }

    static void bc3(byte[] s, int p, int[] o) {
        bc1(s, p + 8, o, false);
        int a0 = s[p] & 255, a1 = s[p + 1] & 255;
        int[] a = new int[8];
        a[0] = a0; a[1] = a1;
        if (a0 > a1) for (int i = 1; i < 7; i++) a[i + 1] = ((7 - i) * a0 + i * a1) / 7;
        else { for (int i = 1; i < 5; i++) a[i + 1] = ((5 - i) * a0 + i * a1) / 5; a[6] = 0; a[7] = 255; }
        long bits = 0;
        for (int i = 0; i < 6; i++) bits |= (long) (s[p + 2 + i] & 255) << (8 * i);
        for (int i = 0; i < 16; i++) o[i] = (o[i] & 0xFFFFFF) | (a[(int) ((bits >>> (3 * i)) & 7)] << 24);
    }

    // ---- BC7 ----

    private static final int[][] W = {null, null, {0, 21, 43, 64}, {0, 9, 18, 27, 37, 46, 55, 64},
            {0, 4, 9, 13, 17, 21, 26, 30, 34, 38, 43, 47, 51, 55, 60, 64}};
    // modes: subsets, partition bits, rotation bits, index-selection bits, color bits, alpha bits, endpoint p-bits,
    //        shared p-bits, index bits, index2 bits
    private static final int[][] MODE = {
            {3, 4, 0, 0, 4, 0, 1, 0, 3, 0}, {2, 6, 0, 0, 6, 0, 0, 1, 3, 0}, {3, 6, 0, 0, 5, 0, 0, 0, 2, 0},
            {2, 6, 0, 0, 7, 0, 1, 0, 2, 0}, {1, 0, 2, 1, 5, 6, 0, 0, 2, 3}, {1, 0, 2, 0, 7, 8, 0, 0, 2, 2},
            {1, 0, 0, 0, 7, 7, 1, 0, 4, 0}, {2, 6, 0, 0, 5, 5, 1, 0, 2, 0}};
    // Partition tables (2 bits per texel: the texel's subset) from Mesa's texcompress_bptc_tmp.h, Copyright (C) 2014 Intel
    // Corporation, MIT licence (permission notice in the Mesa source; the values are the D3D11 BC7 specification's).
    private static final int[] P2 = {
            0x50505050, 0x40404040, 0x54545454, 0x54505040, 0x50404000, 0x55545450, 0x55545040, 0x54504000,
            0x50400000, 0x55555450, 0x55544000, 0x54400000, 0x55555440, 0x55550000, 0x55555500, 0x55000000,
            0x55150100, 0x00004054, 0x15010000, 0x00405054, 0x00004050, 0x15050100, 0x05010000, 0x40505054,
            0x00404050, 0x05010100, 0x14141414, 0x05141450, 0x01155440, 0x00555500, 0x15014054, 0x05414150,
            0x44444444, 0x55005500, 0x11441144, 0x05055050, 0x05500550, 0x11114444, 0x41144114, 0x44111144,
            0x15055054, 0x01055040, 0x05041050, 0x05455150, 0x14414114, 0x50050550, 0x41411414, 0x00141400,
            0x00041504, 0x00105410, 0x10541000, 0x04150400, 0x50410514, 0x41051450, 0x05415014, 0x14054150,
            0x41050514, 0x41505014, 0x40011554, 0x54150140, 0x50505500, 0x00555050, 0x15151010, 0x54540404};
    private static final int[] P3 = {
            0xaa685050, 0x6a5a5040, 0x5a5a4200, 0x5450a0a8, 0xa5a50000, 0xa0a05050, 0x5555a0a0, 0x5a5a5050,
            0xaa550000, 0xaa555500, 0xaaaa5500, 0x90909090, 0x94949494, 0xa4a4a4a4, 0xa9a59450, 0x2a0a4250,
            0xa5945040, 0x0a425054, 0xa5a5a500, 0x55a0a0a0, 0xa8a85454, 0x6a6a4040, 0xa4a45000, 0x1a1a0500,
            0x0050a4a4, 0xaaa59090, 0x14696914, 0x69691400, 0xa08585a0, 0xaa821414, 0x50a4a450, 0x6a5a0200,
            0xa9a58000, 0x5090a0a8, 0xa8a09050, 0x24242424, 0x00aa5500, 0x24924924, 0x24499224, 0x50a50a50,
            0x500aa550, 0xaaaa4444, 0x66660000, 0xa5a0a5a0, 0x50a050a0, 0x69286928, 0x44aaaa44, 0x66666600,
            0xaa444444, 0x54a854a8, 0x95809580, 0x96969600, 0xa85454a8, 0x80959580, 0xaa141414, 0x96960000,
            0xaaaa1414, 0xa05050a0, 0xa0a5a5a0, 0x96000000, 0x40804080, 0xa9a8a9a8, 0xaaaaaa44, 0x2a4a5254};
    private static final int[] A2 = {15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 2, 8, 2, 2, 8, 8, 15,
            2, 8, 2, 2, 8, 8, 2, 2, 15, 15, 6, 8, 2, 8, 15, 15, 2, 8, 2, 2, 2, 15, 15, 6, 6, 2, 6, 8, 15, 15, 2, 2, 15, 15, 15,
            15, 15, 2, 2, 15};
    private static final int[] A3a = {3, 3, 15, 15, 8, 3, 15, 15, 8, 8, 6, 6, 6, 5, 3, 3, 3, 3, 8, 15, 3, 3, 6, 10, 5, 8, 8, 6, 8,
            5, 15, 15, 8, 15, 3, 5, 6, 10, 8, 15, 15, 3, 15, 5, 15, 15, 15, 15, 3, 15, 5, 5, 5, 8, 5, 10, 5, 10, 8, 13, 15, 12,
            3, 3};
    private static final int[] A3b = {15, 8, 8, 3, 15, 15, 3, 8, 15, 15, 15, 15, 15, 15, 15, 8, 15, 8, 15, 3, 15, 8, 15, 8, 3, 15,
            6, 10, 15, 15, 10, 8, 15, 3, 15, 10, 10, 8, 9, 10, 6, 15, 8, 15, 3, 6, 6, 8, 15, 3, 15, 15, 15, 15, 15, 15, 15, 15,
            15, 15, 3, 15, 15, 8};

    private static final class Bits {
        final byte[] s; final int base; int pos;
        Bits(byte[] s, int base) { this.s = s; this.base = base; }
        int get(int n) {
            int v = 0;
            for (int i = 0; i < n; i++, pos++) v |= ((s[base + (pos >> 3)] >> (pos & 7)) & 1) << i;
            return v;
        }
    }

    static void bc7(byte[] s, int p, int[] o) {
        int first = s[p] & 255, mode = 0;
        while (mode < 8 && (first & (1 << mode)) == 0) mode++;
        if (mode == 8) { java.util.Arrays.fill(o, 0); return; }
        int[] m = MODE[mode];
        Bits b = new Bits(s, p); b.pos = mode + 1;
        int ns = m[0], part = b.get(m[1]), rot = b.get(m[2]), isel = b.get(m[3]);
        int cb = m[4], ab = m[5];
        int ne = ns * 2;
        int[][] e = new int[ne][4];
        for (int c = 0; c < 3; c++) for (int i = 0; i < ne; i++) e[i][c] = b.get(cb);
        for (int i = 0; i < ne; i++) e[i][3] = ab > 0 ? b.get(ab) : 255;
        int pbits = 0;
        if (m[6] != 0) {
            for (int i = 0; i < ne; i++) {
                int pb = b.get(1);
                for (int c = 0; c < 3; c++) e[i][c] = (e[i][c] << 1) | pb;
                if (ab > 0) e[i][3] = (e[i][3] << 1) | pb;
            }
            pbits = 1;
        } else if (m[7] != 0) {
            for (int sset = 0; sset < ns; sset++) {
                int pb = b.get(1);
                for (int k = 0; k < 2; k++) for (int c = 0; c < 3; c++) e[sset * 2 + k][c] = (e[sset * 2 + k][c] << 1) | pb;
            }
            pbits = 1;
        }
        int cprec = cb + pbits, aprec = ab > 0 ? ab + pbits : 0;
        for (int i = 0; i < ne; i++) {
            for (int c = 0; c < 3; c++) e[i][c] = expand(e[i][c], cprec);
            e[i][3] = ab > 0 ? expand(e[i][3], aprec) : 255;
        }
        int[] subset = new int[16];
        for (int i = 0; i < 16; i++) subset[i] = ns == 1 ? 0 : ((ns == 2 ? P2[part] : P3[part]) >>> (2 * i)) & 3;
        int ib = m[8], ib2 = m[9];
        int[] idx = new int[16], idx2 = new int[16];
        for (int i = 0; i < 16; i++) {
            boolean anchor = i == 0 || (ns == 2 && i == A2[part]) || (ns == 3 && (i == A3a[part] || i == A3b[part]));
            idx[i] = b.get(anchor ? ib - 1 : ib);
        }
        if (ib2 > 0) for (int i = 0; i < 16; i++) idx2[i] = b.get(i == 0 ? ib2 - 1 : ib2);
        for (int i = 0; i < 16; i++) {
            int[] e0 = e[subset[i] * 2], e1 = e[subset[i] * 2 + 1];
            int ci, ai, cbits, abits;
            if (ib2 > 0) {
                if (isel == 0) { ci = idx[i]; cbits = ib; ai = idx2[i]; abits = ib2; }
                else { ci = idx2[i]; cbits = ib2; ai = idx[i]; abits = ib; }
            } else { ci = ai = idx[i]; cbits = abits = ib; }
            int wc = W[cbits][ci], wa = W[abits][ai];
            int r = lerp(e0[0], e1[0], wc), g = lerp(e0[1], e1[1], wc), bl = lerp(e0[2], e1[2], wc), a = lerp(e0[3], e1[3], wa);
            switch (rot) {
                case 1: { int t = a; a = r; r = t; break; }
                case 2: { int t = a; a = g; g = t; break; }
                case 3: { int t = a; a = bl; bl = t; break; }
                default: break;
            }
            o[i] = argb(a, r, g, bl);
        }
    }

    private static int expand(int v, int bits) { v <<= 8 - bits; return v | (v >> bits); }
    private static int lerp(int a, int b, int w) { return (a * (64 - w) + b * w + 32) >> 6; }
    private static int argb(int a, int r, int g, int b) { return (a << 24) | (r << 16) | (g << 8) | b; }
    private static int u16(byte[] s, int p) { return (s[p] & 255) | (s[p + 1] & 255) << 8; }
    private static int u32(byte[] s, int p) { return u16(s, p) | u16(s, p + 2) << 16; }
}
