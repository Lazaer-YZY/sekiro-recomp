/*
 * sek_uev.h: stage 3 of our notes, the engine's DL event class kept in
 * memory. Design and proof: our notes. NOT built into the stub yet: only the PC stress test
 * (tools/steamstub/test/uev_stress.c) uses it. Header only, no C runtime, x64 and ARM64EC.
 *
 * One 32-bit word per handle value (h >> 2), changed only by locked read-modify-write operations (never plain loads or stores:
 * under FEX a plain x86 access is not guaranteed to be ordered; a LOCK-prefixed one always is):
 *   bit 0 L  entry lock (taken only on the paths that call the kernel, and by issue / park / close)
 *   bit 1 S  signalled: the event's real state, as the game sees it
 *   bit 2 K  the real Windows event is signalled too
 *   bit 3 P  parked by the pool: acts as a closed handle
 *   bit 4 C  the handle is one of the class's events (else every call passes straight to Windows)
 *   bit 5 E  Wine's own entry for the object is known to be filled (a Wine call on it has returned under L). The phone's Wine
 *            fills it at the object's first use, type before descriptor number, so threads at a fresh object's first use together
 *            can act on an old number (our notes, e837b5d). Every Wine call on a class event happens
 *            under L except a sleeper's wait, and a sleeper primes the entry under L first (a zero-timeout wait), so no two first
 *            uses of a class event overlap, with or without our repair at creation.
 *   bits 8-31 W  threads inside a kernel wait on it (raised only under L; lowered without it)
 * Invariants: K implies S (both cleared together under L). While W > 0, K == S (a sleeper exists only after it found S clear
 * under L; every set while W > 0 makes the kernel event signalled under L, every reset clears both under L).
 * The real event stays the sleeper: no futex, no new kernel object, and its handle stays a real handle.
 * Kernel calls are made only under L, and the pool's park and real close take L: so no real SetEvent can be under way when
 * the class's handle is closed (the late write of our notes cannot come from these events).
 *
 * UEV_BUG (tests only, to prove the stress test can fail): 1 = a set ignores sleepers (the classic lost wake-up),
 * 2 = the real close does not take L (a close while a SetEvent is under way), 3 = a reset leaves the kernel event signalled.
 */
#ifndef SEK_UEV_H
#define SEK_UEV_H
#include <windows.h>
#include <stdint.h>

#ifndef UEV_N
#define UEV_N (1 << 16)
#endif
#ifndef UEV_BUG
#define UEV_BUG 0
#endif
#ifndef UEV_TRACE_SET_IN
#define UEV_TRACE_SET_IN(i) ((void)0)
#define UEV_TRACE_SET_OUT(i) ((void)0)
#define UEV_TRACE_CLOSE(i) ((void)0)
#endif

#define UEV_L 1L
#define UEV_S 2L
#define UEV_K 4L
#define UEV_P 8L
#define UEV_C 16L
#define UEV_E 32L
#define UEV_W1 256L
#define UEV_W(v) ((unsigned long)(v) >> 8)

typedef struct {
    BOOL (WINAPI *set)(HANDLE);
    BOOL (WINAPI *reset)(HANDLE);
    BOOL (WINAPI *close)(HANDLE);
    DWORD (WINAPI *wait1x)(HANDLE, DWORD, BOOL);
    DWORD (WINAPI *waitnx)(DWORD, const HANDLE *, BOOL, DWORD, BOOL);
} uev_real;

static struct {
    volatile LONG64 set_fast, set_noop, set_kernel, reset_fast, reset_noop, reset_kernel, wait_fast, wait_poll, wait_slow, waitn,
                    refused, spin_long, w_at_issue, w_at_park, w_at_close, primed;
} g_uevs;
static volatile LONG g_uev[UEV_N];

static int uev_idx(HANDLE h) { uintptr_t v = (uintptr_t)h; return (v && !(v & 3) && (v >> 2) < UEV_N) ? (int)(v >> 2) : -1; }
static LONG uev_rd(int i) { return InterlockedOr(&g_uev[i], 0); }
static LONG uev_lock(int i)
{
    unsigned n = 0;
    for (;;) {
        LONG v = uev_rd(i);
        if (!(v & UEV_L) && InterlockedCompareExchange(&g_uev[i], v | UEV_L, v) == v) return v | UEV_L;
        if (++n < 64) YieldProcessor();
        else if (n < 256) SwitchToThread();
        else { if (n == 256) InterlockedIncrement64(&g_uevs.spin_long); Sleep(n < 1024 ? 0 : 1); }
    }
}
static void uev_unlock(int i) { InterlockedAnd(&g_uev[i], ~UEV_L); }
static BOOL uev_refuse(void) { InterlockedIncrement64(&g_uevs.refused); SetLastError(ERROR_INVALID_HANDLE); return FALSE; }

