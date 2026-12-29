/* The respawn crash with shadows off (2026-12-22).
 *
 * The sun's shadow view (GXCascadedShadowScene) holds its shadow block twice: the game side's at view+AA0h and the render side's at view+3500h
 * (180h bytes: four matrices, and at +170h = view+3670h the shadow map's shader view, a plain pointer). The constructor clears the first copy
 * only. The second is filled when shadows are drawn; with ShadowQuality DISABLE (our Low preset; the PC menu does not offer it) nothing fills
 * it, and the view-space shadow pass (GXViewSpaceShadowVolumeImpl) hands whatever the heap held there to the shader bind: a crash once the
 * scene is built again on used memory (a load after a death), none on fresh memory (all zero).
 *
 * steam_stub.ini, [fix] section:
 *   shadow_view=1  (default) clear the second copy too, before the inner constructor runs, as the game does with the first. An empty pointer
 *                  is a case the bind code handles (it binds nothing), and it is what every first load has. With shadows on the game fills
 *                  the block before the pass reads it, as without the fix. One log line per start, the first time something was cleared.
 *                  0: off (nothing hooked unless shadow_log=1).
 *   shadow_log=0   1 (logging only): what the block held when each view was built, and the pass's pointer whenever it changes. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>
#include "sek_fix.h"
#include "patterns_fix_gen.h"

#define BLOCK 0xD10      /* in the render side's copy (view+27F0h): view+3500h */
#define BLOCK_N 0x180
static sek_fix_log_fn x_log;
static int x_on, x_dbg;
static char *x_cat(char *d, const char *s) { while (*s) *d++ = *s++; *d = 0; return d; }
static char *x_hex(char *d, uint64_t v) { int i, on = 0; for (i = 60; i >= 0; i -= 4) { int c = (int)(v >> i) & 15; if (c || on || !i) { on = 1; *d++ = "0123456789abcdef"[c]; } } *d = 0; return d; }
static void say(const char *s) { if (x_log) x_log(s); }

typedef void *(*inner_fn)(unsigned char *);
typedef uint64_t (*pass_fn)(unsigned char *, void *, void *, unsigned char *);
static inner_fn o_inner; static pass_fn o_pass;

static void *h_inner(unsigned char *p)
{
    static volatile LONG told; volatile uint64_t *q = (volatile uint64_t *)(p + BLOCK); int i, used = 0;
    for (i = 0; i < BLOCK_N / 8; i++) used += q[i] != 0;
    if (x_dbg) {
        char l[200], *e;
        e = x_cat(l, "fix: shadow view "); e = x_hex(e, (uint64_t)(uintptr_t)(p - 0x27F0)); e = x_cat(e, " built: leftovers in ");
        e = x_hex(e, (uint64_t)used); e = x_cat(e, "h of 30h words, the pointer's place held "); e = x_hex(e, q[0x170 / 8]); x_cat(e, x_on ? " (cleared)" : " (left)");
        say(l);
    }
    if (x_on && used && !InterlockedExchange(&told, 1)) {
        char l[160], *e = x_cat(l, "fix: shadow view: leftovers cleared (first time in this start), the pointer's place held "); x_hex(e, q[0x170 / 8]); say(l);
    }
    if (x_on) for (i = 0; i < BLOCK_N / 8; i++) q[i] = 0;
    return o_inner(p);
}
static uint64_t h_pass(unsigned char *pass, void *ctx, void *target, unsigned char *view)
{
    static unsigned char *lv; static uint64_t lq = 1; static int n;
    uint64_t q = *(uint64_t *)(view + 0x3670), native = 0; SIZE_T got = 0;
    if ((view != lv || q != lq) && n < 400) {
        char l[320], *e;
        int ok = q && ReadProcessMemory(GetCurrentProcess(), (void *)(uintptr_t)(q + 0x10), &native, 8, &got) && got == 8;
        lv = view; lq = q; n++;
        e = x_cat(l, "fix: shadow pass, view "); e = x_hex(e, (uint64_t)(uintptr_t)view); e = x_cat(e, ": map pointer "); e = x_hex(e, q);
        e = x_cat(e, !q ? " (empty)" : ok ? " (readable, holds " : " (NOT READABLE)"); if (ok) { e = x_hex(e, native); e = x_cat(e, ")"); }
        e = x_cat(e, ", game side's "); e = x_hex(e, *(uint64_t *)(view + 0xC10)); e = x_cat(e, ", half-size map "); e = x_hex(e, *(uint64_t *)(view + 0x50D0));
        e = x_cat(e, ", its switch "); x_hex(e, pass[0xA8]); say(l);
    }
    return o_pass(pass, ctx, target, view);
}

