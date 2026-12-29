"""The APK's neutral launcher icon: our own vector art, no FromSoftware art, logo or wordmark.

A sheathed katana diagonally across a pale crescent moon on black, inside a thin rust-orange ring.
Adaptive icon on the 108 x 108 grid (safe zone: radius 33 around 54,54).

Writes:
  <out>/res/drawable/sek_ic_fg.xml, sek_ic_bg.xml, sek_ic_mono.xml  (Android vector drawables)
  <out>/res/mipmap-anydpi-v26/ic_launcher.xml, ic_launcher_round.xml (adaptive icons with a monochrome layer)
  <out>/preview/icon_full.svg, icon_mono.svg, preview.html          (a preview sheet)

Usage: python -I tools/android/sek_icon_gen.py <out dir>
"""
import math, os, sys

BG = "#0B0A0A"
MOON = "#E8E0CB"
MOON_SHADE = "#D6CCB3"
RING = "#B4532A"
SAYA = "#2E2622"
SAYA_EDGE = "#A39581"
WRAP = "#C9BDA3"
TSUBA = "#8C6B3C"
CORD = "#B4532A"
ANGLE = -38          # the katana's angle (degrees; lower left to upper right)


def f(v):
    return ("%.2f" % v).rstrip("0").rstrip(".")


def crescent():
    """Outer circle minus an offset circle: the lit part faces lower left."""
    c1, r1 = (54.0, 54.0), 21.0
    c2, r2 = (62.5, 46.5), 18.5
    dx, dy = c2[0] - c1[0], c2[1] - c1[1]
    d = math.hypot(dx, dy)
    a = (r1 * r1 - r2 * r2 + d * d) / (2 * d)
    h = math.sqrt(r1 * r1 - a * a)
    mx, my = c1[0] + a * dx / d, c1[1] + a * dy / d
    p1 = (mx + h * dy / d, my - h * dx / d)
    p2 = (mx - h * dy / d, my + h * dx / d)
    # p1 -> p2 the long way round the outer circle, back along the inner circle
    return ("M%s,%s A%s,%s 0 1,0 %s,%s A%s,%s 0 0,1 %s,%s Z" %
            (f(p1[0]), f(p1[1]), f(r1), f(r1), f(p2[0]), f(p2[1]), f(r2), f(r2), f(p1[0]), f(p1[1])))


def circle(cx, cy, r):
    return "M%s,%s a%s,%s 0 1,0 %s,0 a%s,%s 0 1,0 %s,0 Z" % (f(cx - r), f(cy), f(r), f(r), f(2 * r), f(r), f(r), f(-2 * r))


def ring(r_out, r_in):
    return circle(54, 54, r_out) + " " + circle(54, 54, r_in)   # evenodd: the band between


# ---- the katana in local coordinates: x along the sword (handle at -x), y across; a gentle curve (sori) ----
def sori(x):
    return -0.0045 * (x - 2) ** 2 + 0.0045 * 30 ** 2 * 0   # up toward the middle


def band(x0, x1, w0, w1, steps=10):
    top, bot = [], []
    for i in range(steps + 1):
        x = x0 + (x1 - x0) * i / steps
        w = w0 + (w1 - w0) * i / steps
        c = sori(x)
        top.append((x, c - w / 2))
        bot.append((x, c + w / 2))
    pts = top + bot[::-1]
    return "M" + " L".join("%s,%s" % (f(x), f(y)) for x, y in pts) + " Z"


def saya():
    # scabbard from the koiguchi to a rounded kojiri
    x0, x1, w0, w1 = -10.5, 28.0, 4.4, 3.8
    top, bot = [], []
    n = 14
    for i in range(n + 1):
        x = x0 + (x1 - x0) * i / n
        w = w0 + (w1 - w0) * i / n
        c = sori(x)
        top.append((x, c - w / 2))
        bot.append((x, c + w / 2))
    end = top[-1]
    s = "M" + " L".join("%s,%s" % (f(x), f(y)) for x, y in top)
    s += " A%s,%s 0 0,1 %s,%s" % (f(w1 / 2), f(w1 / 2), f(bot[-1][0]), f(bot[-1][1]))
    s += " L" + " L".join("%s,%s" % (f(x), f(y)) for x, y in bot[::-1]) + " Z"
    return s