static BOOL uev_set(const uev_real *r, HANDLE h)
{
    int i = uev_idx(h); LONG v; BOOL ok = TRUE;
    if (i < 0) return r->set(h);
    for (;;) {
        v = uev_rd(i);
        if (!(v & UEV_C)) return r->set(h);
        if (v & UEV_P) return uev_refuse();
        if (v & UEV_L) break;
        if (v & UEV_S) { InterlockedIncrement64(&g_uevs.set_noop); return TRUE; }   /* set already; with sleepers K == S */
#if UEV_BUG != 1
        if (UEV_W(v)) break;                                                          /* somebody sleeps: the kernel path */
#endif
        if (InterlockedCompareExchange(&g_uev[i], v | UEV_S, v) == v) { InterlockedIncrement64(&g_uevs.set_fast); return TRUE; }
    }
    v = uev_lock(i);
    if (!(v & UEV_C)) { uev_unlock(i); return r->set(h); }
    if (v & UEV_P) { uev_unlock(i); return uev_refuse(); }
    v = InterlockedOr(&g_uev[i], UEV_S) | UEV_S;   /* W may only have fallen since the lock: read it after S is up */
    if (UEV_W(v) && !(v & UEV_K)) {
        UEV_TRACE_SET_IN(i); ok = r->set(h); UEV_TRACE_SET_OUT(i);
        if (ok) InterlockedOr(&g_uev[i], UEV_K | UEV_E);
        InterlockedIncrement64(&g_uevs.set_kernel);
    } else InterlockedIncrement64(UEV_W(v) || (v & UEV_K) ? &g_uevs.set_noop : &g_uevs.set_fast);
    uev_unlock(i);
    return ok;
}

static BOOL uev_reset(const uev_real *r, HANDLE h)
{
    int i = uev_idx(h); LONG v; BOOL ok = TRUE;
    if (i < 0) return r->reset(h);
    for (;;) {
        v = uev_rd(i);
        if (!(v & UEV_C)) return r->reset(h);
        if (v & UEV_P) return uev_refuse();
        if (v & UEV_L) break;
        if (!(v & UEV_S)) { InterlockedIncrement64(&g_uevs.reset_noop); return TRUE; }   /* K implies S */
        if (v & UEV_K) break;
        if (InterlockedCompareExchange(&g_uev[i], v & ~UEV_S, v) == v) { InterlockedIncrement64(&g_uevs.reset_fast); return TRUE; }
    }
    v = uev_lock(i);
    if (!(v & UEV_C)) { uev_unlock(i); return r->reset(h); }
    if (v & UEV_P) { uev_unlock(i); return uev_refuse(); }
#if UEV_BUG == 3
    InterlockedAnd(&g_uev[i], ~UEV_S);
#else
    if (v & UEV_K) { ok = r->reset(h); InterlockedIncrement64(&g_uevs.reset_kernel); }
    InterlockedAnd(&g_uev[i], ~(UEV_S | UEV_K));
    if (v & UEV_K) InterlockedOr(&g_uev[i], UEV_E);
#endif
    uev_unlock(i);
    return ok;
}

/* WaitForSingleObject(Ex) */
static DWORD uev_wait1(const uev_real *r, HANDLE h, DWORD ms, BOOL al)
{
    int i = uev_idx(h); LONG v; DWORD rr;
    if (i < 0) return r->wait1x(h, ms, al);
    v = uev_rd(i);
    if (!(v & UEV_C)) return r->wait1x(h, ms, al);
    if (v & UEV_P) { uev_refuse(); return WAIT_FAILED; }
    if (v & UEV_S) { InterlockedIncrement64(&g_uevs.wait_fast); return WAIT_OBJECT_0; }
    if (!ms) { InterlockedIncrement64(&g_uevs.wait_poll); return WAIT_TIMEOUT; }
    v = uev_lock(i);
    if (!(v & UEV_C)) { uev_unlock(i); return r->wait1x(h, ms, al); }
    if (v & UEV_P) { uev_unlock(i); uev_refuse(); return WAIT_FAILED; }
    if (v & UEV_S) { uev_unlock(i); InterlockedIncrement64(&g_uevs.wait_fast); return WAIT_OBJECT_0; }
    if (!(v & UEV_E)) { r->wait1x(h, 0, FALSE); InterlockedOr(&g_uev[i], UEV_E); InterlockedIncrement64(&g_uevs.primed); }   /* Wine's entry filled under L */
    InterlockedAdd(&g_uev[i], UEV_W1);   /* S and K are clear: from here every set goes to the kernel */
    uev_unlock(i);
    InterlockedIncrement64(&g_uevs.wait_slow);
    rr = r->wait1x(h, ms, al);
    InterlockedAdd(&g_uev[i], -UEV_W1);
    return rr;
}

