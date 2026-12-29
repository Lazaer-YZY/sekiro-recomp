/*
 * the waits census (W1 / W2), built into the Steam stub (x86-64 Windows, no C runtime). Logging only: it changes no
 * behaviour, and it is never on in a release default. Plan and findings: our notes.
 *
 * steam_stub.ini, [engine] section:
 *   w1_census=0     N > 0: hook about 30 of the exe's imports (events, waits, sleeps, cursor, input, messages) by name in
 *                   its import address table, and log every N seconds (1 = 20 s; minimum 5) what happened in that interval:
 *                   - main thread (the thread that called SteamAPI_Init): count, µs inside the call and the longest call, per
 *                     (import, call site, the caller's caller); call sites are exe rvas;
 *                   - other threads: count and µs per import;
 *                   - main's waits by handle: where the handle was made (if by the exe, after the hooks went in) and the
 *                     last thread / site that set it (SetEvent through the exe's import, any thread).
 *                   Lines start "engine: w1:". The counters restart after each report, so each report is one interval.
 *   w1_long=0       N > 0 (ms, 2026-12-22): every wait on main longer than N ms gets one line, on the frame
 *                   log's clock, to name what main waits on in late frames: "engine: w1: long t=<start us> us=<length>
 *                   <import> at <site> from <caller>", the handle (where it was made, the thread that last set it, its call
 *                   site and how long before the wait's end), and the busy thread-us of the stub's hooked Oodle calls
 *                   ("oodle=") and archive reads ("read=") during the wait, with how many were in flight at its end (needs
 *                   io_log on; 0 without). With w1_long also EnterCriticalSection, AcquireSRWLock*, SleepConditionVariable*
 *                   are hooked, timed only (no tables); a critical section's line names its address and the thread that held
 *                   it when main began to wait (its OwningThread, read just before the call), and its LockCount then. PC test
 *                   2026-12-22: the count is in the newer Windows encoding (bit 0 clear = locked, bit 1 clear = a waiter was
 *                   woken, (-1 - count) >> 2 = threads waiting): -18 = locked, 4 waiting. OwningThread was often still 0 at that
 *                   moment, so "held by (free at entry)" does not prove the lock was free: read the count. Works without w1_census (then no interval reports, and main's calls
 *                   are only timed). Like w1_census it takes the import slots of w1_events / w1_cursor / w2_*.
 *   w1_sleep=0      (with w1_census 2026-12-25, row 4 of our notes) 1: every
 *                   thread's hooked waits count themselves in per handle while inside the call, and each SetEvent / ReleaseSemaphore
 *                   looks, before the call, whether anybody waits on that handle: "slept" = a waiter has been inside for 20 us or
 *                   more (most likely asleep in the kernel, so the call wakes it), "fresh" = waiters, all less than 20 us inside
 *                   (they may still return without sleeping), "none" = nobody (the call wakes nobody: an event in user space would
 *                   save the whole call). Per interval, main and other threads: "engine: w1: sleep SetEvent main s/f/n = ...".
 *                   Waits of other modules (DXVK, sound) on the exe's handles are not seen, so "none" is an upper bound.
 * No pattern: the slots are found by import name, so a missing import only leaves that one unhooked (logged). Off (absent or
 * 0): nothing is hooked and this file's code never runs.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>
#include "sek_engine.h"


static void (*w_log)(const char *);
static char *w_cat(char *d, const char *s) { while (*s) *d++ = *s++; *d = 0; return d; }
static char *w_dec(char *d, uint64_t v) { char t[24]; int n = 0; do { t[n++] = (char)('0' + v % 10); v /= 10; } while (v); while (n) *d++ = t[--n]; *d = 0; return d; }
static char *w_hex(char *d, uint64_t v) { int i, s = 0; *d++ = '0'; *d++ = 'x'; for (i = 60; i >= 0; i -= 4) { int x = (int)(v >> i) & 15; if (x || s || !i) { *d++ = "0123456789abcdef"[x]; s = 1; } } *d = 0; return d; }

static unsigned char *w_base; static uint64_t w_size;
static char *w_addr(char *d, const void *p)   /* exe rva, or "x" + absolute address outside the exe */
{
    uintptr_t a = (uintptr_t)p;
    if (a >= (uintptr_t)w_base && a < (uintptr_t)w_base + w_size) return w_hex(d, a - (uintptr_t)w_base);
    *d++ = 'x'; return w_hex(d, a);
}

/* ---- the hooked imports ---- */
enum { K_EV_MAKE = 1, K_EV_SET = 2, K_WAIT1 = 4, K_WAITN = 8, K_SEM = 16, K_LONG = 32, K_CS = 64, K_CSLEAVE = 128 };
struct imp { const char *dll, *name; int kind; };
static const struct imp IMP[] = {
    { "kernel32", "CreateEventW", K_EV_MAKE }, { "kernel32", "CreateEventA", K_EV_MAKE }, { "kernel32", "CreateEventExW", K_EV_MAKE },
    { "kernel32", "ResetEvent", 0 }, { "kernel32", "SetEvent", K_EV_SET }, { "kernel32", "CloseHandle", 0 },
    { "kernel32", "WaitForSingleObject", K_WAIT1 }, { "kernel32", "WaitForSingleObjectEx", K_WAIT1 },
    { "kernel32", "WaitForMultipleObjects", K_WAITN }, { "kernel32", "WaitForMultipleObjectsEx", K_WAITN },
    { "kernel32", "Sleep", 0 }, { "kernel32", "SleepEx", 0 }, { "kernel32", "SwitchToThread", 0 },
    { "user32", "ShowCursor", 0 }, { "user32", "SetCursor", 0 }, { "user32", "SetCursorPos", 0 }, { "user32", "ClipCursor", 0 },
    { "user32", "GetCursorPos", 0 }, { "user32", "ClientToScreen", 0 }, { "user32", "ScreenToClient", 0 },
    { "user32", "GetClientRect", 0 }, { "user32", "GetWindowRect", 0 }, { "user32", "GetAsyncKeyState", 0 },
    { "user32", "GetKeyState", 0 }, { "user32", "GetForegroundWindow", 0 }, { "user32", "GetActiveWindow", 0 },
    { "user32", "PeekMessageW", 0 }, { "user32", "GetMessageW", 0 }, { "user32", "TranslateMessage", 0 },
    { "user32", "DispatchMessageW", 0 }, { "user32", "GetSystemMetrics", 0 }, { "user32", "MsgWaitForMultipleObjectsEx", 0 },
    { "user32", "MsgWaitForMultipleObjects", 0 },
    { "kernel32", "ReleaseSemaphore", K_SEM },
    { "kernel32", "ReleaseMutex", K_EV_SET },   /* DLReadWriteLock's mutex: who released it (w1_long) */   /* the job wakes; previous-count histogram below */
    /* w1_long only: hot locks, timed only */
    { "kernel32", "EnterCriticalSection", K_LONG | K_CS }, { "kernel32", "AcquireSRWLockExclusive", K_LONG },
    { "kernel32", "AcquireSRWLockShared", K_LONG }, { "kernel32", "SleepConditionVariableSRW", K_LONG },
    { "kernel32", "SleepConditionVariableCS", K_LONG },
    { "kernel32", "LeaveCriticalSection", K_LONG | K_CSLEAVE },   /* the watched lock's holder at release */
};
#define NIMP ((int)(sizeof IMP / sizeof IMP[0]))
typedef uint64_t (*fn6)(uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t);
static fn6 g_orig[NIMP];
/* ReleaseSemaphore: the semaphore's count before the release, main [0] / other threads [1], buckets
 * 0, 1, 2-3, 4-7, 8+, and releases of more than 1. A release onto a count > 0 finds no sleeper to wake (any sleeper would
 * have taken the earlier token): its eventfd write is a syscall without a wake-up. */
