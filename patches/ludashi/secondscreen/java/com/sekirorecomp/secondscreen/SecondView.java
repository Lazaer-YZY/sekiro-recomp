package com.sekirorecomp.secondscreen;

import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.LinearGradient;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.RadialGradient;
import android.graphics.RectF;
import android.graphics.Shader;
import android.graphics.Typeface;

import java.util.Locale;
import java.util.Random;

/**
 * Sekiro port: draws the lower screen (our notes, "Layout"). One base layout of
 * 1240x1080 (the AYN Thor's lower panel), scaled uniformly and centred on any other size. Plain Canvas calls only, so it
 * draws the same on a CPU canvas (lockCanvas, the default: Adreno 7xx garbles GPU-sampled bitmaps beside the game's Vulkan)
 * and on a bitmap for previews. With the game's art (SecondArt: the in-game menu board, the HUD's own bars, item icons,
 * the game's text face) it draws with those; without it (art not made yet, or a step failed) the look is drawn.
 */
final class SecondView {
    static final int BW = 1240, BH = 1080;
    /** With the game's art, vitality, posture (its glow included) and the resurrections all lie above this line. */
    static final int TOP = 294;

    /**
     * 0 = upright; 90 or 270 = the canvas is the panel's own (h x w pixels, turned clockwise by that much): the picture is drawn turned, so the display
     * hardware can show the buffer as it is (SecondSurface, "turned buffer"). draw() always takes the upright size.
     */
    int turn;

    /** An upright rectangle of a w x h picture, in the pixels of a canvas turned by turn. */
    static android.graphics.Rect turned(android.graphics.Rect r, int w, int h, int turn) {
        if (turn == 90) return new android.graphics.Rect(h - r.bottom, r.left, h - r.top, r.right);
        if (turn == 270) return new android.graphics.Rect(r.top, w - r.right, r.bottom, w - r.left);
        return r;
    }

    private static void turn(Canvas c, int w, int h, int turn) {
        if (turn == 90) { c.translate(h, 0); c.rotate(90); }
        else if (turn == 270) { c.translate(0, w); c.rotate(-90); }
    }

    /** The top strip in pixels of a w x h panel, for a redraw of only that. */
    static android.graphics.Rect top(int w, int h) {
        float k = Math.min(w / (float) BW, h / (float) BH);
        return new android.graphics.Rect(0, 0, w, Math.min(h, (int) Math.ceil((h - BH * k) / 2f + TOP * k)));
    }

    // Palette (Sekiro's menus: dark ink, parchment text, vermilion, aged gold)
    static final int GROUND = 0xFF0E0C0B, INK = 0xFF1A1715, TEXT = 0xFFE6DCC8, MUTED = 0xFF9C9080, GOLD = 0xFFB08D57,
            GOLD_DIM = 0xFF5E4C33, VERMILION = 0xFFC8341F, HP_LO = 0xFF7E1712, HP_HI = 0xFFC9372A, HP_TRACK = 0xFF2A0E0C,
            POST_LO = 0xFFD08A1E, POST_HI = 0xFFF2C14E, POST_TRACK = 0xFF2B2014;

    private final Paint p = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Typeface serif = Typeface.create(Typeface.SERIF, Typeface.NORMAL);
    private final Typeface serifBold = Typeface.create(Typeface.SERIF, Typeface.BOLD);
    private Bitmap ground;
    private int groundW, groundH, groundTurn;
    /** The game's art, or null (set by the surface's thread). */
    SecondArt.Set art;
    private SecondArt.Set groundArt;
    /** The option "combat art and ninjutsu": both in the middle, between the item and the tool. */
    boolean arts;
    private final Paint bp = new Paint(Paint.ANTI_ALIAS_FLAG | Paint.FILTER_BITMAP_FLAG);
    private final RectF r = new RectF();

    /** Shown values (eased toward the state by the surface). */
    static final class Shown {
        float hp, hpMax, post, postMax;
        float dim;          // 0 = full picture, 1 = dimmed (no update for a while: the game is paused or stopped)
        float cover;        // 0 = HUD, 1 = cover (no character)
    }

    /** Parts of the game's HUD, bits as in tools/steamstub/sek_second_hide.c. */
    static final int HP = 1, POSTURE = 2, REVIVE = 4, ITEM = 8, TOOL = 16, EMBLEMS = 32, SEN = 64, XP = 128, COMBAT_ART = 256, NINJUTSU = 512;

    /** What this view shows of the game's HUD with these values: only that may be left out on the main screen. */
    int parts(SecondState s) {
        int m = 0;
        if (s.hpMax > 0) m |= HP;
        if (s.postMax > 0) m |= POSTURE;
        if (s.emblems >= 0) m |= EMBLEMS;
        if (s.sen >= 0) m |= SEN;
        if (s.sp >= 0 && s.xp >= 0) m |= XP;
        if (s.quickSel >= 0 && s.quickSel < s.quickId.length) m |= ITEM;
        if (art != null) {   // the drawn look has neither of these
            if (s.reviveMax >= 0 && s.revive >= 0) m |= REVIVE;
            if (s.toolSel >= 0 && s.toolSel < s.toolId.length) m |= TOOL;
            if (arts && s.combatArt >= 0) m |= COMBAT_ART;
            if (arts && s.ninjutsu >= 0) m |= NINJUTSU;
        }
        return m;
    }

