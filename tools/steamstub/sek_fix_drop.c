/* Cached copies of our own files let go of at the title, before the load needs the room (2026-12-25). Phone, 12-25: 89 -> 531 MB free in the graphics zone.
 *
 * steam_stub.ini, [fix] section:
 *   title_drop=-1      the default: as 1 with title_drop_rest=1, but only where the app has left the file C:\sek\title_drop_ok (patch 0075; files/sek/title_drop_off takes it away) AND this session reads the
 *                      archives past the file cache (direct_read): only both together have been shown to help (Thor, 12-26: bad starts 8 of 30 against 17). The log always says on or off and why.
 *                   0: off. 1: on by itself, for tests: once per session, when the title stands still, the recompiled library's cached copy (about 236 MB; the game runs on its own copy in memory).
 *   title_drop_rest=0  1 (with title_drop=1): then the container's files too (Wine, Proton), one by one; ends at once when a load begins. Not the driver's shader cache:
 *                      going through a player's 68,617 files there cost 240 MB in the graphics zone for at most 93 (Thor, 12-25).
 *   title_drop_ms=4000  for tests: how long no archive may have been read. 0: TEST, the worst case: it runs at the moment the first load begins, as if Continue had been pressed a hair before.
 * "The title stands still": Data5.bdt has been read, then no archive read for 4 s, and no map load has begun in this session (sek_fix_oldmap.c's hook). Continue pressed before that: nothing is done.
 * Needs sek_drop_ec.dll beside sek_rd_ec.dll (phones only); without it the log says when it would have run, which is the PC test. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>
#include "sek_fix.h"

volatile LONG sek_drop_loads, sek_drop_stop;     /* map loads begun; set by every archive read and every load step */
static sek_fix_log_fn t_log; static int t_rest; static uint32_t t_ms; static HMODULE t_ec; static sek_unix_fn t_ux;
typedef long long (WINAPI *run_fn)(int, const char *, const volatile int32_t *, uint64_t *);
static char *t_cat(char *d, const char *s) { while (*s) *d++ = *s++; *d = 0; return d; }
static char *t_num(char *d, const char *what, uint64_t v) { char b[24]; int n = 0; d = t_cat(d, what); do b[n++] = (char)('0' + v % 10); while (v /= 10); while (n) *d++ = b[--n]; *d = 0; return d; }
static uint64_t us(void) { LARGE_INTEGER c, f; QueryPerformanceCounter(&c); QueryPerformanceFrequency(&f); return (uint64_t)c.QuadPart / (uint64_t)f.QuadPart * 1000000 + (uint64_t)c.QuadPart % (uint64_t)f.QuadPart * 1000000 / (uint64_t)f.QuadPart; }
static void one(run_fn run, const char *what, int tree, const char *path)
{
    uint64_t n[3] = { 0, 0, 0 }, t = us(); long long r = run(tree, path, (const volatile int32_t *)&sek_drop_stop, n); char l[260], *p = t_cat(l, "title_drop: ");
    t = us() - t; p = t_cat(p, what); p = t_num(p, r == 1 && tree ? ": stopped, a read or a load began; files " : r ? ": not done, error " : ": let go, files ", r < 0 ? (uint64_t)-r : n[0]);
    p = t_num(p, ", refused ", n[1]); p = t_num(p, ", microseconds ", t); t_log(l);
}
static void turn(void)
{
    static const char inner[] = "/files/imagefs/"; run_fn run = NULL; sek_unix_fn ux = t_ux; char *lib, *cut = NULL, *c, path[700]; ULONGLONG t0 = GetTickCount64(); uint32_t quiet; int i;
    if (t_ec) run = (run_fn)(void *)GetProcAddress(t_ec, "sek_drop_run");
    if (!t_ms) { while (!sek_drop_loads) Sleep(10); sek_drop_stop = 0; quiet = 0; }
    else for (;;) {
        Sleep(250); if (sek_drop_loads) { t_log("title_drop: a load began before the title stood still: nothing done"); return; }
        sek_drop_stop = 0; quiet = sek_read_quiet(); if (quiet >= t_ms && !sek_drop_loads && !sek_drop_stop) break;
    }
    { char l[160], *p = t_num(l, t_ms ? "title_drop: the title stands still " : "title_drop: TEST: the first load begins ", GetTickCount64() - t0); p = t_num(p, " ms after the start (clock ", GetTickCount64()); p = t_num(p, "), no archive read for ", quiet); t_cat(p, run && ux ? " ms" : " ms; no phone library: nothing to do"); t_log(l); }
    if (!run || !ux) return;
    lib = ux(L"C:\\sek\\libsekaot.so"); if (!lib) { t_log("title_drop: no path: nothing done"); return; }
    for (c = lib; *c && !cut; c++) { i = 0; while (inner[i] && c[i] == inner[i]) i++; if (!inner[i]) cut = c; }
    if (!cut || cut - lib > 600) t_log("title_drop: not the app's own folder: nothing done");
    else {
        one(run, "library", 0, lib);
        if (t_rest) {
            for (i = 0; i < (int)(cut - lib); i++) path[i] = lib[i];
            path[i] = 0; t_cat(path + i, "/files/imagefs"); if (!sek_drop_stop) one(run, "container", 1, path);
        }
    }
    HeapFree(GetProcessHeap(), 0, lib);
}
static DWORD WINAPI go(LPVOID u)
{
    ULONGLONG t; char l[160], *p; (void)u; turn(); if (sek_drop_loads) return 0; sek_swap_turn();
    t = GetTickCount64(); while (!sek_drop_loads) Sleep(100);
    p = t_num(l, "title_drop: the first load began ", GetTickCount64() - t); t_cat(t_num(p, " ms later (clock ", GetTickCount64()), ")"); t_log(l); sek_swap_after(); return 0;
}
void sek_drop_init(sek_fix_log_fn log, const char *ini)
{
    HANDLE h; int m = (int)GetPrivateProfileIntA("fix", "title_drop", -1, ini); t_log = log;
    if (m != 1 && m != -1) { log("title_drop: off (steam_stub.ini)"); return; }
    if (m == -1 && !sek_sekfile(L"title_drop_ok")) { log("title_drop: off (no C:\\sek\\title_drop_ok)"); return; }
    if (m == -1 && !sek_read_past()) { log("title_drop: off (the archives are read as always)"); return; }
    t_ec = sek_ec_lib(L"sek_drop_ec.dll", &t_ux);
    if (m == -1 && !(t_ec && t_ux)) { log("title_drop: off (sek_drop_ec.dll is not there or does not load)"); return; }
    t_ms = GetPrivateProfileIntA("fix", "title_drop_ms", 4000, ini); if (t_ms && t_ms < 1000) t_ms = 1000;
    t_rest = GetPrivateProfileIntA("fix", "title_drop_rest", m == -1, ini) == 1;
    if (!sek_read_watched() || !sek_oldmap_hooked()) { log("title_drop: off, it cannot see the archive reads or the start of a load"); return; }
    sek_swap_init(log, ini); h = CreateThread(NULL, 0, go, NULL, 0, NULL); if (!h) return;
    CloseHandle(h); log(t_rest ? "title_drop: on: the library, then the container" : "title_drop: on: the library");
}
