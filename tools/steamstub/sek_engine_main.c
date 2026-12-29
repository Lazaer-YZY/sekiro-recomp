/*
 * the game's frame schedule (the FD4 task executor), built into the Steam stub (x86-64 Windows, no C runtime).
 * Map and evidence: our notes. Patterns: patterns_engine_main.txt (one match each, or the key stays off, logged).
 *
 * The engine runs a frame as a table of ~106 phases x 6 lanes (lane 0 = the main thread, 1-5 = its FD4 job workers); each cell is
 * {task group, mode}; a phase ends when every lane named in it has arrived (a barrier).
 *
 * steam_stub.ini, [engine] section (read by sek_main_install, called from sek_engine_init):
 *   mt_census=0     logging only: N > 0 logs every N s (minimum 5), per phase: main's own work, main's wait for the workers, the
 *                   workers' work and how late they start, and tasks a frame; plus the wait at the schedule's end. Lines
 *                   "engine: mt:". Changes no behaviour; never on in a release default.
 *   mt_detail=0     (with mt_census) 1: also times the characters' behaviour tasks and every event script test (thousands a frame).
 *   mt_late=0       logging only: N > 0 names what main waited for in every frame of N ms or more (from one end of the schedule to the next), on the
 *                   frame log's clock. Turns mt_census on (20 s). Runs beside w1_long. One line a frame, then one for each wait of 1 ms or more at the
 *                   end of a phase (8 at most):
 *                   "engine: mt: late frame t=<start us> us=<length> outside=<before the schedule> work=<main's own> wait=<for workers> end=<for the
 *                   workers to leave> oodle= read= longest=<phase>:<us>,<phase>:<us>"
 *                   "engine: mt: late wait t= us= phase= main=<group>/<mode> last=<lane, - = none> tid= cell=<its group>/<mode> began=<us after the phase's
 *                   start> ran=<us> work=<us> lock=<us> tail=<us> mine=<us> again=<us> oodle= read="
 *                   us = work + lock + tail: until the last worker was done; until it had reported so (the schedule's lock); until main saw the next
 *                   phase. mine: main's own first report, which needs the lock too. again: main goes round until the phase changes; its work
 *                   in later rounds (in the frame's work=, not in us; one poll each is in it). oodle, read: busy thread-us meanwhile (sek_io_busy, needs io_log).
 *   mt_prio=0       2: main at THREAD_PRIORITY_HIGHEST, as the game itself does on 10 and more processors (rva 0x11e437a: the CPU count from cpuid against 10); 1 = above normal. With 8 the game leaves
 *                   main at normal and its ~15 job and pool threads one step above it. Wine makes real priorities of these (Thor: main and the workers nice -2, highest -5), and main
 *                   waits ~13 % of a fight for a core (our notes).
 *   mt_check=0      test only, logging: 1 checks every task as it runs: does its lane hold its group in this phase, is the phase still the same when it is
 *                   done, does any lane still run a task of another phase; and compares each frame's tasks, group by group (in order for a lane's own
 *                   group), with the frame before. Turns mt_census on (10 s). Lines "engine: mt: check".
 *   mt_alt=0        (with mt_fast) test only: 1 = two frames by the game's loop, two by ours, and so on: mt_check then compares the loops within one run.
 *   mt_fast=0       (2: also with fewer than 6 CPUs, where 1 stays off and says so) 1: the lane loop is ours (fast_lane below). Same table, same phases and barriers, same tasks through the same queues,
 *                   on the same lanes' threads. What goes: the lock around every poll (six threads fight for it), the wake-up of
 *                   workers that have nothing to run, main's wait for workers that wake too late to find any work, and main's
 *                   spin at the end until the woken workers have left. Main reads the table's row and looks the groups up at every phase, as
 *                   the engine does, and decides once a frame for all lanes: a table with a mode it does not know, or a last phase
 *                   that is set, sends that frame to the game's own loop (logged).
 *                   Memory ordering: a hand-over between lanes is a locked write of slot.st on one side and a locked operation on it on
 *                   the other. This file must be translated with x86 ordering on (as the stub is today).
 *   mt_help=2       (with mt_fast) helper lanes in a phase that has them (0-5). The game sends 5, which fight main for the queue's lock.
 *   mt_grain=40     (with mt_fast) microseconds of work a shared queue must usually hold for each worker that is woken for it.
 *   mt_batch=4      (with mt_fast) most tasks a lane takes from a shared queue at once (1-16; the game takes 1). They wait for that thread if it
 *                   loses its core.
 *   mt_shake=0      (with mt_fast) test only: random delays of 0-300 us at the hand-overs, and other help / grain / batch values every frame.
 *   fx_half=0       1: the effects' update runs in every second frame with both frames' time (not proven yet: our notes). fx_off=N: ceiling test only, effects stand still for N of every 2N seconds.
 *   mt_outer=0      1 with mt_census (logging only): the frame timer and the window messages on main timed by call site, outside and inside the schedule.
 *   mt_pump=0       N > 1: the frame's window message pump looks for messages only every Nth frame (at least every 50 ms). Pads do not
 *                   use window messages; keyboard and mouse messages may come up to 50 ms later, and a tap shorter than that can be missed
 *                   by code that polls the key state. 1: skips nothing; with mt_census, logs which messages come.
 *   mt_level0=1     the HUD and menu code asks Scaleform for "_level0" (the movie's root) many times a frame, and each time every loaded
 *                   ActionScript class file is searched for a class of that name first, which never exists. The search is run in full once
 *                   for each movie and class list, and every 64th time as a check; the others are skipped. Exact. If it ever finds
 *                   something, the lever turns itself off.
 *   mt_uiwait=0     1: a fix for a fault of the game itself, on its own. In its draw step (phase 100) the game starts its menu job (the step of all Scaleform movies, on a job thread) and waits for it only on the way to drawing.
 *                   After a frame it does not draw, the job still runs while main works on the same movies in the next frame (HUD step, loads): both are then in Scaleform's class search at once (a crash on the PC, 2026-12-27:
 *                   our notes). And the job's fence is used again with its event still set, so the next drawn frame's wait returns at once. With 1 the draw step ends as in a drawn frame: when nobody has
 *                   waited, main does what the game does there (its lock, its wait, let go of the fence), at most 2 s. 2: only counts such frames, for tests.
 *   mt_textlock_ms=2000  the longest wait for mt_textlock's lock, on either side; then that thread goes on without it (0: no limit, tests only). sek_textlock.h
 *   mt_textlock=0   1: a fix for a fault of the game itself, on its own (needs none of the keys above). Scaleform's clean-up of old texts walks a list on
 *                   the graphics thread under a lock; main takes texts out of the same list without it (every quit to the title, and whenever a text
 *                   changes), and now and then the clean-up walks into a text that is gone: a crash. With the fix, everything that changes the list takes
 *                   the clean-up's own lock. Lines "engine: mt_textlock:" say how often a thread had to wait for it (the 1st, 10th, 100th, ... time).
 * Off (absent or 0): nothing is patched, no thread, no memory.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <tlhelp32.h>
#include <stdint.h>
#include "sek_engine.h"
#if defined(__has_include)
#if __has_include("patterns_engine_main_gen.h")
#include "patterns_engine_main_gen.h"
#define SEK_MAIN_PATTERNS 1
#endif
#endif

#ifdef SEK_MAIN_PATTERNS
#define MPAT_LEN(p) ((int)(sizeof(p) / sizeof((p)[0])))
static const struct sek_host *m_host;
static void mlog(const char *s) { m_host->log(s); }
static char *m_cat(char *d, const char *s) { while (*s) *d++ = *s++; *d = 0; return d; }
static char *m_dec(char *d, uint64_t v) { char t[24]; int n = 0; do { t[n++] = (char)('0' + v % 10); v /= 10; } while (v); while (n) *d++ = t[--n]; *d = 0; return d; }

#define LANES 6
#define PHASES 128
/* the schedule object: +8 int phase count; +10h int table[count][6][2] = {group, mode}; +18h int phase; +1Ch int state */
struct sched { void *vt; int count, pad; int *table; int phase, state; };

/* ---- census ---- */
static struct {
    uint64_t start;                 /* sum of nothing; the phase's start this frame (first lane to see it) */
    uint64_t work0, wait0;          /* main: ticks from seeing the phase to arriving, and from arriving to the next phase */
    uint64_t workw, late;           /* workers: the same work, summed; how long after the phase's start they saw it */
    uint64_t again;                 /* the part of work0 after main's first report */
    uint32_t nlate, tasks, seen;
} g_ph[PHASES];
static volatile uint64_t g_enter[LANES];
static volatile int g_cur[LANES];
static uint64_t g_arr0;             /* main's arrival in the current phase (0 = it had nothing to arrive for) */
/* The game's loop: main goes round (its group's tasks, report, poll) until the phase changes. A later round that ran tasks is main's work, not waiting. */
static uint64_t g_again, g_arrout; static uint32_t g_arrn; static uint32_t lane0_now(void);
static uint64_t g_leave_t; static uint32_t g_frames;
static uint64_t g_t0; static LARGE_INTEGER g_q0, g_qf; static int g_secs;
static unsigned char **g_count;     /* -> per-lane counters of tasks run */
static uint32_t g_ctasks;
static DWORD g_tid[LANES]; static uint32_t g_ltasks[LANES];   /* which thread runs each lane; tasks by lane at the last report */
static uint64_t g_first, g_prev_leave_end, g_outside;

static volatile LONG l0_calls, l0_run, l0_other;   /* mt_level0, for the census */
static uint32_t f_inv, f_cancel, f_late, f_frames, f_other, f_again, f_againw, f_missed, f_rows, f_orig_frames;   /* mt_fast counters; main only */
static unsigned char *g_map;                                    /* the task groups by id, for the census of tasks left in their queues */
static struct { uint32_t frames, tasks; } g_leftp[PHASES], g_lefte[256];   /* main's own group when its phase ended; every group at the frame's end */
static struct { UINT msg; uint32_t n; } g_msg[32]; static uint32_t g_pump_calls, g_pump_looked;
static uint64_t tsc(void) { return __builtin_ia32_rdtsc(); }

static uint32_t lane0_now(void) { unsigned char *c = g_count ? *g_count : NULL; return c ? *(volatile uint32_t *)(c + 0x44) : 0; }
static void g_close(int o, uint64_t t)   /* main leaves phase o */
{
    if (g_arr0) { g_ph[o].work0 += g_arr0 - g_enter[0] + g_again; g_ph[o].wait0 += t - g_arr0 - g_again; g_ph[o].again += g_again; } else g_ph[o].wait0 += t - g_enter[0];
}

/* ---- mt_late ---- */
uint64_t sek_io_busy(int which, uint64_t now, int *in_flight);   /* sek_engine_stutter.c */
static uint64_t l_min;                                                              /* us; 0 = off */
static struct { volatile uint64_t en, ar, out; } l_t[PHASES][LANES];                /* this frame: a lane sees the phase, is done, has reported it */
static struct { uint64_t end, o0, r0, o1, r1, again, mine; } l_p[PHASES];                        /* main leaves it; Oodle / read busy us at main's arrival and at the end */
static DWORD l_tid[LANES]; static uint64_t l_bt, l_bus, l_pt, l_pus, l_tpms, l_prev, l_fo, l_fr; static uint32_t l_lines;
static uint64_t l_qus(void) { LARGE_INTEGER q; QueryPerformanceCounter(&q); return (uint64_t)(q.QuadPart / g_qf.QuadPart) * 1000000u + (uint64_t)(q.QuadPart % g_qf.QuadPart) * 1000000u / (uint64_t)g_qf.QuadPart; }
static uint64_t l_us(uint64_t t) { return l_tpms ? (uint64_t)((int64_t)l_pus + (int64_t)(t - l_pt) * 1000 / (int64_t)l_tpms) : 0; }   /* ticks -> the frame log's us */
static uint64_t l_d(uint64_t a, uint64_t b) { return b > a && l_tpms ? (b - a) * 1000 / l_tpms : 0; }
static void l_enter(int lane, int p, uint64_t t) { if (!l_t[p][lane].en) l_t[p][lane].en = t; l_tid[lane] = GetCurrentThreadId(); }
static void l_busy(uint64_t t, uint64_t *o, uint64_t *r) { uint64_t u = l_us(t); *o = u ? sek_io_busy(0, u, NULL) : 0; *r = u ? sek_io_busy(1, u, NULL) : 0; }
static void l_main_arrives(int p, uint64_t t) { l_t[p][0].ar = t; l_busy(t, &l_p[p].o0, &l_p[p].r0); }
static void l_main_leaves(int p, uint64_t t, int next)
{
    if (p >= 0) { l_p[p].end = t; l_p[p].again = g_again; l_busy(t, &l_p[p].o1, &l_p[p].r1); if (next >= 0) { l_p[next].o0 = l_p[p].o1; l_p[next].r0 = l_p[p].r1; } }
    else if (next >= 0) l_busy(t, &l_p[next].o0, &l_p[next].r0);
}
static char *l_kv(char *p, const char *k, uint64_t v) { p = m_cat(p, k); return m_dec(p, v); }
static void l_frame(struct sched *s, uint64_t tl, uint64_t te)   /* main, every worker has left; tl, te: main at the schedule's end, and past its wait there */
{
    char b[420], *p; int i, l, n = s->count < PHASES ? s->count : PHASES, a = -1, c = -1; uint64_t work = 0, wait = 0, wa = 0, wc = 0, o, r, len = l_d(l_prev, te);
    l_busy(te, &o, &r);
    if (l_prev && len >= l_min && l_lines < 20000) {
        for (i = 0; i < n; i++) {
            uint64_t en = l_t[i][0].en, ar = l_t[i][0].ar ? l_t[i][0].ar : en, w;
            if (!en || !l_p[i].end) continue;
            w = l_d(en, ar); work += w; wait += l_d(ar, l_p[i].end);
            if (w > wa) { wc = wa; c = a; wa = w; a = i; } else if (w > wc) { wc = w; c = i; }
        }
        p = l_kv(b, "engine: mt: late frame t=", l_us(l_prev)); p = l_kv(p, " us=", len); p = l_kv(p, " outside=", l_d(l_prev, l_t[0][0].en)); p = l_kv(p, " work=", work); p = l_kv(p, " wait=", wait);
        p = l_kv(p, " end=", l_d(tl, te)); p = l_kv(p, " oodle=", o - l_fo); p = l_kv(p, " read=", r - l_fr); p = m_cat(p, " longest=");
        if (a >= 0) { p = m_dec(p, (uint64_t)a); p = l_kv(p, ":", wa); } if (c >= 0) { p = l_kv(p, ",", (uint64_t)c); l_kv(p, ":", wc); }
        mlog(b); l_lines++;
        for (i = 0, l = 0; i < n && l < 8; i++) {
            uint64_t en = l_t[i][0].en, ar = l_t[i][0].ar ? l_t[i][0].ar : en, e = l_p[i].end, x = ar, y; int k, last = 0, *t = s->table + i * LANES * 2;
            if (!en || !e || l_d(ar, e) < 1000) continue;
            for (k = 1; k < LANES; k++) if (l_t[i][k].ar && (!last || l_t[i][k].out > l_t[i][last].out)) last = k;   /* the last to have reported */
            if (last) { x = l_t[i][last].ar; if (x < ar) x = ar; if (x > e) x = e; }
            y = last && l_t[i][last].out > x ? l_t[i][last].out : x; if (y > e) y = e;
            p = l_kv(b, "engine: mt: late wait t=", l_us(ar)); p = l_kv(p, " us=", l_d(ar, e)); p = l_kv(p, " phase=", (uint64_t)i); p = l_kv(p, " main=", (uint64_t)(uint32_t)t[0]); p = l_kv(p, "/", (uint64_t)(uint32_t)t[1]);
            if (last) { p = l_kv(p, " last=", (uint64_t)last); p = l_kv(p, " tid=", l_tid[last]); p = l_kv(p, " cell=", (uint64_t)(uint32_t)t[last * 2]); p = l_kv(p, "/", (uint64_t)(uint32_t)t[last * 2 + 1]);
                p = l_kv(p, " began=", l_d(en, l_t[i][last].en)); p = l_kv(p, " ran=", l_d(l_t[i][last].en, l_t[i][last].ar)); }
            else p = m_cat(p, " last=- tid=0 cell=0/0 began=0 ran=0");
            p = l_kv(p, " work=", l_d(ar, x)); p = l_kv(p, " lock=", l_d(x, y)); p = l_kv(p, " tail=", l_d(y, e)); p = l_kv(p, " mine=", l_d(0, l_p[i].mine)); p = l_kv(p, " again=", l_d(0, l_p[i].again));
            p = l_kv(p, " oodle=", l_p[i].o1 - l_p[i].o0); l_kv(p, " read=", l_p[i].r1 - l_p[i].r0);
            mlog(b); l_lines++; l++;
        }
        if (l_lines >= 20000) mlog("engine: mt_late: 20000 lines: no more");
    }
    ZeroMemory((void *)l_t, sizeof l_t[0] * (size_t)n); ZeroMemory(l_p, sizeof l_p[0] * (size_t)n);
}
static void l_next(void)   /* main, after all logging: the next frame starts; both clocks together */
{
    uint64_t t = tsc(), u = l_qus();
    if (!l_bt) { l_bt = t; l_bus = u; } else if (u - l_bus > 1000000) l_tpms = (t - l_bt) * 1000 / (u - l_bus);
    l_pt = t; l_pus = u; l_prev = l_tpms ? t : 0; l_busy(t, &l_fo, &l_fr);
}