static volatile LONG64 g_sem_prev[2][5], g_sem_multi[2];
/* w1_sleep: waiters inside a hooked wait, per handle (open addressing, never emptied: a handle value made again counts on in the
 * same entry, which is right, since the count only says who waits on that value now) */
#define SLT 4096
static struct { volatile LONG64 h; volatile LONG n; volatile LONG64 tin; } g_sl[SLT];
static int g_sleep, g_iset = -1, g_isem = -1; static int64_t g_fresh;
static volatile LONG64 g_slc[2][2][3], g_sl_full;   /* [main, other][SetEvent, ReleaseSemaphore][slept, fresh, none] */
static int sl_find(HANDLE h, int make)
{
    uint32_t i = (uint32_t)(((uintptr_t)h >> 2) * 2654435761u) & (SLT - 1), k;
    LONG64 hv = (LONG64)(uintptr_t)h;
    if (!h) return -1;
    for (k = 0; k < 64; k++, i = (i + 1) & (SLT - 1)) {
        LONG64 v = g_sl[i].h;
        if (v == hv) return (int)i;
        if (!v) { if (!make) return -1; if (InterlockedCompareExchange64(&g_sl[i].h, hv, 0) == 0 || g_sl[i].h == hv) return (int)i; }
    }
    if (make) InterlockedIncrement64(&g_sl_full);
    return -1;
}

static DWORD g_main_tid;
static LARGE_INTEGER g_freq;
static int64_t g_period, g_next;          /* QPC ticks */
static int64_t g_t0;

/* main thread table: (import, site, parent) */
#define MT 512
static struct { void *site, *parent; int imp; uint32_t n; int64_t t, tmax; HANDLE h; } g_m[MT];
static uint32_t g_m_full;
/* other threads: per import */
static volatile LONG64 g_o_n[NIMP], g_o_t[NIMP];
/* handles: who made, who set, main's waits */
#define HT 1024
static SRWLOCK g_hlock = SRWLOCK_INIT;
static struct { HANDLE h; void *mk_site, *mk_parent; DWORD set_tid; void *set_site; uint32_t sets; uint32_t waits; int64_t wait_t; int64_t set_t; } g_h[HT];
static int64_t g_long;   /* w1_long in QPC ticks (0 = off) */
static LONG g_cs_lock;   /* main only: the critical section's LockCount as main began to wait */
/* w1_frames=1 (with w1_long, for the PC, which has no frame log): main's PeekMessageW returning 0 (the end of the frame's
 * message pump, once a frame) as "2800026 <us>" lines in <stub folder>sek_frames_w1.txt, the Android frame log's format and
 * clock, so sek_late_waits.py and sek_route_compare.py read it. Written by main only, in 4 KB pieces. */
static HANDLE g_ff = INVALID_HANDLE_VALUE; static char g_fbuf[4608]; static int g_flen, g_ipeek = -1;
static void frame_mark(uint64_t u)
{
    char *p = g_fbuf + g_flen; DWORD n;
    p = w_cat(p, "2800026 "); p = w_dec(p, u); p = w_cat(p, "\r\n"); g_flen = (int)(p - g_fbuf);
    if (g_flen > 4096) { WriteFile(g_ff, g_fbuf, (DWORD)g_flen, &n, NULL); g_flen = 0; }
}
/* The watched lock (w1_long): the critical section main last waited on for >= w1_long. Every thread's EnterCriticalSection
 * on it notes who took it, when and from where; its LeaveCriticalSection logs the hold when main is waiting for it meanwhile
 * ("engine: w1: cs release"), and every 20 s a summary of all its holds (by holder thread, call site) is logged. */
static volatile uint64_t g_watch_cs, g_main_wait_cs;
static volatile DWORD g_cs_tid; static void *volatile g_cs_site; static volatile int64_t g_cs_t; static volatile ULONG64 g_cs_cyc;
static struct { uint64_t cs; uint32_t n; } g_wl[8];
/* The holder's side (w1_long): while a thread other than main holds the watched lock, its hooked calls are counted (n, time)
 * for the release line, and each of its waits >= w1_hold_us is logged as "engine: w1: hold-wait" (the long-line format).
 * w1_watch=<exe rva of the caller of the lock wrapper> pins the watch to the lock main enters from there (else the most
 * waited-on); with a pin the holders are named sek_holder for the sampler (at most 8 threads). */
