/* 2026-12-24: visb_wait=N, how long the game's own hidden-cell test waits for the GPU (our notes, "The game's own test").
 *
 * GXVisbTestNode, state 1 (hidden): each frame the node looks whether its last box query has an answer. No answer: count up, and past 2 the
 * cell and all under it count as visible for 11 frames, then the test starts over. A phone whose GPU sets the pace answers on the fourth look,
 * so its hidden cells come back for most of every 18 frames (S10, all still traces). N = the count it may reach before that; the game has 2.
 * The price: a cell that comes into sight can appear later, by up to about two answer times. Default 0: nothing is touched.
 * One byte of game code (the immediate of cmp byte [rbx+54h], 2), found by pattern.
 */
#include <windows.h>
#include <stdint.h>
#include "sek_engine.h"
#include "sek_ringwait.h"

/* inc byte [rbx+54h]; mov rcx,rbx; cmp byte [rbx+54h],2; jle +14h; call; mov dl,1; mov rcx,rbx */
static const short VISB[] = { 0xFE, 0x43, 0x54, 0x48, 0x8B, 0xCB, 0x80, 0x7B, 0x54, 0x02, 0x7E, 0x14, 0xE8, -1, -1, -1, -1, 0xB2, 0x01, 0x48, 0x8B, 0xCB };

void sek_geo_install(const struct sek_host *host, int visb_wait)
{
    unsigned char *at, b;
    if (visb_wait <= 2) return;
    b = (unsigned char)(visb_wait > 60 ? 60 : visb_wait);   /* signed byte, and an answer that never comes must still time out */
    at = host->find("engine: visb_wait", VISB, (int)(sizeof VISB / sizeof *VISB));
    if (!at) return;
    if (host->write("engine: visb_wait", at + 9, &b, 1) && host->log) host->log("engine: visb_wait: on");
}

/* 2026-12-25: ring_wait=N, how long the game collects changes of its map before it draws the stored shadow rings anew
 * (our notes, "Why the stored rings are drawn anew").
 *
 * Whenever a map part with a static shadow is shown or hidden, or joins or leaves its group, anywhere on the map, the game sets one countdown a
 * ring (5, 6, 7 and 11 frames) and then throws all four stored shadow rings away. While Wolf walks this happens all the time. A countdown that
 * runs is not started again, so a longer one gathers more changes into one redraw. The price: the shadow of a part that has just appeared or
 * gone follows up to N frames later. N = frames for ring 0; the others keep their distance (+1, +2, +6). Default 0: nothing is touched.
 * Four numbers at two places of game code (two calls of the same function; a third call stays as it is), found by pattern.
 */
/* mov byte [rsp+28h],1; mov r9b,7; mov r8b,6; mov byte [rsp+20h],0Bh; mov dl,5; call */
static const short RING1[] = { 0xC6, 0x44, 0x24, 0x28, 0x01, 0x41, 0xB1, 0x07, 0x41, 0xB0, 0x06, 0xC6, 0x44, 0x24, 0x20, 0x0B, 0xB2, 0x05, 0xE8 };
/* mov byte [rsp+28h],1; mov byte [rsp+20h],0Bh; mov r9b,7; mov r8b,6; mov dl,5; call */
static const short RING2[] = { 0xC6, 0x44, 0x24, 0x28, 0x01, 0xC6, 0x44, 0x24, 0x20, 0x0B, 0x41, 0xB1, 0x07, 0x41, 0xB0, 0x06, 0xB2, 0x05, 0xE8 };

/* 2026-12-27: ring_wait_ms=N, the same by time: every ring is drawn anew within N ms of the change, at any cap and frame rate (sek_ringwait.h; 1000 = the longest time
 * passed, nothing longer is taken; under 200 it is off). The countdown starts long, and a look at the clock once a frame, right before the game counts down, ends it. One more
 * place of game code: a call in the shadow manager's frame step goes by way of us. All three places are found or nothing is written. ring_wait_ms wins over ring_wait, which
 * stays for tests. ring_log=1: a line a minute with the number of waits and the longest. */
/* mov rdx,r14; call; mov rcx,[rsi+350h]; mov rax,[rcx]; call [rax+18h]; mov rdi,rax; test rax,rax; je; xor bl,bl; cmp [rip],bl; je; mov ecx,[rip]; dec ecx */
static const short RINGF[] = { 0x49, 0x8B, 0xD6, 0xE8, -1, -1, -1, -1, 0x48, 0x8B, 0x8E, 0x50, 0x03, 0x00, 0x00, 0x48, 0x8B, 0x01, 0xFF, 0x50, 0x18, 0x48, 0x8B, 0xF8, 0x48, 0x85, 0xC0,
    0x0F, 0x84, -1, -1, -1, -1, 0x32, 0xDB, 0x38, 0x1D, -1, -1, -1, -1, 0x74, -1, 0x8B, 0x0D, -1, -1, -1, -1, 0xFF, 0xC9 };