    /**
     * In play only the two bars and their numbers move. All the rest (ground, nodes, bases, items, counters) is kept as one ready picture, turned
     * already, so a move copies a narrow band and draws the bars into it; the posture's red glow is kept ready-made as well. In a fight on the Thor
     * (trace c40t, 2026-12-27) the whole top strip was drawn anew 20 times a second at 6.5 ms. plain = always everything (comparison, previews).
     */
    boolean plain;
    private Bitmap page, glowMade;
    private int glowX, glowY;
    private String pageKey = "";

    /** The HUD at rest over the ready picture: no fade, not dimmed, with the game's art. */
    boolean kept(Shown v) { return !plain && art != null && v.cover <= 0f && v.dim <= 0f; }

    /** What of the moving parts can be seen: vitality's number and bar end, posture's number, bar end (half pixels) and glow. Equal = nothing to draw. */
    int[] look(SecondState s, Shown v) {
        float d = damage(v), f = v.postMax > 0 ? Math.min(1f, d / v.postMax) : 0f;
        return new int[] {Math.round(v.hp), Math.round((v.hpMax > 0 ? Math.max(0f, Math.min(1f, v.hp / v.hpMax)) : 0f) * 2 * BW),
                Math.round(d), f > 0f ? Math.max(1, Math.round(f * 600)) : 0, Math.round(255 * heat(f))};   // any damage at all shows a short bar, none shows none
    }

    /** The upright pixels of a w x h panel that differ between two looks; null = none. */
    static android.graphics.Rect moved(int[] a, int[] b, int w, int h) {
        boolean hp = a[0] != b[0] || a[1] != b[1], po = a[2] != b[2] || a[3] != b[3] || a[4] != b[4], red = a[4] != 0 || b[4] != 0;
        if (!hp && !po) return null;
        float x0 = hp ? 44 : red ? 50 : 190, x1 = BW - 44, y0 = hp ? 78 : red ? 182 : 198, y1 = !po ? 192 : red ? 292 : 274;
        float k = Math.min(w / (float) BW, h / (float) BH), ox = (w - BW * k) / 2f, oy = (h - BH * k) / 2f;
        return new android.graphics.Rect(Math.max(0, (int) Math.floor(ox + x0 * k)), Math.max(0, (int) Math.floor(oy + y0 * k)),
                Math.min(w, (int) Math.ceil(ox + x1 * k)), Math.min(h, (int) Math.ceil(oy + y1 * k)));
    }

    private static float damage(Shown v) { return v.postMax > 0 ? Math.max(0f, v.postMax - v.post) : 0f; }
    private static float heat(float f) { return Math.max(0f, Math.min(1f, (f - 0.70f) / 0.01f)); }   // nothing at 70 %, all of it at 71 % (measured)

    private void place(Canvas c, int w, int h) {
        float k = Math.min(w / (float) BW, h / (float) BH);
        c.save();
        turn(c, w, h, turn);
        c.translate((w - BW * k) / 2f, (h - BH * k) / 2f);
        c.scale(k, k);
    }

    /** Right for any clip the canvas has: the ready picture, then everything that moves over it. */
    private void drawKept(Canvas c, int w, int h, SecondState s, Shown v) {
        String key = s.still + "|" + arts;
        boolean anew = page == null || page.getWidth() != ground.getWidth() || page.getHeight() != ground.getHeight() || pageArt != art || pageTurn != turn;
        if (anew) {
            if (page != null) page.recycle();
            page = Bitmap.createBitmap(ground.getWidth(), ground.getHeight(), Bitmap.Config.ARGB_8888);
            page.setHasAlpha(false);   // opaque: a plain copy
            pageArt = art; pageTurn = turn; pageKey = "";
            makeGlow(w, h);
        }
        if (anew || !key.equals(pageKey)) {
            Canvas q = new Canvas(page);
            q.drawBitmap(ground, 0, 0, null);
            place(q, w, h);
            artStill(q, s);
            q.restore();
            pageKey = key;
        }
        c.drawBitmap(page, 0, 0, null);
        float d = damage(v), f = v.postMax > 0 ? Math.min(1f, d / v.postMax) : 0f, red = heat(f);
        place(c, w, h);
        vitality(c, s, v);
        postureFill(c, BW / 2f, 236, f);
        c.restore();
        if (red > 0 && glowMade != null) {
            bp.setXfermode(ADD); bp.setAlpha(Math.round(255 * red));
            c.drawBitmap(glowMade, glowX, glowY, bp);
            bp.setXfermode(null); bp.setAlpha(255);
        }
        place(c, w, h);
        postureNumbers(c, s, d);
        line(c, 280);
        c.restore();
    }
    private SecondArt.Set pageArt;
    private int pageTurn;

    /** The glow at its place and size, turned: a plain added copy instead of a scaled and turned one. */
    private void makeGlow(int w, int h) {
        if (glowMade != null) { glowMade.recycle(); glowMade = null; }
        Bitmap glow = art.get("posture_glow");
        if (glow == null) return;
        float k = Math.min(w / (float) BW, h / (float) BH), ox = (w - BW * k) / 2f, oy = (h - BH * k) / 2f, g = GLOW;
        android.graphics.Rect a = turned(new android.graphics.Rect((int) Math.floor(ox + (BW / 2f - 322 * g) * k) - 1, (int) Math.floor(oy + (236 - 29.6f * g) * k) - 1,
                (int) Math.ceil(ox + (BW / 2f + 322 * g) * k) + 1, (int) Math.ceil(oy + (236 + 29.7f * g) * k) + 1), w, h, turn);
        glowX = a.left; glowY = a.top;
        glowMade = Bitmap.createBitmap(a.right - a.left, a.bottom - a.top, Bitmap.Config.ARGB_8888);
        Canvas q = new Canvas(glowMade);
        q.translate(-glowX, -glowY);
        place(q, w, h);
        img(q, glow, BW / 2f - 322 * g, 236 - 29.6f * g, 644 * g, 59.3f * g, 255);
        q.restore();
    }
    private static final float GLOW = 1.75f;

