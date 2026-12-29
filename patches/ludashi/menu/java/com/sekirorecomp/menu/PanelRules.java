package com.sekirorecomp.menu;

/**
 * The 120 Hz guard's rules (our design, our notes, 2026-12-24), as plain Java: events and a
 * clock in, "name 60" / "ask 120" / files / log lines out. PanelRate is the Android layer (window mode, display, lifecycle).
 * Goal: the panel is at 120 Hz only while the player plays with the screen on, and has gone back to 60 before it is switched off.
 * Off (no switch file): the app names no mode at all, as before the guard.
 */
final class PanelRules {
    interface Out {
        void ask120(String why);
        void name60(String why);
        void log(String line);
        void writeAsked();   // files/sek/panel120_asked with this boot's id, before asking for 120
        void clearAsked();   // once 60 is confirmed
        void writeBad();     // files/sek/panel120_bad: no ask in this or a later start until the option is switched on anew
    }

    static final long STEADY_MS = 4000;          // every condition held without a break this long before an ask
    static final long AFTER_PICTURE_MS = 2000;   // and the game's first picture at least this long ago
    static final long CONFIRM_120_MS = 3000;     // 120 must be active this soon after the ask, else refused
    static final long CONFIRM_60_MS = 1000;      // 60 must be active this soon after naming it, else bad
    static final long START_60_MS = 5000;        // at the app's start (a busy launch on a phone standing at 120: our review)
    static final long STEADY_60_MS = 1000;       // 60 counts as confirmed only after this long read without a break (a drop
                                                 // during the switch to 120 still reads 60 for a moment: our review)

    private final Out out;
    // inputs
    private boolean enabled, offers120, resumed, screenOn, ended;
    private int cap;
    private long pictureAt = -1;
    private int activeHz;                        // 0: not known yet
    // state
    private boolean asked, got120, waiting60, refused, bad;
    private long since = -1, askAt, dropAt, deadline60, lowSince = -1;

    PanelRules(Out out) { this.out = out; }

    /** At the launch. switchOn: the option (files/sek/panel120 in test builds); badFile: files/sek/panel120_bad exists;
     *  askedBoot: the boot id found in files/sek/panel120_asked (null: none); boot: this boot's id; cap: the frame cap in
     *  effect; offers120: the display has a 120 Hz mode at its present size. */
    void start(long now, boolean switchOn, boolean badFile, String askedBoot, String boot, int cap, boolean offers120) {
        this.cap = cap; this.offers120 = offers120;
        if (!switchOn) return;   // off: no mode named, as before
        enabled = true;
        if (askedBoot != null && !askedBoot.equals(boot)) {
            out.log("bad: the phone was restarted while the app held 120 Hz: off until the option is switched on anew");
            out.writeBad(); bad = true;
        } else if (askedBoot != null) {
            out.log("the last start ended while the app held 120 Hz (the app was killed): 60 named, checked");
        }
        if (badFile && !bad) { out.log("off: 60 was not confirmed in an earlier start (panel120_bad)"); bad = true; }
        out.log("on: cap " + cap + (offers120 ? ", the display offers 120 Hz" : ", no 120 Hz mode at this size: never asks")
            + (bad ? ", but off after a bad switch" : ""));
        name60(now, "start", START_60_MS);   // by name: the Thor's default mode is 120, so "no wish" could mean 120
    }

    // ---- events (each on the UI thread, before anything else in that callback) ----
    void resumed(long now)                 { resumed = true; update(now, "resume"); }
    void paused(long now, String why)      { resumed = false; update(now, why); }   // onPause, leave hint, picture-in-picture
    void screen(long now, boolean on, String why) { screenOn = on; update(now, why); }   // display STATE_ON and interactive
    void firstPicture(long now)            { if (pictureAt < 0) pictureAt = now; update(now, "first picture"); }
    void gameEnded(long now)               { ended = true; update(now, "game ended"); }
    void cap(long now, int c)              { cap = c; update(now, "cap " + c); }
    void destroyed(long now)               { resumed = false; ended = true; update(now, "destroy"); }

    /** The display's active refresh rate, rounded (from a DisplayListener or a poll). */
    void mode(long now, int hz) {
        boolean changed = hz != activeHz;
        activeHz = hz;
        if (hz > 61) lowSince = -1; else if (hz > 0 && lowSince < 0) lowSince = now;
        if (asked && !got120 && hz >= 119) { got120 = true; out.log("active 120 after " + (now - askAt) + " ms"); }
        // above 60 while nothing is asked and nothing awaited (120 arriving after a drop or a refusal): name 60 again
        if (enabled && !bad && !asked && !waiting60 && hz > 61) {
            out.log("unexpected " + hz + " Hz while 60 is named: 60 named again");
            name60(now, "unexpected " + hz + " Hz", CONFIRM_60_MS);
        }
        check60(now);
        if (changed) update(now, "mode " + hz);
    }

    /** The clock: the read-back deadlines and the steady wait. */
    void tick(long now) {
        if (asked && !got120 && now - askAt >= CONFIRM_120_MS) {
            refused = true;
            out.log("refused: still at " + activeHz + " Hz " + (now - askAt) + " ms after asking for 120: 60 for this start");
            drop(now, "refused");
        }
        check60(now);
        if (waiting60 && now - dropAt >= deadline60 && activeHz > 61) {
            waiting60 = false; bad = true;
            out.log("bad: still at " + activeHz + " Hz " + (now - dropAt) + " ms after naming 60: off in this and later starts");
            out.writeBad();
        }
        update(now, "tick");
    }

    // ---- for the tests and the log ----
    boolean asked()   { return asked; }
    boolean bad()     { return bad; }
    boolean refused() { return refused; }
    boolean waiting60() { return waiting60; }

    private boolean eligible() {
        return enabled && !bad && !refused && !ended && cap == 40 && offers120 && resumed && screenOn && pictureAt >= 0;
    }

    private void update(long now, String why) {
        if (!eligible()) {
            since = -1;
            if (asked) drop(now, why);
            return;
        }
        if (since < 0) since = now;
        if (!asked && !waiting60 && now - since >= STEADY_MS && now - pictureAt >= AFTER_PICTURE_MS) {
            out.writeAsked();
            asked = true; got120 = false; askAt = now;
            out.log("ask 120 (cap 40, playing, screen on " + (now - since) + " ms)");
            out.ask120("playing");
        }
    }

    private void drop(long now, String why) {
        asked = false; got120 = false;
        out.log("drop (" + why + ")");
        name60(now, why, CONFIRM_60_MS);
    }

    private void name60(long now, String why, long deadline) {
        out.name60(why);
        waiting60 = true; dropAt = now; deadline60 = deadline;
        check60(now);
    }

    /** 60 confirmed once it has been read without a break for STEADY_60_MS since the wish. */
    private void check60(long now) {
        if (!waiting60 || lowSince < 0) return;
        long from = Math.max(lowSince, dropAt);
        if (now - from < STEADY_60_MS) return;
        waiting60 = false;
        long after = from - dropAt;
        out.log("active 60 after " + after + " ms" + (after > CONFIRM_60_MS ? " (late)" : "") + ", screen " + (screenOn ? "on" : "off"));
        out.clearAsked();
    }
}
