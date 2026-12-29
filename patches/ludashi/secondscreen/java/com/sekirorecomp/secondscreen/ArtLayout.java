package com.sekirorecomp.secondscreen;

import java.nio.charset.StandardCharsets;
import java.util.HashMap;
import java.util.Map;
import java.util.regex.Matcher;
import java.util.regex.Pattern;

/**
 * Sekiro port: the game's sprite layouts (menu/hi/01_common.sblytbnd: XML TextureAtlas files in a BND4, stored
 * uncompressed), name -> atlas texture + rectangle. Plain Java, shared with the desk tool.
 */
final class ArtLayout {
    static final class Sprite { String atlas; int x, y, w, h; }

    final Map<String, Sprite> sprites = new HashMap<>();

    ArtLayout(byte[] bnd) {
        String s = new String(bnd, StandardCharsets.UTF_8);
        Matcher a = Pattern.compile("<TextureAtlas imagePath=\"([^\"]+)\\.png\">(.*?)</TextureAtlas>", Pattern.DOTALL).matcher(s);
        Pattern sub = Pattern.compile("name=\"([^\"]+?)(?:\\.png)?\" x=\"(\\d+)\" y=\"(\\d+)\" width=\"(\\d+)\" height=\"(\\d+)\"");
        while (a.find()) {
            Matcher m = sub.matcher(a.group(2));
            while (m.find()) {
                Sprite p = new Sprite();
                p.atlas = a.group(1);
                p.x = Integer.parseInt(m.group(2)); p.y = Integer.parseInt(m.group(3));
                p.w = Integer.parseInt(m.group(4)); p.h = Integer.parseInt(m.group(5));
                sprites.put(m.group(1), p);
            }
        }
    }

    /** ARGB pixels of a named sprite, or null. */
    int[] pixels(ArtTpf tpf, String name) throws java.io.IOException {
        Sprite p = sprites.get(name);
        return p == null ? null : tpf.pixels(p.atlas, p.x, p.y, p.w, p.h);
    }
}
