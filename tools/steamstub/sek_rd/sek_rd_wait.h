/* we (2026-12-26): the wait for one asynchronous read, with a limit. Shared by the phone library (sek_rd_ec.c) and the WSL test (test/sek_rd_wait_test.c); the includer brings RSYS(getevents number is its own) and RD_KEEP, RD_LOST.
 * The limit counts whole seconds in which nothing at all came back (io_getevents with a timeout of one second), not a clock: a phone that slept or a game that was stopped in between is not taken for a dead storage.
 * RD_LOST: the read may still be under way and write into its buffer later, so the caller must never use that buffer again. */
#ifndef SEK_RD_WAIT_H
#define SEK_RD_WAIT_H
#include <stdint.h>
#define RD_WAIT_S 5
struct event_ { uint64_t data, obj; int64_t res, res2; };
static int64_t rd_res[RD_KEEP]; static volatile char rd_on[RD_KEEP];
static long rd_wait_slot(uint64_t ctx, int s)
{
    struct event_ e[RD_KEEP]; int64_t r, i; int silent = 0, broken = 0;
    while (rd_on[s]) {
        int64_t one[2] = { 1, 0 };   /* struct timespec */
        r = RSYS_GETEVENTS(ctx, 1, RD_KEEP, e, one);
        if (r > 0) { for (i = 0; i < r; i++) if (e[i].data < RD_KEEP) { rd_res[e[i].data] = e[i].res; rd_on[e[i].data] = 0; } continue; }
        if (r == 0) { if (++silent >= RD_WAIT_S) return RD_LOST; continue; }
        if (r != -4 /* EINTR */ || ++broken >= 200) return RD_LOST;
    }
    return (long)rd_res[s];
}
#endif
