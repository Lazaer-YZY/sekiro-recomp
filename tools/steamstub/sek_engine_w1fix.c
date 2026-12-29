/*
 * the W1 fixes (Wine server round trips on the game's main thread), built into the Steam stub (x86-64 Windows, no C
 * runtime). Each is off by default and a test lever until it is decided. Evidence: our census
 * (our notes). Hooks go into the exe's import address table by import name; the event pool
 * also needs the DL event class found by pattern (eng_dlev). Not with w1_census (both hook the same slots): census wins.
 *
 * steam_stub.ini, [engine] section:
 *   w1_events=1   default ON since 2026-12-14; 0 turns it off. The DL event class (ctor 0x1a5bad0 in 1.06: CreateEventW(NULL, manual reset, init, NULL); dtor: CloseHandle)
 *                 makes ~10 events a frame on main and drops them again. Under Wine each make, its first use and its close is a
 *                 server round trip. With the switch the dtor's CloseHandle parks the handle in a pool instead, and the ctor's
 *                 CreateEventW takes the oldest parked handle once more than 64 wait (so a late SetEvent / wait on a dropped
 *                 event can only reach a handle that has been idle for several frames), then sets its initial state
 *                 (SetEvent / ResetEvent). Only calls whose return address is the class's own call site are touched.
 *   w1_bgclose=0  1 (2026-12-23; off until the Thor A-B): when the pool is full, the class's close goes to a helper
 *                 thread instead of the caller: a bounded FIFO (32768 handles), closed in order; while queued a handle acts as
 *                 closed (the same state as parked, also for w1_ec), is never handed out again, and its value cannot be reused
 *                 by Windows until the helper has closed it. A full queue closes on the caller as before. Why: a fast travel
 *                 drops ~22,000 of these events at once (the save load made them); with the pool full each close was a server
 *                 round trip on main: the travel's ~800 ms frame (our notes). Needs w1_events.
 *   w1_pool=1024  N (2026-12-24, test): the pool's size, 128 to 32768 (the arrays hold 32768). A fast travel drops ~22,000
 *                 class events; with 32768 they are all parked (no server call) and the next load takes them back.
 *   w1_used=0     1 (2026-12-23, logging): the pool's report adds how many of the class's dropped events were never set,
 *                 reset or waited on by the exe (also on with w1_bgclose). Off: not counted (no cost in the default path).
 *   w1_age_ms=0   N (2026-12-21; S10 respawn crash hunt): a parked handle is handed out again only after it has also
 *                 been parked N ms (not just 64 parks later: a load makes 64 parks in a few ms). 0 = the old count-only rule.
 *   w1_ec=0       (2026-12-22; off until the Thor A-B) 1, on ARM64 phones: SetEvent / ResetEvent / the waits go to the same checks built as ARM64EC
 *                 code (sek_ev_ec.dll beside the stub, tools/steamstub/sek_ec): native calls from the recompiled code, not exits
 *                 to the JIT. Used only if that DLL is in the stub's folder and loads (never on an x64 PC); 0 = always the x64
 *                 hooks. Not with w2_time / w2_spin (their wait hook stays x64). Same shared state, same behaviour.
 *   w1_sleep=0    (2026-12-25, logging only: row 4 of our notes) 1 with the pool on
 *                 (without w1_census, which turns the pool off and has its own w1_sleep): the pool's wait hooks count themselves in
 *                 per handle while inside the call, and each SetEvent / ReleaseSemaphore looks first whether anybody waits on that
 *                 handle: slept (a waiter >= 20 us inside), fresh (< 20 us), none. ResetEvent: was the handle set (through the
 *                 exe) since its last reset? Split into the DL event class (the pool's live events) and other handles. Every
 *                 20 s "engine: w1_sleep:" lines. Adds a ReleaseSemaphore hook; w1_ec stays off with it (its hooks do not count).
 *   w1_cursor=0   1: the per-frame cursor calls skip what cannot change anything: ShowCursor keeps its count in the stub and
 *                 calls Windows only when visibility flips; SetCursor and ClipCursor skip a repeat of the last value;
 *                 SetCursorPos(x, y) is skipped only when the game's own last GetCursorPos returned exactly (x, y). Every 60th
 *                 call of each passes regardless (so anything that reset the clip / cursor outside the game is redone).
 * The W2 switches (main's waits on the GX job groups; our notes, "W2"):
 *   gx_spin=0     1: write 0 to the engine's own debug-menu byte "Enable Worker Opt" (eng_gxjob; 1 in the shipped game). With it
 *                 0 a job group's wait spins on the group's job counter and keeps helping run jobs instead of sleeping on the
 *                 group's event; workers are woken in batches by the waiter's kick instead of on every push. Data, not code.
 *   w2_spin=0     N (10-500): microseconds that the DL event class's wait (eng_dlwait) polls its event (WaitForSingleObject
 *                 with a zero timeout, a syscall under esync, no server call) before it sleeps. Only that call site and only
 *                 on the game's main thread (the SteamAPI_Init thread): the workers make ~50,000 such waits a second.
 *   w2_time=0     1 (2026-12-14; logging only, needs w1_events on and eng_dlwait): W2's long waits named. Every
 *                 SetEvent (any thread) records its thread and QPC time per handle; every wait at the DL event class's site on
 *                 main is timed. Waits >= 200 us are booked by (caller of the DL wait, the thread that last set the event) with
 *                 the gap from that set to the wait's end (the wake-up latency). Logs "engine: w2_time:" every 20 s.
 *                 2: also names the job: the job runner (eng_jobrun) goes through a trampoline that notes the job's vtable in
 *                 the thread's TEB slot ArbitraryUserPointer (gs:[0x28]) before its Run; SetEvent records that per handle, and
 *                 long waits are booked by (caller, job class from MSVC RTTI). A code patch: logging only, never a default.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>
#include "sek_engine.h"

#if defined(__has_include)
#if __has_include("patterns_engine_gen.h")
#include "patterns_engine_gen.h"
#define W1F_PATTERNS 1
#endif
#endif
#ifndef W1F_PATTERNS
static const short k_eng_dlev_pat[2] = { 0, 0 };
static const short k_eng_gxjob_pat[2] = { 0, 0 };
static const short k_eng_dlwait_pat[2] = { 0, 0 };
static const short k_eng_jobrun_pat[2] = { 0, 0 };
static const short k_eng_jobdrain_pat[2] = { 0, 0 };
#endif
#define FPAT_LEN(p) ((int)(sizeof(p) / sizeof((p)[0])))

static const struct sek_host *f_host;
static void flog(const char *s) { if (f_host && f_host->log) f_host->log(s); }
static char *f_cat(char *d, const char *s) { while (*s) *d++ = *s++; *d = 0; return d; }
static char *f_dec(char *d, uint64_t v) { char t[24]; int n = 0; do { t[n++] = (char)('0' + v % 10); v /= 10; } while (v); while (n) *d++ = t[--n]; *d = 0; return d; }

static unsigned char *f_base;

/* the IAT slot of dll!name in the exe, or NULL */
static uint64_t *iat_slot(const char *dll, const char *name)
{
    IMAGE_NT_HEADERS64 *nt = (IMAGE_NT_HEADERS64 *)(f_base + ((IMAGE_DOS_HEADER *)f_base)->e_lfanew);
    IMAGE_DATA_DIRECTORY dd = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    IMAGE_IMPORT_DESCRIPTOR *id;
    if (!dd.VirtualAddress) return NULL;
    for (id = (IMAGE_IMPORT_DESCRIPTOR *)(f_base + dd.VirtualAddress); id->Name; id++) {
        const char *dn = (const char *)(f_base + id->Name), *a = dn, *b = dll;
        IMAGE_THUNK_DATA64 *names; uint64_t *slots; int n;
        while (*b) { char c = *a++; if (c >= 'A' && c <= 'Z') c += 32; if (c != *b++) break; }
        if (*b || (*a && *a != '.')) continue;
        names = (IMAGE_THUNK_DATA64 *)(f_base + (id->OriginalFirstThunk ? id->OriginalFirstThunk : id->FirstThunk));
        slots = (uint64_t *)(f_base + id->FirstThunk);
        for (n = 0; names[n].u1.AddressOfData; n++) {
            const char *fn, *p = name;
            if (IMAGE_SNAP_BY_ORDINAL64(names[n].u1.Ordinal)) continue;
            fn = (const char *)((IMAGE_IMPORT_BY_NAME *)(f_base + names[n].u1.AddressOfData))->Name;
            while (*fn && *fn == *p) { fn++; p++; }
            if (!*fn && !*p) return &slots[n];
        }
    }
    return NULL;
}

