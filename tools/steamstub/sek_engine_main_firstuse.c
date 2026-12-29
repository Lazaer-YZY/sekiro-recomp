/* sek_engine_main_firstuse.c: 2026-12-25. Repair for the hang in a loading screen (our notes, tools/analysis/main_firstuse_model.py).
 *
 * The phone's Wine (esync) makes its table entry for an event, mutex or semaphore only when a thread first USES it, and writes "this is a mutex" before it writes the descriptor number. Threads that use a brand-new object together can then
 * work with the number of the object that had the handle before, read a stranger's signal, and two of them own one mutex; its count never comes back to zero and the game stands still (S10, 2026-12-25).
 * Here the thread that makes an object asks for its state once (NtQueryMutant / NtQueryEvent / NtQuerySemaphore: they change nothing) before the handle goes back to the game. So the entry is complete before a second thread can know the handle.
 *
 *   [fix] wine_first_use=0   a sum: 1 mutexes, semaphores and automatic events (the parts of the game's locks); 2 manual events too; 4 also on Windows (PC test, no use there)
 *
 * Manual events are left out of 1 on purpose: a load makes ~20,000 of them (the engine's job events), each question costs ~0.1 ms on the S10, and the first load after Continue took 58 s instead of 50 to 53 (one start, 2026-12-25). Locks: ~3,200 in 15 minutes of play.
 * What stays open then: a manual event whose first set and first wait meet can still go wrong the same way (a wait that ends too early or never). The hang was a mutex.
 *
 * Works on the exe's import slots, no game code is touched. Must go in BEFORE w1_events (sek_engine_w1fix.c): the pool tells its class by the return address of the call through the slot and passes new events on to what it found there.
 * Not covered: objects of other DLLs, duplicated handles. LastError stays as the create left it (the Nt calls do not touch it). */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>
#include "sek_engine.h"

typedef HANDLE (WINAPI *cev_fn)(LPSECURITY_ATTRIBUTES, BOOL, BOOL, const void *);
typedef HANDLE (WINAPI *cmx_fn)(LPSECURITY_ATTRIBUTES, BOOL, const void *);
typedef HANDLE (WINAPI *csm_fn)(LPSECURITY_ATTRIBUTES, LONG, LONG, const void *);
typedef LONG (WINAPI *qry_fn)(HANDLE, int, void *, ULONG, ULONG *);
static const struct sek_host *u_host; static cev_fn o_ea, o_ew; static cmx_fn o_ma, o_mw; static csm_fn o_sa, o_sw; static qry_fn q_ev, q_mx, q_sm;
static volatile LONG64 u_n[3], u_bad; static int u_manual;
static char *u_cat(char *d, const char *s) { while (*s) *d++ = *s++; *d = 0; return d; }
static char *u_dec(char *d, uint64_t v) { char t[24]; int n = 0; do { t[n++] = (char)('0' + v % 10); v /= 10; } while (v); while (n) *d++ = t[--n]; *d = 0; return d; }
static HANDLE used(HANDLE h, qry_fn q, int k)
{
    ULONG b[4]; LONG64 n;   /* the three answers are 8 bytes each */
    if (!h) return h;
    if (q(h, 0, b, 8, NULL) < 0) InterlockedIncrement64(&u_bad);
    n = InterlockedIncrement64(&u_n[k]);
    if (n == 100 || n % (k ? 1000 : 20000) == 0) {
        DWORD e = GetLastError(); char l[200], *p = u_cat(l, "fix: wine_first_use: prepared events "); p = u_dec(p, (uint64_t)u_n[0]); p = u_cat(p, ", mutexes "); p = u_dec(p, (uint64_t)u_n[1]);
        p = u_cat(p, ", semaphores "); p = u_dec(p, (uint64_t)u_n[2]); p = u_cat(p, ", refused "); u_dec(p, (uint64_t)u_bad); u_host->log(l); SetLastError(e);
    }
    return h;
}
static HANDLE WINAPI h_ea(LPSECURITY_ATTRIBUTES a, BOOL m, BOOL i, const void *n) { HANDLE h = o_ea(a, m, i, n); return m && !u_manual ? h : used(h, q_ev, 0); }
static HANDLE WINAPI h_ew(LPSECURITY_ATTRIBUTES a, BOOL m, BOOL i, const void *n) { HANDLE h = o_ew(a, m, i, n); return m && !u_manual ? h : used(h, q_ev, 0); }
static HANDLE WINAPI h_ma(LPSECURITY_ATTRIBUTES a, BOOL i, const void *n) { return used(o_ma(a, i, n), q_mx, 1); }
static HANDLE WINAPI h_mw(LPSECURITY_ATTRIBUTES a, BOOL i, const void *n) { return used(o_mw(a, i, n), q_mx, 1); }
static HANDLE WINAPI h_sa(LPSECURITY_ATTRIBUTES a, LONG i, LONG m, const void *n) { return used(o_sa(a, i, m, n), q_sm, 2); }
static HANDLE WINAPI h_sw(LPSECURITY_ATTRIBUTES a, LONG i, LONG m, const void *n) { return used(o_sw(a, i, m, n), q_sm, 2); }

