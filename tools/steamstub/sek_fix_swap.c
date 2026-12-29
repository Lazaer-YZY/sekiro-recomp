/* TEST, off (2026-12-26): at the title, after title_drop, a bounded part of the game's own ordinary memory goes to the phone's compressed swap. Why: in starts in which the phone wakes its
 * parked memory late, up to 1.9 GB of our programs' memory lies in the zone graphics memory needs. What is touched again comes back, and the kernel then takes the other zone first.
 *
 * steam_stub.ini, [fix] section:
 *   title_swap=0         off. 1: nothing is moved, only counted (how much there is, the phone's free memory). 64 and more: at most so many MB are handed over; ends at once when an archive read or a load begins.
 *   title_swap_floor=1200  only while so many MB are free, looked at every 64 MB; and only with 1 GB of swap to spare.
 * Runs on title_drop's own thread, once per session, so it needs title_drop on; and sek_swap_ec.dll beside sek_drop_ec.dll. Without that (PC) it only counts what Windows calls committed. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>
#include "sek_fix.h"
typedef long long (WINAPI *swap_run_fn)(uint64_t, uint64_t, uint64_t *, uint64_t, const volatile int32_t *, uint64_t *); typedef long long (WINAPI *swap_mem_fn)(uint64_t *);
static sek_fix_log_fn w_log; static int w_mb; static uint64_t w_floor; static swap_run_fn w_run; static swap_mem_fn w_mem;
#define WR 4096
static struct { uint64_t at, bytes; } w_r[WR]; static int w_n;
static char *w_cat(char *d, const char *s) { while (*s) *d++ = *s++; *d = 0; return d; }
static char *w_num(char *d, const char *what, uint64_t v) { char b[24]; int n = 0; d = w_cat(d, what); do b[n++] = (char)('0' + v % 10); while (v /= 10); while (n) *d++ = b[--n]; *d = 0; return d; }
static uint64_t w_us(void) { LARGE_INTEGER c, f; QueryPerformanceCounter(&c); QueryPerformanceFrequency(&f); return (uint64_t)c.QuadPart / (uint64_t)f.QuadPart * 1000000 + (uint64_t)c.QuadPart % (uint64_t)f.QuadPart * 1000000 / (uint64_t)f.QuadPart; }
static uint64_t find(void)      /* private, committed, plain read-write memory in pieces of 1 MB and more: no code, no files, no guard pages */
{
    MEMORY_BASIC_INFORMATION m; unsigned char *p = (unsigned char *)0x10000; uint64_t all = 0; w_n = 0;
    while (w_n < WR && (uint64_t)(uintptr_t)p < 0x7fffffff0000ull && VirtualQuery(p, &m, sizeof m)) {
        if (m.State == MEM_COMMIT && m.Type == MEM_PRIVATE && m.Protect == PAGE_READWRITE && m.RegionSize >= 1 << 20) { w_r[w_n].at = (uint64_t)(uintptr_t)m.BaseAddress; w_r[w_n].bytes = m.RegionSize; all += m.RegionSize; w_n++; }
        if ((unsigned char *)m.BaseAddress + m.RegionSize <= p) break; p = (unsigned char *)m.BaseAddress + m.RegionSize;
    }
    return all;
}
static long long pass(uint64_t *budget, uint64_t *n) { long long r = 0; int i; for (i = 0; i < w_n && !r; i++) r = w_run(w_r[i].at, w_r[i].bytes, budget, w_floor, (const volatile int32_t *)&sek_drop_stop, n); return r; }
static void say(const char *what, long long r, const uint64_t *n, uint64_t us)
{
    char l[320], *p = w_cat(l, "title_swap: "); p = w_cat(p, what); p = w_num(p, ": MB there ", n[0] >> 8); p = w_num(p, ", in swap ", n[1] >> 8); p = w_num(p, ", handed over ", n[2] >> 8); p = w_num(p, ", refused ", n[3]);
    p = w_cat(p, r == 1 ? "; stopped, a read or a load began" : r == 2 ? "; stopped, free memory low" : r ? "; error " : ""); if (r < 0) p = w_num(p, "", (uint64_t)-r); w_num(p, "; microseconds ", us); w_log(l);
}
static void mem(const char *what, uint64_t *n) { char l[200], *p; if (w_mem(n)) { w_log("title_swap: the phone's memory cannot be read"); n[4] = n[6] = 0; return; } p = w_cat(l, "title_swap: "); p = w_cat(p, what); p = w_num(p, ": MB free ", n[4]); p = w_num(p, ", available ", n[5]); w_num(p, ", swap free ", n[6]); w_log(l); }
void sek_swap_turn(void)        /* on title_drop's thread, when it is done and no load has begun */
{
    uint64_t n[7] = { 0 }, none = 0, budget, t, all; long long r; char l[200], *p; if (!w_log || sek_drop_loads) return;
    all = find(); p = w_num(l, "title_swap: pieces ", (uint64_t)w_n); p = w_num(p, ", MB committed ", all >> 20); w_cat(p, w_run ? "" : "; no phone library: only counted"); w_log(l); if (!w_run) return;
    mem("before", n); t = w_us(); r = pass(&none, n); say("counted", r, n, w_us() - t);
    if (w_mb < 64 || r) return;
    if (n[4] < w_floor || n[6] < (uint64_t)w_mb + 1024) { w_log("title_swap: not enough free memory or swap: nothing done"); return; }
    n[0] = n[1] = n[2] = n[3] = 0; budget = 1; r = pass(&budget, n);      /* one step of 2 MB first: kernels before 5.4 do not know the call (S10, 4.14: every step refused) */
    if (!r && n[3] && !n[2]) { w_log("title_swap: this phone's kernel does not know the call: off"); w_n = 0; return; }      /* w_n = 0: no look 40 s after the load either */
    if (r) { say("first step", r, n, 0); return; }
    n[0] = n[1] = n[2] = n[3] = 0; budget = (uint64_t)w_mb << 8; t = w_us(); r = pass(&budget, n); say("done", r, n, w_us() - t); mem("after", n);
}
void sek_swap_after(void)       /* 40 s after the first load began: how much has stayed out? */
{
    uint64_t n[7] = { 0 }, none = 0, t; long long r; if (!w_log || !w_run || !w_n) return; Sleep(40000); t = w_us(); r = pass(&none, n); say("40 s after the load began", r, n, w_us() - t); mem("then", n);
}
void sek_swap_init(sek_fix_log_fn log, const char *ini)      /* from sek_drop_init, when title_drop is on */
{
    HMODULE ec; sek_unix_fn ux; w_mb = (int)GetPrivateProfileIntA("fix", "title_swap", 0, ini); if (w_mb <= 0) return; if (w_mb > 2048) w_mb = 2048;
    w_floor = GetPrivateProfileIntA("fix", "title_swap_floor", 1200, ini); if (w_floor < 600) w_floor = 600;
    ec = sek_ec_lib(L"sek_swap_ec.dll", &ux); if (ec) { w_run = (swap_run_fn)(void *)GetProcAddress(ec, "sek_swap_run"); w_mem = (swap_mem_fn)(void *)GetProcAddress(ec, "sek_swap_mem"); if (!w_mem) w_run = NULL; }
    w_log = log; log(w_mb < 64 ? "title_swap: TEST: only counted" : "title_swap: TEST: on");
}