def saya_edge():
    pts = []
    for i in range(15):
        x = -9.5 + 36.5 * i / 14
        w = 4.4 + (3.8 - 4.4) * (x + 10.5) / 40.5
        pts.append((x, sori(x) - w / 2 + 0.55))
    return "M" + " L".join("%s,%s" % (f(x), f(y)) for x, y in pts)


def tsuka():
    return band(-31.5, -13.4, 4.2, 4.6, 6)


def kashira():
    return band(-32.6, -31.0, 4.0, 4.2, 1)


def wrap_diamonds():
    out = []
    x = -29.6
    while x < -14.5:
        c = sori(x)
        out.append("M%s,%s L%s,%s L%s,%s L%s,%s Z" % (f(x - 1.15), f(c), f(x), f(c - 1.55), f(x + 1.15), f(c), f(x), f(c + 1.55)))
        x += 2.6
    return " ".join(out)


def tsuba():
    cx, cy = -12.6, sori(-12.6)
    rx, ry = 1.05, 5.0
    return "M%s,%s a%s,%s 0 1,0 %s,0 a%s,%s 0 1,0 %s,0 Z" % (f(cx - rx), f(cy), f(rx), f(ry), f(2 * rx), f(rx), f(ry), f(-2 * rx))


def cord():
    return band(-8.2, -6.0, 4.9, 4.9, 1)


def katana_parts():
    """(path, fill, stroke) in drawing order."""
    return [
        (saya(), SAYA, None),
        (saya_edge(), None, (SAYA_EDGE, 0.5)),
        (cord(), CORD, None),
        (kashira(), TSUBA, None),
        (tsuka(), SAYA, None),
        (wrap_diamonds(), WRAP, None),
        (tsuba(), TSUBA, None),
    ]


def to_grid(x, y):
    a = math.radians(ANGLE)
    return (KT[0] + x * math.cos(a) - y * math.sin(a), KT[1] + x * math.sin(a) + y * math.cos(a))


def mono_katana():
    """The monochrome katana, pre-rotated onto the grid: one band (kashira to kojiri) and the tsuba's two ends,
    none overlapping, so one evenodd path with the crescent cuts the katana out of the moon."""
    def poly(pts):
        g = [to_grid(x, y) for x, y in pts]
        return "M" + " L".join("%s,%s" % (f(x), f(y)) for x, y in g) + " Z"
    top, bot = [], []
    n = 24
    for i in range(n + 1):
        x = -32.6 + (28.0 + 32.6) * i / n
        w = 4.4 if x < -10.5 else 4.4 + (3.8 - 4.4) * (x + 10.5) / 38.5
        top.append((x, sori(x) - w / 2)); bot.append((x, sori(x) + w / 2))
    for k in range(1, 6):   # rounded kojiri
        t = math.pi / 2 - math.pi * k / 6
        top.append((28.0 + 1.9 * math.cos(t), sori(28.0) - 1.9 * math.sin(t)))
    band_ = poly(top + bot[::-1])
    c = sori(-12.6)
    up = poly([(-13.65, c - 2.2), (-13.4, c - 4.6), (-12.6, c - 5.0), (-11.8, c - 4.6), (-11.55, c - 2.2)])
    dn = poly([(-13.65, c + 2.2), (-13.4, c + 4.6), (-12.6, c + 5.0), (-11.8, c + 4.6), (-11.55, c + 2.2)])
    return " ".join([band_, up, dn])