static uint64_t *u_slot(const char *name)   /* the exe's import slot of kernel32!name */
{
    unsigned char *b = (unsigned char *)GetModuleHandleW(NULL); IMAGE_NT_HEADERS64 *nt = (IMAGE_NT_HEADERS64 *)(b + ((IMAGE_DOS_HEADER *)b)->e_lfanew); IMAGE_IMPORT_DESCRIPTOR *d;
    DWORD rva = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress;
    if (!rva) return NULL;
    for (d = (IMAGE_IMPORT_DESCRIPTOR *)(b + rva); d->Name; d++) {
        const char *k = "kernel32", *a = (const char *)(b + d->Name); IMAGE_THUNK_DATA64 *t; uint64_t *s;
        while (*k && (*a | (*a >= 'A' && *a <= 'Z' ? 32 : 0)) == *k) { a++; k++; }
        if (*k || !d->OriginalFirstThunk) continue;
        for (t = (IMAGE_THUNK_DATA64 *)(b + d->OriginalFirstThunk), s = (uint64_t *)(b + d->FirstThunk); t->u1.AddressOfData; t++, s++) {
            const char *f, *q = name; if (IMAGE_SNAP_BY_ORDINAL64(t->u1.Ordinal)) continue;
            for (f = ((IMAGE_IMPORT_BY_NAME *)(b + t->u1.AddressOfData))->Name; *q && *f == *q; f++, q++) ;
            if (!*f && !*q) return s;
        }
    }
    return NULL;
}

void sek_main_firstuse(const struct sek_host *host)
{
    static const struct { const char *name; void *fn; uint64_t *orig; } H[] = {
        { "CreateMutexA", (void *)h_ma, (uint64_t *)&o_ma }, { "CreateMutexW", (void *)h_mw, (uint64_t *)&o_mw }, { "CreateSemaphoreA", (void *)h_sa, (uint64_t *)&o_sa },
        { "CreateSemaphoreW", (void *)h_sw, (uint64_t *)&o_sw }, { "CreateEventA", (void *)h_ea, (uint64_t *)&o_ea }, { "CreateEventW", (void *)h_ew, (uint64_t *)&o_ew } };
    HMODULE nt = GetModuleHandleA("ntdll.dll"); uint64_t *s[6]; int i, on = (int)GetPrivateProfileIntA("fix", "wine_first_use", 1, host->ini);
    if (on <= 0 || !(on & 3)) return;   /* 1 is the base; 2 alone counts as 3 */
    u_host = host; u_manual = (on & 2) != 0;
    if (!(on & 4) && !(nt && GetProcAddress(nt, "wine_get_version"))) { host->log("fix: wine_first_use: not Wine: off"); return; }
    q_ev = (qry_fn)(void *)GetProcAddress(nt, "NtQueryEvent"); q_mx = (qry_fn)(void *)GetProcAddress(nt, "NtQueryMutant"); q_sm = (qry_fn)(void *)GetProcAddress(nt, "NtQuerySemaphore");
    for (i = 0; i < 6; i++) if (!(s[i] = u_slot(H[i].name))) break;
    if (i < 6 || !q_ev || !q_mx || !q_sm) { host->log("fix: wine_first_use: an import or a query call is missing: off"); return; }
    for (i = 0; i < 6; i++) {
        uint64_t v = (uint64_t)(uintptr_t)H[i].fn; *H[i].orig = *s[i];
        if (!host->write("fix: wine_first_use import slot", (unsigned char *)s[i], (const unsigned char *)&v, 8)) { host->log("fix: wine_first_use: only a part of it is in"); return; }   /* each slot works by itself */
    }
    host->log((on & 2) ? "fix: wine_first_use: on (mutexes, semaphores and all events are prepared by the thread that makes them)" : "fix: wine_first_use: on (mutexes, semaphores and automatic events are prepared by the thread that makes them)");
}