static uint32_t g_hc_n; static int64_t g_hc_t; static int64_t g_hold_min; static uintptr_t g_watch_from;
static DWORD g_named[8]; static LONG g_hcs_lock;
static int g_cs_depth;   /* the holder's recursion depth on the watched lock: a hold runs from the outer enter to the outer leave */   /* the holder's own critical-section wait: LockCount before it */   /* main's long waits per critical section: the watch is the one with the most */
#define CSH 32
static struct { DWORD tid; void *site; uint32_t n, nlong; int64_t t, tmax; } g_csh[CSH];   /* under the watched lock itself */
static int64_t g_cs_next;
static void *parent_of(void *ra);
typedef HRESULT (WINAPI *w_std_fn)(HANDLE, PCWSTR);
static void w_name_self(PCWSTR n)   /* SetThreadDescription when the thread has no name yet (Wine passes it to Linux) */
{
    static w_std_fn std; static int tried; PWSTR old = NULL; typedef HRESULT (WINAPI *gtd_fn)(HANDLE, PWSTR *); static gtd_fn gtd;
    if (!tried) {
        HMODULE k = GetModuleHandleA("kernelbase.dll"); if (!k) k = GetModuleHandleA("kernel32.dll"); tried = 1;
        if (k) { std = (w_std_fn)(void *)GetProcAddress(k, "SetThreadDescription"); gtd = (gtd_fn)(void *)GetProcAddress(k, "GetThreadDescription"); }
    }
    if (!std) return;
    if (gtd && SUCCEEDED(gtd(GetCurrentThread(), &old)) && old) { int named = old[0] != 0; LocalFree(old); if (named) return; }
    std(GetCurrentThread(), n);
}
static void watch_vote(uint64_t a, int64_t now, void *ra)
{
    if (g_watch_from) {   /* pinned: only the lock main enters from that caller */
        if ((uintptr_t)parent_of(ra) != g_watch_from || a == g_watch_cs) return;
        g_watch_cs = a; g_cs_tid = 0; if (!g_cs_next) g_cs_next = now + 20 * g_freq.QuadPart;
        { char l[120], *p = w_cat(l, "engine: w1: cs watch now (pinned) "); w_addr(p, (void *)(uintptr_t)a); w_log(l); }
        return;
    }
    int k, lo = 0, me = -1, best = -1;
    for (k = 0; k < 8; k++) { if (g_wl[k].cs == a) me = k; if (g_wl[k].n < g_wl[lo].n) lo = k; }
    if (me < 0) { me = lo; g_wl[me].cs = a; g_wl[me].n = 0; }
    g_wl[me].n++;
    for (k = 0; k < 8; k++) if (best < 0 || g_wl[k].n > g_wl[best].n) best = k;
    if (g_wl[best].cs != g_watch_cs) {   /* a new watch: its tables start empty */
        int j; g_watch_cs = g_wl[best].cs; g_cs_tid = 0;
        for (j = 0; j < CSH; j++) { g_csh[j].tid = 0; g_csh[j].site = NULL; g_csh[j].n = g_csh[j].nlong = 0; g_csh[j].t = g_csh[j].tmax = 0; }
        char l[120], *p = w_cat(l, "engine: w1: cs watch now "); w_addr(p, (void *)(uintptr_t)g_watch_cs); w_log(l);
    }
    if (!g_cs_next) g_cs_next = now + 20 * g_freq.QuadPart;
}
static void cs_summary(int64_t now);
static void *parent_of(void *ra)   /* the caller of the function that called the import (the lock wrapper's caller) */
{
    void *fr[8] = { 0 }; USHORT k, nf = RtlCaptureStackBackTrace(1, 8, fr, NULL);
    for (k = 0; k + 1 < nf; k++) if (fr[k] == ra) return fr[k + 1];
    return ra;
}
static char *w_tname(char *p, DWORD tid);
static uint64_t us(int64_t ticks)   /* QPC ticks -> us, the frame log's clock for absolute times (as sek_engine_stutter.c's now_us) */
{
    return (uint64_t)(ticks / g_freq.QuadPart) * 1000000u + (uint64_t)(ticks % g_freq.QuadPart) * 1000000u / (uint64_t)g_freq.QuadPart;
}
uint64_t sek_io_busy(int which, uint64_t now, int *in_flight);   /* sek_engine_stutter.c */
static void long_line(const char *tag, int i, void *ra, HANDLE wh, int64_t t1, int64_t t2, uint64_t bo, uint64_t br, uint64_t cs, DWORD holder);

static uint32_t hslot(HANDLE h) { return (uint32_t)(((uintptr_t)h >> 2) * 2654435761u) & (HT - 1); }
static int hfind(HANDLE h, int make)   /* under g_hlock; -1 if absent (and not made) or the table is full */
{
    uint32_t i = hslot(h), k;
    for (k = 0; k < HT; k++, i = (i + 1) & (HT - 1)) {
        if (g_h[i].h == h) return (int)i;
        if (!g_h[i].h) { if (!make) return -1; g_h[i].h = h; return (int)i; }
    }
    return -1;
}

static void report(int64_t now);