static int hook_slot(uint64_t *slot, void *fn, uint64_t *orig)
{
    uint64_t v = (uint64_t)(uintptr_t)fn;
    *orig = *slot;
    return f_host->write("engine: w1 fix import slot", (unsigned char *)slot, (const unsigned char *)&v, 8);
}

/* ---- w1_events: the DL event pool ---- */
typedef HANDLE (WINAPI *create_fn)(LPSECURITY_ATTRIBUTES, BOOL, BOOL, LPCWSTR);
typedef BOOL (WINAPI *close_fn)(HANDLE);
static create_fn o_create; static close_fn o_close;
static void *g_site_make, *g_site_drop;           /* return addresses of the class's CreateEventW / CloseHandle calls */
#define POOL 32768   /* the arrays; w1_pool=N (default 1024) is the size in use */
static uint32_t g_pool_n = 1024;
#define POOL_AGE 64
/* Every handle the class's ctor returns is "live"; the dtor's close parks a live handle ("parked") instead of closing it, and
 * the ctor hands parked handles out again (oldest first, once more than POOL_AGE wait). Only handles the ctor returned are
 * ever parked, so a pooled handle is always one of the class's own unnamed manual-reset events. While parked, a handle acts
 * as closed for the exe: SetEvent / ResetEvent / waits / CloseHandle on it fail with ERROR_INVALID_HANDLE (as on a closed
 * handle), and each such use is counted (the log's "use while parked" must stay 0). State per handle value (h >> 2), for
 * handle values below 0x40000; larger ones are never pooled. */
#define HSTATES (1 << 16)
enum { H_NONE = 0, H_LIVE = 1, H_PARKED = 2 };
static volatile unsigned char g_hstate[HSTATES];
static HANDLE g_pool[POOL]; static uint32_t g_head, g_tail;   /* FIFO: parked at tail, taken at head */
static ULONGLONG g_ptime[POOL]; static ULONGLONG g_age_ms;    /* w1_age_ms: when each slot was parked; minimum age to reuse */
static uint64_t *g_ev_slot[5];               /* SetEvent, ResetEvent, WaitForSingleObject, WaitForSingleObjectEx, WaitForMultipleObjects */
static volatile LONG64 g_young;                                /* creates that made a new event because the oldest was too young */
static SRWLOCK g_plock = SRWLOCK_INIT;
static volatile LONG64 g_reused, g_made, g_parked, g_closed, g_dclose, g_set_p, g_reset_p, g_wait_p;
/* w1_bgclose: closes the pool cannot take, queued for the helper thread (under g_plock); the queued state is H_PARKED */
#define BGQ 32768
static int g_bg; static HANDLE g_bgq[BGQ]; static uint32_t g_bgh, g_bgt, g_bgmax; static HANDLE g_bgwake;
static volatile LONG64 g_bgqueued, g_bgdone, g_bgdrain;   /* g_bgdrain: queued handles closed by a create (the bound) */

/* w1_pool_list=1 (2026-12-26; our repair, our notes "The rare case"; off by default, needs w1_events, not with w1_bgclose): a close takes no lock. The game's file loaders run at idle
 * priority and close events too: one of them taken off its core while it holds g_plock would hold up everybody who makes or closes an event, main included.
 *   A close: the handle's state goes from live to parked in one step (a second close of it then sees "parked"), then its number goes on top of the list with one compare-and-swap. Stopped at any place it holds nobody up.
 *   A new event: takes the lock as before, takes the whole list with one exchange, turns it round (the oldest first) and puts it at the end of the pool; then as before.
 *   g_pn = handles in the pool and on the list, counted before a handle goes in and after it is out: never more than g_pool_n, so the pool's array cannot run over; no room = a real close, as before.
 * Pushing onto such a list has no reuse trouble: when the compare-and-swap succeeds the top IS the number just written behind the new one, whatever happened to it in between; numbers are only ever taken all at once. */
static int g_ls; static volatile LONG g_ltop, g_pn; static volatile uint32_t g_next[HSTATES];
static uint32_t g_lmax; static uint32_t g_rev[POOL];                /* under g_plock: the longest list taken at once; room to turn it round */
/* w1_who=1 (logging only): how many of the class's drops come from threads at idle priority (the loaders), and how many new events (our wish, 12-27: a maker takes the lock and works off the whole list). Each thread's priority is asked for once in 1024 of them: a call to Wine's server */
static int g_who; static DWORD g_whotls = TLS_OUT_OF_INDEXES; static volatile LONG64 g_whoidle, g_whoall, g_mkidle, g_mkall;

static int hidx(HANDLE h) { uintptr_t v = (uintptr_t)h; return (v && !(v & 3) && (v >> 2) < HSTATES) ? (int)(v >> 2) : -1; }
/* w2_time (below): per handle, the last SetEvent's thread and QPC time */
static int g_w2t;
static volatile DWORD g_set_tid[HSTATES]; static volatile LONGLONG g_set_qpc[HSTATES]; static volatile uint64_t g_set_job[HSTATES];
static int g_w2jobs;
static int is_parked(HANDLE h) { int i = hidx(h); return i >= 0 && g_hstate[i] == H_PARKED; }
/* census (logging only, with w1_events): was a class event ever set, reset or waited on by the exe before its drop? */
static volatile unsigned char g_used[HSTATES]; static volatile LONG64 g_dropped, g_unused; static int g_ucount;   /* w1_used=1 or w1_bgclose */
/* live census (w1_used / w1_bgclose): class events alive now, how many of them were never set / reset / waited on, and both at the
 * peak of live events (2026-12-24: on the Thor each event is an eventfd in the game and the Wine server, limit 32768) */
static volatile LONG64 g_live, g_live_un; static LONG64 g_live_max, g_un_at_max;
#define EV_USE(h) do { if (g_ucount) { int i_ = hidx(h); if (i_ >= 0 && g_hstate[i_] == H_LIVE && !InterlockedExchange8((volatile char *)&g_used[i_], 1)) InterlockedDecrement64(&g_live_un); } } while (0)
static void live_add(void) { if (g_ucount) { LONG64 n = InterlockedIncrement64(&g_live); InterlockedIncrement64(&g_live_un); if (n > g_live_max) { g_live_max = n; g_un_at_max = g_live_un; } } }

static void pool_report(void)
{
    char l[800], *p = f_cat(l, "engine: w1_events: reused "); p = f_dec(p, (uint64_t)g_reused);
    p = f_cat(p, ", made new "); p = f_dec(p, (uint64_t)g_made); p = f_cat(p, ", parked "); p = f_dec(p, (uint64_t)g_parked);
    p = f_cat(p, ", closed (pool full) "); p = f_dec(p, (uint64_t)g_closed);
    { DWORD hc = 0; if (GetProcessHandleCount(GetCurrentProcess(), &hc)) { p = f_cat(p, ", process handles "); p = f_dec(p, hc); } }
    p = f_cat(p, ", parked now "); p = f_dec(p, g_ls ? (uint32_t)g_pn : g_tail - g_head); p = f_cat(p, " of "); p = f_dec(p, g_pool_n);
    if (g_ucount) { p = f_cat(p, ", class drops "); p = f_dec(p, (uint64_t)g_dropped); p = f_cat(p, " (never set / reset / waited on: "); p = f_dec(p, (uint64_t)g_unused); p = f_cat(p, ")");
                    p = f_cat(p, ", live now "); p = f_dec(p, (uint64_t)g_live); p = f_cat(p, ", live max "); p = f_dec(p, (uint64_t)g_live_max);
                    p = f_cat(p, " (never used then: "); p = f_dec(p, (uint64_t)g_un_at_max); p = f_cat(p, ")"); }
    if (g_bg) { p = f_cat(p, ", to the helper "); p = f_dec(p, (uint64_t)g_bgqueued); p = f_cat(p, " (closed "); p = f_dec(p, (uint64_t)g_bgdone);
                p = f_cat(p, ", queue max "); p = f_dec(p, g_bgmax); p = f_cat(p, ", closed at a create "); p = f_dec(p, (uint64_t)g_bgdrain); p = f_cat(p, ")"); }
    if (g_ls) { p = f_cat(p, ", closes without a lock, longest list "); p = f_dec(p, g_lmax); }
    if (g_who) { p = f_cat(p, ", drops "); p = f_dec(p, (uint64_t)g_whoall); p = f_cat(p, " (by idle-priority threads "); p = f_dec(p, (uint64_t)g_whoidle); p = f_cat(p, "), new events "); p = f_dec(p, (uint64_t)g_mkall); p = f_cat(p, " (by idle-priority threads "); p = f_dec(p, (uint64_t)g_mkidle); p = f_cat(p, ")"); }
    if (g_age_ms) { p = f_cat(p, ", new while the oldest was young "); p = f_dec(p, (uint64_t)g_young); }
    p = f_cat(p, "; use while parked: set "); p = f_dec(p, (uint64_t)g_set_p); p = f_cat(p, ", reset "); p = f_dec(p, (uint64_t)g_reset_p);
    p = f_cat(p, ", wait "); p = f_dec(p, (uint64_t)g_wait_p); p = f_cat(p, ", double close "); f_dec(p, (uint64_t)g_dclose); flog(l);
}