/* WaitForMultipleObjects(Ex): every class handle in the list is made authoritative in the kernel first (W up, K = S) */
static DWORD uev_waitn(const uev_real *r, DWORD n, const HANDLE *hs, BOOL all, DWORD ms, BOOL al)
{
    int ix[64]; DWORD k, m = n < 64 ? n : 64, rr; int any = 0; LONG v;
    if (!hs) return r->waitnx(n, hs, all, ms, al);
    for (k = 0; k < m; k++) {
        ix[k] = uev_idx(hs[k]);
        if (ix[k] < 0) continue;
        v = uev_rd(ix[k]);
        if (!(v & UEV_C)) { ix[k] = -1; continue; }
        if (v & UEV_P) { uev_refuse(); return WAIT_FAILED; }
        any = 1;
    }
    if (!any) return r->waitnx(n, hs, all, ms, al);
    InterlockedIncrement64(&g_uevs.waitn);
    for (k = 0; k < m; k++) {
        if (ix[k] < 0) continue;
        v = uev_lock(ix[k]);
        if (!(v & UEV_C)) { uev_unlock(ix[k]); ix[k] = -1; continue; }
        if (!(v & UEV_E)) { r->wait1x(hs[k], 0, FALSE); InterlockedOr(&g_uev[ix[k]], UEV_E); InterlockedIncrement64(&g_uevs.primed); }
        v = InterlockedAdd(&g_uev[ix[k]], UEV_W1);
        if ((v & UEV_S) && !(v & UEV_K)) {
            UEV_TRACE_SET_IN(ix[k]);
            if (r->set(hs[k])) InterlockedOr(&g_uev[ix[k]], UEV_K | UEV_E);
            UEV_TRACE_SET_OUT(ix[k]);
        }
        uev_unlock(ix[k]);
    }
    rr = r->waitnx(n, hs, all, ms, al);
    for (k = 0; k < m; k++) if (ix[k] >= 0) InterlockedAdd(&g_uev[ix[k]], -UEV_W1);
    return rr;
}

/* the pool's side: a new class event (the real one made with this initial state), a parked one handed out again, a park,
 * and the real close (taken under L, so no real SetEvent of this entry is under way) */
static void uev_new(HANDLE h, BOOL init)
{
    int i = uev_idx(h); LONG v;
    if (i < 0) return;
    v = uev_lock(i);
    if (UEV_W(v)) InterlockedIncrement64(&g_uevs.w_at_issue);
    InterlockedAnd(&g_uev[i], ~(UEV_S | UEV_K | UEV_P | UEV_E));   /* a fresh object: Wine has no entry for it yet (filled at first use) */
    InterlockedOr(&g_uev[i], UEV_C | (init ? UEV_S | UEV_K : 0));
    uev_unlock(i);
}
static void uev_issue(const uev_real *r, HANDLE h, BOOL init)
{
    int i = uev_idx(h); LONG v;
    if (i < 0) return;
    v = uev_lock(i);
    if (UEV_W(v)) InterlockedIncrement64(&g_uevs.w_at_issue);
    if (v & UEV_K) r->reset(h);   /* the same object as before: E is kept (a parked event that nobody ever used still has none) */
    InterlockedAnd(&g_uev[i], ~(UEV_S | UEV_K | UEV_P));
    InterlockedOr(&g_uev[i], UEV_C | (init ? UEV_S : 0) | ((v & UEV_K) ? UEV_E : 0));
    uev_unlock(i);
}
static void uev_park(HANDLE h)
{
    int i = uev_idx(h); LONG v;
    if (i < 0) return;
    v = uev_lock(i);
    if (v & UEV_C) { if (UEV_W(v)) InterlockedIncrement64(&g_uevs.w_at_park); InterlockedOr(&g_uev[i], UEV_P); }
    uev_unlock(i);
}
static BOOL uev_close(const uev_real *r, HANDLE h)
{
    int i = uev_idx(h); LONG v; BOOL ok;
    if (i < 0) return r->close(h);
#if UEV_BUG == 2
    if (uev_rd(i) & UEV_C) { UEV_TRACE_CLOSE(i); ok = r->close(h); }
    else return r->close(h);
    v = uev_lock(i);
#else
    v = uev_lock(i);
    if (!(v & UEV_C)) { uev_unlock(i); return r->close(h); }
    UEV_TRACE_CLOSE(i);
    ok = r->close(h);
#endif
    if (UEV_W(v)) InterlockedIncrement64(&g_uevs.w_at_close);
    InterlockedAnd(&g_uev[i], ~(UEV_S | UEV_K | UEV_P | UEV_C | UEV_E | UEV_L));
    return ok;
}
#endif