static uint64_t w_call(int i, void *ra, uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f)
{
    LARGE_INTEGER t1, t2; uint64_t r, bo = 0, br = 0; DWORD err, tid = GetCurrentThreadId(), holder = 0; int64_t dt; int lm = g_long && tid == g_main_tid, hm;
    LONG sprev = -1; int sw[64], nsw = 0;
    if ((IMP[i].kind & K_SEM) && !c) c = (uint64_t)(uintptr_t)&sprev;   /* caller passed no lpPreviousCount: use ours */
    QueryPerformanceCounter(&t1);
    hm = g_long && tid == g_cs_tid && tid != g_main_tid && !(IMP[i].kind & K_CSLEAVE);   /* the watched lock's holder, inside its hold */
    if (lm || (hm && g_hold_min)) { uint64_t u = us(t1.QuadPart); bo = sek_io_busy(0, u, NULL); br = sek_io_busy(1, u, NULL); }
    if (hm && (IMP[i].kind & K_CS) && a) { holder = (DWORD)*(volatile uintptr_t *)(uintptr_t)(a + 0x10); g_hcs_lock = *(volatile LONG *)(uintptr_t)(a + 8); }   /* before the call */
    if (lm && (IMP[i].kind & K_CS) && a) {   /* RTL_CRITICAL_SECTION (x64): LockCount at +8 (Wine: -1 = free), OwningThread at +0x10 */
        g_cs_lock = *(volatile LONG *)(uintptr_t)(a + 8); holder = (DWORD)*(volatile uintptr_t *)(uintptr_t)(a + 0x10);
        g_main_wait_cs = a;
    }
    if ((IMP[i].kind & K_CSLEAVE) && a && a == g_watch_cs) {   /* still holding it: the hold ends now */
        LARGE_INTEGER tl; int64_t hold; int k; DWORD ht = g_cs_tid; void *hs = g_cs_site;
        QueryPerformanceCounter(&tl); hold = tl.QuadPart - g_cs_t;
        if (ht == tid && --g_cs_depth > 0) ht = 0;   /* an inner leave of a recursive hold: the hold goes on */
        if (ht == tid && hold >= 0) {
            for (k = 0; k < CSH; k++) if ((g_csh[k].tid == tid && g_csh[k].site == hs) || !g_csh[k].tid) break;
            if (k < CSH) { if (!g_csh[k].tid) { g_csh[k].tid = tid; g_csh[k].site = hs; } g_csh[k].n++; g_csh[k].t += hold; if (hold > g_csh[k].tmax) g_csh[k].tmax = hold; if (hold * 1000 >= g_freq.QuadPart) g_csh[k].nlong++; }
            if (g_main_wait_cs == a && tid != g_main_tid && hold * 1000 >= g_freq.QuadPart) {   /* main is waiting for this hold (>= 1 ms) */
                ULONG64 cy = 0; char l[260], *p = w_cat(l, "engine: w1: cs release t="); p = w_dec(p, us(tl.QuadPart)); p = w_cat(p, " by ");
                p = w_tname(p, tid); p = w_cat(p, " held="); p = w_dec(p, us(hold));
                /* the holder's own CPU cycles in the hold (k): far below held x GHz = it lost its CPU while holding the lock */
                p = w_cat(p, " kcyc="); if (g_cs_cyc && QueryThreadCycleTime(GetCurrentThread(), &cy) && cy >= g_cs_cyc) p = w_dec(p, (cy - g_cs_cyc) / 1000); else p = w_cat(p, "?");
                p = w_cat(p, " calls="); p = w_dec(p, g_hc_n); p = w_cat(p, " in_calls="); p = w_dec(p, us(g_hc_t));
                p = w_cat(p, " taken at "); p = w_addr(p, hs);
                p = w_cat(p, " left at "); p = w_addr(p, parent_of(ra)); p = w_cat(p, " cs="); w_addr(p, (void *)(uintptr_t)a); w_log(l);
            }
            g_cs_tid = 0;
        }
        if (tid == g_main_tid && g_cs_next && tl.QuadPart >= g_cs_next) { g_cs_next = tl.QuadPart + 20 * g_freq.QuadPart; cs_summary(tl.QuadPart); }
    }
    if (g_sleep) {   /* w1_sleep: waits count themselves in; setters look first */
        if (IMP[i].kind & K_WAIT1) { int s = sl_find((HANDLE)(uintptr_t)a, 1); if (s >= 0) { InterlockedIncrement(&g_sl[s].n); g_sl[s].tin = t1.QuadPart; sw[nsw++] = s; } }
        else if ((IMP[i].kind & K_WAITN) && b) {
            DWORD k; for (k = 0; k < (DWORD)a && k < 64; k++) { int s = sl_find(((HANDLE *)(uintptr_t)b)[k], 1); if (s >= 0) { InterlockedIncrement(&g_sl[s].n); g_sl[s].tin = t1.QuadPart; sw[nsw++] = s; } }
        } else if (i == g_iset || i == g_isem) {
            int s = sl_find((HANDLE)(uintptr_t)a, 0), c3 = 2;
            if (s >= 0 && g_sl[s].n > 0) c3 = t1.QuadPart - g_sl[s].tin >= g_fresh ? 0 : 1;
            InterlockedIncrement64(&g_slc[tid != g_main_tid][i == g_isem][c3]);
        }
    }
    r = g_orig[i](a, b, c, d, e, f);
    while (nsw > 0) InterlockedDecrement(&g_sl[sw[--nsw]].n);
    QueryPerformanceCounter(&t2);
    err = GetLastError();
    if (hm && tid == g_cs_tid) {
        g_hc_n++; g_hc_t += t2.QuadPart - t1.QuadPart;
        if (g_hold_min && t2.QuadPart - t1.QuadPart >= g_hold_min) {
            HANDLE wh = (IMP[i].kind & K_WAIT1) ? (HANDLE)(uintptr_t)a : (IMP[i].kind & K_WAITN) && a >= 1 && b ? *(HANDLE *)(uintptr_t)b : NULL;
            long_line("hold-wait", i, ra, wh, t1.QuadPart, t2.QuadPart, bo, br, (IMP[i].kind & K_CS) ? a : 0, holder);
        }
    }
    if (IMP[i].kind & K_LONG) {   /* hot locks: timed only */
        if ((IMP[i].kind & K_CS) && a && a == g_watch_cs && g_cs_tid == tid && g_cs_depth > 0) g_cs_depth++;   /* nested enter */
        else if ((IMP[i].kind & K_CS) && a && a == g_watch_cs) {   /* now holds the watched lock */
            ULONG64 cy = 0; g_cs_tid = tid; g_cs_depth = 1; g_cs_site = parent_of(ra); g_cs_t = t2.QuadPart; g_hc_n = 0; g_hc_t = 0;
            if (g_watch_from && tid != g_main_tid) {   /* name a pinned lock's holders once each, for the sampler */
                int k; for (k = 0; k < 8 && g_named[k] && g_named[k] != tid; k++) {}
                if (k < 8 && !g_named[k]) { g_named[k] = tid; w_name_self(L"sek_holder"); }
            }
            g_cs_cyc = QueryThreadCycleTime(GetCurrentThread(), &cy) ? cy : 0;
        }
        if (lm && (IMP[i].kind & K_CS)) g_main_wait_cs = 0;
        if (lm && t2.QuadPart - t1.QuadPart >= g_long) {
            if ((IMP[i].kind & K_CS) && a) watch_vote(a, t2.QuadPart, ra);   /* the most-waited-on lock is watched */
            long_line("long", i, ra, NULL, t1.QuadPart, t2.QuadPart, bo, br, (IMP[i].kind & K_CS) ? a : 0, holder);
        }
        SetLastError(err);
        return r;
    }
    if ((IMP[i].kind & K_SEM) && r && c) {
        LONG pv = *(LONG *)(uintptr_t)c; int w = tid == g_main_tid ? 0 : 1;
        InterlockedIncrement64(&g_sem_prev[w][pv <= 0 ? 0 : pv == 1 ? 1 : pv <= 3 ? 2 : pv <= 7 ? 3 : 4]);
        if ((LONG)b > 1) InterlockedIncrement64(&g_sem_multi[w]);
    }
    dt = t2.QuadPart - t1.QuadPart;
    if (i == g_ipeek && !r && tid == g_main_tid && g_ff != INVALID_HANDLE_VALUE) frame_mark(us(t2.QuadPart));
    if (IMP[i].kind & (K_EV_MAKE | K_EV_SET | K_SEM)) {
        void *fr[8] = { 0 }; USHORT k, nf = 0; void *parent = NULL;
        if (IMP[i].kind & K_EV_MAKE) { nf = RtlCaptureStackBackTrace(0, 8, fr, NULL); for (k = 0; k + 1 < nf; k++) if (fr[k] == ra) { parent = fr[k + 1]; break; } }
        if (r) {   /* made, or set */
            HANDLE h = (IMP[i].kind & K_EV_MAKE) ? (HANDLE)(uintptr_t)r : (HANDLE)(uintptr_t)a; int s;
            if ((IMP[i].kind & K_SEM) && !g_long) goto set_done;   /* semaphore setters only for w1_long */
            AcquireSRWLockExclusive(&g_hlock);
            s = hfind(h, 1);
            if (s >= 0) {
                if (IMP[i].kind & K_EV_MAKE) { g_h[s].mk_site = ra; g_h[s].mk_parent = parent; g_h[s].set_tid = 0; g_h[s].set_site = NULL; g_h[s].sets = 0; }
                else { g_h[s].set_tid = tid; g_h[s].set_site = ra; g_h[s].sets++; g_h[s].set_t = t2.QuadPart; }
            }
            ReleaseSRWLockExclusive(&g_hlock);
        }
    set_done:;
    }
    if (tid == g_main_tid && !g_period) {   /* w1_long without the census: timed only */
        if (lm && dt >= g_long) {
            HANDLE wh = (IMP[i].kind & K_WAIT1) ? (HANDLE)(uintptr_t)a : (IMP[i].kind & K_WAITN) && a >= 1 && b ? *(HANDLE *)(uintptr_t)b : NULL;
            long_line("long", i, ra, wh, t1.QuadPart, t2.QuadPart, bo, br, 0, 0);
        }
    } else if (tid == g_main_tid) {
        void *fr[8] = { 0 }, *parent = NULL; USHORT k, nf = RtlCaptureStackBackTrace(0, 8, fr, NULL); uint32_t h, j;
        HANDLE wh = (IMP[i].kind & K_WAIT1) ? (HANDLE)(uintptr_t)a : (IMP[i].kind & K_WAITN) && a >= 1 && b ? *(HANDLE *)(uintptr_t)b : NULL;
        if (lm && dt >= g_long) long_line("long", i, ra, wh, t1.QuadPart, t2.QuadPart, bo, br, 0, 0);
        for (k = 0; k + 1 < nf; k++) if (fr[k] == ra) { parent = fr[k + 1]; break; }
        h = (uint32_t)((((uintptr_t)ra >> 2) ^ ((uintptr_t)parent >> 3) ^ (uint32_t)i * 40503u) * 2654435761u) & (MT - 1);
        for (j = 0; j < MT; j++, h = (h + 1) & (MT - 1))
            if ((g_m[h].site == ra && g_m[h].parent == parent && g_m[h].imp == i) || !g_m[h].site) break;
        if (j < MT) {
            if (!g_m[h].site) { g_m[h].site = ra; g_m[h].parent = parent; g_m[h].imp = i; }
            g_m[h].n++; g_m[h].t += dt; if (dt > g_m[h].tmax) g_m[h].tmax = dt; if (wh) g_m[h].h = wh;
        } else g_m_full++;
        if (wh) {
            int s; AcquireSRWLockExclusive(&g_hlock); s = hfind(wh, 1);
            if (s >= 0) { g_h[s].waits++; g_h[s].wait_t += dt; }
            ReleaseSRWLockExclusive(&g_hlock);
        }
        if (!g_t0) { g_t0 = t2.QuadPart; g_next = g_t0 + g_period; }
        else if (t2.QuadPart >= g_next) { report(t2.QuadPart); g_next = t2.QuadPart + g_period; }
    } else { InterlockedIncrement64(&g_o_n[i]); InterlockedAdd64(&g_o_t[i], dt); }
    SetLastError(err);
    return r;
}