    void draw(Canvas c, int w, int h, SecondState s, Shown v) {
        if (ground == null || groundW != w || groundH != h || groundTurn != turn || groundArt != art) makeGround(w, h);
        if (kept(v)) { drawKept(c, w, h, s, v); return; }
        c.drawBitmap(ground, 0, 0, null);   // made turned already: a plain copy
        float k = Math.min(w / (float) BW, h / (float) BH);
        c.save();
        turn(c, w, h, turn);
        c.translate((w - BW * k) / 2f, (h - BH * k) / 2f);
        c.scale(k, k);
        if (v.cover < 1f) {
            int a = Math.round(255 * (1f - v.cover));
            if (a < 255) c.saveLayerAlpha(0, 0, BW, BH, a); else c.save();
            if (art != null) artHud(c, s, v); else hud(c, s, v);
            c.restore();
        }
        if (v.cover > 0f) {
            int a = Math.round(255 * v.cover);
            c.saveLayerAlpha(0, 0, BW, BH, a);
            if (art != null && art.get("MENU_Title_SEKIRO") != null) artCover(c); else cover(c);
            c.restore();
        }
        if (v.dim > 0f) {
            p.setShader(null); p.setStyle(Paint.Style.FILL);
            p.setColor(Color.argb(Math.round(150 * v.dim), 0, 0, 0));
            c.drawRect(0, 0, BW, BH, p);
            if (v.dim > 0.5f && v.cover < 0.5f) {
                say(c, "Paused", BW / 2f, BH - 40, 36, MUTED, Paint.Align.CENTER);
            }
        }
        c.restore();
    }

    // ---- HUD ----

    private void hud(Canvas c, SecondState s, Shown v) {
        // Vitality
        label(c, "VITALITY", 70, 96);
        if (s.hpMax > 0) numbers(c, Math.round(v.hp), s.hpMax, BW - 70, 96);
        bar(c, 70, 118, BW - 140, 40, v.hpMax > 0 ? v.hp / v.hpMax : 0, HP_TRACK, HP_LO, HP_HI, false);

        // Posture: the game's bar grows from the centre as posture damage builds up
        label(c, "POSTURE", 70, 246);
        float dmg = v.postMax > 0 ? Math.max(0f, v.postMax - v.post) : 0;
        if (s.postMax > 0) numbers(c, Math.round(dmg), s.postMax, BW - 70, 246);
        bar(c, 70, 268, BW - 140, 26, v.postMax > 0 ? dmg / v.postMax : 0, POST_TRACK, POST_LO, POST_HI, true);

        rule(c, 352);

        // Three counters: Spirit Emblems, Sen, Skill points
        float colW = BW / 3f;
        counter(c, colW * 0.5f, 400, "SPIRIT EMBLEMS", s.emblems, 0);
        counter(c, colW * 1.5f, 400, "SEN", s.sen, 1);
        counter(c, colW * 2.5f, 400, "SKILL POINTS", s.sp, 2);
        if (s.xp >= 0) text(c, String.format(Locale.US, "experience %,d", s.xp), colW * 2.5f, 640, 26, MUTED, Paint.Align.CENTER, false);

        rule(c, 702);

        // Quick items: the filled slots, the selected one marked
        label(c, "QUICK ITEMS", 70, 760);
        int n = 0;
        for (int i = 0; i < s.quickId.length; i++) if (s.quickId[i] > 0) n = i + 1;
        if (n == 0) { text(c, "-", BW / 2f, 900, 40, MUTED, Paint.Align.CENTER, false); return; }
        float tile = 150, gap = 36, total = n * tile + (n - 1) * gap, x0 = (BW - total) / 2f, y0 = 800;
        for (int i = 0; i < n; i++) {
            float x = x0 + i * (tile + gap);
            boolean sel = i == s.quickSel, filled = s.quickId[i] > 0;
            p.setShader(null); p.setStyle(Paint.Style.FILL); p.setColor(sel ? 0xFF2A211B : INK);
            c.drawRoundRect(new RectF(x, y0, x + tile, y0 + tile), 10, 10, p);
            p.setStyle(Paint.Style.STROKE); p.setStrokeWidth(sel ? 4 : 2); p.setColor(sel ? GOLD : GOLD_DIM);
            c.drawRoundRect(new RectF(x, y0, x + tile, y0 + tile), 10, 10, p);
            text(c, String.valueOf(i + 1), x + 14, y0 + 36, 26, MUTED, Paint.Align.LEFT, false);
            if (filled) text(c, s.quickQty[i] >= 0 ? String.valueOf(s.quickQty[i]) : "-", x + tile / 2f, y0 + tile / 2f + 26, 64,
                    s.quickQty[i] == 0 ? MUTED : TEXT, Paint.Align.CENTER, true);
            if (sel) brush(c, x - 6, y0 + tile + 18, tile + 12);
        }
    }