static uint32_t tasks_now(void)
{
    unsigned char *c = g_count ? *g_count : NULL; uint32_t s = 0; int i;
    if (c) for (i = 0; i < LANES; i++) s += *(volatile uint32_t *)(c + i * 0x14 + 0x44);
    return s;
}

/* the characters' behaviour tasks of phase 32: Havok's scheduler gets two a character (update, then generate) and shares them with its pool threads */
struct hb { volatile LONG64 main, other, top; volatile LONG n, nother; uint64_t tops; };
static struct hb g_hb[2]; static DWORD g_hbmain; static volatile LONG64 g_hb0, g_hb1; static uint64_t g_hbspan;
static void hb_done(struct hb *h, uint64_t t0)
{
    uint64_t t = tsc(), d = t - t0; LONG64 o; BOOL m = GetCurrentThreadId() == g_hbmain;
    InterlockedAdd64(m ? &h->main : &h->other, (LONG64)d); InterlockedIncrement(&h->n); if (!m) InterlockedIncrement(&h->nother);
    while ((o = h->top) < (LONG64)d && InterlockedCompareExchange64(&h->top, (LONG64)d, o) != o) ;
    while ((o = g_hb1) < (LONG64)t && InterlockedCompareExchange64(&g_hb1, (LONG64)t, o) != o) ;
}
typedef void (__fastcall *hbu_fn)(float, void *, void *, void *);
typedef uint64_t (__fastcall *hbg_fn)(void *, void *, void *, uint64_t, float, uint64_t);
static hbu_fn g_hbu; static hbg_fn g_hbg;
static void __fastcall on_hbu(float dt, void *a, void *b, void *c)
{ uint64_t t = tsc(); InterlockedCompareExchange64(&g_hb0, (LONG64)t, 0); g_hbu(dt, a, b, c); hb_done(&g_hb[0], t); }
static uint64_t __fastcall on_hbg(void *a, void *b, void *c, uint64_t d, float e, uint64_t f_)
{ uint64_t t = tsc(), v; InterlockedCompareExchange64(&g_hb0, (LONG64)t, 0); v = g_hbg(a, b, c, d, e, f_); hb_done(&g_hb[1], t); return v; }
static void hb_frame(void)   /* main, at the end of a frame */
{
    int i; g_hbmain = GetCurrentThreadId();
    for (i = 0; i < 2; i++) { g_hb[i].tops += (uint64_t)g_hb[i].top; g_hb[i].top = 0; }
    if (g_hb0 && g_hb1 > g_hb0) g_hbspan += (uint64_t)(g_hb1 - g_hb0);
    g_hb0 = g_hb1 = 0;
}

/* event script conditions (EMEVD): the engine runs every test of a group every frame, also once the group's answer is settled. How much is that? */
struct etest { void ***vt; struct etest *next; volatile unsigned char res, gid, p12[6]; volatile unsigned char flags, p19[7]; unsigned char mode; };   /* +0, +8, +10h, +11h, +18h, +20h */
struct egroup { void *vt; signed char id; char p9[7]; struct etest *first; };
typedef void (__fastcall *etest_fn)(struct etest *, void *, void *);
struct eclass { void *vt; uint64_t all, after; uint32_t n, nafter, nmode; };
static struct eclass g_ec[64]; static uint64_t g_ev_all, g_ev_after, g_ev_best; static uint32_t g_ev_n, g_ev_groups, g_ev_dec;
static int e_true(const struct etest *t) { unsigned fl = t->flags; return fl & 1 ? (fl & 3) == 3 : t->res & 1; }
static void __fastcall on_ev(struct egroup *g, void *a, void *b)
{
    struct etest *t, *nx; int decided = 0, i; uint64_t sum = 0, dec = ~0ull;
    for (t = g->first; t; t = nx) {
        void *vt = t->vt; int mode = t->mode; uint64_t t0 = tsc(), d; struct eclass *c = NULL;
        ((etest_fn)(void *)t->vt[1])(t, a, b); d = tsc() - t0; nx = t->next; sum += d; g_ev_n++;
        for (i = 0; i < 64; i++) if (g_ec[i].vt == vt || !g_ec[i].vt) { c = &g_ec[i]; c->vt = vt; break; }
        if (c) { c->all += d; c->n++; if (mode) c->nmode++; if (decided) { c->after += d; c->nafter++; } }
        if (decided) g_ev_after += d;
        if (e_true(t) == (g->id < 0)) { decided = 1; if (d < dec) dec = d; }   /* AND: a false one settles it; OR: a true one */
    }
    g_ev_all += sum; g_ev_groups++; if (decided) { g_ev_dec++; g_ev_best += sum - dec; }
}

/* Tasks still queued: by phase in main's group once the phase is over, and at the frame's end in any group (the engine throws those away at the next
 * frame's start). The same table must come out of the game's loop and of mt_fast. */
struct mnode { struct mnode *l, *up, *r; char c, nil, pad[6]; uint32_t id, pad2; unsigned char *g; };   /* std::map node: +0, +8, +10h, +19h, +20h, +28h */
static unsigned char g_intab[256]; static uint64_t g_leftin;   /* mt_check: the groups a lane has somewhere in this frame's table; tasks left in those */
static uint64_t left_end(const struct mnode *n, int depth)
{
    uint64_t c = 0, a;
    if (n->nil || depth > 40) return 0;
    a = left_end(n->l, depth + 1);
    if (n->g && (c = *(volatile uint64_t *)(n->g + 0x70))) { g_lefte[n->id & 255].frames++; g_lefte[n->id & 255].tasks += (uint32_t)c; if (g_intab[n->id & 255]) g_leftin += c; }
    return a + c + left_end(n->r, depth + 1);
}
static void left_phase(struct sched *s, int o)
{
    int id = s->table[o * LANES * 2], m = s->table[o * LANES * 2 + 1]; const struct mnode *h, *n; uint64_t c;
    if (!g_map || !id || !m) return;
    h = *(const struct mnode **)(g_map + 0x18);
    for (n = h->up; !n->nil && n->id != (uint32_t)id; n = n->id < (uint32_t)id ? n->r : n->l) ;
    if (!n->nil && n->g && (c = *(volatile uint64_t *)(n->g + 0x70))) { g_leftp[o].frames++; g_leftp[o].tasks += (uint32_t)c; }
}
static void left_report(void)
{
    char l[320], *p; int i, k, n = 0;
    for (k = 0; k < 2; k++) {
        p = m_cat(l, k ? "engine: mt: left at the frame's end, group (id & 255): frames, tasks:" : "engine: mt: left in main's group after its phase, phase: frames, tasks:");
        for (i = 0; i < (k ? 256 : PHASES); i++) {
            uint32_t a = k ? g_lefte[i].frames : g_leftp[i].frames, b = k ? g_lefte[i].tasks : g_leftp[i].tasks;
            if (!a || p - l > 280) continue;
            n++; p = m_cat(p, " "); p = m_dec(p, (uint64_t)i); p = m_cat(p, ":"); p = m_dec(p, a); p = m_cat(p, ","); p = m_dec(p, b);
        }
        if (!n) m_cat(p, " none");
        n = 0; mlog(l);
    }
    ZeroMemory(g_leftp, sizeof g_leftp); ZeroMemory(g_lefte, sizeof g_lefte);
}

/* ---- mt_check ---- */
static int k_on; static volatile LONG k_loop;   /* the loop that runs this frame: 0 the game's, 1 ours */
#define KMAX 8192
struct ktask { uint64_t type, ptr; unsigned char phase, group, mode, pad[5]; };
static struct { uint32_t n; struct ktask *t; char pad[48]; } k_tr[LANES];
static struct { volatile LONG phase1; char pad[60]; } k_in[LANES] __attribute__((aligned(64)));   /* the phase + 1 of the task a lane is in; 0 = none */
struct kgroup { uint64_t type, ptr, phases; uint32_t n; };
static struct kgroup k_prev[256]; static unsigned char k_helped[256];   /* groups that helpers drain: their tasks may run in the phase after */
static int k_prevloop = -1;
static volatile LONG k_badlane, k_badphase, k_badbar, k_over, k_said;
static struct { uint64_t frames, tasks, left, leftf, leftin, undrf, undr; } k_l[2];     /* by loop */
static uint32_t k_undr[2][PHASES];
static struct { uint32_t frames, type, ptr, phase, g[256]; } k_c[4];                    /* by pair of frames: last loop * 2 + this loop */
static uint64_t k_mix(uint64_t x) { x ^= x >> 33; x *= 0xff51afd7ed558ccdull; x ^= x >> 33; x *= 0xc4ceb9fe1a85ec53ull; return x ^ x >> 33; }
static void k_say(const char *what, int lane, int phase, int id)
{
    char b[200], *p; if (InterlockedIncrement(&k_said) > 40) return;
    p = m_cat(b, "engine: mt: check: BAD "); p = m_cat(p, what); p = m_cat(p, ": loop "); p = m_dec(p, (uint64_t)k_loop); p = m_cat(p, " lane "); p = m_dec(p, (uint64_t)lane);
    p = m_cat(p, " phase "); p = m_dec(p, (uint64_t)(uint32_t)phase); p = m_cat(p, " group "); p = m_dec(p, (uint64_t)(id & 255)); p = m_cat(p, " frame "); m_dec(p, k_l[0].frames + k_l[1].frames); mlog(b);
}
static struct sched *g_sched;
static void __fastcall k_begin(void **e, int id, int lane)
{
    struct sched *s = g_sched; int p, i, m = 0; struct ktask *t; void **f1;
    if (!s || (unsigned)lane >= LANES) return;
    p = *(volatile int *)&s->phase;
    if ((unsigned)p < PHASES && p < s->count) { int *c = s->table + (p * LANES + lane) * 2; m = c[1]; if (c[0] != id || !m) { InterlockedIncrement(&k_badlane); k_say("lane", lane, p, id); } }
    else { InterlockedIncrement(&k_badlane); k_say("no phase", lane, p, id); }
    InterlockedExchange(&k_in[lane].phase1, p + 1);
    for (i = 0; i < LANES; i++) { LONG v = k_in[i].phase1; if (v && v != p + 1) { InterlockedIncrement(&k_badbar); k_say("barrier", lane, p, id); } }
    if (m == 5) k_helped[id & 255] = 1;
    if (k_tr[lane].n >= KMAX) { InterlockedIncrement(&k_over); return; }
    t = &k_tr[lane].t[k_tr[lane].n++]; f1 = e[1] ? (void **)e[1] : (void **)e[0];   /* what the engine calls: the functor, else the object */
    t->type = k_mix((uint64_t)(uintptr_t)*f1 + (e[0] ? (uint64_t)(uintptr_t)*(void **)e[0] * 3 : 0)); t->ptr = k_mix((uint64_t)(uintptr_t)f1);
    t->phase = (unsigned char)p; t->group = (unsigned char)id; t->mode = (unsigned char)m;
}
static void __fastcall k_end(int lane)
{
    LONG p1; if (!g_sched || (unsigned)lane >= LANES) return;
    p1 = k_in[lane].phase1; if (p1 && *(volatile int *)&g_sched->phase != p1 - 1) { InterlockedIncrement(&k_badphase); k_say("phase changed under a task", lane, p1 - 1, 0); }
    InterlockedExchange(&k_in[lane].phase1, 0);
}
typedef void (__fastcall *run1x_fn)(void *, void **, int, int);
static run1x_fn g_run1x;
static void __fastcall on_run1(void *u, void **task, int group, int lane) { k_begin(task, group, lane); g_run1x(u, task, group, lane); k_end(lane); }
/* main, phase o is over: a queue that a 2 or 3 lane of it had to empty and that holds tasks. In the game's loop the other lanes may be in the next phase
 * already and have queued new ones, so compare the two loops' counts by phase; in ours nobody runs at this moment. */