#define W(i) static uint64_t w##i(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) \
    { return w_call(i, __builtin_return_address(0), a, b, c, d, e, f); }
W(0) W(1) W(2) W(3) W(4) W(5) W(6) W(7) W(8) W(9) W(10) W(11) W(12) W(13) W(14) W(15) W(16) W(17) W(18) W(19)
W(20) W(21) W(22) W(23) W(24) W(25) W(26) W(27) W(28) W(29) W(30) W(31) W(32) W(33) W(34) W(35) W(36) W(37) W(38) W(39)
W(40) W(41) W(42) W(43)
static fn6 const WR[] = { w0, w1, w2, w3, w4, w5, w6, w7, w8, w9, w10, w11, w12, w13, w14, w15, w16, w17, w18, w19,
                          w20, w21, w22, w23, w24, w25, w26, w27, w28, w29, w30, w31, w32, w33, w34, w35, w36, w37, w38, w39,
                          w40, w41, w42, w43 };
typedef char wr_enough[(sizeof WR / sizeof WR[0]) >= NIMP ? 1 : -1];


static void report(int64_t now)
{
    char l[200], *p; int k, top, best; uint32_t j; int64_t total = 0; static int64_t last;
    int64_t span = now - (last ? last : g_t0);
    last = now;
    for (j = 0; j < MT; j++) total += g_m[j].t;
    p = w_cat(l, "engine: w1: interval "); p = w_dec(p, us(span) / 1000); p = w_cat(p, " ms; main tid "); p = w_dec(p, g_main_tid);
    p = w_cat(p, ", main inside hooked calls "); p = w_dec(p, us(total) / 1000); p = w_cat(p, " ms");
    if (g_m_full) { p = w_cat(p, ", table full x"); w_dec(p, g_m_full); }
    w_log(l);
    for (top = 0; top < 48; top++) {   /* main: largest time first */
        best = -1;
        for (j = 0; j < MT; j++) if (g_m[j].site && g_m[j].n && (best < 0 || g_m[j].t > g_m[best].t)) best = (int)j;
        if (best < 0) break;
        p = w_cat(l, "engine: w1: main "); p = w_cat(p, IMP[g_m[best].imp].name); p = w_cat(p, " at ");
        p = w_addr(p, g_m[best].site); p = w_cat(p, " from "); p = w_addr(p, g_m[best].parent);
        p = w_cat(p, " n="); p = w_dec(p, g_m[best].n); p = w_cat(p, " us="); p = w_dec(p, us(g_m[best].t));
        p = w_cat(p, " max="); p = w_dec(p, us(g_m[best].tmax));
        if (g_m[best].h) { p = w_cat(p, " h="); w_hex(p, (uintptr_t)g_m[best].h); }
        w_log(l);
        g_m[best].n = 0;   /* printed */
    }
    for (j = 0; j < MT; j++) { g_m[j].site = NULL; g_m[j].parent = NULL; g_m[j].n = 0; g_m[j].t = g_m[j].tmax = 0; g_m[j].h = NULL; }
    g_m_full = 0;
    for (k = 0; k < NIMP; k++) {
        LONG64 n = InterlockedExchange64(&g_o_n[k], 0), t = InterlockedExchange64(&g_o_t[k], 0);
        if (!n) continue;
        p = w_cat(l, "engine: w1: other "); p = w_cat(p, IMP[k].name); p = w_cat(p, " n="); p = w_dec(p, (uint64_t)n);
        p = w_cat(p, " us="); w_dec(p, us(t)); w_log(l);
    }
    for (k = 0; k < 2; k++) {
        int b2;
        p = w_cat(l, k ? "engine: w1: sem other prev 0/1/2-3/4-7/8+ =" : "engine: w1: sem main prev 0/1/2-3/4-7/8+ =");
        for (b2 = 0; b2 < 5; b2++) { p = w_cat(p, " "); p = w_dec(p, (uint64_t)InterlockedExchange64(&g_sem_prev[k][b2], 0)); }
        p = w_cat(p, " multi="); w_dec(p, (uint64_t)InterlockedExchange64(&g_sem_multi[k], 0)); w_log(l);
    }
    if (g_sleep) {
        int q, w2, b3;
        for (q = 0; q < 2; q++) {
            p = w_cat(l, q ? "engine: w1: sleep ReleaseSemaphore" : "engine: w1: sleep SetEvent");
            for (w2 = 0; w2 < 2; w2++) {
                p = w_cat(p, w2 ? " other s/f/n =" : " main s/f/n =");
                for (b3 = 0; b3 < 3; b3++) { p = w_cat(p, " "); p = w_dec(p, (uint64_t)InterlockedExchange64(&g_slc[w2][q][b3], 0)); }
            }
            if (q && g_sl_full) { p = w_cat(p, "; handle table full x"); w_dec(p, (uint64_t)g_sl_full); }
            w_log(l);
        }
    }
    AcquireSRWLockExclusive(&g_hlock);
    for (top = 0; top < 12; top++) {   /* main's waits by handle */
        best = -1;
        for (j = 0; j < HT; j++) if (g_h[j].h && g_h[j].waits && (best < 0 || g_h[j].wait_t > g_h[best].wait_t)) best = (int)j;
        if (best < 0) break;
        p = w_cat(l, "engine: w1: wait h="); p = w_hex(p, (uintptr_t)g_h[best].h); p = w_cat(p, " main n="); p = w_dec(p, g_h[best].waits);
        p = w_cat(p, " us="); p = w_dec(p, us(g_h[best].wait_t));
        if (g_h[best].mk_site) { p = w_cat(p, " made at "); p = w_addr(p, g_h[best].mk_site); p = w_cat(p, " from "); p = w_addr(p, g_h[best].mk_parent); }
        if (g_h[best].sets) { p = w_cat(p, " set by tid "); p = w_dec(p, g_h[best].set_tid); p = w_cat(p, " at "); p = w_addr(p, g_h[best].set_site);
                              p = w_cat(p, " sets="); w_dec(p, g_h[best].sets); }
        w_log(l);
        g_h[best].waits = 0; g_h[best].wait_t = 0;
    }
    for (j = 0; j < HT; j++) { g_h[j].waits = 0; g_h[j].wait_t = 0; g_h[j].sets = 0; }
    ReleaseSRWLockExclusive(&g_hlock);
}