typedef BOOL (WINAPI *ev_fn)(HANDLE);
typedef DWORD (WINAPI *wait1_fn)(HANDLE, DWORD);
typedef DWORD (WINAPI *wait1x_fn)(HANDLE, DWORD, BOOL);
typedef DWORD (WINAPI *waitn_fn)(DWORD, const HANDLE *, BOOL, DWORD);
static ev_fn o_set, o_reset; static wait1_fn o_wait1; static wait1x_fn o_wait1x; static waitn_fn o_waitn;

static void list_in(void)      /* under g_plock: what was closed since the last new event goes into the pool, in the order it was closed */
{
    uint32_t i = g_ltop ? (uint32_t)InterlockedExchange(&g_ltop, 0) : 0, n = 0;
    while (i && n < POOL) { g_rev[n++] = i; i = g_next[i]; }       /* the newest first; n cannot reach POOL (g_pn) */
    if (n > g_lmax) g_lmax = n;
    while (n) { if (g_age_ms) g_ptime[g_tail % POOL] = GetTickCount64(); g_pool[g_tail++ % POOL] = (HANDLE)((uintptr_t)g_rev[--n] << 2); }
}
static int list_close(int i, int drop)   /* what h_close does under the lock otherwise: 1 parked, 2 it was parked already, 3 to be closed for real */
{
    if (drop) {
        LONG top;
        if (InterlockedIncrement(&g_pn) > (LONG)g_pool_n) InterlockedDecrement(&g_pn);
        else if (__sync_val_compare_and_swap(&g_hstate[i], H_LIVE, H_PARKED) != H_LIVE) { InterlockedDecrement(&g_pn); return 2; }
        else { do { top = g_ltop; g_next[i] = (uint32_t)top; } while (InterlockedCompareExchange(&g_ltop, i, top) != top); return 1; }
    }
    return __sync_val_compare_and_swap(&g_hstate[i], H_LIVE, H_NONE) == H_LIVE ? 3 : 2;
}
static void who(volatile LONG64 *all, volatile LONG64 *idle)
{
    uintptr_t v = (uintptr_t)TlsGetValue(g_whotls); if (!(v & 1023)) v = (GetThreadPriority(GetCurrentThread()) == THREAD_PRIORITY_IDLE ? 1024 : 0) + 1023; else v--;     /* bit 10: idle; below: drops and new events until it is asked again */
    TlsSetValue(g_whotls, (void *)v); InterlockedIncrement64(all); if (v & 1024) InterlockedIncrement64(idle);
}
static HANDLE WINAPI h_create(LPSECURITY_ATTRIBUTES sa, BOOL manual, BOOL init, LPCWSTR name)
{
    HANDLE h = NULL; int i;
    if (__builtin_return_address(0) != g_site_make || sa || !manual || name) return o_create(sa, manual, init, name);
    if (g_who) who(&g_mkall, &g_mkidle);
    AcquireSRWLockExclusive(&g_plock); if (g_ls) list_in();
    if (g_tail - g_head > POOL_AGE) {
        if (!g_age_ms || GetTickCount64() - g_ptime[g_head % POOL] >= g_age_ms) { h = g_pool[g_head++ % POOL]; g_hstate[hidx(h)] = H_LIVE; g_used[hidx(h)] = 0; if (g_ls) InterlockedDecrement(&g_pn); }
        else InterlockedIncrement64(&g_young);
    }
    ReleaseSRWLockExclusive(&g_plock);
    if (h) {
        live_add();
        if (init) SetEvent(h); else ResetEvent(h);   /* the requested initial state (manual reset, as created) */
        SetLastError(0);
        { LONG64 n = InterlockedIncrement64(&g_reused); if (n % 20000 == 1000) pool_report(); }
        return h;
    }
    if (g_bg) {   /* the bound: while closes wait in the helper's queue, each new event first closes one, so the open count never
                     rises above what closing at the drop would have left (a load right after a travel) */
        HANDLE q = NULL;
        AcquireSRWLockExclusive(&g_plock);
        if (g_bgh != g_bgt) { q = g_bgq[g_bgh++ % BGQ]; g_hstate[hidx(q)] = H_NONE; }
        ReleaseSRWLockExclusive(&g_plock);
        if (q) { o_close(q); InterlockedIncrement64(&g_bgdrain); }
    }
    h = o_create(sa, manual, init, name);
    InterlockedIncrement64(&g_made);
    if (!h) {   /* at the phone's descriptor limit (esync: an eventfd per event) creation fails: say so, once per 1000 */
        static volatile LONG64 nfail; DWORD e = GetLastError(); LONG64 n = InterlockedIncrement64(&nfail);
        if (n % 1000 == 1) { DWORD hc = 0; char l[200], *q = f_cat(l, "engine: w1_events: CreateEvent FAILED (error "); q = f_dec(q, e);
            q = f_cat(q, ", failures "); q = f_dec(q, (uint64_t)n); q = f_cat(q, ", live class events "); q = f_dec(q, (uint64_t)g_live);
            if (GetProcessHandleCount(GetCurrentProcess(), &hc)) { q = f_cat(q, ", process handles "); q = f_dec(q, hc); }
            q = f_cat(q, ")"); flog(l); }
        SetLastError(e); return h;
    }
    if ((i = hidx(h)) >= 0) {
        DWORD e = GetLastError();
        AcquireSRWLockExclusive(&g_plock); g_hstate[i] = H_LIVE; g_used[i] = 0; ReleaseSRWLockExclusive(&g_plock);
        live_add();
        SetLastError(e);
    }
    return h;
}

static BOOL WINAPI h_close(HANDLE h)
{
    int i = hidx(h), st = 0;
    if (i >= 0 && g_hstate[i]) {   /* only handles the pool knows; every other close goes straight through */
        if (g_ucount && g_hstate[i] == H_LIVE) {
            InterlockedDecrement64(&g_live); if (!g_used[i]) InterlockedDecrement64(&g_live_un);
            if (__builtin_return_address(0) == g_site_drop) { InterlockedIncrement64(&g_dropped); if (!g_used[i]) InterlockedIncrement64(&g_unused); }
        }
        if (g_who && __builtin_return_address(0) == g_site_drop) who(&g_whoall, &g_whoidle);
        if (g_ls) st = list_close(i, __builtin_return_address(0) == g_site_drop);
        else {
        AcquireSRWLockExclusive(&g_plock);
        if (g_hstate[i] == H_PARKED) st = 2;
        else if (g_hstate[i] == H_LIVE && __builtin_return_address(0) == g_site_drop && g_tail - g_head < g_pool_n) {
            if (g_age_ms) g_ptime[g_tail % POOL] = GetTickCount64();
            g_pool[g_tail++ % POOL] = h; g_hstate[i] = H_PARKED; st = 1;
        } else if (g_hstate[i] == H_LIVE && g_bg && __builtin_return_address(0) == g_site_drop && g_bgt - g_bgh < BGQ) {
            st = g_bgt == g_bgh ? 5 : 4;   /* 5: the queue was empty, so wake the helper (it drains to empty before it waits again) */
            g_bgq[g_bgt++ % BGQ] = h; g_hstate[i] = H_PARKED;   /* acts as closed; the helper closes it */
            if (g_bgt - g_bgh > g_bgmax) g_bgmax = g_bgt - g_bgh;
        } else if (g_hstate[i] == H_LIVE) { g_hstate[i] = H_NONE; st = 3; }
        ReleaseSRWLockExclusive(&g_plock);
        }
        if (st >= 4) { InterlockedIncrement64(&g_bgqueued); if (st == 5) SetEvent(g_bgwake); return TRUE; }   /* the stub's own SetEvent import */
        if (st == 2) { InterlockedIncrement64(&g_dclose); SetLastError(ERROR_INVALID_HANDLE); return FALSE; }
        if (st == 1) { InterlockedIncrement64(&g_parked); return TRUE; }
        if (st == 3 && __builtin_return_address(0) == g_site_drop) InterlockedIncrement64(&g_closed);
    }
    return o_close(h);
}