    private void bar(Canvas c, float x, float y, float w, float h, float f, int track, int lo, int hi, boolean centre) {
        f = Math.max(0f, Math.min(1f, f));
        p.setStyle(Paint.Style.FILL); p.setShader(null); p.setColor(track);
        c.drawRect(x, y, x + w, y + h, p);
        float l, r;
        if (centre) { l = x + w / 2f * (1f - f); r = x + w / 2f * (1f + f); } else { l = x; r = x + w * f; }
        if (r > l) {
            p.setShader(new LinearGradient(0, y, 0, y + h, hi, lo, Shader.TileMode.CLAMP));
            c.drawRect(l, y, r, y + h, p);
            p.setShader(null);
            p.setColor(0x40FFFFFF);
            c.drawRect(l, y, r, y + Math.max(2, h * 0.12f), p);
        }
        p.setStyle(Paint.Style.STROKE); p.setStrokeWidth(2); p.setColor(GOLD_DIM);
        c.drawRect(x - 3, y - 3, x + w + 3, y + h + 3, p);
        if (centre) { p.setColor(GOLD); c.drawLine(x + w / 2f, y - 8, x + w / 2f, y + h + 8, p); }
    }

    private void counter(Canvas c, float cx, float y, String name, int value, int glyph) {
        text(c, name, cx, y + 16, 26, GOLD, Paint.Align.CENTER, false);
        float gy = y + 80;
        p.setShader(null);
        if (glyph == 0) {          // a paper talisman with a vermilion mark
            p.setStyle(Paint.Style.FILL); p.setColor(0xFFD9CDB2);
            c.drawRoundRect(new RectF(cx - 18, gy - 26, cx + 18, gy + 26), 3, 3, p);
            p.setColor(VERMILION); c.drawCircle(cx, gy - 6, 9, p);
            p.setColor(0xFF3A2E22); p.setStrokeWidth(3); c.drawLine(cx, gy + 6, cx, gy + 20, p);
        } else if (glyph == 1) {   // a coin with a square hole
            p.setStyle(Paint.Style.FILL); p.setColor(0xFFB8933F); c.drawCircle(cx, gy, 26, p);
            p.setStyle(Paint.Style.STROKE); p.setStrokeWidth(3); p.setColor(0xFF6E5520); c.drawCircle(cx, gy, 20, p);
            p.setStyle(Paint.Style.FILL); p.setColor(GROUND); c.drawRect(cx - 7, gy - 7, cx + 7, gy + 7, p);
        } else {                   // a small ink blot with a gold ring
            p.setStyle(Paint.Style.STROKE); p.setStrokeWidth(4); p.setColor(GOLD); c.drawCircle(cx, gy, 22, p);
            p.setStyle(Paint.Style.FILL); p.setColor(0xFF6AA6A0); c.drawCircle(cx, gy, 12, p);
        }
        text(c, value >= 0 ? String.format(Locale.US, "%,d", value) : "-", cx, y + 200, 84, TEXT, Paint.Align.CENTER, true);
    }

    private void label(Canvas c, String s, float x, float y) { text(c, s, x, y, 28, GOLD, Paint.Align.LEFT, false); }

    private void numbers(Canvas c, int cur, int max, float right, float y) {
        p.setShader(null); p.setStyle(Paint.Style.FILL);
        p.setTypeface(serif); p.setTextSize(28); p.setTextAlign(Paint.Align.RIGHT);
        String m = " / " + max;
        p.setColor(MUTED); c.drawText(m, right, y, p);
        float mw = p.measureText(m);
        text(c, String.valueOf(cur), right - mw, y, 40, TEXT, Paint.Align.RIGHT, true);
    }

    private void rule(Canvas c, float y) {
        p.setShader(new LinearGradient(70, 0, BW - 70, 0, new int[]{0x00B08D57, GOLD_DIM, 0x00B08D57}, null, Shader.TileMode.CLAMP));
        p.setStyle(Paint.Style.FILL);
        c.drawRect(70, y, BW - 70, y + 2, p);
        p.setShader(null);
        p.setColor(VERMILION);
        Path d = new Path(); d.moveTo(BW / 2f, y - 7); d.lineTo(BW / 2f + 7, y + 1); d.lineTo(BW / 2f, y + 9); d.lineTo(BW / 2f - 7, y + 1); d.close();
        c.drawPath(d, p);
    }

    /** A vermilion brush stroke under the selected slot (the game marks its selection with a red stroke). */
    private void brush(Canvas c, float x, float y, float w) {
        Path b = new Path();
        b.moveTo(x, y + 4); b.quadTo(x + w * 0.5f, y - 6, x + w, y - 2); b.lineTo(x + w - 6, y + 6);
        b.quadTo(x + w * 0.5f, y + 4, x + 4, y + 10); b.close();
        p.setShader(null); p.setStyle(Paint.Style.FILL); p.setColor(VERMILION);
        c.drawPath(b, p);
    }

    private void text(Canvas c, String s, float x, float y, float size, int color, Paint.Align al, boolean bold) {
        p.setShader(null); p.setStyle(Paint.Style.FILL);
        p.setTypeface(bold ? serifBold : serif); p.setTextSize(size); p.setTextAlign(al);
        p.setLetterSpacing(bold ? 0f : 0.08f);
        p.setColor(0xA0000000); c.drawText(s, x + 2, y + 3, p);
        p.setColor(color); c.drawText(s, x, y, p);
        p.setLetterSpacing(0f);
    }