static int k_quiet;
static void k_phase_end(struct sched *s, int o)
{
    int l, k, *c = s->table + o * LANES * 2, loop = (int)k_loop; const struct mnode *n, *h; uint64_t v;
    if (!g_map || o < 0 || o >= PHASES || o >= s->count) return;
    h = *(const struct mnode **)(g_map + 0x18);
    for (l = 0; l < LANES; l++) {
        if (!c[l * 2] || (c[l * 2 + 1] != 2 && c[l * 2 + 1] != 3)) continue;
        for (k = 0; k < l && c[k * 2] != c[l * 2]; k++) ;
        if (k < l) continue;
        for (n = h->up; !n->nil && n->id != (uint32_t)c[l * 2]; n = n->id < (uint32_t)c[l * 2] ? n->r : n->l) ;
        if (!n->nil && n->g && (v = *(volatile uint64_t *)(n->g + 0x70))) { k_l[loop].undrf++; k_l[loop].undr += v; if (!k_quiet) k_undr[loop][o]++; }
    }
}
static uint32_t k_gaps[2];   /* ours only: phases whose queues got tasks after the last look, with no lane running: before / after the deferred deletes */
static void k_gap(struct sched *s, int o, int after)
{
    static uint64_t u0; uint64_t u = k_l[1].undrf, v = k_l[1].undr;
    k_quiet = 1; k_phase_end(s, o); k_quiet = 0;
    if (!after) { u0 = k_l[1].undr - v; if (u0) k_gaps[0]++; } else if (k_l[1].undr - v > u0) k_gaps[1]++;
    k_l[1].undrf = u; k_l[1].undr = v;
}
static void k_table(struct sched *s)   /* before left_end */
{
    int i, n = (s->count < PHASES ? s->count : PHASES) * LANES;
    ZeroMemory(g_intab, sizeof g_intab); g_leftin = 0;
    for (i = 0; i < n; i++) if (s->table[i * 2] && s->table[i * 2 + 1]) g_intab[s->table[i * 2] & 255] = 1;
}
static void k_frame(uint64_t left)   /* main, all lanes gone */
{
    static struct kgroup g[256]; int l, i, c, loop = (int)k_loop, bt = 0, bp = 0, bh = 0; uint32_t k;
    ZeroMemory(g, sizeof g);
    for (l = 0; l < LANES; l++) {
        for (k = 0; k < k_tr[l].n; k++) {
            struct ktask *t = &k_tr[l].t[k]; struct kgroup *q = &g[t->group];
            if (t->mode == 3) { q->type = q->type * 0x9E3779B97F4A7C15ull + t->type; q->ptr = q->ptr * 0x9E3779B97F4A7C15ull + t->ptr; } else { q->type += t->type; q->ptr += t->ptr; }
            q->phases += k_mix(t->phase + 1); q->n++;
        }
        k_l[loop].tasks += k_tr[l].n; k_tr[l].n = 0;
    }
    k_l[loop].frames++; k_l[loop].left += left; if (left) k_l[loop].leftf++; k_l[loop].leftin += g_leftin;
    if (k_prevloop >= 0) {
        c = k_prevloop * 2 + loop; k_c[c].frames++;
        for (i = 0; i < 256; i++) {
            if (g[i].n != k_prev[i].n || g[i].type != k_prev[i].type) { bt = 1; k_c[c].g[i]++; } else if (!k_helped[i] && g[i].phases != k_prev[i].phases) bh = 1;
            if (g[i].ptr != k_prev[i].ptr) bp = 1;
        }
        k_c[c].type += (uint32_t)bt; k_c[c].ptr += (uint32_t)bp; k_c[c].phase += (uint32_t)bh;
    }
    k_prevloop = loop; CopyMemory(k_prev, g, sizeof g);
}
static void k_report(void)
{
    static const char *const nm[4] = { " game>game ", " game>ours ", " ours>game ", " ours>ours " }; char l[700], *p; int i, c;
    p = m_cat(l, "engine: mt: check, since the start: wrong lane "); p = m_dec(p, (uint64_t)k_badlane); p = m_cat(p, ", phase changed under a task "); p = m_dec(p, (uint64_t)k_badphase); p = m_cat(p, ", barrier "); p = m_dec(p, (uint64_t)k_badbar);
    p = m_cat(p, ", trace full "); p = m_dec(p, (uint64_t)k_over);
    for (i = 0; i < 2; i++) { p = m_cat(p, i ? "; ours: frames " : "; game's loop: frames "); p = m_dec(p, k_l[i].frames); p = m_cat(p, ", tasks "); p = m_dec(p, k_l[i].tasks); p = m_cat(p, ", left "); p = m_dec(p, k_l[i].left); p = m_cat(p, " in "); p = m_dec(p, k_l[i].leftf);
        p = m_cat(p, " ("); p = m_dec(p, k_l[i].leftin); p = m_cat(p, " in groups with a lane), queues not empty after their phase "); p = m_dec(p, k_l[i].undrf); p = m_cat(p, " with "); p = m_dec(p, k_l[i].undr); }
    mlog(l);
    p = m_cat(l, "engine: mt: check, not empty after their phase, ours: at the last look "); p = m_dec(p, f_missed); p = m_cat(p, ", filled before the deferred deletes "); p = m_dec(p, k_gaps[0]); p = m_cat(p, ", by them "); p = m_dec(p, k_gaps[1]); p = m_cat(p, "; phase=game's loop/ours:");
    for (i = 0; i < PHASES; i++) if ((k_undr[0][i] | k_undr[1][i]) && p - l < 640) { p = m_cat(p, " "); p = m_dec(p, (uint64_t)i); p = m_cat(p, "="); p = m_dec(p, k_undr[0][i]); p = m_cat(p, "/"); p = m_dec(p, k_undr[1][i]); }
    mlog(l);
    p = m_cat(l, "engine: mt: check, frame against the one before (pairs: other tasks, other objects, other phases):");
    for (c = 0; c < 4; c++) if (k_c[c].frames) { p = m_cat(p, nm[c]); p = m_dec(p, k_c[c].frames); p = m_cat(p, ": "); p = m_dec(p, k_c[c].type); p = m_cat(p, ", "); p = m_dec(p, k_c[c].ptr); p = m_cat(p, ", "); p = m_dec(p, k_c[c].phase); p = m_cat(p, ";"); }
    mlog(l);
    p = m_cat(l, "engine: mt: check, by group (id & 255 = pairs that differ gg/go/og/oo):");
    for (i = 0; i < 256; i++) { if (!(k_c[0].g[i] | k_c[1].g[i] | k_c[2].g[i] | k_c[3].g[i]) || p - l > 640) continue; p = m_cat(p, " "); p = m_dec(p, (uint64_t)i); for (c = 0; c < 4; c++) { p = m_cat(p, c ? "/" : "="); p = m_dec(p, k_c[c].g[i]); } }
    mlog(l);
}

/* mt_outer=1 with mt_census (logging only): main's calls that may block between two schedules (the "outside the schedule" time): the frame timer 0x11ab400 and the window messages, each by call site, apart for
 * "outside" and "inside a phase". Wall time, count, longest. Asked by the CPU review of 2026-12-25, section 10. */
static struct { const char *what; void *site; uint64_t t[2], mx[2]; uint32_t n[2]; } oc[12]; static int oc_on;
static void oc_add(const char *what, void *site, uint64_t t0)
{
    uint64_t d = tsc() - t0; int i, in = g_cur[0] >= 0;
    for (i = 0; i < 12 && oc[i].what && !(oc[i].what == what && oc[i].site == site); i++) ;
    if (i == 12) return;
    oc[i].what = what; oc[i].site = site; oc[i].t[in] += d; oc[i].n[in]++; if (d > oc[i].mx[in]) oc[i].mx[in] = d;
}
static void oc_report(uint64_t us1000)
{
    int i, k; char l[320], *p; uint64_t base = (uint64_t)(uintptr_t)GetModuleHandleW(NULL); if (!oc_on || !us1000 || !g_frames) return;
    for (i = 0; i < 12 && oc[i].what; i++) {
        p = m_cat(l, "engine: mt: outer: "); p = m_cat(p, oc[i].what); p = m_cat(p, " from rva dec "); p = m_dec(p, (uint64_t)(uintptr_t)oc[i].site - base);
        for (k = 0; k < 2; k++) {
            p = m_cat(p, k ? "; inside a phase: calls x100 a frame " : ": outside the schedule: calls x100 a frame "); p = m_dec(p, (uint64_t)oc[i].n[k] * 100 / g_frames);
            p = m_cat(p, ", us a frame "); p = m_dec(p, oc[i].t[k] * 1000 / us1000 / g_frames); p = m_cat(p, ", longest us "); p = m_dec(p, oc[i].mx[k] * 1000 / us1000);
        }
        mlog(l); oc[i].t[0] = oc[i].t[1] = oc[i].mx[0] = oc[i].mx[1] = 0; oc[i].n[0] = oc[i].n[1] = 0;
    }
}
static void report(struct sched *s)
{
    LARGE_INTEGER q; uint64_t t = tsc(), us1000; int i, k; char l[320], *p; uint64_t w0 = 0, a0 = 0, nt = 0, ag = 0;
    QueryPerformanceCounter(&q);
    us1000 = (t - g_t0) / (((uint64_t)(q.QuadPart - g_q0.QuadPart) * 1000) / g_qf.QuadPart + 1);   /* ticks a ms */
    if (!g_frames || !us1000) return;
#define US(x) ((x) * 1000 / us1000 / g_frames)
    p = m_cat(l, "engine: mt: "); p = m_dec(p, g_frames); p = m_cat(p, " frames in "); p = m_dec(p, (uint64_t)(q.QuadPart - g_q0.QuadPart) * 1000 / g_qf.QuadPart);
    p = m_cat(p, " ms; us a frame: outside the schedule "); p = m_dec(p, US(g_outside)); p = m_cat(p, ", end wait "); p = m_dec(p, US(g_leave_t));
    m_cat(p, "; phase: groups | main work, wait | workers' work, start late (each) | tasks"); mlog(l); oc_report(us1000);
    for (i = 0; i < PHASES && i < s->count; i++) {
        w0 += g_ph[i].work0; a0 += g_ph[i].wait0; nt += g_ph[i].tasks; ag += g_ph[i].again;
        if (US(g_ph[i].work0 + g_ph[i].wait0) < 3 && US(g_ph[i].workw) < 3) continue;
        p = m_cat(l, "engine: mt: "); p = m_dec(p, (uint64_t)i); p = m_cat(p, ":");
        for (k = 0; k < LANES; k++) { int *c = s->table + (i * LANES + k) * 2; if (c[1]) { p = m_cat(p, " "); p = m_dec(p, (uint64_t)(uint32_t)c[0]); p = m_cat(p, "/"); p = m_dec(p, (uint64_t)(uint32_t)c[1]); } else p = m_cat(p, " -"); }
        p = m_cat(p, " | "); p = m_dec(p, US(g_ph[i].work0)); p = m_cat(p, ", "); p = m_dec(p, US(g_ph[i].wait0));
        p = m_cat(p, " | "); p = m_dec(p, US(g_ph[i].workw)); p = m_cat(p, ", "); p = m_dec(p, g_ph[i].nlate ? g_ph[i].late * 1000 / us1000 / g_ph[i].nlate : 0);
        p = m_cat(p, " | "); p = m_dec(p, g_ph[i].tasks / g_frames); p = m_cat(p, "."); m_dec(p, (uint64_t)g_ph[i].tasks * 10 / g_frames % 10); mlog(l);
    }
    if (f_frames) {
        p = m_cat(l, "engine: mt: fast: a frame x100: wakes "); p = m_dec(p, (uint64_t)f_inv * 100 / f_frames); p = m_cat(p, ", taken back "); p = m_dec(p, (uint64_t)f_cancel * 100 / f_frames);
        p = m_cat(p, ", waited for "); p = m_dec(p, (uint64_t)f_late * 100 / f_frames); p = m_cat(p, "; in all: queues filled again after their share "); p = m_dec(p, f_again); p = m_cat(p, " (a worker's "); p = m_dec(p, f_againw); p = m_cat(p, ", missed "); p = m_dec(p, f_missed); p = m_cat(p, ")");
        p = m_cat(p, ", table rows changed "); p = m_dec(p, f_rows); p = m_cat(p, ", frames by the game's loop "); m_dec(p, f_orig_frames); mlog(l); f_inv = f_cancel = f_late = f_frames = 0;
    }
    p = m_cat(l, "engine: mt: lanes, thread (0 = none seen): tasks a frame x10:");
    for (i = 0; i < LANES; i++) {
        uint32_t n = g_count && *g_count ? *(volatile uint32_t *)(*g_count + i * 0x14 + 0x44) : 0;
        p = m_cat(p, " "); p = m_dec(p, g_tid[i]); p = m_cat(p, ":"); p = m_dec(p, (uint64_t)(uint32_t)(n - g_ltasks[i]) * 10 / g_frames); g_ltasks[i] = n; g_tid[i] = 0;
    }
    mlog(l);
    left_report(); if (k_on) k_report();
    if (g_pump_calls) {
        p = m_cat(l, "engine: mt: pump: calls "); p = m_dec(p, g_pump_calls); p = m_cat(p, ", looked "); p = m_dec(p, g_pump_looked); p = m_cat(p, "; first message found, id: times:");
        for (i = 0; i < 32 && g_msg[i].n; i++) { p = m_cat(p, " "); p = m_dec(p, g_msg[i].msg); p = m_cat(p, ":"); p = m_dec(p, g_msg[i].n); }
        mlog(l); g_pump_calls = g_pump_looked = 0; ZeroMemory(g_msg, sizeof g_msg);
    }
    if (g_hb[0].n) {
        p = m_cat(l, "engine: mt: behaviour (us a frame; tasks x10, off main x10, on main, off main, longest):");
        for (i = 0; i < 2; i++) {
            struct hb *h = &g_hb[i]; p = m_cat(p, i ? "; generate " : " update "); p = m_dec(p, (uint64_t)h->n * 10 / g_frames); p = m_cat(p, ", "); p = m_dec(p, (uint64_t)h->nother * 10 / g_frames);
            p = m_cat(p, ", "); p = m_dec(p, US((uint64_t)h->main)); p = m_cat(p, ", "); p = m_dec(p, US((uint64_t)h->other)); p = m_cat(p, ", "); p = m_dec(p, US(h->tops)); ZeroMemory(h, sizeof *h);
        }
        p = m_cat(p, "; first start to last end "); m_dec(p, US(g_hbspan)); g_hbspan = 0; mlog(l);
    }
    if (g_ev_n) {
        p = m_cat(l, "engine: mt: event tests a frame: "); p = m_dec(p, g_ev_n / g_frames); p = m_cat(p, " in "); p = m_dec(p, g_ev_groups / g_frames); p = m_cat(p, " groups, settled "); p = m_dec(p, g_ev_dec / g_frames);
        p = m_cat(p, "; us: all "); p = m_dec(p, US(g_ev_all)); p = m_cat(p, ", after the settling test "); p = m_dec(p, US(g_ev_after)); p = m_cat(p, ", all but the cheapest settling test "); m_dec(p, US(g_ev_best)); mlog(l);
        for (i = 0; i < 64 && g_ec[i].vt; i++) {
            struct eclass *c = &g_ec[i]; if (US(c->all) < 1) continue;
            p = m_cat(l, "engine: mt: event class vt "); p = m_dec(p, (uint64_t)((uintptr_t)c->vt - (uintptr_t)GetModuleHandleA(NULL))); p = m_cat(p, ": tests x10 "); p = m_dec(p, (uint64_t)c->n * 10 / g_frames);
            p = m_cat(p, ", [20h] set "); p = m_dec(p, (uint64_t)c->nmode * 10 / g_frames); p = m_cat(p, ", after "); p = m_dec(p, (uint64_t)c->nafter * 10 / g_frames); p = m_cat(p, "; us x10 all "); p = m_dec(p, US(c->all * 10)); p = m_cat(p, ", after "); m_dec(p, US(c->after * 10)); mlog(l);
        }
        ZeroMemory(g_ec, sizeof g_ec); g_ev_all = g_ev_after = g_ev_best = 0; g_ev_n = g_ev_groups = g_ev_dec = 0;
    }
    if (l0_calls + l0_other) {
        p = m_cat(l, "engine: mt: menu paths a frame x10: _level0 "); p = m_dec(p, (uint64_t)l0_calls * 10 / g_frames); p = m_cat(p, ", searched in full "); p = m_dec(p, (uint64_t)l0_run * 10 / g_frames);
        p = m_cat(p, ", other paths "); m_dec(p, (uint64_t)l0_other * 10 / g_frames); mlog(l); l0_calls = l0_run = l0_other = 0;
    }
    p = m_cat(l, "engine: mt: total main work "); p = m_dec(p, US(w0)); p = m_cat(p, ", waits "); p = m_dec(p, US(a0)); p = m_cat(p, "; tasks a frame x100 "); p = m_dec(p, nt * 100 / g_frames); p = m_cat(p, "; of the work, after the first report "); m_dec(p, US(ag)); mlog(l);
#undef US
    for (i = 0; i < PHASES; i++) { uint64_t st = g_ph[i].start; ZeroMemory(&g_ph[i], sizeof g_ph[i]); g_ph[i].start = st; }
    g_leave_t = g_outside = 0; g_frames = 0; g_t0 = tsc(); QueryPerformanceCounter(&g_q0);
}