/* w1_sleep: waiters inside a pool wait hook per handle; sets, releases and resets classified (logging only) */
static int g_slp;
static volatile LONG g_slw[HSTATES]; static volatile LONG64 g_sltin[HSTATES]; static volatile unsigned char g_slset[HSTATES];
static volatile LONG64 g_slc[2][3][3];   /* [main, other][SetEvent DL class, SetEvent other, ReleaseSemaphore][slept, fresh, none] */
static volatile LONG64 g_slr[2][4];      /* ResetEvent [main, other][DL class: nothing set since, set since; other: nothing set, set] */
static void sl_set(HANDLE h, int sem);
static void sl_reset(HANDLE h);
static BOOL WINAPI h_set(HANDLE h)
{
    if (is_parked(h)) { InterlockedIncrement64(&g_set_p); SetLastError(ERROR_INVALID_HANDLE); return FALSE; }
    EV_USE(h);
    if (g_slp) sl_set(h, 0);
    if (g_w2t) { int i = hidx(h); if (i >= 0) { LARGE_INTEGER t; QueryPerformanceCounter(&t); g_set_qpc[i] = t.QuadPart; g_set_tid[i] = GetCurrentThreadId();
                 if (g_w2jobs) g_set_job[i] = __readgsqword(0x28); } }
    return o_set(h);
}
static BOOL WINAPI h_reset(HANDLE h) { if (is_parked(h)) { InterlockedIncrement64(&g_reset_p); SetLastError(ERROR_INVALID_HANDLE); return FALSE; } EV_USE(h); if (g_slp) sl_reset(h); return o_reset(h); }
/* w2_spin: poll before sleeping, only at the DL event class's wait */
static void *g_site_wait;
static DWORD g_main_tid;   /* the thread that called SteamAPI_Init: the game's main thread */
static LONGLONG g_spin_ticks;
static volatile LONG64 g_sp_hit, g_sp_miss, g_sp_polls, g_sp_ticks, g_sp_calls;
static LARGE_INTEGER g_qpf;
static LONGLONG g_slfresh; static volatile LONG64 g_slnext;
typedef BOOL (WINAPI *relsem_fn)(HANDLE, LONG, LONG *); static relsem_fn o_relsem;
static void sl_report(void)
{
    static const char *const kn[3] = { "SetEvent DL class", "SetEvent other handles", "ReleaseSemaphore" };
    char l[300], *p; int k, w, b;
    for (k = 0; k < 3; k++) {
        p = f_cat(l, "engine: w1_sleep: "); p = f_cat(p, kn[k]);
        for (w = 0; w < 2; w++) { p = f_cat(p, w ? " other s/f/n =" : " main s/f/n ="); for (b = 0; b < 3; b++) { p = f_cat(p, " "); p = f_dec(p, (uint64_t)InterlockedExchange64(&g_slc[w][k][b], 0)); } }
        flog(l);
    }
    p = f_cat(l, "engine: w1_sleep: ResetEvent nothing set / set since the last reset: DL class main");
    for (w = 0; w < 2; w++) {
        if (w) p = f_cat(p, "; DL class other");
        for (b = 0; b < 2; b++) { p = f_cat(p, " "); p = f_dec(p, (uint64_t)InterlockedExchange64(&g_slr[w][b], 0)); }
    }
    p = f_cat(p, "; other handles main");
    for (w = 0; w < 2; w++) {
        if (w) p = f_cat(p, "; other handles other");
        for (b = 2; b < 4; b++) { p = f_cat(p, " "); p = f_dec(p, (uint64_t)InterlockedExchange64(&g_slr[w][b], 0)); }
    }
    flog(l);
}
static void sl_tick(LONGLONG now)
{
    LONG64 nx = g_slnext;
    if (now >= nx && InterlockedCompareExchange64(&g_slnext, now + 20 * g_qpf.QuadPart, nx) == nx) sl_report();
}
static void sl_set(HANDLE h, int sem)
{
    int i = hidx(h), c = 2, k; LARGE_INTEGER t;
    QueryPerformanceCounter(&t);
    if (i >= 0 && g_slw[i] > 0) c = t.QuadPart - g_sltin[i] >= g_slfresh ? 0 : 1;
    k = sem ? 2 : (i >= 0 && g_hstate[i] == H_LIVE) ? 0 : 1;
    InterlockedIncrement64(&g_slc[GetCurrentThreadId() != g_main_tid][k][c]);
    if (!sem && i >= 0) g_slset[i] = 1;
    sl_tick(t.QuadPart);
}
static void sl_reset(HANDLE h)
{
    int i = hidx(h), k;
    if (i < 0) return;
    k = (g_hstate[i] == H_LIVE ? 0 : 2) + (g_slset[i] ? 1 : 0);
    g_slset[i] = 0;
    InterlockedIncrement64(&g_slr[GetCurrentThreadId() != g_main_tid][k]);
}
static int sl_in(HANDLE h)   /* -1 or the index counted in */
{
    int i = hidx(h); LARGE_INTEGER t;
    if (i < 0) return -1;
    QueryPerformanceCounter(&t); g_sltin[i] = t.QuadPart; InterlockedIncrement(&g_slw[i]);
    return i;
}
static BOOL WINAPI h_relsem(HANDLE h, LONG n, LONG *prev) { sl_set(h, 1); return o_relsem(h, n, prev); }
static void spin_report(void)
{
    char l[256], *p = f_cat(l, "engine: w2_spin: waits "); p = f_dec(p, (uint64_t)g_sp_calls);
    p = f_cat(p, ", caught while spinning "); p = f_dec(p, (uint64_t)g_sp_hit); p = f_cat(p, ", slept after the spin ");
    p = f_dec(p, (uint64_t)g_sp_miss); p = f_cat(p, ", polls "); p = f_dec(p, (uint64_t)g_sp_polls);
    p = f_cat(p, ", spin us total "); f_dec(p, g_qpf.QuadPart ? (uint64_t)g_sp_ticks * 1000000 / (uint64_t)g_qpf.QuadPart : 0); flog(l);
}
/* ---- w2_time (logging only): main's DL waits, named by the thread that set the event ---- */
#define W2T_SLOTS 64
static struct { void *caller; DWORD tid; uint64_t job; uint32_t n; LONGLONG t; LONGLONG lat[4]; } g_w2[W2T_SLOTS];   /* lat: <50, 50-200, 200-1000, >1000 us */
static uint32_t g_w2_full; static LONGLONG g_w2_all_n, g_w2_all_t, g_w2_long_n, g_w2_long_t, g_w2_noset, g_w2_next, g_w2_t0;
typedef HRESULT (WINAPI *gtd_fn)(HANDLE, PWSTR *);
static char *f_tname(char *p, DWORD tid)   /* "GXWorker:3" etc. (GetThreadDescription), else the tid */
{
    static gtd_fn gtd; static int tried; HANDLE th; PWSTR w = NULL; int k = 0;
    if (!tried) { HMODULE k32 = GetModuleHandleA("kernel32.dll"); tried = 1; if (k32) gtd = (gtd_fn)(void *)GetProcAddress(k32, "GetThreadDescription"); }
    if (gtd && (th = OpenThread(THREAD_QUERY_LIMITED_INFORMATION, FALSE, tid)) != NULL) {
        if (SUCCEEDED(gtd(th, &w)) && w && w[0]) { for (k = 0; w[k] && k < 24; k++) *p++ = (char)(w[k] < 128 ? w[k] : '?'); *p = 0; }
        if (w) LocalFree(w);
        CloseHandle(th);
        if (k > 0 && w) { p = f_cat(p, "/"); return f_dec(p, tid); }
    }
    p = f_cat(p, "tid "); return f_dec(p, tid);
}
static char *f_hex(char *d, uint64_t v) { int i, s = 0; *d++ = '0'; *d++ = 'x'; for (i = 60; i >= 0; i -= 4) { int x = (int)(v >> i) & 15; if (x || s || !i) { *d++ = "0123456789abcdef"[x]; s = 1; } } *d = 0; return d; }
static char *f_job(char *p, uint64_t vt)   /* "vt 0x... Class@ns" from MSVC RTTI (CompleteObjectLocator at vt-8) */
{
    IMAGE_NT_HEADERS64 *nt = (IMAGE_NT_HEADERS64 *)(f_base + ((IMAGE_DOS_HEADER *)f_base)->e_lfanew);
    uint64_t lo = (uint64_t)(uintptr_t)f_base, hi = lo + nt->OptionalHeader.SizeOfImage, col; const char *nm; int k;
    if (!vt) return f_cat(p, "job ?");
    if (vt < lo + 8 || vt >= hi) { p = f_cat(p, "job x"); return f_hex(p, vt); }
    p = f_cat(p, "job vt "); p = f_hex(p, vt - lo);
    col = *(uint64_t *)(uintptr_t)(vt - 8);
    if (col < lo || col + 24 > hi || *(uint32_t *)(uintptr_t)col != 1) return p;
    nm = (const char *)(f_base + *(uint32_t *)(uintptr_t)(col + 12) + 0x10);
    if ((uint64_t)(uintptr_t)nm + 64 > hi || nm[0] != '.' || nm[1] != '?') return p;
    p = f_cat(p, " "); for (k = 4; nm[k] && k < 70; k++) *p++ = nm[k]; *p = 0;   /* skip ".?AV" */
    return p;
}
static uint64_t w2_us(LONGLONG t) { return g_qpf.QuadPart ? (uint64_t)t * 1000000 / (uint64_t)g_qpf.QuadPart : 0; }
static void w2t_report(LONGLONG span)
{
    char l[240], *p; int top, best, j;
    p = f_cat(l, "engine: w2_time: interval ms "); p = f_dec(p, w2_us(span) / 1000);
    p = f_cat(p, ", main DL waits "); p = f_dec(p, (uint64_t)g_w2_all_n); p = f_cat(p, " us "); p = f_dec(p, w2_us(g_w2_all_t));
    p = f_cat(p, ", >= 200 us: "); p = f_dec(p, (uint64_t)g_w2_long_n); p = f_cat(p, " us "); p = f_dec(p, w2_us(g_w2_long_t));
    p = f_cat(p, ", no set seen "); p = f_dec(p, (uint64_t)g_w2_noset);
    if (g_w2_full) { p = f_cat(p, ", table full "); f_dec(p, g_w2_full); }
    flog(l);
    for (top = 0; top < 16; top++) {
        best = -1;
        for (j = 0; j < W2T_SLOTS; j++) if (g_w2[j].n && (best < 0 || g_w2[j].t > g_w2[best].t)) best = j;
        if (best < 0) break;
        p = f_cat(l, "engine: w2_time: long from "); p = f_hex(p, (uint64_t)((unsigned char *)g_w2[best].caller - f_base));
        p = f_cat(p, " set by "); p = g_w2[best].tid ? f_tname(p, g_w2[best].tid) : f_cat(p, "(none seen)");
        if (g_w2jobs) { p = f_cat(p, " "); p = f_job(p, g_w2[best].job); }
        p = f_cat(p, " n="); p = f_dec(p, g_w2[best].n); p = f_cat(p, " us="); p = f_dec(p, w2_us(g_w2[best].t));
        p = f_cat(p, " wake gap <50/50-200/200-1000/>1000 us:");
        for (j = 0; j < 4; j++) { p = f_cat(p, " "); p = f_dec(p, (uint64_t)g_w2[best].lat[j]); }
        flog(l);
        g_w2[best].n = 0;
    }
    for (j = 0; j < W2T_SLOTS; j++) { g_w2[j].caller = NULL; g_w2[j].tid = 0; g_w2[j].job = 0; g_w2[j].n = 0; g_w2[j].t = 0; g_w2[j].lat[0] = g_w2[j].lat[1] = g_w2[j].lat[2] = g_w2[j].lat[3] = 0; }
    g_w2_full = 0; g_w2_all_n = g_w2_all_t = g_w2_long_n = g_w2_long_t = g_w2_noset = 0;
}
static void w2t_book(HANDLE h, LARGE_INTEGER t0, LARGE_INTEGER t1)   /* main thread only: no lock needed for the tables */
{
    LONGLONG dt = t1.QuadPart - t0.QuadPart; int i = hidx(h);
    g_w2_all_n++; g_w2_all_t += dt;
    if (!g_w2_t0) { g_w2_t0 = t1.QuadPart; g_w2_next = t1.QuadPart + 20 * g_qpf.QuadPart; }
    if (dt * 5000 >= g_qpf.QuadPart) {   /* >= 200 us */
        void *fr[4] = { 0 }, *caller = NULL; USHORT k, nf = RtlCaptureStackBackTrace(0, 4, fr, NULL);
        DWORD tid = i >= 0 ? g_set_tid[i] : 0; LONGLONG ts = i >= 0 ? g_set_qpc[i] : 0, gap; uint32_t j, hs;
        uint64_t job = (g_w2jobs && i >= 0) ? g_set_job[i] : 0; DWORD key;
        for (k = 0; k + 1 < nf; k++) if (fr[k] == g_site_wait) { caller = fr[k + 1]; break; }
        g_w2_long_n++; g_w2_long_t += dt;
        if (!tid || ts < t0.QuadPart) { g_w2_noset++; tid = 0; job = 0; gap = -1; } else gap = (LONGLONG)w2_us(t1.QuadPart - ts);
        key = g_w2jobs ? (DWORD)(job >> 3) : tid;   /* with job names: one row per (caller, job class); the tid is the last setter */
        hs = (uint32_t)((((uintptr_t)caller >> 2) ^ key * 40503u) * 2654435761u) & (W2T_SLOTS - 1);
        for (j = 0; j < W2T_SLOTS; j++, hs = (hs + 1) & (W2T_SLOTS - 1))
            if ((g_w2[hs].caller == caller && (g_w2jobs ? g_w2[hs].job == job : g_w2[hs].tid == tid)) || !g_w2[hs].n) break;
        if (j < W2T_SLOTS) {
            g_w2[hs].caller = caller; g_w2[hs].tid = tid; g_w2[hs].job = job; g_w2[hs].n++; g_w2[hs].t += dt;
            if (gap >= 0) g_w2[hs].lat[gap < 50 ? 0 : gap < 200 ? 1 : gap < 1000 ? 2 : 3]++;
        } else g_w2_full++;
    }
    if (t1.QuadPart >= g_w2_next) { w2t_report(t1.QuadPart - (g_w2_next - 20 * g_qpf.QuadPart)); g_w2_next = t1.QuadPart + 20 * g_qpf.QuadPart; }
}
static DWORD WINAPI h_wait1(HANDLE h, DWORD ms)
{
    if (is_parked(h)) { InterlockedIncrement64(&g_wait_p); SetLastError(ERROR_INVALID_HANDLE); return WAIT_FAILED; }
    EV_USE(h);
    if (g_slp) { int i = sl_in(h); DWORD r = o_wait1(h, ms); if (i >= 0) InterlockedDecrement(&g_slw[i]); return r; }
    if (g_w2t && __builtin_return_address(0) == g_site_wait && GetCurrentThreadId() == g_main_tid) {
        LARGE_INTEGER t0, t1; DWORD r, e;
        QueryPerformanceCounter(&t0); r = o_wait1(h, ms); e = GetLastError(); QueryPerformanceCounter(&t1);
        w2t_book(h, t0, t1); SetLastError(e); return r;
    }
    if (g_spin_ticks && ms && __builtin_return_address(0) == g_site_wait && GetCurrentThreadId() == g_main_tid) {
        LARGE_INTEGER t0, t; DWORD r; LONG64 polls = 0, n; int k;
        QueryPerformanceCounter(&t0);
        for (;;) {
            r = o_wait1(h, 0); polls++;
            QueryPerformanceCounter(&t);
            if (r != WAIT_TIMEOUT) break;
            if (t.QuadPart - t0.QuadPart >= g_spin_ticks) break;
            for (k = 0; k < 64; k++) YieldProcessor();
        }
        InterlockedAdd64(&g_sp_polls, polls); InterlockedAdd64(&g_sp_ticks, t.QuadPart - t0.QuadPart);
        n = InterlockedIncrement64(&g_sp_calls);
        if (r != WAIT_TIMEOUT) InterlockedIncrement64(&g_sp_hit); else InterlockedIncrement64(&g_sp_miss);
        if (n % 100000 == 2000) spin_report();
        if (r != WAIT_TIMEOUT) return r;
    }
    return o_wait1(h, ms);
}
static DWORD WINAPI h_wait1x(HANDLE h, DWORD ms, BOOL al)
{
    if (is_parked(h)) { InterlockedIncrement64(&g_wait_p); SetLastError(ERROR_INVALID_HANDLE); return WAIT_FAILED; }
    EV_USE(h);
    if (g_slp) { int i = sl_in(h); DWORD r = o_wait1x(h, ms, al); if (i >= 0) InterlockedDecrement(&g_slw[i]); return r; }
    return o_wait1x(h, ms, al);
}
static DWORD WINAPI h_waitn(DWORD n, const HANDLE *hs, BOOL all, DWORD ms)
{
    DWORD k;
    for (k = 0; hs && k < n && k < 64; k++) if (is_parked(hs[k])) { InterlockedIncrement64(&g_wait_p); SetLastError(ERROR_INVALID_HANDLE); return WAIT_FAILED; }
    for (k = 0; hs && k < n && k < 64; k++) EV_USE(hs[k]);
    if (g_slp && hs) {
        int ix[64]; DWORD m = n < 64 ? n : 64, r;
        for (k = 0; k < m; k++) ix[k] = sl_in(hs[k]);
        r = o_waitn(n, hs, all, ms);
        for (k = 0; k < m; k++) if (ix[k] >= 0) InterlockedDecrement(&g_slw[ix[k]]);
        return r;
    }
    return o_waitn(n, hs, all, ms);
}

