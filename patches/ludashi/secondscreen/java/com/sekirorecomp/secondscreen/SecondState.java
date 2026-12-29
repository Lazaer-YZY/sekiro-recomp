package com.sekirorecomp.secondscreen;

import java.io.File;
import java.io.RandomAccessFile;
import java.nio.charset.StandardCharsets;
import java.util.HashMap;
import java.util.Map;

/**
 * Sekiro port: the values the Steam stub's reader publishes (tools/steamstub/sek_second.c), read from its state
 * file. Record: "SEK2 <seq> <tick>\n<key=value;...>\n<seq>\n" padded with spaces; accepted only when both seqs agree (a read
 * that crossed a write is retried at the next poll). Unknown keys are ignored and missing ones keep -1, so the reader can
 * grow without breaking the view.
 */
final class SecondState {
    /** A demo line for layout checks (files/second_demo, or SEK_SECOND_DEMO in the container's environment). */
    static final String DEMO = "w=1;p=1;ps=1;hp=612;hpmax=720;post=190;postmax=270;sen=1834;xp=4062;sp=2;em=17;"
            + "rv=1;rm=2;rt=1;rc=35;xn=6886;q=3000:9,3400:3,3220:5,3440:3,3980:1,,,,,;qs=0;a=,71200,76100;as=2;ca=5100;nj=2110;";

    boolean world, player;
    int serial = -1;
    int hp = -1, hpMax = -1, post = -1, postMax = -1, sen = -1, xp = -1, sp = -1, emblems = -1, quickSel = -1;
    int[] quickId = new int[0], quickQty = new int[0];
    /** Resurrection: left, the most, and the extra one (0 / 1); -1 = the reader does not say. */
    int revive = -1, reviveMax = -1, reviveExtra = -1;
    /** 0-100: how far a used resurrection is charged again (by kills). */
    int reviveCharge = 0;
    /** The experience that gives the next skill point. */
    int xpNext = -1;
    /** Prosthetic tools per slot (EquipParamWeapon ids, -1 = empty) and the one in use. */
    int[] toolId = new int[0];
    int toolSel = -1;
    /** The combat art in use (EquipParamWeapon id) and the ninjutsu (goods id); 0 = none, -1 = the reader does not say. */
    int combatArt = -1, ninjutsu = -1;
    long seq = -1;
    /** Time (elapsedRealtime) the file last changed; 0 = never read. */
    long changedAt;
    String line = "";
    /** The line without what is drawn in the view's top strip (vitality, posture, resurrections). */
    String below = "";
    /** The line without the four values that move in play (vitality, posture): what the view keeps as a ready picture. */
    String still = "";

    /** What the view shows, without the sequence number: equal signatures need no redraw. */
    String signature() { return line; }

    private static final String TOP = ",hp,hpmax,post,postmax,rv,rm,rt,rc,";

    static SecondState parse(String body) {
        SecondState s = new SecondState();
        s.line = body;
        Map<String, String> kv = new HashMap<>();
        StringBuilder rest = new StringBuilder(), quiet = new StringBuilder();
        for (String part : body.split(";")) {
            int eq = part.indexOf('=');
            if (eq <= 0) continue;
            String k = part.substring(0, eq).trim();
            kv.put(k, part.substring(eq + 1).trim());
            if (!TOP.contains("," + k + ",")) rest.append(part).append(';');
            if (!k.equals("hp") && !k.equals("post")) quiet.append(part).append(';');
        }
        s.below = rest.toString(); s.still = quiet.toString();
        s.world = "1".equals(kv.get("w"));
        s.player = "1".equals(kv.get("p"));
        s.serial = num(kv.get("ps"));
        s.hp = num(kv.get("hp")); s.hpMax = num(kv.get("hpmax"));
        s.post = num(kv.get("post")); s.postMax = num(kv.get("postmax"));
        s.sen = num(kv.get("sen")); s.xp = num(kv.get("xp")); s.sp = num(kv.get("sp"));
        s.emblems = num(kv.get("em")); s.quickSel = num(kv.get("qs"));
        s.revive = num(kv.get("rv")); s.reviveMax = num(kv.get("rm")); s.reviveExtra = num(kv.get("rt"));
        s.reviveCharge = Math.max(0, num(kv.get("rc")));
        s.combatArt = num(kv.get("ca")); s.ninjutsu = num(kv.get("nj"));
        s.xpNext = num(kv.get("xn")); s.toolSel = num(kv.get("as"));
        String a = kv.get("a");
        if (a != null) {
            String[] slots = a.split(",", -1);
            s.toolId = new int[slots.length];
            for (int i = 0; i < slots.length; i++) s.toolId[i] = num(slots[i]);
        }
        String q = kv.get("q");
        if (q != null) {
            String[] slots = q.split(",", -1);
            s.quickId = new int[slots.length]; s.quickQty = new int[slots.length];
            for (int i = 0; i < slots.length; i++) {
                int c = slots[i].indexOf(':');
                s.quickId[i] = c > 0 ? num(slots[i].substring(0, c)) : -1;
                s.quickQty[i] = c > 0 ? num(slots[i].substring(c + 1)) : -1;
            }
        }
        return s;
    }

    static int num(String v) {
        if (v == null || v.isEmpty()) return -1;
        try { return Integer.parseInt(v); } catch (NumberFormatException e) { return -1; }
    }

    /** Reads the state file; null when it is missing, torn or not a record. */
    static String readBody(File f, long[] seqOut) {
        byte[] b = new byte[1024];
        int n;
        try (RandomAccessFile r = new RandomAccessFile(f, "r")) {
            n = r.read(b);
        } catch (Exception e) {
            return null;
        }
        if (n < 8) return null;
        String t = new String(b, 0, n, StandardCharsets.UTF_8);
        String[] lines = t.split("\n");
        if (lines.length < 3 || !lines[0].startsWith("SEK2 ")) return null;
        String[] head = lines[0].split(" ");
        if (head.length < 2 || !head[1].equals(lines[2].trim())) return null;
        try { seqOut[0] = Long.parseLong(head[1]); } catch (NumberFormatException e) { return null; }
        return lines[1];
    }
}