/* a lane sees a new phase */
#ifdef SEK_RWMAP   /* PC measurement only: tools/pc/main_rwmap_build.sh */
void sek_rw_phase(int p); void sek_rw_init(const char *ini, void (*log)(const char *));
#endif
static void __fastcall on_phase(int lane, int phase, struct sched *s)
{
    uint64_t t = tsc();
    if ((unsigned)lane >= LANES || (unsigned)phase >= PHASES) return;
#ifdef SEK_RWMAP
    if (!lane) sek_rw_phase(phase);
#endif
    if (l_min) { l_enter(lane, phase, t); if (!lane) l_main_leaves(g_cur[0], t, phase); }
    if (!lane) {
        int o = g_cur[0]; uint32_t n = tasks_now();
        if (o >= 0) {   /* close the last phase */
            g_close(o, t);
            g_ph[o].tasks += n - g_ctasks; left_phase(s, o); if (k_on) k_phase_end(s, o);
        } else if (g_prev_leave_end) g_outside += t - g_prev_leave_end;
        g_ctasks = n; g_arr0 = 0; g_again = 0; g_ph[phase].start = t; g_ph[phase].seen++;
    } else {
        uint64_t st = g_ph[phase].start;
        if (st && t > st && t - st < 1ull << 32 && g_cur[0] == phase) { InterlockedAdd64((LONG64 *)&g_ph[phase].late, (LONG64)(t - st)); InterlockedIncrement((LONG *)&g_ph[phase].nlate); }
    }
    g_enter[lane] = t; g_cur[lane] = phase; if (!phase) g_tid[lane] = GetCurrentThreadId(); else if (!g_tid[lane]) g_tid[lane] = GetCurrentThreadId();
}

typedef void (__fastcall *arrive_fn)(struct sched *, int *, int);
static arrive_fn g_arrive;
static void __fastcall on_arrive(struct sched *s, int *phase, int lane)
{
    uint64_t t = tsc(); int p = *phase;
    if ((unsigned)lane < LANES && (unsigned)*phase < PHASES && g_cur[lane] == *phase) {
        if (l_min && !l_t[p][lane].ar) {   /* the first time counts: from then on the phase may end */
            if (lane) l_t[p][lane].ar = t; else l_main_arrives(p, t);
            if (lane) InterlockedAdd64((LONG64 *)&g_ph[p].workw, (LONG64)(t - g_enter[lane])); else { g_arr0 = t; g_arrn = lane0_now(); }
            g_arrive(s, phase, lane); l_t[p][lane].out = tsc(); if (!lane) { g_arrout = l_t[p][0].out; l_p[p].mine = g_arrout - t; } return;
        }
        if (!lane) {
            uint32_t c = lane0_now();
            if (!g_arr0) g_arr0 = t; else if (c != g_arrn) { g_again += t - g_arrout; if (l_min) l_main_arrives(p, t); }
            g_arrn = c; g_arrive(s, phase, lane); g_arrout = tsc(); return;
        }
        else InterlockedAdd64((LONG64 *)&g_ph[*phase].workw, (LONG64)(t - g_enter[lane]));
    }
    g_arrive(s, phase, lane);
}

typedef void (__fastcall *leave_fn)(void *);
static leave_fn g_leave;
static void m_sched(struct sched *s)   /* the sampler (tools/pc/main_stacks.c, phase=) reads the phase from here */
{
    char b[80], *p; int i; if (g_sched == s) return;
    g_sched = s; p = m_cat(b, "engine: mt: phase at "); for (i = 60; i >= 0; i -= 4) *p++ = "0123456789abcdef"[(uint64_t)(uintptr_t)&s->phase >> i & 15]; *p = 0; mlog(b);
}
static void __fastcall on_phase_top(int lane, int phase, struct sched *s, unsigned char *runner)   /* runner + 8: the group map */
{ if (!lane) { m_sched(s); g_map = *(unsigned char **)(runner + 8); } on_phase(lane, phase, s); }
static void __fastcall on_leave(void *set)
{
    uint64_t t = tsc(); int o = g_cur[0];
    if (o >= 0) { g_close(o, t); g_ph[o].tasks += tasks_now() - g_ctasks; }
    if (o >= 0 && g_sched) { left_phase(g_sched, o); if (k_on) k_phase_end(g_sched, o); }
    if (k_on && g_sched) k_table(g_sched);
    if (l_min) l_main_leaves(o, t, -1);
    g_cur[0] = -1; g_arr0 = 0;
    g_leave(set);
#ifdef SEK_RWMAP
    sek_rw_phase(-1);
#endif
    if (g_map) { uint64_t left = left_end((*(const struct mnode **)(g_map + 0x18))->up, 0); if (k_on) k_frame(left); }   /* all lanes have left */
    g_prev_leave_end = tsc(); g_leave_t += g_prev_leave_end - t; g_frames++; hb_frame();
    if (l_min && g_sched) l_frame(g_sched, t, g_prev_leave_end);
    if (!g_first) { g_first = g_prev_leave_end; g_t0 = g_first; QueryPerformanceCounter(&g_q0); }
    else { LARGE_INTEGER q; QueryPerformanceCounter(&q); if (q.QuadPart - g_q0.QuadPart > g_secs * g_qf.QuadPart && g_sched) report(g_sched); }
    if (l_min) l_next();
}



/* ---- mt_fast ---- */
/* Cell modes in this game's table: 0 empty; 2 shared queue (pop until empty, then arrive); 3 the lane's own group (run all in order, clear,
 * arrive); 5 helper (pop and run while the phase's 2 / 3 lanes are still at work, then arrive; what is left stays queued for a later phase).
 * The engine turns 2 into 3 at the first frame where no other lane of the phase has the group. */
struct runner { void *vt; unsigned char *map; struct sched *s; int limit, pad; const char *name; };
struct group { unsigned char head[0x50]; void ***list; unsigned char p58[0x10]; volatile uint64_t first, count; uint64_t p78[2]; unsigned char lock[8]; };   /* +50h, +68h, +70h, +88h */
struct work { volatile LONG64 ticks; volatile LONG tasks; uint32_t frames; uint64_t all, one; };   /* this frame; then means: all lanes together, one task */
struct cell { struct group *g; const char *name; struct work *w; int id, mode; };
struct slot { volatile LONG st; LONG pad0; HANDLE ev; char pad[128 - 16]; };
enum { S_IDLE = 0, S_INVITED = 1, S_RUN = 2, S_DONE = 3, S_LEAVE = 4, S_ORIG = 5 };   /* st = phase << 3 | one of these */
#define BATCH 16
typedef void (__fastcall *run1_fn)(void *unused, void **task, int group, int lane);
typedef void (__fastcall *clear_fn)(struct group *);
typedef const char *(__fastcall *name_fn)(void *reg, int group);
typedef void (__fastcall *del_fn)(void *);
typedef char (__fastcall *enter_fn)(void *lock, int ms);
typedef void (__fastcall *leave2_fn)(void *lock);
typedef void (__fastcall *lane_fn)(struct runner *, int *);
static struct cell f_cell[PHASES][LANES];
static struct work f_work[PHASES][LANES];
static struct slot f_slot[LANES] __attribute__((aligned(128)));
static uint32_t f_tick;
static volatile LONG f_mand __attribute__((aligned(128)));   /* the phase whose 2 / 3 lanes are done: its helpers stop */
static struct { run1_fn run1; clear_fn clear; name_fn name; del_fn del; enter_fn enter; leave2_fn leave; lane_fn orig; unsigned char **reg; const char *noname;
                struct sched *s; int count, last, help, batch, shake, alt; uint64_t grain, us; volatile LONG ready; } f;
static uint64_t f_row[PHASES][LANES];   /* the table's cells {group, mode} as f_cell was made from them */
static int f_nbad;                      /* rows with a mode this loop does not know */
static signed char f_bad[PHASES];

static struct group *f_find(unsigned char *map, int id)   /* std::map lookup, as the engine does it: header at [map+18h] */
{
    unsigned char *h = *(unsigned char **)(map + 0x18), *n = *(unsigned char **)(h + 8), *r = h;
    while (!n[0x19]) { if (*(uint32_t *)(n + 0x20) >= (uint32_t)id) { r = n; n = *(unsigned char **)n; } else n = *(unsigned char **)(n + 0x10); }
    return r == h || (uint32_t)id < *(uint32_t *)(r + 0x20) ? NULL : *(struct group **)(r + 0x28);
}

static uint32_t f_rnd(void) { static volatile LONG s = 1; LONG v = InterlockedExchangeAdd(&s, 0x61C88647); uint32_t x = (uint32_t)v; x ^= x >> 16; x *= 0x85EBCA6Bu; x ^= x >> 13; x *= 0xC2B2AE35u; return x ^ x >> 16; }
static void f_shake(void)   /* mt_shake: every fourth hand-over waits for up to 300 us */
{
    uint64_t t; uint32_t r;
    if (!f.shake || (r = f_rnd()) & 3) return;
    t = tsc(); r = (r >> 2) % 300; while (tsc() - t < r * f.us) YieldProcessor();
}

/* takes over one row of the engine's table. Main only, while no worker is in the phase */
static void f_take_row(int p, const uint64_t *row, int say)
{
    int l, k, bad = 0; void *reg = *(void **)(*f.reg + 0x40); char b[200], *q;
    for (l = 0; l < LANES; l++) {
        struct cell *c = &f_cell[p][l]; const char *n; uint64_t v = row[l]; int m = (int)(v >> 32);
        f_row[p][l] = v; c->id = (int)(uint32_t)v; c->mode = c->id ? m : 0; c->g = NULL;
        /* 1 and 4 (a group registered over several phases, before its last one) and a helper on main: such a cell may run tasks but the phase does not
         * wait for it. A frame that starts with one goes to the game's loop; one that comes up within a frame is passed over. */
        if ((m != 0 && m != 2 && m != 3 && m != 5) || (m == 5 && !l)) { bad = 1; c->mode = 0; }
        for (k = 0; k < l && !(f_cell[p][k].mode && f_cell[p][k].id == c->id); k++) ;
        c->w = &f_work[p][k];
        n = reg && c->id ? f.name(reg, c->id) : NULL; c->name = n ? n : f.noname;
    }
    f_nbad += bad - f_bad[p]; f_bad[p] = (signed char)bad;
    if (say && f_rows++ < 40) { q = m_cat(b, "engine: mt_fast: the game changed phase "); q = m_dec(q, (uint64_t)p); q = m_cat(q, " in frame "); q = m_dec(q, f_tick); if (bad) m_cat(q, " (a mode only its own loop knows)"); mlog(b); }
}
static void f_find_last(void)
{
    int p, l; f.last = -1;
    for (p = 0; p < f.count; p++) for (l = 1; l < LANES; l++) if (f_cell[p][l].mode) f.last = p;
}
static int f_same(const uint64_t *a, const uint64_t *b) { return !((a[0] ^ b[0]) | (a[1] ^ b[1]) | (a[2] ^ b[2]) | (a[3] ^ b[3]) | (a[4] ^ b[4]) | (a[5] ^ b[5])); }

/* main, once a frame, before any worker is asked: 1 = this loop can run the frame */
static int f_frame(struct runner *r)
{
    struct sched *s = r->s; const uint64_t (*t)[LANES] = (const uint64_t (*)[LANES])(const void *)s->table; int p, ch = 0, first = !f.count; char b[200], *q;
    f_tick++;
    if (r->limit != -1 || !*f.reg || !t || !r->map || s->count < 1 || s->count > PHASES || s->phase != 0 || s->state != 1) return 0;
    if (s->count != f.count) { f.count = s->count; ch = 1; for (p = 0; p < f.count; p++) f_take_row(p, t[p], 0); f_nbad = 0; for (p = 0; p < f.count; p++) f_nbad += f_bad[p]; }
    else for (p = 0; p < f.count; p++) if (!f_same(t[p], f_row[p])) { f_take_row(p, t[p], 1); ch = 1; }
    if (ch) f_find_last();
    if (first) {
        q = m_cat(b, "engine: mt_fast: on: "); q = m_dec(q, (uint64_t)s->count); q = m_cat(q, " phases, the last with a worker is "); q = m_dec(q, (uint64_t)f.last);
        q = m_cat(q, "; helpers "); q = m_dec(q, (uint64_t)f.help); q = m_cat(q, ", ticks a worker "); q = m_dec(q, f.grain); q = m_cat(q, ", batch "); q = m_dec(q, (uint64_t)f.batch); if (f.shake) m_cat(q, ", SHAKEN (test)"); mlog(b);
    }
    return !f_nbad;
}

/* up to n tasks from a queue under its own lock (the engine's pop, more than one at a time) */
static int f_pop(struct group *g, void *t[][3], int n)
{
    uint64_t *d, c; int i;
    f.enter(g->lock, -1);
    c = g->count; if (c < (uint64_t)n) n = (int)c;
    d = (uint64_t *)*g->list;
    for (i = 0; i < n; i++) { void **e = ((void ***)d[1])[(d[2] - 1) & (g->first + i)]; t[i][0] = e[0]; t[i][1] = e[1]; t[i][2] = e[2]; }
    g->first = c == (uint64_t)n ? 0 : g->first + n; g->count = c - n;
    f.leave(g->lock);
    return n;
}

/* how many to take at once: a quarter of a worker's grain at most, and never more than a fair share */
static int f_batch(struct cell *c)
{
    uint64_t one = c->w->one, n = one ? f.grain / 4 / one : 1, share = c->g->count / (LANES * 2) + 1;
    if (n > share) n = share;
    return n < 1 ? 1 : n > (uint64_t)f.batch ? f.batch : (int)n;
}