static DWORD WINAPI bg_closer(void *unused)   /* w1_bgclose: closes the queued handles in order */
{
    (void)unused;
    for (;;) {
        WaitForSingleObject(g_bgwake, INFINITE);   /* the stub's own import: not hooked */
        for (;;) {
            HANDLE h = NULL;
            AcquireSRWLockExclusive(&g_plock);
            if (g_bgh != g_bgt) { h = g_bgq[g_bgh++ % BGQ]; g_hstate[hidx(h)] = H_NONE; }   /* before the close: a new event may get the value after it */
            ReleaseSRWLockExclusive(&g_plock);
            if (!h) break;
            o_close(h); InterlockedIncrement64(&g_bgdone);
        }
    }
    return 0;
}

static void events_install(void)
{
    static const struct { const char *name; void *fn; uint64_t *orig; } H[] = {
        { "SetEvent", (void *)h_set, (uint64_t *)&o_set }, { "ResetEvent", (void *)h_reset, (uint64_t *)&o_reset },
        { "WaitForSingleObject", (void *)h_wait1, (uint64_t *)&o_wait1 }, { "WaitForSingleObjectEx", (void *)h_wait1x, (uint64_t *)&o_wait1x },
        { "WaitForMultipleObjects", (void *)h_waitn, (uint64_t *)&o_waitn },
        { "CloseHandle", (void *)h_close, (uint64_t *)&o_close }, { "CreateEventW", (void *)h_create, (uint64_t *)&o_create },
    };
    unsigned char *at = f_host->find("engine: eng_dlev (w1_events)", k_eng_dlev_pat, FPAT_LEN(k_eng_dlev_pat));
    uint64_t *slot[7]; int i, n = (int)(sizeof H / sizeof H[0]);
    if (!at) return;
    for (i = 0; i < n; i++) if (!(slot[i] = iat_slot("kernel32", H[i].name))) { flog("engine: w1_events: an event / wait import is missing: lever off"); return; }
    /* the class's two calls must go through exactly these slots: call [rip+disp] at +0x35 and +0x87 */
    if ((uint64_t *)(at + 0x3b + *(int32_t *)(at + 0x37)) != slot[6] || (uint64_t *)(at + 0x8d + *(int32_t *)(at + 0x89)) != slot[5]) {
        flog("engine: w1_events: the DL event class does not call the imported CreateEventW / CloseHandle: lever off"); return;
    }
    g_site_make = at + 0x3b; g_site_drop = at + 0x8d;
    if (g_bg) {   /* the helper before any hook: a queue nobody empties would leak handles */
        HANDLE th = NULL;
        if (!(g_bgwake = CreateEventW(NULL, FALSE, FALSE, NULL)) || !(th = CreateThread(NULL, 0, bg_closer, NULL, 0, NULL))) {
            flog("engine: w1_bgclose: no helper thread: off"); g_bg = 0;
        } else {
            typedef HRESULT (WINAPI *setdesc_fn)(HANDLE, PCWSTR);
            setdesc_fn sd = (setdesc_fn)(void *)GetProcAddress(GetModuleHandleA("kernel32.dll"), "SetThreadDescription");
            if (sd) sd(th, L"sek_bgclose");   /* named, so its nice value can be read on the phone (/proc/<pid>/task/<tid>/comm) */
            SetThreadPriority(th, THREAD_PRIORITY_BELOW_NORMAL); CloseHandle(th); flog("engine: w1_bgclose: on (closes the full pool cannot take go to a helper thread, in order, at most 32768 queued)"); }
    }
    /* checks first, CreateEventW last: nothing is pooled until every guard is in place */
    for (i = 0; i < n; i++) if (!hook_slot(slot[i], H[i].fn, H[i].orig)) { flog("engine: w1_events: slot write failed (hooks in place pass through)"); return; }
    for (i = 0; i < 5; i++) g_ev_slot[i] = slot[i];   /* H[0..4]: SetEvent, ResetEvent, WaitForSingleObject(Ex), WaitForMultipleObjects */
    if (g_age_ms) { char l[120], *p = f_cat(l, "engine: w1_events: on (DL events pooled, reuse after 64 parked and "); p = f_dec(p, g_age_ms);
                    f_cat(p, " ms; a parked handle acts as closed)"); flog(l); }
    else flog("engine: w1_events: on (DL events pooled, reuse after 64 parked; a parked handle acts as closed)");
    if (g_ls) flog("engine: w1_pool_list: on (a close of a pooled event takes no lock)");
}