    // ---- cover (title, loads, no character) ----

    private void cover(Canvas c) {
        float cy = BH / 2f;
        // the vermilion seal with the title's two characters
        p.setShader(null); p.setStyle(Paint.Style.FILL); p.setColor(VERMILION);
        RectF seal = new RectF(BW / 2f - 70, cy - 250, BW / 2f + 70, cy - 110);
        c.drawRoundRect(seal, 12, 12, p);
        p.setColor(0xFFF3E6CF); p.setTypeface(serifBold); p.setTextSize(56); p.setTextAlign(Paint.Align.CENTER);
        c.drawText("隻", BW / 2f, cy - 186, p);
        c.drawText("狼", BW / 2f, cy - 124, p);
        p.setTypeface(serif); p.setTextSize(104); p.setLetterSpacing(0.32f); p.setColor(0xFFE9E4DA);
        c.drawText("SEKIRO", BW / 2f + 16, cy + 40, p);
        p.setTextSize(40); p.setLetterSpacing(0.18f); p.setColor(GOLD);
        c.drawText("SHADOWS DIE TWICE", BW / 2f + 8, cy + 110, p);
        p.setLetterSpacing(0f);
    }

    // ---- with the game's art ----

    private static final android.graphics.PorterDuffXfermode ADD = new android.graphics.PorterDuffXfermode(android.graphics.PorterDuff.Mode.ADD);
    static final int HP_TINT = 0xFFB4281C, LABEL = 0xFFCFC3A8, XP_TINT = 0xFF4E9AA2, XP_TEXT = 0xFF7FC4C6;

    /**
     * our layout (2026-12-21): vitality, posture and the resurrection nodes on top; the item and the prosthetic tool in
     * use, large, in the middle (item left, tool right, as in the game's HUD); sen, emblems and experience in one strip below.
     */
    private void artHud(Canvas c, SecondState s, Shown v) {
        artStill(c, s);
        float d = damage(v), f = v.postMax > 0 ? Math.min(1f, d / v.postMax) : 0f;
        vitality(c, s, v);
        postureFill(c, BW / 2f, 236, f);
        Bitmap glow = art.get("posture_glow");
        if (glow != null && heat(f) > 0) {
            bp.setXfermode(ADD);
            img(c, glow, BW / 2f - 322 * GLOW, 236 - 29.6f * GLOW, 644 * GLOW, 59.3f * GLOW, Math.round(255 * heat(f)));
            bp.setXfermode(null);
        }
        postureNumbers(c, s, d);
        line(c, 280);
    }

    /** Vitality's number and fill, over the ink base. */
    private void vitality(Canvas c, SecondState s, Shown v) {
        if (s.hpMax > 0) artNumbers(c, Math.round(v.hp), s.hpMax, BW - 64, 118);
        Bitmap bar = art.get("MENU_HP_bar");
        float bx = 50, by = 128, bw = BW - 100, bh = 84;
        float f = v.hpMax > 0 ? Math.max(0f, Math.min(1f, v.hp / v.hpMax)) : 0f;
        if (bar != null && f > 0) {
            float ix = bx + bw * 0.012f, iw = bw * 0.976f, ih = 26, iy = by + (bh - ih) / 2f;
            c.save();
            c.clipRect(ix, iy - 4, ix + iw * f, iy + ih + 4);
            bp.setColorFilter(new android.graphics.PorterDuffColorFilter(HP_TINT, android.graphics.PorterDuff.Mode.MULTIPLY));
            img(c, bar, ix, iy, iw, ih, 255);
            bp.setColorFilter(null);
            c.restore();
        }
    }

    private void postureNumbers(Canvas c, SecondState s, float d) {
        if (s.postMax <= 0) return;
        say(c, String.valueOf(Math.round(d)), BW - 64 - 78, 250, 30, TEXT, Paint.Align.RIGHT);
        say(c, " / " + s.postMax, BW - 64, 250, 24, MUTED, Paint.Align.RIGHT);
    }

    /** Everything that does not move in play. */
    private void artStill(Canvas c, SecondState s) {
        // Resurrection nodes over the bar, as in the game (S10, 2026-12-21): a leaf for each one left, the dark dial for a used
        // one, filling as kills charge it; then the flower while the extra one is held
        float nx = 58, ny = 46, ns = 84;
        for (int i = 0; i < Math.min(s.reviveMax, 5); i++, nx += ns + 8)
            if (i < s.revive) node(c, "MENU_Revive_GaugeMax", nx, ny, ns); else used(c, nx, ny, ns, i == s.revive ? s.reviveCharge / 100f : 0);
        if (s.reviveExtra > 0) node(c, "MENU_Revive_Temp", nx, ny, ns);

        // Vitality: the HUD's ink base and its white bar, tinted as the game does
        Bitmap base = art.get("MENU_HP_base_2");
        if (base != null) img(c, base, 50, 128, BW - 100, 84, 255);
        postureBase(c, BW / 2f, 236);

        // The middle: what is in use, large; under each, everything that is equipped, the one in use ringed
        int item = s.quickSel >= 0 && s.quickSel < s.quickId.length ? s.quickId[s.quickSel] : -1;
        int qty = item > 0 ? s.quickQty[s.quickSel] : -1;
        int tool = s.toolSel >= 0 && s.toolSel < s.toolId.length ? s.toolId[s.toolSel] : -1;
        big(c, "Item", BW * 0.27f, item, qty);
        big(c, "Prosthetic Tool", BW * 0.73f, tool, -1);
        if (arts) {
            if (s.combatArt >= 0) mid(c, 366, SecondArt.isCombatArt(s.combatArt) ? SecondArt.ART + s.combatArt : 0, "No Combat Art");
            if (s.ninjutsu >= 0) mid(c, 572, s.ninjutsu, "No Ninjutsu");
        }
        row(c, BW * 0.27f, s.quickId, s.quickQty, Math.min(s.quickId.length, 5), s.quickSel);   // the game's five, empty ones as well
        row(c, BW * 0.73f, s.toolId, null, Math.min(s.toolId.length, 5), s.toolSel);

        // The strip: sen, spirit emblems, skill points with the way to the next one
        line(c, 908);
        float y = 968;
        float x = small(c, 60, y, art.get("MENU_Money"), s.sen, 224);   // seven digits still leave the emblems their place
        small(c, Math.max(x + 44, 330), y, art.goods(1000) != null ? art.goods(1000) : art.get("MENU_ItemIcon_00001"), s.emblems, 80);
        skill(c, 580, y, s);
    }