static int f_some(struct cell *c, int lane)   /* one batch: the number of tasks run */
{
    void *t[BATCH][3]; int n = f_pop(c->g, t, f_batch(c)), i;
    if (n) f_shake();
    for (i = 0; i < n; i++) f.run1(NULL, t[i], c->id, lane);
    return n;
}

static void f_note(struct cell *c, uint64_t t0, int n) { if (n) { InterlockedAdd64((LONG64 *)&c->w->ticks, (LONG64)(tsc() - t0)); InterlockedAdd((LONG *)&c->w->tasks, n); } }

static void f_own(struct cell *c, int lane)   /* mode 3 */
{
    if (c->g->count) {
        uint64_t i = c->g->first, e = i + c->g->count;   /* the end is fixed at the start, as in the engine's loop */
        for (; i != e; i++) { uint64_t *d = (uint64_t *)*c->g->list; f.run1(NULL, ((void ***)d[1])[(d[2] - 1) & i], c->id, lane); }
        f.clear(c->g);
    }
}

static void f_invite(int p, int l, unsigned *inv)
{
    InterlockedExchange(&f_slot[l].st, p << 3 | S_INVITED); f_inv++; *inv |= 1u << l;
    SetEvent(f_slot[l].ev);
}

/* one more lane for the shared group of cell c, if it has one that is not asked yet */
static int f_more(int p, struct cell *of, unsigned *inv)
{
    int l;
    for (l = 1; l < LANES; l++) { struct cell *c = &f_cell[p][l]; if (c->mode == 2 && c->g == of->g && !(*inv >> l & 1)) { f_invite(p, l, inv); return 1; } }
    return 0;
}

/* a wait that is usually a few microseconds: look again after a pause; from 50 us on let another thread have the core every 10 us. By the clock,
 * not by rounds: a pause is ~40 ns on the PC and next to nothing on the phone. */
static void f_relax(uint64_t t0, uint64_t *next)
{
    int i; uint64_t t;
    for (i = 0; i < 16; i++) YieldProcessor();
    t = tsc(); if (!*next) *next = t0 + 50 * f.us;
    if (t > *next) { SwitchToThread(); *next = tsc() + 10 * f.us; }
}

static void f_join(int p, int l)
{
    LONG want = p << 3 | S_INVITED; int k, m = f_cell[p][l].mode; uint64_t t0 = tsc(), next = 0;
    for (k = 0;; k++) {
        LONG v = f_slot[l].st;
        if (v == (p << 3 | S_DONE)) { InterlockedCompareExchange(&f_slot[l].st, S_IDLE, v); return; }   /* locked: what the worker wrote is seen from here on */
        /* not awake yet, and nothing left for it (a helper's phase is over in any case): take the invitation back */
        if (v == want && (m == 5 || (m == 2 && !f_cell[p][l].g->count)) && InterlockedCompareExchange(&f_slot[l].st, S_IDLE, want) == want) { f_cancel++; return; }
        if (!k) f_late++;
        f_relax(t0, &next);
    }
}

static void f_tell(LONG what) { int l; for (l = 1; l < LANES; l++) { InterlockedExchange(&f_slot[l].st, what); SetEvent(f_slot[l].ev); } }

static void f_main(struct runner *r)
{
    struct sched *s = r->s; int p, l, k, gone = 0;
    m_sched(s); g_map = r->map;
    f_mand = -1;
    if (f.shake) { f.help = (int)(f_rnd() % 6); f.grain = (1 + f_rnd() % 1000) * f.us; f.batch = 1 + (int)(f_rnd() % BATCH); }
    for (p = 0; p < f.count; p++) {
        struct cell *c = f_cell[p]; const uint64_t *row = (const uint64_t *)(const void *)(s->table + p * LANES * 2); unsigned inv = 0, seen = 0; void **q;
        if (p) {
            s->phase = p;
            if (k_on) k_gap(s, p - 1, 0);
            q = *(void ***)(*(unsigned char **)(*f.reg + 0x20) + 0x10);   /* the deferred deletes of each phase change; the call only when there are some */
            if (q && q[1] != q[2]) f.del(*(void **)(*f.reg + 0x20));
            if (k_on) k_gap(s, p - 1, 1);
        }
        /* the row and its groups as they are now: the engine, too, reads both at every phase */
        if (!f_same(row, f_row[p])) { f_take_row(p, row, 1); f_find_last(); }
        for (l = 0; l < LANES; l++) if (c[l].mode) {
            for (k = 0; k < l && !(c[k].mode && c[k].id == c[l].id); k++) ;
            c[l].g = k < l ? c[k].g : f_find(r->map, c[l].id);
            if (!c[l].g) { c[l].mode = 0; f_row[p][l] = ~0ull; }   /* no such group: nothing to run; the row is taken again next time */
        }
        if (gone) for (l = 1; l < LANES; l++) if (c[l].mode && c[l].g->count) {   /* a cell that came up after the workers were sent home: main stands in */
            if (c[l].mode == 3) f_own(&c[l], l); else while (f_some(&c[l], l)) ;
        }
        if (g_secs) on_phase(0, p, s);
        r->name = c[0].name;
        if (!gone) for (k = 0, l = 1; l < LANES; l++) {
            if (c[l].mode == 3 && c[l].g->count) f_invite(p, l, &inv);
            else if (c[l].mode == 5 && k < f.help) {   /* as many as its work needs; none where there never is any (looked at again every 64 frames) */
                struct work *w = c[l].w;
                if (c[l].g->count || !w->frames || w->all > f.grain / 2 * (uint64_t)k + f.grain / 8 || !((f_tick + p) & 63)) f_invite(p, l, &inv);
                k++;
            }
            else if (c[l].mode == 2 && c[l].g->count) {
                /* one decision a group: a worker for each grain of the work it usually has, never more lanes than tasks */
                struct work *w = c[l].w; int with0 = c[0].mode == 2 && c[0].g == c[l].g, i = (int)(w - f_work[p]);
                uint64_t n = c[l].g->count - with0, want = w->frames ? (w->all > w->one * c[l].g->count ? w->all : w->one * c[l].g->count) / f.grain : LANES;
                if (seen >> i & 1) continue;
                seen |= 1u << i; if (want < n) n = want; if (!n && !with0) n = 1;
                while (n-- && f_more(p, &c[l], &inv)) ;
            }
        }
        f_shake();
        if (c[0].mode == 3) f_own(&c[0], 0);
        else if (c[0].mode == 2 && c[0].g->count) {
            uint64_t t0 = tsc(), t1 = t0; int n = 0;
            while (c[0].g->count) {
                int d = f_some(&c[0], 0); uint64_t t;
                if (!d) break;
                n += d; t = tsc();
                if (t - t1 > f.grain && c[0].g->count) { f_more(p, &c[0], &inv); t1 = t; }   /* more than usual: ask for one more */
            }
            f_note(&c[0], t0, n);
        }
        if (g_secs) { g_arr0 = tsc(); if (l_min) l_main_arrives(p, g_arr0); }
        if (gone) { if (c[0].mode && c[0].g->count) { f_again++; if (c[0].mode == 3) f_own(&c[0], 0); else while (f_some(&c[0], 0)) ; } continue; }
        for (l = 1; l < LANES; l++) if ((c[l].mode == 2 || c[l].mode == 3) && !(inv >> l & 1) && c[l].g->count) f_invite(p, l, &inv);   /* filled meanwhile */
        for (l = 1; l < LANES; l++) if (inv >> l & 1 && c[l].mode != 5) f_join(p, l);
        InterlockedExchange(&f_mand, p);
        for (l = 1; l < LANES; l++) if (inv >> l & 1 && c[l].mode == 5) f_join(p, l);
        /* The engine's main looks at its group again on every round until the phase changes, at least twice after the last worker is done: tasks that a worker
         * has put there meanwhile run in this phase. A worker that is through sleeps until the next phase, so for a late task in its queue the engine's
         * timing decides whether it runs. Here it always runs, on its own lane. */
        for (k = 0; k < 2; k++) {
            unsigned again = 0; int m0 = c[0].mode && c[0].g->count;
            for (l = 1; l < LANES; l++) if ((c[l].mode == 2 || c[l].mode == 3) && c[l].g->count) f_invite(p, l, &again);
            if (!m0 && !again) break;
            f_again++; if (again) f_againw++;
            if (m0) { if (c[0].mode == 3) f_own(&c[0], 0); else while (f_some(&c[0], 0)) ; }
            for (l = 1; l < LANES; l++) if (again >> l & 1) f_join(p, l);
        }
        for (l = 0; l < LANES; l++) if ((c[l].mode == 2 || c[l].mode == 3) && c[l].g->count) { f_missed++; if (k_on) k_say("queue not empty after the last look", l, p, c[l].id); break; }
        for (l = 0; l < LANES; l++) if (f_work[p][l].tasks || (c[l].mode == 5 && (inv >> l & 1) && c[l].w == &f_work[p][l])) {
            struct work *w = &f_work[p][l]; uint64_t all = (uint64_t)w->ticks, one = w->tasks ? all / (uint32_t)w->tasks + 1 : w->one;
            if (!w->frames) { w->all = all; w->one = one; w->frames = 1; }
            else { w->all = (w->all * 7 + all) / 8; w->one = (w->one * 7 + one + 7) / 8; }
            w->ticks = 0; w->tasks = 0;
        }
        if (p >= f.last) { f_tell(S_LEAVE); gone = 1; }   /* they go home while main draws */
    }
    if (!gone) f_tell(S_LEAVE);
    s->phase = -1; s->state = 4; f_frames++;
}

static int f_worker(struct runner *r, int lane)   /* 0: main gave this frame to the game's own loop */
{
    struct slot *w = &f_slot[lane];
    for (;;) {
        LONG v = w->st;
        if ((v & 7) == S_INVITED) {
            int p = (int)(v >> 3), n = 0; struct cell *c = &f_cell[p][lane]; uint64_t t0, idle = 0, next = 0;
            f_shake();
            if (InterlockedCompareExchange(&w->st, p << 3 | S_RUN, v) != v) continue;
            r->name = c->name; t0 = tsc();
            if (g_secs) on_phase(lane, p, r->s);
            if (c->mode == 3) f_own(c, lane);
            else if (c->mode == 2) { while (c->g->count) { int d = f_some(c, lane); if (!d) break; n += d; } f_note(c, t0, n); }
            else while (f_mand != p) {
                if (c->g->count) { uint64_t t = tsc(); f_note(c, t, f_some(c, lane)); idle = next = 0; }
                else if (!idle) idle = tsc();
                else if (tsc() - idle > 15 * f.us && c->w->frames && c->w->all < f.grain) break;   /* a queue that never holds much: do not spin until main is done */
                else f_relax(idle, &next);
            }
            if (g_secs) InterlockedAdd64((LONG64 *)&g_ph[p].workw, (LONG64)(tsc() - g_enter[lane]));
            if (l_min) l_t[p][lane].ar = l_t[p][lane].out = tsc();
            f_shake();
            InterlockedExchange(&w->st, p << 3 | S_DONE);
        } else if (v == S_LEAVE) { InterlockedExchange(&w->st, S_IDLE); return 1; }
        else if (v == S_ORIG) { InterlockedExchange(&w->st, S_IDLE); return 0; }
        else WaitForSingleObject(w->ev, INFINITE);
    }
}

static void __fastcall fast_lane(struct runner *r, int *plane)
{
    int lane = *plane;
    /* the first schedule that runs is ours; every lane of a frame carries the same one */
    if (!f.ready && !InterlockedCompareExchange(&f.ready, 1, 0)) { f.s = r->s; InterlockedExchange(&f.ready, 2); }
    while (f.ready == 1) YieldProcessor();
    MemoryBarrier();
    if (r->s != f.s || (unsigned)lane >= LANES) { if (!lane && !f_other++) mlog("engine: mt_fast: another schedule: the game's own loop runs it"); f.orig(r, plane); return; }
    if (lane) { if (!f_worker(r, lane)) f.orig(r, plane); return; }
    if (f_frame(r) && !(f.alt && f_tick & 2)) { k_loop = 1; f_main(r); return; }
    k_loop = 0;
    if (!f_orig_frames++ && !f.alt) mlog("engine: mt_fast: a frame this loop cannot run: it goes to the game's own loop");
    f_tell(S_ORIG); f.orig(r, plane);
}

/* ---- patching ---- */
static unsigned char *m_near(unsigned char *at, SIZE_T size)
{
    uintptr_t base = (uintptr_t)at & ~(uintptr_t)0xFFFF, d; void *p;
    for (d = 0x10000; d < 0x70000000; d += 0x10000) {
        if (base > d && (p = VirtualAlloc((void *)(base - d), size, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE))) return p;
        if ((p = VirtualAlloc((void *)(base + d), size, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE))) return p;
    }
    return NULL;
}
static unsigned char *put(unsigned char *p, const char *b, int n) { while (n--) *p++ = (unsigned char)*b++; return p; }
static unsigned char *put64(unsigned char *p, const void *t) { uint64_t v = (uint64_t)(uintptr_t)t; int i; for (i = 0; i < 8; i++) *p++ = (unsigned char)(v >> (8 * i)); return p; }
static unsigned char *put_jmp(unsigned char *p, const void *t) { return put64(put(p, "\xFF\x25\0\0\0\0", 6), t); }
static int hook(const char *what, unsigned char *at, int n, const unsigned char *to)   /* n >= 5 bytes: jmp rel32 + nops */
{
    unsigned char b[16]; int64_t rel = to - (at + 5); int i;
    b[0] = 0xE9; for (i = 0; i < 4; i++) b[1 + i] = (unsigned char)((uint64_t)rel >> (8 * i));
    for (i = 5; i < n; i++) b[i] = 0x90;
    return m_host->write(what, at, b, n);
}
/* entry detour: near stub at m jumps to fn; returns the trampoline that runs the n moved bytes and goes on */
static unsigned char *detour(const char *what, unsigned char *at, int n, const void *fn, unsigned char *m)
{
    unsigned char *tr = m + 16, *p; int i;
    put_jmp(m, fn);
    for (p = tr, i = 0; i < n; i++) *p++ = at[i];
    put_jmp(p, at + n);
    return hook(what, at, n, m) ? tr : NULL;
}

static int m_dist(const unsigned char *a, const unsigned char *b) { int64_t d = a - b; return d > -0x7fff0000LL && d < 0x7fff0000LL; }   /* a rel32 reaches */