typedef HRESULT (WINAPI *w_gtd_fn)(HANDLE, PWSTR *);
static char *w_tname(char *p, DWORD tid);
static void cs_summary(int64_t now)   /* main, at a LeaveCriticalSection of the watched lock: its holds by thread and site */
{
    char l[240], *p; int k, top, best; static int64_t last; int64_t span = now - (last ? last : now - 20 * g_freq.QuadPart);
    last = now;
    p = w_cat(l, "engine: w1: cs watch "); p = w_addr(p, (void *)(uintptr_t)g_watch_cs); p = w_cat(p, " holds in the last ");
    p = w_dec(p, us(span) / 1000); w_cat(p, " ms (thread, taken at, n, >= 1 ms, us, max us):"); w_log(l);
    for (top = 0; top < 12; top++) {
        best = -1;
        for (k = 0; k < CSH; k++) if (g_csh[k].tid && g_csh[k].n && (best < 0 || g_csh[k].t > g_csh[best].t)) best = k;
        if (best < 0) break;
        p = w_cat(l, "engine: w1: cs hold "); p = w_tname(p, g_csh[best].tid); p = w_cat(p, " at "); p = w_addr(p, g_csh[best].site);
        p = w_cat(p, " n="); p = w_dec(p, g_csh[best].n); p = w_cat(p, " long="); p = w_dec(p, g_csh[best].nlong);
        p = w_cat(p, " us="); p = w_dec(p, us(g_csh[best].t)); p = w_cat(p, " max="); w_dec(p, us(g_csh[best].tmax)); w_log(l);
        g_csh[best].n = 0;
    }
    for (k = 0; k < CSH; k++) { g_csh[k].tid = 0; g_csh[k].site = NULL; g_csh[k].n = g_csh[k].nlong = 0; g_csh[k].t = g_csh[k].tmax = 0; }
}
static char *w_tname(char *p, DWORD tid)   /* "GXWorker:3/1234" (GetThreadDescription), else "tid 1234" */
{
    static w_gtd_fn gtd; static int tried; HANDLE th; PWSTR w = NULL; int k = 0;
    if (!tried) { HMODULE k32 = GetModuleHandleA("kernel32.dll"); tried = 1; if (k32) gtd = (w_gtd_fn)(void *)GetProcAddress(k32, "GetThreadDescription"); }
    if (gtd && (th = OpenThread(THREAD_QUERY_LIMITED_INFORMATION, FALSE, tid)) != NULL) {
        if (SUCCEEDED(gtd(th, &w)) && w && w[0]) { for (k = 0; w[k] && k < 24; k++) *p++ = (char)(w[k] > 32 && w[k] < 128 ? w[k] : '_'); *p = 0; }
        if (w) LocalFree(w);
        CloseHandle(th);
        if (k > 0) { p = w_cat(p, "/"); return w_dec(p, tid); }
    }
    p = w_cat(p, "tid "); return w_dec(p, tid);
}
/* w1_long: one line per long wait on main (main thread only, so no lock for the line buffer) */
static void long_line(const char *tag, int i, void *ra, HANDLE wh, int64_t t1, int64_t t2, uint64_t bo, uint64_t br, uint64_t cs, DWORD holder)
{
    char l[400], *p; void *fr[8] = { 0 }, *parent = NULL; USHORT k, nf = RtlCaptureStackBackTrace(0, 8, fr, NULL);
    uint64_t e = us(t2); int no = 0, nr = 0; uint64_t o2 = sek_io_busy(0, e, &no), r2 = sek_io_busy(1, e, &nr);
    for (k = 0; k + 1 < nf; k++) if (fr[k] == ra) { parent = fr[k + 1]; break; }
    p = w_cat(l, "engine: w1: "); p = w_cat(p, tag); p = w_cat(p, " t="); p = w_dec(p, us(t1)); p = w_cat(p, " us="); p = w_dec(p, e - us(t1));
    p = w_cat(p, " "); p = w_cat(p, IMP[i].name); p = w_cat(p, " at "); p = w_addr(p, ra); p = w_cat(p, " from "); p = w_addr(p, parent);
    if (cs) {   /* a critical section: its address and the thread that held it when main began to wait */
        p = w_cat(p, " cs="); p = w_addr(p, (void *)(uintptr_t)cs);
        if (holder) { p = w_cat(p, " held by "); p = w_tname(p, holder); } else p = w_cat(p, " held by (free at entry)");
        { LONG lc = tag[0] == 'h' ? g_hcs_lock : g_cs_lock;
        p = w_cat(p, " lockcount="); if (lc < 0) { p = w_cat(p, "-"); p = w_dec(p, (uint64_t)(-(int64_t)lc)); } else p = w_dec(p, (uint64_t)lc); }
    }
    if (wh) {
        int s; void *mk = NULL, *mkp = NULL, *ss = NULL; DWORD st = 0; int64_t stt = 0;
        AcquireSRWLockExclusive(&g_hlock);
        s = hfind(wh, 0);
        if (s >= 0) { mk = g_h[s].mk_site; mkp = g_h[s].mk_parent; st = g_h[s].set_tid; ss = g_h[s].set_site; stt = g_h[s].set_t; }
        ReleaseSRWLockExclusive(&g_hlock);
        p = w_cat(p, " h="); p = w_hex(p, (uintptr_t)wh);
        if (mk) { p = w_cat(p, " made at "); p = w_addr(p, mk); p = w_cat(p, " from "); p = w_addr(p, mkp); }
        if (st && stt >= t1) {   /* set during this wait: the thread that woke main */
            p = w_cat(p, " set by "); p = w_tname(p, st); p = w_cat(p, " at "); p = w_addr(p, ss);
            p = w_cat(p, " gap="); p = w_dec(p, stt <= t2 ? (uint64_t)((t2 - stt) * 1000000 / g_freq.QuadPart) : 0);
        } else if (st) { p = w_cat(p, " last set before the wait by "); p = w_tname(p, st); }
        else p = w_cat(p, " no set seen");
    }
    {   /* busy thread-us can't exceed the wait times a few threads: anything else is a torn read, shown as 0 */
        uint64_t len = e - us(t1), cap = len * 16 + 1000;
        if (o2 < bo || o2 - bo > cap) o2 = bo;
        if (r2 < br || r2 - br > cap) r2 = br;
    }
    p = w_cat(p, " oodle="); p = w_dec(p, o2 - bo); p = w_cat(p, " ("); p = w_dec(p, (uint64_t)(no > 0 ? no : 0));
    p = w_cat(p, ") read="); p = w_dec(p, r2 - br); p = w_cat(p, " ("); p = w_dec(p, (uint64_t)(nr > 0 ? nr : 0)); w_cat(p, ")");
    w_log(l);
}