static unsigned char *x_near(unsigned char *at)   /* a page within 2 GB of at */
{
    uintptr_t base = (uintptr_t)at & ~(uintptr_t)0xFFFF, d; void *p;
    for (d = 0x10000; d < 0x70000000; d += 0x10000) {
        if (base > d && (p = VirtualAlloc((void *)(base - d), 4096, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE))) return p;
        if ((p = VirtualAlloc((void *)(base + d), 4096, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE))) return p;
    }
    return NULL;
}
static void jmp_abs(unsigned char *m, const void *to)   /* 14 bytes: jmp [rip+0]; address */
{
    uint64_t v = (uint64_t)(uintptr_t)to; int i;
    m[0] = 0xFF; m[1] = 0x25; m[2] = m[3] = m[4] = m[5] = 0; for (i = 0; i < 8; i++) m[6 + i] = (unsigned char)(v >> (8 * i));
}
static void rel32(unsigned char *b, const unsigned char *next, const unsigned char *to) { int32_t r = (int32_t)(to - next); int i; for (i = 0; i < 4; i++) b[i] = (unsigned char)((uint32_t)r >> (8 * i)); }

void sek_fix_init(sek_fix_log_fn log, sek_fix_find_fn find, sek_fix_write_fn write, const char *dir)
{
    char ini[MAX_PATH + 32]; unsigned char *at, *m, *pg, b[5]; int i;
    x_cat(x_cat(ini, dir), "steam_stub.ini"); x_log = log;
    sek_oldmap_init(log, find, write, ini);
    sek_read_init(log, write, ini);
    sek_drop_init(log, ini);
    x_on = (int)GetPrivateProfileIntA("fix", "shadow_view", 1, ini); x_dbg = (int)GetPrivateProfileIntA("fix", "shadow_log", 0, ini);
    if (!x_on && !x_dbg) return;
    at = find("fix: shv_ctor", k_shv_ctor_pat, (int)(sizeof k_shv_ctor_pat / sizeof k_shv_ctor_pat[0]));
    if (!at || !(pg = x_near(at))) { say("fix: shadow view: not installed"); return; }
    m = at + 12 + *(int32_t *)(at + 8); o_inner = (inner_fn)(uintptr_t)m;
    jmp_abs(pg, (void *)(uintptr_t)h_inner); rel32(b, at + 12, pg);
    if (!write("fix: shadow view constructor", at + 8, b, 4)) { say("fix: shadow view: write failed"); return; }
    say(x_on ? "fix: shadow view: the render side's shadow block is cleared when a view is built" : "fix: shadow view: logging only");
    if (!x_dbg || !(at = find("fix: shv_pass", k_shv_pass_pat, (int)(sizeof k_shv_pass_pat / sizeof k_shv_pass_pat[0])))) return;
    jmp_abs(pg + 32, (void *)(uintptr_t)h_pass);
    for (i = 0; i < 5; i++) pg[64 + i] = at[i];
    jmp_abs(pg + 69, at + 5); o_pass = (pass_fn)(uintptr_t)(pg + 64);
    b[0] = 0xE9; rel32(b + 1, at + 5, pg + 32); write("fix: shadow pass entry", at, b, 5);
}