def katana_outline():
    """One silhouette for the monochrome layer (kashira to kojiri, tsuba included)."""
    return " ".join([saya(), kashira(), tsuka(), tsuba(), band(-12.2, -10.0, 4.4, 4.4, 1)])


CRATERS = [(46.5, 63.0, 2.6), (40.5, 55.5, 1.6), (52.0, 70.0, 1.3)]
KT = (54.0, 55.0)   # the katana's centre on the grid


# ---- SVG (preview) ----
def svg_full(size=108, mask=None):
    body = []
    body.append('<path d="%s" fill="%s"/>' % (crescent(), MOON))
    for cx, cy, r in CRATERS:
        body.append('<path d="%s" fill="%s"/>' % (circle(cx, cy, r), MOON_SHADE))
    body.append('<path d="%s" fill="%s" fill-rule="evenodd"/>' % (ring(31.6, 30.4), RING))
    k = ['<g transform="translate(%s %s) rotate(%s)">' % (f(KT[0]), f(KT[1]), ANGLE)]
    for d, fill, stroke in katana_parts():
        if stroke:
            k.append('<path d="%s" fill="none" stroke="%s" stroke-width="%s" stroke-linecap="round"/>' % (d, stroke[0], stroke[1]))
        else:
            k.append('<path d="%s" fill="%s"/>' % (d, fill))
    k.append("</g>")
    body += k
    return body


def svg_mono():
    return ['<path d="%s" fill="#000" fill-rule="evenodd"/>' % (ring(31.6, 30.4)),
            '<g fill="#000" fill-rule="evenodd"><path d="%s %s"/></g>' % (crescent(), "")]


# ---- Android vector drawables ----
VEC = '<vector xmlns:android="http://schemas.android.com/apk/res/android"\n    android:width="108dp" android:height="108dp"\n    android:viewportWidth="108" android:viewportHeight="108">\n%s</vector>\n'


def apath(d, fill=None, stroke=None, evenodd=False):
    a = '    <path android:pathData="%s"' % d
    if fill:
        a += ' android:fillColor="%s"' % fill
    if stroke:
        a += ' android:strokeColor="%s" android:strokeWidth="%s" android:strokeLineCap="round"' % (stroke[0], f(stroke[1]))
    if evenodd:
        a += ' android:fillType="evenOdd"'
    return a + "/>\n"


def android_fg():
    s = apath(crescent(), MOON)
    for cx, cy, r in CRATERS:
        s += apath(circle(cx, cy, r), MOON_SHADE)
    s += apath(ring(31.6, 30.4), RING, evenodd=True)
    s += '    <group android:translateX="%s" android:translateY="%s" android:rotation="%s">\n' % (f(KT[0]), f(KT[1]), ANGLE)
    for d, fill, stroke in katana_parts():
        s += "    " + apath(d, fill, stroke)
    s += "    </group>\n"
    return VEC % s


def android_bg():
    return VEC % apath("M0,0 H108 V108 H0 Z", BG)


def android_mono():
    # ring; crescent; the katana cut out of the moon where it crosses it (two evenodd layers)
    s = apath(ring(31.6, 30.4), "#FFFFFFFF", evenodd=True)
    s += apath(crescent() + " " + mono_katana(), "#FFFFFFFF", evenodd=True)
    return VEC % s


ADAPTIVE = '<?xml version="1.0" encoding="utf-8"?>\n<adaptive-icon xmlns:android="http://schemas.android.com/apk/res/android">\n    <background android:drawable="@drawable/sek_ic_bg"/>\n    <foreground android:drawable="@drawable/sek_ic_fg"/>\n    <monochrome android:drawable="@drawable/sek_ic_mono"/>\n</adaptive-icon>\n'


def svg_doc(inner, bg=True):
    head = '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 108 108">'
    b = '<rect width="108" height="108" fill="%s"/>' % BG if bg else ""
    return head + b + "".join(inner) + "</svg>"