/* ---- w1_cursor ---- */
typedef int (WINAPI *showc_fn)(BOOL);
typedef HCURSOR (WINAPI *setc_fn)(HCURSOR);
typedef BOOL (WINAPI *clipc_fn)(const RECT *);
typedef BOOL (WINAPI *setpos_fn)(int, int);
typedef BOOL (WINAPI *getpos_fn)(POINT *);
static showc_fn o_show; static setc_fn o_setc; static clipc_fn o_clip; static setpos_fn o_setpos; static getpos_fn o_getpos;
static int g_cnt, g_cnt_known;                    /* ShowCursor's display count as the game sees it */
static HCURSOR g_last_cur; static int g_cur_known;
static RECT g_last_clip; static int g_clip_state;  /* 0 unknown, 1 NULL clip, 2 rect clip */
static POINT g_last_pos; static int g_pos_known;
static uint32_t n_show, n_setc, n_clip, n_pos;
static volatile LONG64 g_skipped, g_passed;

static void cursor_report(void)
{
    char l[128], *p = f_cat(l, "engine: w1_cursor: calls skipped "); p = f_dec(p, (uint64_t)g_skipped);
    p = f_cat(p, ", passed "); f_dec(p, (uint64_t)g_passed); flog(l);
}
static void skipped(void) { if (InterlockedIncrement64(&g_skipped) % 100000 == 1000) cursor_report(); }

static int WINAPI h_show(BOOL show)
{
    int next;
    if (g_cnt_known && (++n_show % 60)) {
        next = g_cnt + (show ? 1 : -1);
        if ((next >= 0) == (g_cnt >= 0)) { g_cnt = next; skipped(); return next; }
    }
    g_cnt = o_show(show); g_cnt_known = 1; InterlockedIncrement64(&g_passed);
    return g_cnt;
}

static HCURSOR WINAPI h_setc(HCURSOR c)
{
    if (g_cur_known && c == g_last_cur && (++n_setc % 60)) { skipped(); return c; }
    { HCURSOR prev = o_setc(c); g_last_cur = c; g_cur_known = 1; InterlockedIncrement64(&g_passed); return prev; }
}