    /**
     * The posture gauge as the game draws it. Shapes from the HUD movie (menu/01_000_fe.gfx, sprites 1007, 1009, 1018, 1017, in stage
     * pixels, times k); behaviour measured on the Thor (tools/device/sek_second_posture.py, 2026-12-21): an ink strip with grey end
     * marks; each half of the fill is the whole tapered bar, scaled and moved outward with the value (never cut at its tip), with a
     * gold arrowhead; the bar keeps its colour, and above 70 % a red glow is added over its middle, so it turns orange.
     */
    private void postureBase(Canvas c, float cx, float cy) {
        final float k = GLOW;
        Bitmap strip = art.get("MENU_Taikan_base_03"), mark = art.get("MENU_Taikan_Arrow");
        if (strip != null) {
            bp.setColorFilter(new android.graphics.PorterDuffColorFilter(0xFF000000, android.graphics.PorterDuff.Mode.MULTIPLY));
            img(c, strip, cx - 332 * k, cy - 16.5f * k, 664 * k, 33 * k, 166);
            bp.setColorFilter(null);
        }
        for (int side = 1; side >= -1; side -= 2) {
            c.save();
            c.scale(side, 1f, cx, 0);
            if (mark != null) img(c, mark, cx + 179 * k, cy - 7.4f * k, 39 * k, 14.8f * k, 205);
            c.restore();
        }
    }

    private void postureFill(Canvas c, float cx, float cy, float f) {
        final float k = GLOW, g = 1.3f * k;
        Bitmap bar = art.get("MENU_Taikan_bar"), tip = art.get("MENU_Taikan_Arrow_2");
        float sc = 0.0799f + 0.2201f * f, t = -19.65f + 72.2f * f;
        for (int side = 1; side >= -1; side -= 2) {
            c.save();
            c.scale(side, 1f, cx, 0);
            c.clipRect(cx, cy - 20 * k, cx + 240 * k, cy + 20 * k);
            if (f > 0 && bar != null) {
                img(c, bar, cx + (t - 344 * sc) * g, cy - 8 * g, 688 * sc * g, 16 * g, 255);
                if (tip != null) img(c, tip, cx + (t + 238.7f * sc) * g, cy - 7.2f * g, 124.6f * sc * g, 14 * g, 255);
            }
            c.restore();
        }
        p.setShader(null); p.setStyle(Paint.Style.FILL); p.setColor(0xFFABABAB);
        c.drawRect(cx - 1.6f * g, cy - 5.2f * g, cx + 1.6f * g, cy + 5.2f * g, p);
    }

    private void used(Canvas c, float x, float y, float size, float charge) {
        if (charge > 0) {   // the pink disc shows clockwise from the top (the needle's place on the dial)
            float cx = x + size / 2f, cy = y + size / 2f;
            Path w = new Path();
            w.moveTo(cx, cy);
            int n = Math.max(2, Math.round(48 * charge));
            for (int i = 0; i <= n; i++) {
                double a = 2 * Math.PI * charge * i / n;
                w.lineTo(cx + (float) Math.sin(a) * size, cy - (float) Math.cos(a) * size);
            }
            w.close();
            node(c, "MENU_Revive_Window_2", x, y, size);
            c.save();
            c.clipPath(w);
            node(c, "MENU_Revive_Gauge", x, y, size);
            c.restore();
        } else node(c, "MENU_Revive_Window_2", x, y, size);
    }

    private void node(Canvas c, String n, float x, float y, float size) {
        Bitmap b = art.get(n);
        if (b == null) return;
        float k = size / 106f;   // the node pieces share the empty window's 102x106 scale; each is centred on its place
        float w = b.getWidth() * k, h = b.getHeight() * k;
        img(c, b, x + (size - w) / 2f, y + (size - h) / 2f, w, h, 255);
    }