static void check_install(unsigned char *run1, unsigned char *m)   /* slots 600h - 8ffh of the census's near page */
{
    unsigned char *e = m_host->find("engine: mt_run2", k_mt_run2_pat, MPAT_LEN(k_mt_run2_pat)), *p; int i;
    if (!e || !m_dist(e, m) || !m_dist(run1, m)) return;
    if (run1[0] != 0x40 || run1[1] != 0x57 || run1[2] != 0x48 || run1[3] != 0x83 || run1[4] != 0xEC) { mlog("engine: mt_check: the run function's entry is not as expected: off"); return; }
    for (i = 0; i < LANES; i++) if (!(k_tr[i].t = VirtualAlloc(NULL, KMAX * sizeof(struct ktask), MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE))) { mlog("engine: mt_check: no memory: off"); return; }
    /* before the task: k_begin(rbp - 30h, r14d, r12d); after it: k_end(r12d). At both places the engine is about to load or has just used all volatile registers */
    p = put(m + 0x700, "\x48\x8D\x4D\xD0\x44\x89\xF2\x45\x89\xE0\x48\xB8", 12); p = put64(p, (const void *)k_begin); p = put(p, "\xFF\xD0", 2);
    for (i = 0; i < 8; i++) *p++ = e[i];
    put_jmp(p, e + 8);
    p = put(m + 0x780, "\x44\x89\xE1\x48\xB8", 5); p = put64(p, (const void *)k_end); p = put(p, "\xFF\xD0", 2);
    for (i = 0; i < 8; i++) *p++ = e[0x20 + i];
    put_jmp(p, e + 0x28);
    g_run1x = (run1x_fn)(void *)(m + 0x610); FlushInstructionCache(GetCurrentProcess(), m, 4096);
    if (!detour("engine: mt_run1x", run1, 6, (const void *)on_run1, m + 0x600)) return;
    if (!hook("engine: mt_run2", e, 8, m + 0x700) || !hook("engine: mt_run2 end", e + 0x20, 8, m + 0x780)) return;
    k_on = 1; mlog("engine: mt_check: on (test, logging only)");
}
static void census_install(int secs)
{
    unsigned char *ph = m_host->find("engine: mt_phase", k_mt_phase_pat, MPAT_LEN(k_mt_phase_pat));
    unsigned char *ar = m_host->find("engine: mt_arrive", k_mt_arrive_pat, MPAT_LEN(k_mt_arrive_pat));
    unsigned char *lv = m_host->find("engine: mt_leave", k_mt_leave_pat, MPAT_LEN(k_mt_leave_pat));
    unsigned char *rn = m_host->find("engine: mt_run1", k_mt_run1_pat, MPAT_LEN(k_mt_run1_pat)), *m, *p, *fn; int i;
    if (!ph || !ar || !lv || !rn) return;
    fn = ar + 16 + *(int32_t *)(ar + 12);
    if (fn[0] != 0x40 || fn[1] != 0x57 || fn[2] != 0x48 || fn[3] != 0x83 || fn[4] != 0xEC) { mlog("engine: mt_census: the arrive function's entry is not as expected: off"); return; }
    m = m_near(ph, 4096); if (!m) { mlog("engine: mt_census: no memory within 2 GB: off"); return; }
    g_count = (unsigned char **)(rn + 0x18 + *(int32_t *)(rn + 0x14));
    g_secs = secs < 5 ? 5 : secs; QueryPerformanceFrequency(&g_qf);
    for (i = 0; i < LANES; i++) g_cur[i] = -1;
    g_leave = (leave_fn)(void *)(m + 0x110); g_arrive = (arrive_fn)(void *)(m + 0x210);   /* set before the hooks go in */
    /* phase hook: save the volatile integer registers, on_phase_top(r12d, ebx, r9, r13), restore, the 8 moved bytes, back */
    p = put(m, "\x50\x51\x52\x41\x50\x41\x51\x41\x52\x41\x53\x48\x83\xEC\x28\x44\x89\xE1\x89\xDA\x4D\x89\xC8\x4D\x89\xE9\x48\xB8", 28);
    p = put64(p, (const void *)on_phase_top);
    p = put(p, "\xFF\xD0\x48\x83\xC4\x28\x41\x5B\x41\x5A\x41\x59\x41\x58\x5A\x59\x58", 17);
    for (i = 0; i < 8; i++) *p++ = ph[i];
    put_jmp(p, ph + 8);
    if (!detour("engine: mt_leave", lv, 6, (const void *)on_leave, m + 0x100)) return;
    if (!detour("engine: mt_arrive", fn, 6, (const void *)on_arrive, m + 0x200)) return;
    if (!hook("engine: mt_phase", ph, 8, m)) return;
    if (GetPrivateProfileIntA("engine", "mt_detail", 0, m_host->ini) <= 0) goto done;
    if ((fn = m_host->find("engine: mt_hbu", k_mt_hbu_pat, MPAT_LEN(k_mt_hbu_pat))) && m_dist(fn, m)) { g_hbu = (hbu_fn)(void *)(m + 0x310); detour("engine: mt_hbu", fn, 5, (const void *)on_hbu, m + 0x300); }
    if ((fn = m_host->find("engine: mt_hbg", k_mt_hbg_pat, MPAT_LEN(k_mt_hbg_pat))) && m_dist(fn, m)) { g_hbg = (hbg_fn)(void *)(m + 0x410); detour("engine: mt_hbg", fn, 5, (const void *)on_hbg, m + 0x400); }
    if ((fn = m_host->find("engine: mt_ev", k_mt_ev_pat, MPAT_LEN(k_mt_ev_pat))) && m_dist(fn, m)) detour("engine: mt_ev", fn, 5, (const void *)on_ev, m + 0x500);
done:
    if (GetPrivateProfileIntA("engine", "mt_check", 0, m_host->ini) > 0) check_install(rn - 6, m);
    FlushInstructionCache(GetCurrentProcess(), m, 4096);
    mlog("engine: mt_census: on (logging only)");
}
static int memcmp_(const void *a, const void *b, int n) { const unsigned char *x = a, *y = b; while (n--) if (*x++ != *y++) return 1; return 0; }
static unsigned char *f_call(unsigned char *at) { return at[0] == 0xE8 ? at + 5 + *(int32_t *)(at + 1) : NULL; }
static unsigned char *f_lea(unsigned char *at, int op) { return at[0] == 0x48 && at[1] == op && (at[2] == 0x05 || at[2] == 0x0D) ? at + 7 + *(int32_t *)(at + 3) : NULL; }
/* Under 6 CPUs the loop has never run in the real game (only its test program, on 2): then it stays off. mt_fast=2: there too, for tests. The number is the one the process may use (Windows' own, not the one aff_cpus tells the game). */
static int fast_cpus(int want)
{
    DWORD_PTR p = 0, all = 0; int n = 0; char l[160], *q;
    if (!GetProcessAffinityMask(GetCurrentProcess(), &p, &all) || !p) return 1;   /* not known: as before */
    for (; p; p &= p - 1) n++;
    if (n >= LANES) return 1;
    q = m_cat(l, "engine: mt_fast: only "); q = m_dec(q, (uint64_t)n); m_cat(q, want == 2 ? " CPUs: on all the same (mt_fast=2, test)" : " CPUs, fewer than its 6 lanes: off"); mlog(l);
    return want == 2;
}
static void fast_install(int help, int grain_us, int batch, int shake)
{
    unsigned char *e = m_host->find("engine: mt_lane", k_mt_lane_pat, MPAT_LEN(k_mt_lane_pat)), *poll, *pop, *m, *t; int l; LARGE_INTEGER q0, q1, qf; uint64_t t0;
    if (!e) return;
    poll = f_call(e + 0x61);
    f.name = (name_fn)(void *)f_call(e + 0x123); pop = f_call(e + 0x20C); f.run1 = (run1_fn)(void *)f_call(e + 0x2DB); f.clear = (clear_fn)(void *)f_call(e + 0x2F9);
    f.reg = (unsigned char **)f_lea(e + 0xD8, 0x8B); f.noname = (const char *)f_lea(e + 0x12B, 0x8D);
    /* poll + 0EFh: mov rcx,[rcx+20h]; call the deferred deletes */
    if (poll && poll[0xEF] == 0x48 && poll[0xF0] == 0x8B && poll[0xF1] == 0x49 && poll[0xF2] == 0x20) f.del = (del_fn)(void *)f_call(poll + 0xF3);
    /* the pop: add rcx,88h; or edx,-1 .. call enter (+2Eh); cmp [rdi+70h],0 (+35h); .. call leave (+9Ah) */
    if (pop && !memcmp_(pop + 0x27, "\x48\x81\xC1\x88\0\0\0", 7) && !memcmp_(pop + 0x35, "\x48\x83\x7F\x70\0", 5)) { f.enter = (enter_fn)(void *)f_call(pop + 0x2E); f.leave = (leave2_fn)(void *)f_call(pop + 0x9A); }
    if (!f.name || !f.enter || !f.leave || !f.run1 || !f.clear || !f.reg || !f.noname || !f.del) { mlog("engine: mt_fast: the lane loop's calls are not where they were: off"); return; }
    for (l = 1; l < LANES; l++) if (!(f_slot[l].ev = CreateEventA(NULL, FALSE, FALSE, NULL))) { mlog("engine: mt_fast: no events: off"); return; }
    /* ticks a microsecond, over 5 ms */
    QueryPerformanceFrequency(&qf); QueryPerformanceCounter(&q0); t0 = tsc(); Sleep(5); QueryPerformanceCounter(&q1);
    f.us = (tsc() - t0) * (uint64_t)qf.QuadPart / 1000000 / (uint64_t)(q1.QuadPart - q0.QuadPart); if (!f.us) f.us = 1;
    f.grain = f.us * (uint64_t)grain_us; f.help = help; f.batch = batch; f.shake = shake;
    m = m_near(e, 4096); if (!m) { mlog("engine: mt_fast: no memory within 2 GB: off"); return; }
    f.orig = (lane_fn)(void *)(m + 16);   /* before the hook goes in */
    t = detour("engine: mt_lane", e, 5, (const void *)fast_lane, m);
    FlushInstructionCache(GetCurrentProcess(), m, 4096);
    mlog(t ? "engine: mt_fast: installed" : "engine: mt_fast: not written: off");
}

/* ---- fx_half / fx_off: the effects' update less often (our notes) ---- */
/* The game calls update(scene, seconds) once a frame for each effect scene. fx_half=1: every second call is left out and its seconds go into the next one. fx_off=N (ceiling TEST, not for play): N seconds as always, N seconds
 * without any update (effects stand still), in turn, each stretch with one log line: calls, wall time, time inside the update. The line's time is the stretch's end, for the frame log. */
typedef void (__fastcall *fx_fn)(void *, float);
static fx_fn fx_o; static int fx_half, fx_off; static struct { void *s; float owed; int odd; } fx_s[8]; static struct { int out; uint32_t n; uint64_t in; LARGE_INTEGER t0; } fx_w; static LARGE_INTEGER fx_f;
static void __fastcall fx_h(void *scene, float dt)
{
    LARGE_INTEGER a, b; int i;
    if (fx_off) {
        QueryPerformanceCounter(&a); if (!fx_w.t0.QuadPart) fx_w.t0 = a;
        if (a.QuadPart - fx_w.t0.QuadPart >= (LONGLONG)fx_off * fx_f.QuadPart) {
            char l[240], *p = m_cat(l, fx_w.out ? "engine: fx_off: update LEFT OUT: calls " : "engine: fx_off: update as always: calls "); p = m_dec(p, fx_w.n); p = m_cat(p, ", ms "); p = m_dec(p, (uint64_t)(a.QuadPart - fx_w.t0.QuadPart) * 1000 / fx_f.QuadPart);
            p = m_cat(p, ", us in the update a call "); p = m_dec(p, fx_w.n ? fx_w.in * 1000000 / (uint64_t)fx_f.QuadPart / fx_w.n : 0); p = m_cat(p, ", qpc us at the end "); m_dec(p, (uint64_t)a.QuadPart / 10 * 10000000 / (uint64_t)fx_f.QuadPart); mlog(l);
            fx_w.out ^= 1; fx_w.n = 0; fx_w.in = 0; fx_w.t0 = a;
        }
        fx_w.n++; if (fx_w.out) return;
        fx_o(scene, dt); QueryPerformanceCounter(&b); fx_w.in += (uint64_t)(b.QuadPart - a.QuadPart); return;
    }
    for (i = 0; i < 8 && fx_s[i].s && fx_s[i].s != scene; i++) ;
    if (i == 8) { fx_o(scene, dt); return; }   /* more scenes than known: as always */
    fx_s[i].s = scene;
    if ((fx_s[i].odd ^= 1)) { fx_s[i].owed += dt; return; }
    dt += fx_s[i].owed; fx_s[i].owed = 0; fx_o(scene, dt);
}
static void fx_install(void)
{
    unsigned char *f = m_host->find("engine: fx_half", k_fx_update_pat, MPAT_LEN(k_fx_update_pat)), *m;
    if (!f || !(m = m_near(f, 4096))) { mlog("engine: fx_half / fx_off: off"); return; }
    QueryPerformanceFrequency(&fx_f); fx_o = (fx_fn)(void *)(m + 0x10);
    mlog(!detour("engine: fx_half", f, 6, (const void *)fx_h, m) ? "engine: fx_half / fx_off: off" : fx_off ? "engine: fx_off: on (test: effects stand still in turn)" : "engine: fx_half: on: effects move in every second frame");
}

/* ---- mt_outer: hooks ---- */
typedef BOOL (WINAPI *oc_peek_fn)(MSG *, HWND, UINT, UINT, UINT); typedef BOOL (WINAPI *oc_get_fn)(MSG *, HWND, UINT, UINT); typedef LRESULT (WINAPI *oc_disp_fn)(const MSG *); typedef uint64_t (__fastcall *oc_timer_fn)(void *);
static oc_peek_fn oc_peek; static oc_get_fn oc_get; static oc_disp_fn oc_disp; static oc_timer_fn oc_timer; static DWORD oc_main;
static BOOL WINAPI oc_h_peek(MSG *m, HWND w, UINT a, UINT b, UINT f) { uint64_t t = tsc(); BOOL v = oc_peek(m, w, a, b, f); if (GetCurrentThreadId() == oc_main) oc_add("PeekMessageW", __builtin_return_address(0), t); return v; }
static BOOL WINAPI oc_h_get(MSG *m, HWND w, UINT a, UINT b) { uint64_t t = tsc(); BOOL v = oc_get(m, w, a, b); if (GetCurrentThreadId() == oc_main) oc_add("GetMessageW", __builtin_return_address(0), t); return v; }
static LRESULT WINAPI oc_h_disp(const MSG *m) { uint64_t t = tsc(); LRESULT v = oc_disp(m); if (GetCurrentThreadId() == oc_main) oc_add("DispatchMessageW", __builtin_return_address(0), t); return v; }
static uint64_t __fastcall oc_h_timer(void *o) { uint64_t t = tsc(), v = oc_timer(o); if (GetCurrentThreadId() == oc_main) oc_add("frame timer", __builtin_return_address(0), t); return v; }
static int oc_slot(const char *name, void *fn, void *orig)   /* the exe's own import slot of user32!name */
{
    unsigned char *b = (unsigned char *)GetModuleHandleW(NULL); IMAGE_NT_HEADERS64 *nt = (IMAGE_NT_HEADERS64 *)(b + ((IMAGE_DOS_HEADER *)b)->e_lfanew); IMAGE_IMPORT_DESCRIPTOR *d; uint64_t v = (uint64_t)(uintptr_t)fn;
    if (!nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress) return 0;
    for (d = (IMAGE_IMPORT_DESCRIPTOR *)(b + nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress); d->Name; d++) {
        IMAGE_THUNK_DATA64 *n; uint64_t *slot = (uint64_t *)(b + d->FirstThunk); const char *dn = (const char *)(b + d->Name);
        if ((dn[0] | 32) != 'u' || (dn[1] | 32) != 's' || (dn[2] | 32) != 'e' || (dn[3] | 32) != 'r' || dn[4] != '3' || dn[5] != '2' || !d->OriginalFirstThunk) continue;
        for (n = (IMAGE_THUNK_DATA64 *)(b + d->OriginalFirstThunk); n->u1.AddressOfData; n++, slot++) {
            const char *f, *q = name; if (IMAGE_SNAP_BY_ORDINAL64(n->u1.Ordinal)) continue;
            for (f = ((IMAGE_IMPORT_BY_NAME *)(b + n->u1.AddressOfData))->Name; *q && *f == *q; f++, q++) ;
            if (!*f && !*q) { *(uint64_t *)orig = *slot; return m_host->write("engine: mt_outer import slot", (unsigned char *)slot, (const unsigned char *)&v, 8) != 0; }
        }
    }
    return 0;
}
static void outer_install(void)
{
    unsigned char *f = m_host->find("engine: mt_outer timer", k_mt_timer_pat, MPAT_LEN(k_mt_timer_pat)), *m; int a, b, c, t = 0;
    oc_main = GetCurrentThreadId();   /* SteamAPI_Init's caller: main */
    a = oc_slot("PeekMessageW", (void *)oc_h_peek, &oc_peek); b = oc_slot("GetMessageW", (void *)oc_h_get, &oc_get); c = oc_slot("DispatchMessageW", (void *)oc_h_disp, &oc_disp);
    if (f && (m = m_near(f, 4096))) { oc_timer = (oc_timer_fn)(void *)(m + 0x10); t = detour("engine: mt_outer", f, 5, (const void *)oc_h_timer, m) != 0; }
    oc_on = 1; mlog(a && b && c && t ? "engine: mt_outer: on: frame timer and window messages timed" : "engine: mt_outer: only a part of it is in (missing calls do not appear)");
}