static BOOL WINAPI h_clip(const RECT *r)
{
    if (g_clip_state && (++n_clip % 60)) {
        if (!r && g_clip_state == 1) { skipped(); return TRUE; }
        if (r && g_clip_state == 2 && r->left == g_last_clip.left && r->top == g_last_clip.top && r->right == g_last_clip.right
            && r->bottom == g_last_clip.bottom) { skipped(); return TRUE; }
    }
    {
        BOOL ok = o_clip(r);
        if (ok) { if (r) { g_last_clip = *r; g_clip_state = 2; } else g_clip_state = 1; } else g_clip_state = 0;
        InterlockedIncrement64(&g_passed); return ok;
    }
}

static BOOL WINAPI h_getpos(POINT *pt)
{
    BOOL ok = o_getpos(pt);
    if (ok && pt) { g_last_pos = *pt; g_pos_known = 1; } else g_pos_known = 0;
    return ok;
}

static BOOL WINAPI h_setpos(int x, int y)
{
    if (g_pos_known && g_last_pos.x == x && g_last_pos.y == y && (++n_pos % 60)) { skipped(); return TRUE; }
    {
        BOOL ok = o_setpos(x, y);
        if (ok) { g_last_pos.x = x; g_last_pos.y = y; g_pos_known = 1; } else g_pos_known = 0;
        InterlockedIncrement64(&g_passed); return ok;
    }
}

static void cursor_install(void)
{
    static const struct { const char *name; void *fn; uint64_t *orig; } H[] = {
        { "ShowCursor", (void *)h_show, (uint64_t *)&o_show }, { "SetCursor", (void *)h_setc, (uint64_t *)&o_setc },
        { "ClipCursor", (void *)h_clip, (uint64_t *)&o_clip }, { "GetCursorPos", (void *)h_getpos, (uint64_t *)&o_getpos },
        { "SetCursorPos", (void *)h_setpos, (uint64_t *)&o_setpos },
    };
    uint64_t *slot[5]; int i;
    for (i = 0; i < 5; i++) if (!(slot[i] = iat_slot("user32", H[i].name))) { flog("engine: w1_cursor: a cursor import is missing: lever off"); return; }
    for (i = 0; i < 5; i++) if (!hook_slot(slot[i], H[i].fn, H[i].orig)) { flog("engine: w1_cursor: slot write failed (partly hooked, all pass-through safe)"); return; }
    flog("engine: w1_cursor: on (repeat cursor calls skipped)");
}

static void gxspin_install(void)
{
    unsigned char *at = f_host->find("engine: eng_gxjob (gx_spin)", k_eng_gxjob_pat, FPAT_LEN(k_eng_gxjob_pat)), *flag;
    IMAGE_NT_HEADERS64 *nt = (IMAGE_NT_HEADERS64 *)(f_base + ((IMAGE_DOS_HEADER *)f_base)->e_lfanew);
    if (!at) return;
    flag = at + 0x30 + *(int32_t *)(at + 0x2b);
    /* identity: the function tests the same byte again at +0x18f; it lies in the image and holds 0 or 1 */
    if (at[0x18f] != 0x80 || at[0x190] != 0x3d || at + 0x196 + *(int32_t *)(at + 0x191) != flag
        || flag < f_base || flag >= f_base + nt->OptionalHeader.SizeOfImage || *flag > 1) {
        flog("engine: gx_spin: \"Enable Worker Opt\" is not where expected: lever off"); return;
    }
    flog(*flag ? "engine: gx_spin: on (\"Enable Worker Opt\" 1 -> 0: job group waits spin and help instead of sleeping)"
               : "engine: gx_spin: \"Enable Worker Opt\" is already 0");
    *(volatile unsigned char *)flag = 0;
}

static void spin_install(int us)
{
    unsigned char *at = f_host->find("engine: eng_dlwait (w2_spin)", k_eng_dlwait_pat, FPAT_LEN(k_eng_dlwait_pat));
    uint64_t *slot;
    if (!at) return;
    if (!(slot = iat_slot("kernel32", "WaitForSingleObject")) || (uint64_t *)(at + 0x6b + *(int32_t *)(at + 0x67)) != slot) {
        flog("engine: w2_spin: the DL event wait does not call the imported WaitForSingleObject: lever off"); return;
    }
    if (us < 10) us = 10; else if (us > 500) us = 500;
    QueryPerformanceFrequency(&g_qpf);
    g_site_wait = at + 0x6b;
    g_main_tid = GetCurrentThreadId();
    if (!o_wait1 && !hook_slot(slot, (void *)h_wait1, (uint64_t *)&o_wait1)) return;   /* w1_events may have hooked it already */
    g_spin_ticks = g_qpf.QuadPart * us / 1000000;
    {
        char l[96], *p = f_cat(l, "engine: w2_spin: on (DL event waits poll up to "); p = f_dec(p, (uint64_t)us);
        f_cat(p, " us before sleeping, main thread only)"); flog(l);
    }
}

static unsigned char *w_alloc_near(unsigned char *at, SIZE_T size)
{
    uintptr_t base = (uintptr_t)at & ~(uintptr_t)0xFFFF, step = 0x10000, d;
    for (d = step; d < 0x70000000; d += step) {
        void *p;
        if (base > d && (p = VirtualAlloc((void *)(base - d), size, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE))) return p;
        if ((p = VirtualAlloc((void *)(base + d), size, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE))) return p;
    }
    return NULL;
}
/* one Run call site: the 14 bytes at at+off (mov rcx,[rsp+30h]; mov edx,[rbx+10h]; mov rax,[rcx]; call [rax+8]) go through a
 * trampoline at m that also notes rax (the job's vtable) in gs:[0x28], then jumps back to at+off+14 */
static int w2t_patch_run(unsigned char *at, int off, unsigned char *m, const char *what)
{
    static const unsigned char orig[14] = { 0x48, 0x8B, 0x4C, 0x24, 0x30, 0x8B, 0x53, 0x10, 0x48, 0x8B, 0x01, 0xFF, 0x50, 0x08 };
    static const unsigned char note[9] = { 0x65, 0x48, 0x89, 0x04, 0x25, 0x28, 0x00, 0x00, 0x00 };   /* mov gs:[0x28], rax */
    unsigned char patch[5]; uint64_t back; int i; int64_t rel;
    for (i = 0; i < 14; i++) if (at[off + i] != orig[i]) { flog("engine: w2_time: a job Run call is not as expected: no job names there"); return 0; }
    for (i = 0; i < 11; i++) m[i] = orig[i];
    for (i = 0; i < 9; i++) m[11 + i] = note[i];
    m[20] = 0xFF; m[21] = 0x50; m[22] = 0x08;
    m[23] = 0xFF; m[24] = 0x25; m[25] = m[26] = m[27] = m[28] = 0;
    back = (uint64_t)(uintptr_t)(at + off + 14); for (i = 0; i < 8; i++) m[29 + i] = (unsigned char)(back >> (8 * i));
    FlushInstructionCache(GetCurrentProcess(), m, 64);
    rel = (int64_t)(m - (at + off + 5));
    patch[0] = 0xE9; for (i = 0; i < 4; i++) patch[1 + i] = (unsigned char)((uint64_t)rel >> (8 * i));
    /* only the first instruction (mov rcx,[rsp+30h], exactly 5 bytes) becomes the jump: a thread already past it runs the
     * untouched original rest, so a running thread never meets a torn instruction */
    return f_host->write(what, at + off, patch, 5);
}
static void w2t_jobs_install(void)
{
    unsigned char *run = f_host->find("engine: eng_jobrun (w2_time=2)", k_eng_jobrun_pat, FPAT_LEN(k_eng_jobrun_pat));
    unsigned char *drain = f_host->find("engine: eng_jobdrain (w2_time=2)", k_eng_jobdrain_pat, FPAT_LEN(k_eng_jobdrain_pat)), *m;
    int n = 0;
    if (!run && !drain) return;
    if (!(m = w_alloc_near(run ? run : drain, 4096))) { flog("engine: w2_time: no memory near the game: no job names"); return; }
    if (run && w2t_patch_run(run, 0x81, m, "engine: w2_time job runner")) n++;            /* main's runner (0x38c9f0 in 1.06) */
    if (drain && w2t_patch_run(drain, 0x6e, m + 64, "engine: w2_time job drain")) n++;    /* the workers' drain loop (0x38c960) */
    if (!n) return;
    g_w2jobs = 1;
    flog(n == 2 ? "engine: w2_time: job names on (runner and drain loop note each job's vtable)" : "engine: w2_time: job names on one of two sites");
}

