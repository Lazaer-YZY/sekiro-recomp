/* 2026-12-27: ring_wait_ms, the clock behind the longer countdown of the stored shadow rings (sek_engine_geo.c; test/ringwait_test.c runs this file by itself).
 *
 * The game counts frames: one byte a ring, set when the map changes, one less each frame, the ring is thrown away and drawn anew at 0. A wait in frames is
 * one second at one frame rate only (30 frames are 1.5 s at 20 fps), so the countdown starts long and is ended here by time. Called once a frame, just before the game
 * takes one off: a ring whose wait would otherwise outlast the limit is set to 1, so this frame ends it. That follows the cap, a change of the cap in the Menu, and a game
 * that runs below its cap.
 *
 * The rings end in the game's own order, 0, 1, 2 and then 3 (0, 1, 2 and 6 frames apart), so that their draws do not fall into one frame; the LAST one is within the limit.
 * Each ring has its own clock: a new change may start ring 0 again while ring 3 still counts. A wait begins, at the latest, at the frame before the one that first sees it: that time
 * is taken, so a wait is never longer than counted. The game's own short countdowns (5, 6, 7, 11 frames, other causes) are left alone. */
#ifndef SEK_RINGWAIT_H
#define SEK_RINGWAIT_H
#include <stdint.h>
#define RINGS 4
static const unsigned char RW_SHIP[RINGS] = { 5, 6, 7, 11 }, RW_START[RINGS] = { 121, 122, 123, 127 };   /* the game's numbers; ours (the frame count ends a wait only above 120 fps) */
static const unsigned char RW_LEAD[RINGS] = { 6, 5, 4, 0 };                                              /* frames a ring ends before the last one */
struct ringwait {
    int64_t limit, last;                 /* us; the frame before */
    int64_t t0[RINGS]; int n[RINGS];     /* a wait's start and the frames since; n = 0: none */
    int64_t longest; uint32_t waits;     /* over all rings, for the log */
};
static void rw_frame(struct ringwait *w, unsigned char *c, int64_t now)   /* c = the four countdowns */
{
    int i; int64_t el;
    if (!w->last) w->last = now - 100000;   /* the first frame of all: a wait it already sees is taken as 0.1 s old */
    for (i = 0; i < RINGS; i++) {
        if (w->n[i]) w->n[i]++;
        else if (c[i] > RW_SHIP[i]) { w->n[i] = 1; w->t0[i] = w->last; }
        if (!w->n[i]) continue;
        el = now - w->t0[i];
        if (c[i] > 1 && el + (RW_LEAD[i] + 1) * (el / w->n[i]) > w->limit) c[i] = 1;   /* one frame later would be too late for the last ring */
        if (c[i] <= 1) { w->n[i] = 0; w->waits++; if (el > w->longest) w->longest = el; }
    }
    w->last = now;
}
#endif