/* cmp byte [rsi+5C2h],0; jbe; dec byte [rsi+5C2h]: where the countdowns lie; must stand a little further on in the same function */
static const unsigned char RINGC[] = { 0x80, 0xBE, 0xC2, 0x05, 0x00, 0x00, 0x00, 0x76, 0x18, 0xFE, 0x8E, 0xC2, 0x05, 0x00, 0x00 };
#define RING_AT 0x5C2
typedef void (__fastcall *ring_fn)(void *, void *);
static ring_fn r_orig; static struct ringwait r_w; static int64_t r_f, r_next; static int r_log, r_mgrs; static unsigned char *r_mgr; static void (*r_say)(const char *);
static char *r_dec(char *p, uint64_t v) { char t[24]; int n = 0; do t[n++] = (char)('0' + v % 10); while (v /= 10); while (n) *p++ = t[--n]; *p = 0; return p; }
static char *r_cat(char *p, const char *s) { while (*s) *p++ = *s++; *p = 0; return p; }
static void __fastcall ring_frame(void *a, void *b, unsigned char *mgr)   /* mgr = the caller's rsi, handed on by the near stub */
{
    LARGE_INTEGER q; int64_t now;
    r_orig(a, b);
    QueryPerformanceCounter(&q); now = q.QuadPart / r_f * 1000000 + q.QuadPart % r_f * 1000000 / r_f;
    if (mgr != r_mgr) { r_mgr = mgr; r_mgrs++; }   /* one a map is expected; its bytes start at 0, which ends every wait of the old one */
    rw_frame(&r_w, mgr + RING_AT, now);
    if (r_log && now >= r_next) {
        char l[120], *p = r_cat(l, "engine: ring_wait_ms: waits ");
        if (r_next && r_say) { p = r_dec(p, r_w.waits); p = r_cat(p, ", longest ms "); p = r_dec(p, (uint64_t)r_w.longest / 1000); p = r_cat(p, ", managers so far "); r_dec(p, (uint64_t)r_mgrs); r_say(l); }
        r_next = now + 60000000; r_w.waits = 0; r_w.longest = 0;
    }
}
static unsigned char *ring_near(unsigned char *at)   /* a page a rel32 reaches */
{
    uintptr_t base = (uintptr_t)at & ~(uintptr_t)0xFFFF, d; void *p;
    for (d = 0x10000; d < 0x70000000; d += 0x10000) {
        if (base > d && (p = VirtualAlloc((void *)(base - d), 4096, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE))) return p;
        if ((p = VirtualAlloc((void *)(base + d), 4096, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE))) return p;
    }
    return NULL;
}
static int ring_hook(const struct sek_host *host, unsigned char *e)   /* e = the pattern's place, the call at +3 */
{
    static const unsigned char head[9] = { 0x4C, 0x8B, 0xC6, 0xFF, 0x25, 0, 0, 0, 0 };   /* mov r8,rsi; jmp [rip+0] */
    unsigned char *m = ring_near(e), b[4]; uint64_t v; int64_t rel; int i; LARGE_INTEGER f;
    if (!m || !QueryPerformanceFrequency(&f) || f.QuadPart <= 0) return 0;
    r_f = f.QuadPart; r_orig = (ring_fn)(void *)(e + 8 + *(int32_t *)(void *)(e + 4));
    for (i = 0; i < 9; i++) m[i] = head[i];
    v = (uint64_t)(uintptr_t)ring_frame; for (i = 0; i < 8; i++) m[9 + i] = (unsigned char)(v >> (8 * i));
    FlushInstructionCache(GetCurrentProcess(), m, 64);
    rel = m - (e + 8); for (i = 0; i < 4; i++) b[i] = (unsigned char)((uint64_t)rel >> (8 * i));
    return host->write("engine: ring_wait_ms (frame)", e + 4, b, 4);
}

void sek_geo_rings(const struct sek_host *host, int ring_wait, int ms, int log)
{
    static const unsigned char o1[4] = { 17, 10, 7, 15 }, o2[4] = { 17, 15, 12, 9 }, add[4] = { 0, 1, 2, 6 };   /* where the numbers of rings 0 to 3 stand */
    unsigned char *a1, *a2, *a3 = NULL, b;
    int i = 0, k, ok = 1;
    if (ms < 200) ms = 0;
    if (ms > 1000) ms = 1000;                  /* one second, not more */
    if (!ms && ring_wait <= 5) return;
    if (ring_wait > 121) ring_wait = 121;      /* one byte each, and ring 3 gets 6 more */
    a1 = host->find("engine: ring_wait (part)", RING1, (int)(sizeof RING1 / sizeof *RING1));
    a2 = host->find("engine: ring_wait (map)", RING2, (int)(sizeof RING2 / sizeof *RING2));
    if (ms && (a3 = host->find("engine: ring_wait_ms (frame)", RINGF, (int)(sizeof RINGF / sizeof *RINGF)))) {
        for (k = 0; k < 160; k++) { for (i = 0; i < (int)sizeof RINGC && a3[k + i] == RINGC[i]; i++) { } if (i == (int)sizeof RINGC) break; }
        if (k == 160) { a3 = NULL; if (host->log) host->log("engine: ring_wait_ms: the countdowns lie elsewhere"); }
    }
    if (!a1 || !a2 || (ms && !a3)) return;
    if (ms) {                                  /* the clock first: without it the long countdown must not go in */
        r_w.limit = (int64_t)ms * 1000; r_log = log > 0; r_say = host->log;
        if (!ring_hook(host, a3)) { if (host->log) host->log("engine: ring_wait_ms: the clock did not go in: off"); return; }
    }
    for (i = 0; i < 4; i++) {
        b = ms ? RW_START[i] : (unsigned char)(ring_wait + add[i]);
        if (!host->write("engine: ring_wait", a1 + o1[i], &b, 1)) ok = 0;
        if (!host->write("engine: ring_wait", a2 + o2[i], &b, 1)) ok = 0;
    }
    if (ok && host->log) {
        char l[64], *p = r_cat(l, "engine: ring_wait_ms: on, ");
        if (ms) { p = r_dec(p, (uint64_t)ms); r_cat(p, " ms"); host->log(l); } else host->log("engine: ring_wait: on");
    }
}