/* ---- mt_pump ---- */
typedef BOOL (WINAPI *peek_fn)(MSG *, HWND, UINT, UINT, UINT);
static peek_fn *g_peek; static int g_pump_n; static uint32_t g_pump_i; static DWORD g_pump_t;
static BOOL WINAPI h_peek(MSG *m, HWND w, UINT a, UINT b, UINT rm)
{
    DWORD t = GetTickCount(); BOOL got; int i;
    g_pump_calls++;
    if (++g_pump_i % (uint32_t)g_pump_n && t - g_pump_t < 50) { if (g_pump_i == 600) mlog("engine: mt_pump: live: 600 calls"); return FALSE; }
    g_pump_t = t; g_pump_looked++; got = (*g_peek)(m, w, a, b, rm);
    if (got && g_secs) for (i = 0; i < 32; i++) if (g_msg[i].msg == m->message || !g_msg[i].n) { g_msg[i].msg = m->message; g_msg[i].n++; break; }
    return got;
}
static void pump_install(int n)
{
    unsigned char *e = m_host->find("engine: mt_pump", k_mt_pump_pat, MPAT_LEN(k_mt_pump_pat)), *m, b[6]; int64_t rel; int i;
    if (!e || !(m = m_near(e, 4096))) return;
    e += 0x34; g_peek = (peek_fn *)(void *)(e + 6 + *(int32_t *)(e + 2)); g_pump_n = n;   /* the import slot: later hooks of it still count */
    put_jmp(m, (const void *)h_peek); FlushInstructionCache(GetCurrentProcess(), m, 64);
    rel = m - (e + 5); b[0] = 0xE8; for (i = 0; i < 4; i++) b[1 + i] = (unsigned char)((uint64_t)rel >> (8 * i)); b[5] = 0x90;
    if (m_host->write("engine: mt_pump", e, b, 6)) mlog("engine: mt_pump: on");
}

/* ---- mt_level0 ---- */
struct gfx_list { void *data; uint64_t count; };
typedef void (__fastcall *l0_fn)(uint64_t *out, void *vm, struct gfx_list *list, void *name, void *domain);
static l0_fn l0_orig; static volatile LONG l0_off, l0_live;
static struct { volatile uint64_t key; volatile LONG n; } l0_tab[64];
static void __fastcall h_level0(uint64_t *out, void *vm, struct gfx_list *list, void *name, void *domain, const char *path)
{
    const char *w = "_level0", *q = path; uint64_t k; int i;
    while (*w && *q == *w) q++, w++;
    if (*w || *q || l0_off) { InterlockedIncrement(&l0_other); l0_orig(out, vm, list, name, domain); return; }
    InterlockedIncrement(&l0_calls);
    k = (uint64_t)(uintptr_t)vm; k = (k ^ k >> 29) * 0x9E3779B97F4A7C15ull + (uint64_t)(uintptr_t)list; k = (k ^ k >> 31) * 0xBF58476D1CE4E5B9ull + (uint64_t)(uintptr_t)list->data;
    k = (k ^ k >> 29) * 0x94D049BB133111EBull + list->count; k = (k ^ k >> 32) * 0x9E3779B97F4A7C15ull + (uint64_t)(uintptr_t)domain; k |= 1;
    i = (int)(k >> 58);   /* one place for each key; a clash only means more full searches */
    if (l0_tab[i].key == k && InterlockedIncrement(&l0_tab[i].n) & 63) { if (!l0_live && !InterlockedExchange(&l0_live, 1)) mlog("engine: mt_level0: live: first search skipped"); return; }   /* not found: out stays empty, as the caller made it */
    InterlockedIncrement(&l0_run);
    l0_orig(out, vm, list, name, domain);
    /* the caller's own test for "not found": no value, or a slot of 1 or 2 with nothing else (the search leaves the last class file it tried in
     * the value). It then only releases the value, so for a skipped search the empty one the caller made is the same. */
    if (!(out[2] & 0x1f) || out[0] == 1 || ((out[0] & 2) && !(out[0] & ~2ull))) l0_tab[i].key = k;
    else if (!InterlockedExchange(&l0_off, 1)) {
        char b[160], *p2 = m_cat(b, "engine: mt_level0: the search found something: off; slot "); p2 = m_dec(p2, out[0]); p2 = m_cat(p2, ", value type "); m_dec(p2, out[2] & 0xffffffff); mlog(b);
    }
}
static void level0_install(void)
{
    unsigned char *e = m_host->find("engine: mt_level0", k_mt_level0_pat, MPAT_LEN(k_mt_level0_pat)), *m, *p, b[5]; int64_t rel; int i;
    if (!e || !(m = m_near(e, 4096))) return;
    e += 0x1B; if (!(l0_orig = (l0_fn)(void *)f_call(e))) return;
    p = put(m, "\x48\x89\x7C\x24\x30", 5);   /* the path (rdi) as the sixth argument: a free outgoing slot of the caller */
    put_jmp(p, (const void *)h_level0); FlushInstructionCache(GetCurrentProcess(), m, 64);
    rel = m - (e + 5); b[0] = 0xE8; for (i = 0; i < 4; i++) b[1 + i] = (unsigned char)((uint64_t)rel >> (8 * i));
    if (m_host->write("engine: mt_level0", e, b, 5)) mlog("engine: mt_level0: on");
}
#include "sek_textlock.h"
/* ---- mt_textlock ---- */
/* Layout: patterns_engine_main.txt, mt_text_*. The lock is looked up each time the way the game does it (manager -> queue -> critical section); a
 * manager without a queue has no clean-up yet, or is being shut down: then there is no lock to take, as before. */
typedef uint64_t (__fastcall *t_fn)(void *);
static struct { t_fn rm, add, pass, move, run; void *volatile walking; volatile LONG bare; } tx;
/* mt_textcount=1 (logging only, 2026-12-25): how often the four hooks are called, on the thread that installed them (main) and on others; a line every 20 s, written by the clean-up's walk (once a frame) */
static struct { int on; DWORD main; volatile LONG n[4][2]; ULONGLONG t; } tc;
static void t_count(int k)
{
    static const char *const nm[4] = { " removal ", ", addition ", ", clean-up ", ", move " }; ULONGLONG t; char l[240], *p; int i;
    InterlockedIncrement(&tc.n[k][GetCurrentThreadId() != tc.main]);
    if (k != 2 || (t = GetTickCount64()) - tc.t < 20000) return;
    p = m_cat(l, "engine: mt_textcount: calls in "); p = m_dec(p, tc.t ? t - tc.t : 0); p = m_cat(p, " ms, main/others:"); tc.t = t;
    for (i = 0; i < 4; i++) { p = m_cat(p, nm[i]); p = m_dec(p, (uint64_t)InterlockedExchange(&tc.n[i][0], 0)); p = m_cat(p, "/"); p = m_dec(p, (uint64_t)InterlockedExchange(&tc.n[i][1], 0)); }
    mlog(l);
}
/* The lock itself, with its time limit and its lines in the log: sek_textlock.h. NULL = go on without it (none there, or not got within mt_textlock_ms) and do not give it back. */
static void t_say(const char *l) { mlog(l); }
#ifdef SEK_TEXTHOLD   /* test builds only: [engine] mt_texthold=N ms: the lock is held on purpose. mt_texthold_side 0: by the draw thread's clean-up (main stands still then by itself: it waits for the draw thread in every frame), 1: by a removal or addition,
 * 2: by a thread of its own, which nobody waits for: the one that shows the limit on both sides. mt_texthold_wait=1: only main waits for the lock, the others pass when it is held (the draw thread comes by in every frame and would run into the limit first).
 * Side 1 is main only: additions come from the draw thread too. mt_texthold_from: seconds after the first clean-up (75); mt_texthold_every: again after so many ms (0: once) */
static struct { int ms, side, every, wait; DWORD main; ULONGLONG next; volatile LONG busy, n; CRITICAL_SECTION *volatile cs; } th = { -1 };
static void t_hold_say(void) { static const char *const w[3] = { "the clean-up", "a removal or addition", "a thread of the test" }; char l[120]; if (++th.n <= 3) { m_dec(m_cat(m_cat(m_cat(l, "engine: TEST: mt_texthold: held by "), w[th.side]), ", ms "), (uint64_t)th.ms); mlog(l); } }
static DWORD WINAPI t_holder(void *v)
{
    (void)v;
    do { while (GetTickCount64() < th.next || !th.cs) Sleep(5); if (tl_take(th.cs, "a thread of the test")) { t_hold_say(); Sleep((DWORD)th.ms); tl_give(th.cs); if (th.n <= 3) mlog("engine: TEST: mt_texthold: let go"); } th.next = GetTickCount64() + (ULONGLONG)th.every; } while (th.every);
    return 0;
}
static void t_hold(int side)
{
    ULONGLONG t = GetTickCount64();
    if (side == 1 && GetCurrentThreadId() != th.main) return;
    if (th.ms < 0) { th.side = (int)GetPrivateProfileIntA("engine", "mt_texthold_side", 0, m_host->ini); th.every = (int)GetPrivateProfileIntA("engine", "mt_texthold_every", 0, m_host->ini); th.next = t + 1000ull * GetPrivateProfileIntA("engine", "mt_texthold_from", 75, m_host->ini); th.ms = (int)GetPrivateProfileIntA("engine", "mt_texthold", 0, m_host->ini);
        if (th.side < 0 || th.side > 2) th.side = 0; if (th.ms > 0 && th.side == 2) CloseHandle(CreateThread(NULL, 0, t_holder, NULL, 0, NULL)); }
    if (th.ms <= 0 || side != th.side || t < th.next || InterlockedExchange(&th.busy, 1)) return;
    th.next = th.every ? t + (ULONGLONG)th.ms + (ULONGLONG)th.every : ~0ull; t_hold_say(); Sleep((DWORD)th.ms); if (th.n <= 3) mlog("engine: TEST: mt_texthold: let go"); InterlockedExchange(&th.busy, 0);
}
static int t_passes(CRITICAL_SECTION *cs) { if (!th.wait || GetCurrentThreadId() == th.main) return 0; if (!TryEnterCriticalSection(cs)) return 1; LeaveCriticalSection(cs); return 0; }
#else
#define t_hold(side) ((void)0)
#endif
static CRITICAL_SECTION *t_lock(void *mgr, const char *what)
{
    char *q; CRITICAL_SECTION *cs;
    if (!mgr || !(q = *(char *volatile *)((char *)mgr + 0x1070)) || !(cs = *(CRITICAL_SECTION **)(q + 0x10))) return NULL;
#ifdef SEK_TEXTHOLD
    if (t_passes(cs)) return NULL;
#endif
    if (!tl_take(cs, what)) return NULL;
    if (cs->RecursionCount == 1) t_hold(1);
    return cs;
}
/* The draw thread's side: the game takes this lock itself in the queue's run, without a limit, and holds it through the whole clean-up (it may ask the graphics card again and again there, 0x2215e90). Taken here first, with the
 * limit; the game's own take inside is then a nested one. Not got: this clean-up is left out, its work stays in the queue for the next frame: never a clean-up without the lock. */