static void w2t_install(int level)
{
    unsigned char *at = f_host->find("engine: eng_dlwait (w2_time)", k_eng_dlwait_pat, FPAT_LEN(k_eng_dlwait_pat));
    uint64_t *slot;
    if (!at) return;
    if (!o_wait1 || !o_set) { flog("engine: w2_time: needs w1_events on (its SetEvent / wait hooks): off"); return; }
    if (!(slot = iat_slot("kernel32", "WaitForSingleObject")) || (uint64_t *)(at + 0x6b + *(int32_t *)(at + 0x67)) != slot) {
        flog("engine: w2_time: the DL event wait does not call the imported WaitForSingleObject: off"); return;
    }
    QueryPerformanceFrequency(&g_qpf);
    g_site_wait = at + 0x6b; g_main_tid = GetCurrentThreadId(); g_w2t = 1;
    flog("engine: w2_time: on (main's DL waits timed; >= 200 us named by the setting thread; report every 20 s)");
    if (level >= 2) w2t_jobs_install();
}

/* ---- w1_ec: the hot hooks as ARM64EC code (sek_ev_ec.dll) ---- */
struct sek_ec_shared {                       /* layout shared with tools/steamstub/sek_ec/sek_ev_ec.c */
    uint32_t version, hstates;
    volatile unsigned char *hstate;
    volatile LONG64 *set_p, *reset_p, *wait_p;
    ev_fn o_set, o_reset; wait1_fn o_wait1; wait1x_fn o_wait1x; waitn_fn o_waitn;
};
static int g_ec = 0;
static void ec_install(void)
{
    static const char *const fn[5] = { "sek_ec_set", "sek_ec_reset", "sek_ec_wait1", "sek_ec_wait1x", "sek_ec_waitn" };
    static struct sek_ec_shared sh;
    WCHAR path[MAX_PATH]; HMODULE self = NULL, ec; DWORD n; int i; void *f[5];
    typedef int (WINAPI *init_fn)(const struct sek_ec_shared *); init_fn init;
    if (!g_ec || !g_ev_slot[0]) return;
    if (g_ucount) { flog("engine: w1_ec: off while w1_used / w1_bgclose count uses (the ARM64EC hooks do not mark them): the x64 hooks stay"); return; }
    {   /* only where x64 code is emulated on an ARM64 machine (Wine ARM64EC + FEX): on an x64 PC the DLL is never touched */
        typedef BOOL (WINAPI *w64p2_fn)(HANDLE, USHORT *, USHORT *);
        w64p2_fn w = (w64p2_fn)(void *)GetProcAddress(GetModuleHandleA("kernel32.dll"), "IsWow64Process2");
        USHORT pm = 0, nm = 0;
        if (g_ec != 2 && (!w || !w(GetCurrentProcess(), &pm, &nm) || nm != IMAGE_FILE_MACHINE_ARM64)) return;   /* 2: skip this check (PC test only) */
    }
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCWSTR)(void *)ec_install, &self)) return;
    n = GetModuleFileNameW(self, path, MAX_PATH - 16);
    if (!n || n >= MAX_PATH - 16) return;
    while (n && path[n - 1] != L'\\' && path[n - 1] != L'/') n--;
    { static const WCHAR nm[] = L"sek_ev_ec.dll"; for (i = 0; nm[i]; i++) path[n + i] = nm[i]; path[n + i] = 0; }
    if (GetFileAttributesW(path) == INVALID_FILE_ATTRIBUTES) return;   /* not shipped here (a PC): the x64 hooks stay, silently */
    if (!(ec = LoadLibraryW(path))) { flog("engine: w1_ec: sek_ev_ec.dll did not load: the x64 hooks stay"); return; }
    init = (init_fn)(void *)GetProcAddress(ec, "sek_ec_init");
    for (i = 0; i < 5; i++) f[i] = (void *)GetProcAddress(ec, fn[i]);
    sh.version = 1; sh.hstates = HSTATES; sh.hstate = g_hstate; sh.set_p = &g_set_p; sh.reset_p = &g_reset_p; sh.wait_p = &g_wait_p;
    sh.o_set = o_set; sh.o_reset = o_reset; sh.o_wait1 = o_wait1; sh.o_wait1x = o_wait1x; sh.o_waitn = o_waitn;
    if (!init || !f[0] || !f[1] || !f[2] || !f[3] || !f[4] || !init(&sh)) { flog("engine: w1_ec: sek_ev_ec.dll is not the expected version: the x64 hooks stay"); return; }
    for (i = 0; i < 5; i++) {
        uint64_t v = (uint64_t)(uintptr_t)f[i];
        if (!f_host->write("engine: w1_ec import slot", (unsigned char *)g_ev_slot[i], (const unsigned char *)&v, 8)) {
            flog("engine: w1_ec: slot write failed (each slot holds an equivalent hook either way)"); return;
        }
    }
    flog("engine: w1_ec: on (SetEvent / ResetEvent / waits checked in ARM64EC code)");
}
void sek_w1fix_ec(int on) { g_ec = on; }   /* before sek_w1fix_install */

void sek_w1fix_bgclose(int on, int used) { g_bg = on > 0; g_ucount = g_bg || used > 0; }
void sek_w1fix_pool(int n) { g_pool_n = n <= 0 ? 1024 : n < 128 ? 128 : n > POOL ? POOL : (uint32_t)n; }   /* before sek_w1fix_install */   /* before sek_w1fix_install; needs w1_events. used: w1_used=1, the census alone */
void sek_w1fix_list(int on, int count) { g_ls = on > 0 && !g_bg; g_who = count > 0 && (g_whotls = TlsAlloc()) != TLS_OUT_OF_INDEXES; }   /* w1_pool_list, w1_who; before sek_w1fix_install, after sek_w1fix_bgclose */
uint32_t sek_w1fix_pool_in_use(void) { return g_ev_slot[0] ? g_pool_n : 0; }   /* read once, after sek_w1fix_install: the event pool's size, 0 when w1_events did not go in (asked by old_map, sek_fix_oldmap.c) */
void sek_w1fix_sleep(int on) { g_slp = on > 0; }   /* before sek_w1fix_install; logging only */
void sek_w1fix_age(int ms) { g_age_ms = ms > 0 ? (ULONGLONG)(ms > 60000 ? 60000 : ms) : 0; }   /* before sek_w1fix_install */

void sek_w1fix_install(const struct sek_host *host, int events, int cursor, int gxspin, int spin_us, int w2time)
{
    f_host = host;
    f_base = (unsigned char *)GetModuleHandleA(NULL);
    if (!f_base) return;
#ifndef W1F_PATTERNS
    if (events) { flog("engine: w1_events: built without patterns_engine_gen.h: lever off"); events = 0; }
#endif
    if (events) events_install();
    if (g_slp) {   /* w1_sleep: needs the pool's hooks in place; logging only */
        uint64_t *rs = iat_slot("kernel32", "ReleaseSemaphore");
        if (!g_ev_slot[0]) { flog("engine: w1_sleep: needs w1_events (the pool's hooks): off"); g_slp = 0; }
        else {
            QueryPerformanceFrequency(&g_qpf); g_slfresh = g_qpf.QuadPart * 20 / 1000000; g_main_tid = GetCurrentThreadId();
            { LARGE_INTEGER t; QueryPerformanceCounter(&t); g_slnext = t.QuadPart + 20 * g_qpf.QuadPart; }
            if (!rs || !hook_slot(rs, (void *)h_relsem, (uint64_t *)&o_relsem)) flog("engine: w1_sleep: ReleaseSemaphore not hooked (sets and resets counted)");
            flog("engine: w1_sleep: on (logging only: sets / releases find a waiter >= 20 us in, < 20 us, none; resets with or without a set before; every 20 s)");
        }
    }
    if (cursor) cursor_install();
#ifdef W1F_PATTERNS
    if (gxspin) gxspin_install();
    if (spin_us > 0) spin_install(spin_us);
    if (w2time) { if (spin_us > 0) flog("engine: w2_time: off while w2_spin is on"); else w2t_install(w2time); }
    if (events && !g_w2t && !g_spin_ticks && !g_slp) ec_install();
#else
    if (gxspin || spin_us > 0) flog("engine: gx_spin / w2_spin: built without patterns_engine_gen.h: lever off");
#endif
}