def svg_mono_doc(fg, bg):
    """The themed (monochrome) look: the launcher tints the layer's alpha; the katana is cut out of the moon."""
    return ('<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 108 108"><rect width="108" height="108" fill="%s"/>'
            '<path d="%s" fill="%s" fill-rule="evenodd"/><path d="%s %s" fill="%s" fill-rule="evenodd"/></svg>'
            % (bg, ring(31.6, 30.4), fg, crescent(), mono_katana(), fg))


def main():
    out = sys.argv[1]
    for d in ("res/drawable", "res/mipmap-anydpi-v26", "preview"):
        os.makedirs(os.path.join(out, d), exist_ok=True)
    w = lambda p, s: open(os.path.join(out, p), "w", encoding="utf-8", newline="\n").write(s)
    w("res/drawable/sek_ic_fg.xml", android_fg())
    w("res/drawable/sek_ic_bg.xml", android_bg())
    w("res/drawable/sek_ic_mono.xml", android_mono())
    w("res/mipmap-anydpi-v26/ic_launcher.xml", ADAPTIVE)
    w("res/mipmap-anydpi-v26/ic_launcher_round.xml", ADAPTIVE)
    full = svg_doc(svg_full())
    w("preview/icon_full.svg", full)
    mono_light = svg_mono_doc("#3E4A3A", "#DCE6D6")   # a Material You light theme example
    mono_dark = svg_mono_doc("#CFE0C8", "#2A3328")
    w("preview/icon_mono.svg", mono_light)
    # the sheet: the 72 dp visible part (inset 18 of 108) in each mask, at launcher sizes
    def tile(svg, px, mask):
        radius = {"circle": "50%", "squircle": "30%", "rounded": "18%"}[mask]
        sc = px * 108 / 72
        return ('<div class="t" style="width:%dpx;height:%dpx;border-radius:%s"><div style="width:%dpx;height:%dpx;margin:%dpx">%s</div></div>'
                % (px, px, radius, sc, sc, -(sc - px) / 2, svg))
    rows = []
    for label, svg in (("Full colour", full), ("Themed icons (monochrome layer), light", mono_light), ("Themed icons, dark", mono_dark)):
        cells = []
        for mask in ("circle", "squircle", "rounded"):
            for px in (48, 64, 96, 144):
                cells.append(tile(svg, px, mask))
        rows.append('<h2>%s</h2><div class="row">%s</div>' % (label, "".join(cells)))
    big = '<div class="row">%s%s%s</div>' % (tile(full, 320, "circle"), tile(full, 320, "squircle"),
                                              '<div class="t" style="width:320px;height:320px">%s</div>' % full)
    html = ("<!doctype html><html><head><meta charset='utf-8'><style>body{margin:0;padding:24px;font:15px sans-serif;"
            "background:linear-gradient(135deg,#5b6f8a,#c7a57a);color:#fff}h1{font-size:20px;margin:0 0 6px}"
            "h2{font-size:15px;margin:18px 0 8px}.row{display:flex;gap:18px;align-items:center;flex-wrap:wrap}"
            ".t{overflow:hidden;box-shadow:0 2px 6px rgba(0,0,0,.35)}.t svg{width:100%%;height:100%%;display:block}"
            "p{margin:0}</style></head><body><h1>Sekiro Recomp: neutral launcher icon (public builds)</h1>"
            "<p>Our own vector art: sheathed katana across a crescent moon, rust ring. No FromSoftware art, logo or wordmark. "
            "Masks: circle, squircle, rounded square at 48 / 64 / 96 / 144 px (a phone shows ~120-150 px).</p>"
            "%s<h2>Large: circle, squircle, full 108 dp layer (the outer band is cut by every mask)</h2>%s</body></html>") % ("".join(rows), big)
    w("preview/preview.html", html)
    print("icon: wrote", out)


if __name__ == "__main__":
    main()