static uint64_t __fastcall t_run(void *queue)
{
    CRITICAL_SECTION *cs = queue ? *(CRITICAL_SECTION *volatile *)((char *)queue + 0x10) : NULL; uint64_t v; static volatile LONG seen;
    if (!cs) return tx.run(queue);
    if (!InterlockedExchange(&seen, 1)) mlog("engine: mt_textlock: the clean-up's own take has the limit too");
#ifdef SEK_TEXTHOLD
    if (t_passes(cs)) return 0;
#endif
    if (!tl_take(cs, "the draw thread's clean-up")) return 0;
#ifdef SEK_TEXTHOLD
    th.cs = cs;
#endif
    if (cs->RecursionCount == 1) t_hold(0);
    v = tx.run(queue); tl_give(cs); return v;
}
static uint64_t __fastcall t_rm(void *b)
{
    CRITICAL_SECTION *cs = NULL; void *mgr = *(void **)((char *)b + 0x18), *was = NULL; uint64_t v; if (tc.on) t_count(0);
    /* In a list, or with glyphs left (+30h: how many; the game gives them back to the manager): the manager is alive. Otherwise it may be long gone, so
     * it is only looked at while a clean-up or a removal of it is running, which may have cleared this entry's flags and still be busy with it. */
    if (*(volatile int *)((char *)b + 0x20) & 6 || *(volatile uint64_t *)((char *)b + 0x30) || (mgr && tx.walking == mgr)) cs = t_lock(mgr, "a removal");
    /* The clean-up also throws out glyph slots and removes the entries that still use them (0x21f8750 -> 0x21f9f60 -> here), and main may close the same text
     * right then. A removal clears flags and count first and frees the rest after: marked as busy until its end, so the other side waits for all of it. */
    if (cs) was = InterlockedExchangePointer(&tx.walking, mgr);
    v = tx.rm(b); if (cs) { InterlockedExchangePointer(&tx.walking, was); tl_give(cs); }
    return v;
}
static uint64_t __fastcall t_add(void *b)
{
    CRITICAL_SECTION *cs; uint64_t v; if (tc.on) t_count(1);
    if (*(volatile int *)((char *)b + 0x20) & 6) return tx.add(b);   /* in a list already: nothing is changed */
    cs = t_lock(*(void **)((char *)b + 0x18), "an addition"); v = tx.add(b); if (cs) tl_give(cs);
    return v;
}
static uint64_t t_walk(void *mgr, t_fn fn, const char *what)
{
    CRITICAL_SECTION *cs = t_lock(mgr, what); void *was; uint64_t v;
    if (!cs) return fn(mgr);   /* no lock, no mark: two threads' marks would cross and one stay for good, and main would then look at a manager that may be gone (review, 2026-12-25) */
    if (cs->RecursionCount == 1 && !InterlockedExchange(&tx.bare, 1)) mlog("engine: mt_textlock: the game also walks the list without its lock (now taken)");
    was = InterlockedExchangePointer(&tx.walking, mgr); v = fn(mgr); InterlockedExchangePointer(&tx.walking, was);
    tl_give(cs);
    return v;
}
static uint64_t __fastcall t_pass(void *mgr) { if (tc.on) t_count(2); return t_walk(mgr, tx.pass, "the clean-up"); }
static uint64_t __fastcall t_move(void *mgr) { if (tc.on) t_count(3); return t_walk(mgr, tx.move, "the list's move"); }
static void text_install(void)
{
    unsigned char *a[5], *m, *run, *q; int i;
    static const int n[5] = { 6, 5, 5, 5, 5 };
    const void *const to[5] = { (const void *)t_rm, (const void *)t_add, (const void *)t_pass, (const void *)t_move, (const void *)t_run };
    a[0] = m_host->find("engine: mt_textlock rm", k_mt_text_rm_pat, MPAT_LEN(k_mt_text_rm_pat));
    a[1] = m_host->find("engine: mt_textlock add", k_mt_text_add_pat, MPAT_LEN(k_mt_text_add_pat));
    a[2] = m_host->find("engine: mt_textlock pass", k_mt_text_pass_pat, MPAT_LEN(k_mt_text_pass_pat));
    a[3] = m_host->find("engine: mt_textlock move", k_mt_text_move_pat, MPAT_LEN(k_mt_text_move_pat));
    run = m_host->find("engine: mt_textlock run", k_mt_text_run_pat, MPAT_LEN(k_mt_text_run_pat));
    a[4] = run;
    q = m_host->find("engine: mt_textlock q", k_mt_text_q_pat, MPAT_LEN(k_mt_text_q_pat));
    if (!a[0] || !a[1] || !a[2] || !a[3] || !run || !q) { mlog("engine: mt_textlock: off"); return; }
    q += MPAT_LEN(k_mt_text_q_pat); if (q + 4 + *(int32_t *)q != run) { mlog("engine: mt_textlock: the queue's call is not as expected: off"); return; }
    if (!(m = m_near(a[0], 4096))) { mlog("engine: mt_textlock: no memory within 2 GB: off"); return; }
    for (i = 0; i < 5; i++) if (!m_dist(a[i], m)) { mlog("engine: mt_textlock: too far: off"); return; }
    tx.rm = (t_fn)(void *)(m + 0x10); tx.add = (t_fn)(void *)(m + 0x110); tx.pass = (t_fn)(void *)(m + 0x210); tx.move = (t_fn)(void *)(m + 0x310); tx.run = (t_fn)(void *)(m + 0x410);
#ifdef SEK_TEXTHOLD
    th.main = GetCurrentThreadId(); th.wait = (int)GetPrivateProfileIntA("engine", "mt_texthold_wait", 0, m_host->ini);
#endif
    tl.say = t_say; tl.limit = (int)GetPrivateProfileIntA("engine", "mt_textlock_ms", 2000, m_host->ini); if (tl.limit < 0) tl.limit = 0;
    for (i = 4; i >= 0; i--) if (!detour("engine: mt_textlock", a[i], n[i], to[i], m + 0x100 * i)) { mlog("engine: mt_textlock: only a part of it is in"); return; }   /* each part is safe on its own */
    FlushInstructionCache(GetCurrentProcess(), m, 4096); mlog("engine: mt_textlock: on"); if (tc.on) mlog("engine: mt_textcount: on");
}
#endif

#ifdef SEK_RWMAP
void *sek_rw_detour(const short *pat, int n, int len, const void *fn)
{
    unsigned char *a = m_host->find("engine: rwmap: the recording step", pat, n), *m; if (!a || !(m = m_near(a, 4096))) return NULL;
    return detour("engine: rwmap: the recording step", a, len, fn, m);
}
#endif
/* the process's first thread is the game's main thread (WinMain runs its loop there) */
static void prio_install(int want)
{
    HANDLE h, t; THREADENTRY32 e; DWORD best = 0, pid = GetCurrentProcessId(); ULONGLONG bt = ~0ull; char b[160], *q; int was, now;
    if (want != 1 && want != 2) { mlog("engine: mt_prio: 1 or 2 only: off"); return; }
    h = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0); if (h == INVALID_HANDLE_VALUE) { mlog("engine: mt_prio: no thread list: off"); return; }
    e.dwSize = sizeof e;
    if (Thread32First(h, &e)) do {
        FILETIME c, x, k, u; ULONGLONG v; if (e.th32OwnerProcessID != pid || !(t = OpenThread(THREAD_QUERY_LIMITED_INFORMATION, FALSE, e.th32ThreadID))) continue;
        if (GetThreadTimes(t, &c, &x, &k, &u) && (v = (ULONGLONG)c.dwHighDateTime << 32 | c.dwLowDateTime) < bt) { bt = v; best = e.th32ThreadID; }
        CloseHandle(t);
    } while (Thread32Next(h, &e));
    CloseHandle(h);
    /* full access: Wine refuses SetThreadPriority with the limited right that Windows takes (Thor, 2026-12-25) */
    if (!best || !(t = OpenThread(THREAD_SET_INFORMATION | THREAD_QUERY_INFORMATION, FALSE, best))) { mlog("engine: mt_prio: main thread not found: off"); return; }
    was = GetThreadPriority(t); if (was < want) SetThreadPriority(t, want); now = GetThreadPriority(t); CloseHandle(t);
    q = m_cat(b, now == want ? "engine: mt_prio: on: main (thread " : "engine: mt_prio: NOT set: main (thread "); q = m_dec(q, best); q = m_cat(q, best == GetCurrentThreadId() ? ", this one) from " : ", not this one) from ");
    q = m_cat(q, was < 0 ? "-" : ""); q = m_dec(q, (uint64_t)(was < 0 ? -was : was)); q = m_cat(q, " to "); q = m_cat(q, now < 0 ? "-" : ""); m_dec(q, (uint64_t)(now < 0 ? -now : now)); mlog(b);
}

#ifdef SEK_MAIN_PATTERNS
/* ---- mt_uiwait ---- */
typedef uint64_t (__fastcall *ui_ms)(void *, int); typedef uint64_t (__fastcall *ui_pp)(void *, void *);
static struct { unsigned char *obj; ui_ms lock, wait; ui_pp reset, unlock; int mode; unsigned char *lost; uint64_t frames, open, worst, all; ULONGLONG said; } ui;
/* in place of a call of an empty function at the end of the draw step, for drawn and undrawn frames (main only). The job's object: +8 its fence (+20h: work not done yet; NULL once somebody has waited, and before the menus exist), +10h its lock.
 * Its address is read out of the game's getter, which is not called: its first call builds the object, and that is the game's to do (review, 2026-12-27). The empty function it stands for is not called either. */
static uint64_t __fastcall ui_drawn(void *a, void *b)
{
    unsigned char *o = ui.obj, *f; (void)a; (void)b; ui.frames++;
    if (!*(unsigned char *volatile *)(o + 8)) ui.lost = NULL;   /* the fence of a time-out is gone: a new one may lie at its address */
    else {   /* nobody has waited: this frame is not drawn */
        uint64_t t = l_qus(); char l[200], *p; ui.open++; ui.lock(o + 0x10, -1); f = *(unsigned char *volatile *)(o + 8);
        if (f && ui.mode == 1) {
            volatile int *left = (volatile int *)(f + 0x20); int k;
            if (*left > 0 && f != ui.lost) {
                ui.wait(o + 8, 2000000);                                   /* us. The game's own, there without a limit. */
                for (k = 0; k < 2000 && *left > 0 && l_qus() - t < 2000000; k++) Sleep(1);   /* only if the event was still set from an earlier job; cannot happen while every frame ends here */
            }
            if (*left <= 0) { ui.reset(o + 8, NULL); ui.lost = NULL; }     /* as the game: the next job gets a new fence */
            else if (f != ui.lost) { ui.lost = f; mlog("engine: mt_uiwait: TIME-OUT: the menu job did not end in 2 s, main goes on without it"); }   /* and does not wait for this one again */
        }
        ui.unlock(o + 0x10, NULL); t = l_qus() - t; ui.all += t; if (t > ui.worst) ui.worst = t;
        if (ui.open == 1 || GetTickCount64() - ui.said > 20000) {
            ui.said = GetTickCount64(); p = m_cat(l, "engine: mt_uiwait: frames not drawn "); p = m_dec(p, ui.open); p = m_cat(p, " of "); p = m_dec(p, ui.frames);
            if (ui.mode == 1) { p = m_cat(p, "; waited for their menu jobs, us: all "); p = m_dec(p, ui.all); p = m_cat(p, ", longest "); p = m_dec(p, ui.worst); }
            mlog(l);
        }
    }
    return 0;
}
static unsigned char *ui_to(unsigned char *next) { return next + *(int32_t *)(next - 4); }   /* where a call goes, from the byte after it */
static void ui_install(int mode)
{
    unsigned char *d = m_host->find("engine: mt_uiwait draw", k_mt_ui_draw_pat, MPAT_LEN(k_mt_ui_draw_pat)), *e = m_host->find("engine: mt_uiwait wait", k_mt_ui_wait_pat, MPAT_LEN(k_mt_ui_wait_pat)), *m, *g, b[4]; int i, n = 0; int32_t r;
    if (!d || !e) { mlog("engine: mt_uiwait: off"); return; }
    d += 12;
    if (*ui_to(d + 5) != 0xC3 && *ui_to(d + 5) != 0xC2) { mlog("engine: mt_uiwait: the draw step's last call is not to an empty function: off"); return; }
    for (g = ui_to(e + 8), i = 0; i < 0x120; i++)   /* the getter ends: lea rax,[the object]; add rsp,..; ret */
        if (g[i] == 0x48 && g[i + 1] == 0x8D && g[i + 2] == 0x05 && g[i + 7] == 0x48 && g[i + 8] == 0x83 && g[i + 9] == 0xC4 && g[i + 11] == 0xC3) { ui.obj = ui_to(g + i + 7); n++; }
    if (n != 1) { mlog("engine: mt_uiwait: the menu job's object is not where expected: off"); return; }
    ui.lock = (ui_ms)(void *)ui_to(e + 23); ui.wait = (ui_ms)(void *)ui_to(e + 35); ui.reset = (ui_pp)(void *)ui_to(e + 46); ui.unlock = (ui_pp)(void *)ui_to(e + 55);
    if (!(m = m_near(d, 4096)) || !m_dist(d, m)) { mlog("engine: mt_uiwait: no memory within 2 GB: off"); return; }
    m[0] = 0xFF; m[1] = 0x25; m[2] = m[3] = m[4] = m[5] = 0; *(uint64_t *)(m + 6) = (uint64_t)(uintptr_t)&ui_drawn; FlushInstructionCache(GetCurrentProcess(), m, 4096);
    ui.mode = mode; if (!g_qf.QuadPart) QueryPerformanceFrequency(&g_qf);
    r = (int32_t)(m - (d + 5)); for (i = 0; i < 4; i++) b[i] = (unsigned char)((uint32_t)r >> (8 * i));
    if (m_host->write("engine: mt_uiwait", d + 1, b, 4)) mlog(mode == 1 ? "engine: mt_uiwait: on" : "engine: mt_uiwait: counting only"); else mlog("engine: mt_uiwait: off");
}
#endif

void sek_desk_install(const struct sek_host *host);   /* sek_engine_desk.c: w1_desk */
void sek_main_install(const struct sek_host *host)
{
    int c = (int)GetPrivateProfileIntA("engine", "mt_census", 0, host->ini), fast = (int)GetPrivateProfileIntA("engine", "mt_fast", 0, host->ini), pump = (int)GetPrivateProfileIntA("engine", "mt_pump", 0, host->ini);
    sek_desk_install(host);
#ifdef SEK_MAIN_PATTERNS
    m_host = host;
    if (c <= 0 && GetPrivateProfileIntA("engine", "mt_check", 0, host->ini) > 0) c = 10;
    if ((l_min = (uint64_t)GetPrivateProfileIntA("engine", "mt_late", 0, host->ini) * 1000) && c <= 0) c = 20;
    if (c > 0) census_install(c);
#ifdef SEK_RWMAP
    if (c > 0) sek_rw_init(host->ini, host->log);
#endif
    if (l_min) mlog(g_secs ? "engine: mt_late: on (logging only)" : "engine: mt_late: off: the census is not in");
    if (GetPrivateProfileIntA("engine", "mt_level0", 0, host->ini) > 0) level0_install();
    tc.on = GetPrivateProfileIntA("engine", "mt_textcount", 0, host->ini) > 0; tc.main = GetCurrentThreadId();
    if (GetPrivateProfileIntA("engine", "mt_textlock", 1, host->ini) > 0) text_install();
    { int u = (int)GetPrivateProfileIntA("engine", "mt_uiwait", 0, host->ini); if (u == 1 || u == 2) ui_install(u); }
    { int pr = (int)GetPrivateProfileIntA("engine", "mt_prio", 0, host->ini); if (pr > 0) prio_install(pr); }
    fx_half = GetPrivateProfileIntA("engine", "fx_half", 0, host->ini) > 0; fx_off = (int)GetPrivateProfileIntA("engine", "fx_off", 0, host->ini); if (fx_half || fx_off > 0) fx_install();
    if (c > 0 && GetPrivateProfileIntA("engine", "mt_outer", 0, host->ini) > 0) outer_install();   /* before mt_pump: its look through the import slot is then timed too */
    if (pump > 0) pump_install(pump > 30 ? 30 : pump);
    if (fast > 0 && fast_cpus(fast)) {
        int help = (int)GetPrivateProfileIntA("engine", "mt_help", 2, host->ini), grain = (int)GetPrivateProfileIntA("engine", "mt_grain", 40, host->ini);
        int batch = (int)GetPrivateProfileIntA("engine", "mt_batch", 4, host->ini);
        fast_install(help < 0 ? 0 : help > 5 ? 5 : help, grain < 1 ? 1 : grain > 1000 ? 1000 : grain, batch < 1 ? 1 : batch > BATCH ? BATCH : batch, GetPrivateProfileIntA("engine", "mt_shake", 0, host->ini) > 0);
        f.alt = GetPrivateProfileIntA("engine", "mt_alt", 0, host->ini) > 0; if (f.alt) mlog("engine: mt_alt: two frames by the game's loop, two by ours (test)");
    }
#else
    if (c > 0 || fast > 0 || pump > 1) host->log("engine: mt_*: built without patterns_engine_main_gen.h (build.sh): off");
#endif
}