    /** The item or tool in use: its name on the brush stroke, the icon on the ink tile, the count. */
    private void big(Canvas c, String what, float cx, int id, int qty) {
        String name = id > 0 ? art.name.get(id) : null;
        float w = 500, top = 304, tile = 330, ty = top + 74;
        Bitmap cap = art.get("MENU_Caption_02"), tb = art.get("MENU_IconBase_02");
        if (cap != null) img(c, cap, cx - w / 2f, top, w, 62, 235);
        fit(c, name != null ? name : id > 0 ? what : "No " + what, cx - w / 2f + 40, top + 43, 38, w - 60, id > 0 ? LABEL : MUTED);
        if (tb != null) img(c, tb, cx - tile / 2f, ty, tile, tile, 255);
        Bitmap ic = id > 0 ? art.goods(id) : null;
        float s = 268;
        if (ic != null) img(c, ic, cx - s / 2f, ty + (tile - s) / 2f, s, s, qty == 0 ? 110 : 255);
        if (qty >= 0) say(c, String.valueOf(qty), cx + tile / 2f - 16, ty + tile - 14, 92, qty == 0 ? MUTED : TEXT, Paint.Align.RIGHT);
    }

    /** The combat art or the ninjutsu: a smaller tile in the gap between the two large ones, its name below it. */
    private void mid(Canvas c, float y, int id, String none) {
        float tile = 134, cx = BW / 2f, s = 114, max = 224;
        Bitmap tb = art.get("MENU_IconBase_02"), ic = id > 0 ? art.goods(id) : null;
        if (tb != null) img(c, tb, cx - tile / 2f, y, tile, tile, 255);
        if (ic != null) img(c, ic, cx - s / 2f, y + (tile - s) / 2f, s, s, 255);
        String name = id > 0 ? art.name.get(id) : none;
        if (name == null) return;
        int cut = -1;
        if (width(name, 26) > max)   // two lines, cut at the space nearest the middle
            for (int i = name.indexOf(' '); i >= 0; i = name.indexOf(' ', i + 1))
                if (cut < 0 || Math.abs(2 * i - name.length()) < Math.abs(2 * cut - name.length())) cut = i;
        String[] lines = cut < 0 ? new String[] {name} : new String[] {name.substring(0, cut), name.substring(cut + 1)};
        for (int i = 0; i < lines.length; i++) {
            float w = width(lines[i], 26);
            say(c, lines[i], cx, y + tile + 28 + 26 * i, w > max ? 26 * max / w : 26, id > 0 ? LABEL : MUTED, Paint.Align.CENTER);
        }
    }

    private void row(Canvas c, float cx, int[] ids, int[] qty, int n, int sel) {
        float tile = 96, gap = 14, x = cx - (n * tile + (n - 1) * gap) / 2f, y = 794;
        Bitmap tb = art.get("MENU_IconBase_02"), ring = art.get("MENU_Cursor_02");
        for (int i = 0; i < n; i++, x += tile + gap) {
            if (tb != null) img(c, tb, x - 3, y - 3, tile + 6, tile + 6, i == sel ? 255 : 190);
            Bitmap ic = ids[i] > 0 ? art.goods(ids[i]) : null;
            boolean none = qty != null && qty[i] == 0;
            if (ic != null) img(c, ic, x + 5, y + 5, tile - 10, tile - 10, none ? 100 : i == sel ? 255 : 200);
            if (i == sel && ring != null) img(c, ring, x - tile * 0.1f, y - tile * 0.1f, tile * 1.2f, tile * 1.2f, 255);
            if (ids[i] > 0 && qty != null && qty[i] >= 0) say(c, String.valueOf(qty[i]), x + tile + 2, y + tile + 4, 32, none ? MUTED : TEXT, Paint.Align.RIGHT);
        }
    }

    /** A picture and a number in the strip; returns where it ends. */
    private float small(Canvas c, float x, float y, Bitmap pic, int value, float max) {
        float s = 64;
        if (pic != null) {
            float k = s / Math.max(pic.getWidth(), pic.getHeight());
            img(c, pic, x + (s - pic.getWidth() * k) / 2f, y - pic.getHeight() * k / 2f, pic.getWidth() * k, pic.getHeight() * k, 255);
        }
        String t = value >= 0 ? String.format(Locale.US, "%,d", value) : "-";
        fit(c, t, x + s + 14, y + 16, 46, max, TEXT);
        return x + s + 14 + Math.min(max, width(t, 46));
    }

    /** Skill points in the game's ink leaf, then the experience bar toward the next one (the pause menu's own pair). */
    private void skill(Canvas c, float x, float y, SecondState s) {
        Bitmap leaf = art.get("MENU_SkillPoint");
        float lw = 112, lh = leaf != null ? leaf.getHeight() * lw / leaf.getWidth() : 0;
        if (leaf != null) img(c, leaf, x, y - lh / 2f, lw, lh, 255);
        say(c, s.sp >= 0 ? String.valueOf(s.sp) : "-", x + lw / 2f, y + 15, 42, XP_TEXT, Paint.Align.CENTER);
        float bx = x + lw + 16, bw = BW - 64 - bx, by = y - 9, bh = 16;
        float f = s.xp >= 0 && s.xpNext > 0 ? Math.min(1f, s.xp / (float) s.xpNext) : 0;
        p.setShader(null); p.setStyle(Paint.Style.FILL); p.setColor(0xD0100E0D);
        c.drawRect(bx, by, bx + bw, by + bh, p);
        Bitmap bar = art.get("MENU_HP_bar");
        if (bar != null && f > 0) {
            c.save();
            c.clipRect(bx, by, bx + bw * f, by + bh);
            bp.setColorFilter(new android.graphics.PorterDuffColorFilter(XP_TINT, android.graphics.PorterDuff.Mode.MULTIPLY));
            img(c, bar, bx, by + 2, bw, bh - 4, 255);
            bp.setColorFilter(null);
            c.restore();
        }
        if (s.xp >= 0) say(c, String.format(Locale.US, "%,d XP", s.xp), bx, y - 20, 28, XP_TEXT, Paint.Align.LEFT);
        if (s.xp >= 0 && s.xpNext >= s.xp) say(c, String.format(Locale.US, "%,d to next Skill Point", s.xpNext - s.xp), BW - 64, y + 38, 26, LABEL, Paint.Align.RIGHT);
    }