static int name_eq_ci(const char *a, const char *b)   /* b lower case, without ".dll" */
{
    while (*b) { char c = *a++; if (c >= 'A' && c <= 'Z') c += 32; if (c != *b++) return 0; }
    return *a == 0 || ((a[0] == '.') && (a[1] | 32) == 'd');
}
static int str_eq(const char *a, const char *b) { while (*a && *a == *b) { a++; b++; } return *a == *b; }

void sek_w1_install(const struct sek_host *host, int seconds, int long_ms)
{
    IMAGE_NT_HEADERS64 *nt; IMAGE_DATA_DIRECTORY dd; IMAGE_IMPORT_DESCRIPTOR *id; int hooked = 0, i; char l[420], *p;
    w_log = host->log;
    w_base = (unsigned char *)GetModuleHandleA(NULL);
    if (!w_base) return;
    nt = (IMAGE_NT_HEADERS64 *)(w_base + ((IMAGE_DOS_HEADER *)w_base)->e_lfanew);
    w_size = nt->OptionalHeader.SizeOfImage;
    dd = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    if (!dd.VirtualAddress) { w_log("engine: w1: no import directory: census off"); return; }
    QueryPerformanceFrequency(&g_freq);
    if (seconds <= 0) seconds = 0; else if (seconds == 1) seconds = 20; else if (seconds < 5) seconds = 5;
    g_period = g_freq.QuadPart * seconds;   /* 0: no census tables or reports (w1_long alone) */
    g_long = long_ms > 0 ? g_freq.QuadPart * long_ms / 1000 : 0;
    if (g_long) {
        char wv[32], *q; uintptr_t v = 0; int hu = (int)GetPrivateProfileIntA("engine", "w1_hold_us", 1000, host->ini);
        GetPrivateProfileStringA("engine", "w1_watch", "", wv, sizeof wv, host->ini);
        for (q = wv + ((wv[0] == '0' && (wv[1] | 32) == 'x') ? 2 : 0); *q; q++) {
            int dg = *q >= '0' && *q <= '9' ? *q - '0' : (*q | 32) >= 'a' && (*q | 32) <= 'f' ? (*q | 32) - 'a' + 10 : -1;
            if (dg < 0) { v = 0; break; } v = v << 4 | (uintptr_t)dg;
        }
        g_watch_from = v && v < w_size ? (uintptr_t)w_base + v : 0;
        g_hold_min = hu > 0 ? g_freq.QuadPart * hu / 1000000 : 0;
        p = w_cat(l, "engine: w1: holder side: waits >= "); p = w_dec(p, (uint64_t)(hu > 0 ? hu : 0)); p = w_cat(p, " us logged; watch ");
        if (g_watch_from) { p = w_cat(p, "pinned to the lock entered from "); w_addr(p, (void *)g_watch_from); } else w_cat(p, "= main's most waited-on lock");
        w_log(l);
    }
    g_main_tid = GetCurrentThreadId();
    if (seconds && GetPrivateProfileIntA("engine", "w1_sleep", 0, host->ini) > 0) {
        for (i = 0; i < NIMP; i++) { if (!lstrcmpA(IMP[i].name, "SetEvent")) g_iset = i; if (!lstrcmpA(IMP[i].name, "ReleaseSemaphore")) g_isem = i; }
        g_fresh = g_freq.QuadPart * 20 / 1000000; g_sleep = 1;
        w_log("engine: w1: sleep count on (SetEvent / ReleaseSemaphore: a waiter >= 20 us inside a hooked wait, < 20 us, none; logging only)");
    }
    if (g_long && GetPrivateProfileIntA("engine", "w1_frames", 0, host->ini) > 0) {
        char fp[MAX_PATH + 32]; p = w_cat(fp, host->dir); w_cat(p, "sek_frames_w1.txt");
        g_ff = CreateFileA(fp, GENERIC_WRITE, FILE_SHARE_READ, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
        for (i = 0; i < NIMP; i++) if (!lstrcmpA(IMP[i].name, "PeekMessageW")) g_ipeek = i;
        p = w_cat(l, "engine: w1: frames (main's PeekMessageW = 0) to "); w_cat(p, g_ff != INVALID_HANDLE_VALUE ? fp : "(could not open)"); w_log(l);
    }
    for (id = (IMAGE_IMPORT_DESCRIPTOR *)(w_base + dd.VirtualAddress); id->Name; id++) {
        const char *dll = (const char *)(w_base + id->Name);
        IMAGE_THUNK_DATA64 *names = (IMAGE_THUNK_DATA64 *)(w_base + (id->OriginalFirstThunk ? id->OriginalFirstThunk : id->FirstThunk));
        uint64_t *slots = (uint64_t *)(w_base + id->FirstThunk);
        int n;
        for (n = 0; names[n].u1.AddressOfData; n++) {
            const char *fn;
            if (IMAGE_SNAP_BY_ORDINAL64(names[n].u1.Ordinal)) continue;
            fn = (const char *)((IMAGE_IMPORT_BY_NAME *)(w_base + names[n].u1.AddressOfData))->Name;
            for (i = 0; i < NIMP; i++) {
                uint64_t v;
                if (g_orig[i] || !name_eq_ci(dll, IMP[i].dll) || !str_eq(fn, IMP[i].name)) continue;
                if ((IMP[i].kind & K_LONG) && !g_long) continue;
                g_orig[i] = (fn6)(uintptr_t)slots[n];
                v = (uint64_t)(uintptr_t)WR[i];
                if (!host->write("engine: w1 import slot", (unsigned char *)&slots[n], (const unsigned char *)&v, 8)) { g_orig[i] = NULL; continue; }
                hooked++;
            }
        }
    }
    p = w_cat(l, seconds ? "engine: w1: census on, " : "engine: w1: hooks on (no census), "); p = w_dec(p, (uint64_t)hooked);
    p = w_cat(p, " imports hooked, main tid "); p = w_dec(p, g_main_tid);
    if (seconds) { p = w_cat(p, ", report every "); p = w_dec(p, (uint64_t)seconds); p = w_cat(p, " s"); }
    if (g_long) { p = w_cat(p, ", long waits on main >= "); p = w_dec(p, (uint64_t)long_ms); p = w_cat(p, " ms logged"); }
    w_log(l);
    for (i = 0; i < NIMP; i++) if (!g_orig[i] && (g_long || !(IMP[i].kind & K_LONG))) { p = w_cat(l, "engine: w1: not imported by the exe: "); w_cat(p, IMP[i].name); w_log(l); }
}