    private float width(String s, float size) {
        return art.font != null && art.font.covers(s) ? art.font.measure(s, size) : size * 0.5f * s.length();
    }

    /** Text from x, made smaller when it is wider than max. */
    private void fit(Canvas c, String s, float x, float y, float size, float max, int color) {
        float w = width(s, size);
        say(c, s, x, y, w > max ? size * max / w : size, color, Paint.Align.LEFT);
    }

    private void line(Canvas c, float y) {
        Bitmap b = art.get("MENU_ME_Line");
        if (b != null) img(c, b, 60, y - 3, BW - 120, 6, 255); else rule(c, y);
    }

    private void artNumbers(Canvas c, int cur, int max, float right, float y) {
        String m = " / " + max;
        say(c, m, right, y, 26, MUTED, Paint.Align.RIGHT);
        float mw = art.font != null && art.font.covers(m) ? art.font.measure(m, 26) : 26 * 0.5f * m.length();
        say(c, String.valueOf(cur), right - mw, y, 40, TEXT, Paint.Align.RIGHT);
    }

    private void artCover(Canvas c) {
        Bitmap t = art.get("MENU_Title_SEKIRO"), a = art.get("MENU_Shadows"), b = art.get("MENU_DieTwice");
        float th = 440, tw = t.getWidth() * th / t.getHeight();
        img(c, t, (BW - tw) / 2f, 220, tw, th, 255);
        if (a != null && b != null) {
            float k = 0.42f, gap = 30, aw = a.getWidth() * k, bw = b.getWidth() * k, x = (BW - aw - gap - bw) / 2f;
            img(c, a, x, 760, aw, a.getHeight() * k, 255);
            img(c, b, x + aw + gap, 760, bw, b.getHeight() * k, 255);
        }
    }

    private void img(Canvas c, Bitmap b, float x, float y, float w, float h, int alpha) {
        r.set(x, y, x + w, y + h);
        bp.setAlpha(alpha);
        c.drawBitmap(b, null, r, bp);
        bp.setAlpha(255);
    }

    /** Text in the game's face when it has every character, else the fallback serif. */
    private void say(Canvas c, String s, float x, float y, float size, int color, Paint.Align al) {
        SecondFont f = art != null ? art.font : null;
        if (f == null || !f.covers(s)) { text(c, s, x, y, size, color, al, false); return; }
        p.setShader(null); p.setStyle(Paint.Style.FILL);
        p.setColor(0xB0000000); f.draw(c, s, x + 2, y + 3, size, p, al);
        p.setColor(color); f.draw(c, s, x, y, size, p, al);
    }

    // ---- ground: dark ink with a soft glow and grain, made once per size ----

    private void makeGround(int w, int h) {
        if (ground != null) ground.recycle();
        ground = Bitmap.createBitmap(Math.max(1, turn == 0 ? w : h), Math.max(1, turn == 0 ? h : w), Bitmap.Config.ARGB_8888);
        groundW = w; groundH = h; groundTurn = turn;
        Canvas g = new Canvas(ground);
        turn(g, w, h, turn);
        g.drawColor(GROUND);
        groundArt = art;
        Paint q = new Paint(Paint.ANTI_ALIAS_FLAG);
        Bitmap board = art != null ? art.get("ground") : null;
        if (board != null) {   // the game's menu board, filling the panel, darkened for legibility
            float k = Math.max(w / (float) board.getWidth(), h / (float) board.getHeight());
            float bw = board.getWidth() * k, bh = board.getHeight() * k;
            g.drawBitmap(board, null, new RectF((w - bw) / 2f, (h - bh) / 2f, (w + bw) / 2f, (h + bh) / 2f), bp);
            q.setShader(new RadialGradient(w / 2f, h * 0.4f, Math.max(w, h) * 0.8f, 0x40000000, 0xB0000000, Shader.TileMode.CLAMP));
            g.drawRect(0, 0, w, h, q);
            return;
        }
        q.setShader(new RadialGradient(w / 2f, h * 0.32f, Math.max(w, h) * 0.75f, 0xFF231D18, GROUND, Shader.TileMode.CLAMP));
        g.drawRect(0, 0, w, h, q);
        q.setShader(null);
        Random r = new Random(7);   // faint ink speckle (fixed seed: the same ground every time)
        for (int i = 0; i < w * h / 900; i++) {
            q.setColor(Color.argb(10 + r.nextInt(14), 200, 180, 150));
            g.drawCircle(r.nextFloat() * w, r.nextFloat() * h, 0.6f + r.nextFloat() * 1.4f, q);
        }
        q.setShader(new LinearGradient(0, 0, 0, h, new int[]{0x50000000, 0x00000000, 0x00000000, 0x70000000},
                new float[]{0f, 0.18f, 0.8f, 1f}, Shader.TileMode.CLAMP));
        g.drawRect(0, 0, w, h, q);
    }
}
