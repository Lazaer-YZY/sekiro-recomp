/*
 * engine levers on the game's main thread, built into the Steam stub (x86-64 Windows, no C runtime).
 * Map, costs and evidence: our notes. Patterns: patterns_engine.txt (our rule: found by byte
 * pattern, exactly one match, never a fixed address; a missing pattern or a failed identity check switches off only that lever,
 * logged). Every lever is off by default; with none on, sek_engine_init returns without a patch or a thread.
 *
 * steam_stub.ini, [engine] section:
 *   lb_off=           comma list of the game's GPU load balancer features to switch off (the developers' own cut ladder; the
 *                     balancer itself stays disabled as on PC): each named feature's threshold is set to 0, so the game's own
 *                     apply pass fades it out. Names: sfx_emit (half particle emission), sfx_half (particles in the reduced-size
 *                     buffer), glow_sfx, distortion, softsprite, lightshaft_sfx, reflection_sfx, water, bloom, glow, ssao,
 *                     dof, motion_blur, mb_iter, shadow_blur, shadow_half, lightshaft, aa. VISIBLE: it takes effects out of the
 *                     picture (bloom and glow off: darker, harder), so it stays off and needs a decision before any
 *                     default or Menu row. Written every 2 s: up to 2 s of full effects after the game sets a value back.
 *   cloth_max=0       N > 0: at most N characters (nearest first) simulate cloth; the rest take the game's fallback (skinned).
 *                     Game default 10.
 *   cloth_dist=0      M > 0: cloth simulates only within M metres. Game default 300.
 *   shadow_far=0      M > 0: the sun shadow ends at M metres at most (the game's param says 1000 at the title). The game
 *                     itself keeps it above the last cascade split, so a cap below that split also needs shadow_split.
 *   shadow_split=100  P in 10..99: the three cascade splits (10 / 30 / 70 m at the title) scaled to P %. Near shadows get
 *                     sharper, each cascade covers less ground, so fewer casters are culled and drawn per cascade.
 *                     shadow_*: the shadow map update gets a scaled copy of the frame's blended shadow param (the game's
 *                     own param objects are never written; nothing compounds).
 *   dlshadow_off=0    1: the dynamic-light shadow pass (point / spot lights: lanterns, fires; light type 0xb in the scene's
 *                     shadow-task dispatcher) is skipped. The game's own enable byte for it (a .data byte set to 1, which no
 *                     code writes) is set to 0 once at start; the sun's cascaded shadows are untouched. Test lever for the
 *                     step between ShadowQuality Low and DISABLE. 2: nothing is switched off; only the light counts are logged.
 *                     With 1 or 2 a lowest-priority thread samples the shadow-light lists (0xb and 0x3b) every 100 ms and logs
 *                     every 10 s the mean and largest number of lights in each (the dispatcher walks the scene once per light).
 *   w1_census=0       logging only (the waits census, sek_engine_w1.c): N > 0 hooks the exe's event / wait / cursor /
 *                     input / message imports by name and logs every N s (1 = 20 s) who calls them on main and how long
 *                     they take. Changes no behaviour; never on in a release default. w1_long=N (ms): each wait on main
 *                     longer than N ms one line (what it waited on, who woke it, Oodle / reads busy meanwhile; with io_log).
 *   gx_spin=0, w2_spin=0       the W2 switches (sek_engine_w1fix.c): job group waits spin (the engine's own mode) / DL event
 *                              waits poll N us before sleeping. w2_time=0: 1 = logging only, main's long DL waits named by
 *                              the thread that set the event (needs w1_events).
 *   w1_events=1 (default on since 2026-12-14; 0 = off), w1_cursor=0   the W1 fixes (sek_engine_w1fix.c): a pool for the DL event class's per-frame events, and
 *                     repeat cursor calls skipped. Test levers, off by default.
 *   dev_log=0, dev_poke=0   logging only (sek_engine_stutter.c): N > 0 logs the game's DirectInput
 *                     device enumeration, WM_DEVICECHANGE handling and XInputGetState costs every N s; dev_poke=N (test)
 *                     sends the game window WM_DEVICECHANGE every N s. io_log=N (+ io_slow=ms): the exe's file reads timed
 *                     (+ io_names=1: the decompressing and archive-reading threads named sek_oodle / sek_read, for a sampler;
 *                     io_pin=<hex CPU mask>: those threads pinned to it, test lever)
 *                     (FUSE question). Never on in a release default. dev_cache=1 (test lever): repeat EnumDevices answered
 *                     from the first scan (the WM_DEVICECHANGE re-scan, ~170 ms of main thread on a PC, costs microseconds).
 * lb_off and cloth_* are written by a low-priority watcher thread once the objects exist, and again after the game reloads
 * them (every 0.5 s until applied, then every 2 s a compare). Nothing runs on the game's threads for them.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>
#include "sek_engine.h"
/* k_eng_*_pat[]: tools/steamstub/patterns_engine.txt, generated by gen_patterns.py into patterns_engine_gen.h (build.sh). A build
 * without that header still links, with every lever off (logged when an [engine] key asks for one). */
#if defined(__has_include)
#if __has_include("patterns_engine_gen.h")
#include "patterns_engine_gen.h"
#define SEK_ENGINE_PATTERNS 1
#endif
#endif
#ifndef SEK_ENGINE_PATTERNS
static const short k_eng_lb_pat[2] = { 0, 0 }, k_eng_cloth_pat[2] = { 0, 0 };   /* never searched */
static const short k_eng_shd_pat[2] = { 0, 0 }, k_eng_shd_fld_pat[2] = { 0, 0 }, k_eng_dls_pat[2] = { 0, 0 };
#endif
void *memcpy(void *d, const void *s, size_t n);   /* steam_stub.c (no C runtime) */
void sek_w1_install(const struct sek_host *host, int seconds, int long_ms);   /* sek_engine_w1.c */
void sek_stutter_install(const struct sek_host *host, int seconds, int poke, int cache);   /* sek_engine_stutter.c */
void sek_io_install(const struct sek_host *host, int seconds, int slow_ms, int names, uint64_t pin);     /* sek_engine_stutter.c */
void sek_io_trace(int on);   /* sek_engine_stutter.c: io_trace=1 with io_log, one line per archive read (2026-12-25, logging only) */
void sek_w1fix_install(const struct sek_host *host, int events, int cursor, int gxspin, int spin_us, int w2time);   /* sek_engine_w1fix.c */
void sek_w1fix_age(int ms);
void sek_w1fix_bgclose(int on, int used);
void sek_w1fix_list(int on, int count);   /* w1_pool_list=1, w1_who=1 (sek_engine_w1fix.c) */
void sek_w1fix_pool(int n);   /* w1_pool=N: the event pool's size (test; default 1024) */   /* w1_bgclose=1: the full pool's closes on a helper thread (test, off by default) */
uint32_t sek_w1fix_pool_in_use(void);   /* read once after the install: the pool's size, 0 when w1_events did not go in (our old_map asks) */
void sek_w1fix_ec(int on);
void sek_w1fix_sleep(int on);   /* w1_sleep=1 with the pool (logging only 2026-12-25); with w1_census the census counts instead */
void sek_aff_install(const struct sek_host *host, int log, int remap, int cpus);   /* sek_engine_aff.c */
void sek_aff_early(int cpus);   /* sek_engine_aff.c */
void sek_main_install(const struct sek_host *host);   /* sek_engine_main.c */
void sek_main_firstuse(const struct sek_host *host);   /* sek_engine_main_firstuse.c */
void sek_close_install(const struct sek_host *host, int on);   /* sek_engine_close.c: cl_census=N, CloseHandle bursts by caller (test) */
void sek_crash_install(const struct sek_host *host, int on);   /* sek_engine_crash.c: crash_info=1, the pooled object at the +0x26959a5 crash (test) */
void sek_mist_install(const struct sek_host *host, int drawn);   /* sek_engine_mist.c: low_mist=0, the maps' mist sprites left out */
void sek_geo_install(const struct sek_host *host, int visb_wait);   /* sek_engine_geo.c: visb_wait=N>2, frames the hidden-cell test waits for the GPU (test, off) */
void sek_geo_rings(const struct sek_host *host, int ring_wait, int ms, int log);   /* sek_engine_geo.c: map changes share one redraw of the stored shadow rings: ring_wait_ms=1000 by time (off), ring_wait=N>5 in frames (test, off) */
int _fltused = 0;              /* floats without the C runtime (the cloth distance, the shadow scale) */
#define EPAT_LEN(p) ((int)(sizeof(p) / sizeof((p)[0])))

static void (*g_log)(const char *);
static void elog(const char *s) { if (g_log) g_log(s); }
static char *e_cat(char *d, const char *s) { while (*s) *d++ = *s++; *d = 0; return d; }
static char *e_dec(char *d, uint64_t v) { char t[24]; int n = 0; do { t[n++] = (char)('0' + v % 10); v /= 10; } while (v); while (n) *d++ = t[--n]; *d = 0; return d; }
static char *e_hex(char *d, uint64_t v) { int i, s = 0; *d++ = '0'; *d++ = 'x'; for (i = 60; i >= 0; i -= 4) { int x = (int)(v >> i) & 15; if (x || s || !i) { *d++ = "0123456789abcdef"[x]; s = 1; } } *d = 0; return d; }
static int e_low(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }

static unsigned char *g_base;
static uint64_t g_image_size;
static int in_image(const void *p) { return (const unsigned char *)p >= g_base && (const unsigned char *)p < g_base + g_image_size; }

static const struct sek_host *g_host;
static unsigned char *e_find(const char *what, const short *pat, int n) { return g_host->find(what, pat, n); }

static unsigned char *rip_target(unsigned char *disp_at, unsigned char *next_insn) { return next_insn + *(int32_t *)disp_at; }

/* RTTI identity: obj's vtable is in the image and its complete-object locator names cls (".?AVName@NS@@") */
static int rtti_is(void *obj, const char *cls)
{
    void **vt; unsigned char *col; const char *name; int i;
    if (!obj) return 0;
    vt = *(void ***)obj;
    if (!in_image(vt)) return 0;
    col = (unsigned char *)vt[-1];
    if (!in_image(col) || *(uint32_t *)col != 1) return 0;
    name = (const char *)(g_base + *(uint32_t *)(col + 12) + 16);
    if (!in_image(name)) return 0;
    for (i = 0; cls[i]; i++) if (name[i] != cls[i]) return 0;
    return name[i] == 0;
}

/* ---- settings ---- */
static uint32_t g_lb_mask;                   /* bit i = feature FEAT[i] off */
static int g_cloth_max;
static int g_cloth_dist;
static int g_dls_off;

struct feat { const char *key; const wchar_t *name; };
static const struct feat FEAT[] = {
    { "sfx_emit", L"Sfx Emittion" }, { "sfx_half", L"Sfx ScaleRender" }, { "glow_sfx", L"Glow Sfx" },
    { "distortion", L"Distortion Sfx" }, { "softsprite", L"SoftSprite Sfx" }, { "lightshaft_sfx", L"LightShaft Sfx" },
    { "reflection_sfx", L"Reflection Sfx" }, { "water", L"Water Interaction" }, { "bloom", L"Bloom" },
    { "glow", L"PostProcess Glow" }, { "ssao", L"SSAO" }, { "dof", L"DOF" }, { "motion_blur", L"Motion Blur" },
    { "mb_iter", L"Motion Blur Iteration" }, { "shadow_blur", L"Shadow Blur" }, { "shadow_half", L"Shadow ResolutionHalf" },
    { "lightshaft", L"PostProcess LightShaft" }, { "aa", L"AntiAliating" },
};
#define NFEAT ((int)(sizeof FEAT / sizeof FEAT[0]))

static void parse_lb(const char *v)
{
    char w[32]; int n, i;
    while (*v) {
        while (*v == ',' || *v == ' ') v++;
        for (n = 0; *v && *v != ',' && *v != ' ' && n < 31; v++) w[n++] = (char)e_low(*v);
        w[n] = 0;
        if (!n) continue;
        for (i = 0; i < NFEAT; i++) {
            const char *k = FEAT[i].key; int j;
            for (j = 0; k[j] && k[j] == w[j]; j++) {}
            if (!k[j] && !w[j]) { g_lb_mask |= 1u << i; break; }
        }
        if (i == NFEAT) { char l[80]; e_cat(e_cat(l, "engine: lb_off: unknown feature "), w); elog(l); }
    }
}

/* ---- lever: GPU load balancer features (lb_off) ---- */
/* The balancer object: 18 entries of 0x18 bytes from +0x40: { int threshold; pad; const wchar_t *name; float alpha; u8 on; }.
 * A feature is on while CurrentLevel (0 on PC, the balancer disabled) < threshold; threshold 0 = off. */
#define LB_FIRST 0x40
#define LB_STRIDE 0x18
#define LB_COUNT 18
static unsigned char **g_gx_global;          /* the GX system singleton pointer */
static uint32_t g_lb_off_in_gx;              /* the balancer's offset in it (0x12628 in 1.6.0) */
static unsigned char *g_lb_seen;             /* last validated balancer object */
static int g_lb_index[LB_COUNT];             /* FEAT index -> entry index, -1 = not found */
static int g_lb_done;
static int g_lb_fades;                       /* log lines so far */

static int wname_eq(const wchar_t *a, const wchar_t *b) { while (*a && *a == *b) { a++; b++; } return *a == *b; }

static int lb_validate(unsigned char *lb)
{
    int i, f, found = 0;
    for (f = 0; f < NFEAT; f++) g_lb_index[f] = -1;
    for (i = 0; i < LB_COUNT; i++) {
        const wchar_t *nm = *(const wchar_t **)(lb + LB_FIRST + LB_STRIDE * i + 8);
        if (!in_image(nm)) return 0;
        for (f = 0; f < NFEAT; f++) if (wname_eq(nm, FEAT[f].name)) { g_lb_index[f] = i; found++; }
    }
    return found >= 10;   /* the object is the balancer when most names are its own */
}

static int lb_apply(void)
{
    unsigned char *gx, *lb; int f, changed = 0;
    if (!g_lb_mask || !g_gx_global) return 1;
    gx = *g_gx_global;
    if (!gx) return 0;
    lb = *(unsigned char **)(gx + g_lb_off_in_gx);
    if (!lb) return 0;
    if (lb != g_lb_seen) {
        if (!lb_validate(lb)) { elog("engine: lb_off: the balancer object failed its name check: lever off"); g_lb_mask = 0; return 1; }
        g_lb_seen = lb;
    }
    for (f = 0; f < NFEAT; f++) {
        int32_t *thr;
        if (!(g_lb_mask & (1u << f))) continue;
        if (g_lb_index[f] < 0) { char l[80]; e_cat(e_cat(l, "engine: lb_off: no entry "), FEAT[f].key); elog(l); g_lb_mask &= ~(1u << f); continue; }
        thr = (int32_t *)(lb + LB_FIRST + LB_STRIDE * g_lb_index[f]);
        if (*thr != 0) {
            char l[96], *p = e_cat(l, "engine: lb_off: "); p = e_cat(p, FEAT[f].key); p = e_cat(p, " off (threshold was ");
            p = e_dec(p, (uint64_t)(uint32_t)*thr); e_cat(p, ")");
            *thr = 0; changed = 1;
            if (!g_lb_done) elog(l);
        }
        /* The level alone does nothing: with the balancer off, as on PC, the game never moves the fade its renderer reads (it stayed
         * at 1, 2026-12-24). So the fade goes to 0 as well, and again when the game sets it back. */
        {
            float *fade = (float *)(lb + LB_FIRST + LB_STRIDE * g_lb_index[f] + 0x10);
            if (*fade != 0.0f) {
                char l[128], *p = e_cat(l, "engine: lb_off: "); p = e_cat(p, FEAT[f].key); e_cat(p, " fade set to 0: this effect is gone from the picture");
                *fade = 0.0f; if (g_lb_fades < 40) { g_lb_fades++; elog(l); }
            }
        }
    }
    (void)changed;
    return 1;
}

/* ---- lever: cloth caps (cloth_max, cloth_dist) ---- */
static unsigned char **g_cloth_global;
static uint8_t g_cloth_count_off, g_cloth_dist_off;
static int g_cloth_done;

static int cloth_apply(void)
{
    unsigned char *c;
    if (!g_cloth_global || (!g_cloth_max && !g_cloth_dist)) return 1;
    c = *g_cloth_global;
    if (!c) return 0;
    if (!rtti_is(c, ".?AVSprjClothImp@NS_SPRJ@@")) {
        elog("engine: cloth: the singleton is not SprjClothImp: lever off"); g_cloth_max = g_cloth_dist = 0; return 1;
    }
    if (g_cloth_max && *(int32_t *)(c + g_cloth_count_off) != g_cloth_max) {
        char l[96], *p = e_cat(l, "engine: cloth: simulated-cloth cap "); p = e_dec(p, (uint64_t)(uint32_t)*(int32_t *)(c + g_cloth_count_off));
        p = e_cat(p, " -> "); e_dec(p, (uint64_t)g_cloth_max);
        *(int32_t *)(c + g_cloth_count_off) = g_cloth_max;
        if (!g_cloth_done) elog(l);
    }
    if (g_cloth_dist && *(float *)(c + g_cloth_dist_off) != (float)g_cloth_dist) {
        char l[96], *p = e_cat(l, "engine: cloth: distance cap "); p = e_dec(p, (uint64_t)(int)*(float *)(c + g_cloth_dist_off));
        p = e_cat(p, " -> "); p = e_dec(p, (uint64_t)g_cloth_dist); e_cat(p, " m");
        *(float *)(c + g_cloth_dist_off) = (float)g_cloth_dist;
        if (!g_cloth_done) elog(l);
    }
    return 1;
}

static DWORD WINAPI watcher(LPVOID arg)
{
    (void)arg;
    for (;;) {
        int lb = lb_apply(), cl = cloth_apply();
        if (lb && !g_lb_done && g_lb_seen) { g_lb_done = 1; elog("engine: lb_off: applied"); }
        if (cl && !g_cloth_done && g_cloth_global && *g_cloth_global && (g_cloth_max || g_cloth_dist)) { g_cloth_done = 1; elog("engine: cloth: applied"); }
        Sleep((g_lb_done || !g_lb_mask) && (g_cloth_done || (!g_cloth_max && !g_cloth_dist)) ? 2000 : 500);
    }
}

/* ---- code detours (shadow_*) ---- */
static unsigned char *alloc_near(unsigned char *at, SIZE_T size)
{
    uintptr_t base = (uintptr_t)at & ~(uintptr_t)0xFFFF, step = 0x10000, d;
    for (d = step; d < 0x70000000; d += step) {
        void *p;
        if (base > d && (p = VirtualAlloc((void *)(base - d), size, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE))) return p;
        if ((p = VirtualAlloc((void *)(base + d), size, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE))) return p;
    }
    return NULL;
}

static void put_absjmp(unsigned char *p, const void *target)   /* jmp [rip+0]; dq target (14 bytes, no register touched) */
{
    uint64_t t = (uint64_t)(uintptr_t)target; int i;
    p[0] = 0xFF; p[1] = 0x25; p[2] = p[3] = p[4] = p[5] = 0;
    for (i = 0; i < 8; i++) p[6 + i] = (unsigned char)(t >> (8 * i));
}

/* ---- lever: sun shadow distance (shadow_far, shadow_split) ---- */
/* The shadow map update (this = one cascaded shadow, param = the frame's blended GX shadow param, read only, never kept)
 * copies near +0x3c, far +0x40, far fade +0x44 and the splits +0x48/+0x4c/+0x50 into the shadow (eng_shd_fld checks those
 * reads); the param is 0xa8 bytes (its last field, +0xa4, is the first read: disp32 at entry+56). Entry: mov rax,rsp;
 * push rbp; push rdi (5 bytes, position-independent) -> jmp to shd_filter, which calls the original with a scaled copy. */
typedef uint64_t (*shd_fn)(void *self, const unsigned char *param);
static shd_fn g_shd_orig;
static int g_shd_far, g_shd_split;          /* metres (0 = game), percent (0 or 100 = game) */
static uint32_t g_shd_size, g_shd_calls;
#define SHD_MAX 0x100

static uint64_t shd_filter(void *self, const unsigned char *param)
{
    __declspec(align(16)) unsigned char loc[SHD_MAX]; float *f = (float *)loc;
    if (!param) return g_shd_orig(self, param);
    memcpy(loc, param, g_shd_size);
    if (g_shd_split) { float k = (float)g_shd_split * 0.01f; f[0x48 / 4] *= k; f[0x4c / 4] *= k; f[0x50 / 4] *= k; }
    if (g_shd_far && f[0x40 / 4] > (float)g_shd_far) f[0x40 / 4] = (float)g_shd_far;
    if (++g_shd_calls == 300) {   /* once a session: the filter runs, with the values the game sent */
        char l[160], *p = e_cat(l, "engine: shadow: 300 shadow updates; game far "); p = e_dec(p, (uint64_t)((const float *)param)[0x40 / 4]);
        p = e_cat(p, " m, splits "); p = e_dec(p, (uint64_t)((const float *)param)[0x48 / 4]); p = e_cat(p, "/");
        p = e_dec(p, (uint64_t)((const float *)param)[0x4c / 4]); p = e_cat(p, "/"); p = e_dec(p, (uint64_t)((const float *)param)[0x50 / 4]);
        p = e_cat(p, " -> far "); p = e_dec(p, (uint64_t)f[0x40 / 4]); p = e_cat(p, ", splits "); p = e_dec(p, (uint64_t)f[0x48 / 4]);
        p = e_cat(p, "/"); p = e_dec(p, (uint64_t)f[0x4c / 4]); p = e_cat(p, "/"); e_dec(p, (uint64_t)f[0x50 / 4]); elog(l);
    }
    return g_shd_orig(self, loc);
}

static void shd_install(void)
{
    unsigned char *at = e_find("engine: eng_shd (shadow_*)", k_eng_shd_pat, EPAT_LEN(k_eng_shd_pat)), *fld, *m, patch[5];
    int i; int64_t rel;
    if (!at) return;
    fld = e_find("engine: eng_shd_fld (shadow_*)", k_eng_shd_fld_pat, EPAT_LEN(k_eng_shd_fld_pat));
    if (!fld || fld < at || fld - at > 0x400) { elog("engine: shadow: the param reads are not in the shadow update: lever off"); return; }
    g_shd_size = *(uint32_t *)(at + 56) + 4;
    if (g_shd_size < 0x54 || g_shd_size > SHD_MAX) { elog("engine: shadow: implausible param size: lever off"); return; }
    m = alloc_near(at, 4096);
    if (!m) { elog("engine: shadow: no memory within 2 GB of the game: lever off"); return; }
    put_absjmp(m, (const void *)shd_filter);                  /* m+0: to the filter */
    for (i = 0; i < 5; i++) m[32 + i] = at[i];                 /* m+32: trampoline = the 5 original bytes ... */
    put_absjmp(m + 37, at + 5);                                /* ... then back into the function */
    FlushInstructionCache(GetCurrentProcess(), m, 64);
    g_shd_orig = (shd_fn)(void *)(m + 32);
    rel = (int64_t)(m - (at + 5));
    patch[0] = 0xE9; for (i = 0; i < 4; i++) patch[1 + i] = (unsigned char)((uint64_t)rel >> (8 * i));
    if (!g_host->write("engine: shadow", at, patch, 5)) return;
    {
        char l[96], *p = e_cat(l, "engine: shadow: on (far cap "); p = e_dec(p, (uint64_t)g_shd_far);
        p = e_cat(p, " m, splits "); p = e_dec(p, (uint64_t)(g_shd_split ? g_shd_split : 100)); e_cat(p, " %)"); elog(l);
    }
}

/* ---- lever: dynamic-light shadows off (dlshadow_off) ---- */
/* eng_dls: entry of the scene's shadow-task dispatcher; +61 is the rip disp32 of "cmp byte [enable], 0" (next insn at +66),
 * the gate of the type-0xb (dynamic light) branch. The byte is .data, initialised to 1, never written by the game. */
static unsigned char **g_dls_gx;    /* the GX system global */
static uint32_t g_dls_mgr_off;      /* the light shadow manager's offset in it (0x11350 in 1.06) */

static int rd(const void *p, void *out, SIZE_T n)   /* a read that cannot fault */
{
    SIZE_T got = 0;
    return ReadProcessMemory(GetCurrentProcess(), p, out, n, &got) && got == n;
}

/* Light lists: manager +0 (type 0x3b), +8 (type 0xb); each list object holds a vector [+0x290, +0x298) of 0x1960-byte lights
 * (the dispatcher's own reads: 0x274863-0x274876, the 0x1960 stride at 0x274a3f). -1 = not readable now. */
static int dls_count(int which)
{
    unsigned char *gx, *mgr, *lst, *v[2];
    if (!rd(g_dls_gx, &gx, 8) || !gx || !rd(gx + g_dls_mgr_off, &mgr, 8) || !mgr) return -1;
    if (!rd(mgr + (which ? 8 : 0), &lst, 8) || !lst || !rd(lst + 0x290, v, 16)) return -1;
    if (v[1] < v[0] || (uint64_t)(v[1] - v[0]) > 0x1960ull * 4096 || (uint64_t)(v[1] - v[0]) % 0x1960) return -1;
    return (int)((uint64_t)(v[1] - v[0]) / 0x1960);
}

static DWORD WINAPI dls_sampler(LPVOID arg)
{
    (void)arg;
    for (;;) {
        int i, k, n[2] = { 0, 0 }, mx[2] = { 0, 0 }, ok[2] = { 0, 0 };
        for (i = 0; i < 100; i++) {
            for (k = 0; k < 2; k++) { int c = dls_count(k); if (c >= 0) { ok[k]++; n[k] += c; if (c > mx[k]) mx[k] = c; } }
            Sleep(100);
        }
        if (ok[0] || ok[1]) {
            char l[160], *p = e_cat(l, "engine: dlshadow: shadow lights per frame, list 0xb mean ");
            p = e_dec(p, ok[1] ? (uint64_t)(n[1] * 10 / ok[1]) / 10 : 0); p = e_cat(p, "."); p = e_dec(p, ok[1] ? (uint64_t)(n[1] * 10 / ok[1]) % 10 : 0);
            p = e_cat(p, " max "); p = e_dec(p, (uint64_t)mx[1]);
            p = e_cat(p, "; list 0x3b mean "); p = e_dec(p, ok[0] ? (uint64_t)(n[0] * 10 / ok[0]) / 10 : 0); p = e_cat(p, ".");
            p = e_dec(p, ok[0] ? (uint64_t)(n[0] * 10 / ok[0]) % 10 : 0); p = e_cat(p, " max "); e_dec(p, (uint64_t)mx[0]); elog(l);
        }
    }
}

static void dls_apply(void)
{
    unsigned char *at = e_find("engine: eng_dls (dlshadow_off)", k_eng_dls_pat, EPAT_LEN(k_eng_dls_pat)), *flag;
    HANDLE t;
    if (!at) return;
    g_dls_gx = (unsigned char **)rip_target(at + 21, at + 25);
    g_dls_mgr_off = *(uint32_t *)(at + 45);
    if (g_dls_mgr_off < 0x100000 && (t = CreateThread(NULL, 64 * 1024, dls_sampler, NULL, 0, NULL))) {
        SetThreadPriority(t, THREAD_PRIORITY_LOWEST); CloseHandle(t);
    } else elog("engine: dlshadow: no light counts (offset or thread)");
    if (g_dls_off != 1) { elog("engine: dlshadow_off=2: counting only, the pass stays on"); return; }
    flag = rip_target(at + 61, at + 66);
    if (!in_image(flag) || *flag > 1) { elog("engine: dlshadow_off: the enable byte is not a 0/1 flag in the exe: lever off"); return; }
    *(volatile unsigned char *)flag = 0;
    elog("engine: dlshadow_off: dynamic-light shadow pass off");
}

/* ---- init ---- */
/* From the stub's DllMain, before any game code: only aff_cpus (or aff_log=2) does anything here (the game sizes its
 * thread pools before SteamAPI_Init). ini = full path of steam_stub.ini. */
void sek_engine_early(const char *ini)
{
    int c = (int)GetPrivateProfileIntA("engine", "aff_cpus", 0, ini), lg = (int)GetPrivateProfileIntA("engine", "aff_log", 0, ini);
    if (c > 0 || lg >= 2) sek_aff_early(c);
}

void sek_engine_init(const struct sek_host *host)
{
    char v[256]; const char *ini = host->ini; int w1;
    g_host = host;
    g_log = host->log;
    v[0] = 0; GetPrivateProfileStringA("engine", "lb_off", "", v, sizeof v, ini);
    g_cloth_max = (int)GetPrivateProfileIntA("engine", "cloth_max", 0, ini);
    g_cloth_dist = (int)GetPrivateProfileIntA("engine", "cloth_dist", 0, ini);
    if (g_cloth_max < 0) g_cloth_max = 0;
    if (g_cloth_dist < 0) g_cloth_dist = 0;
    g_dls_off = (int)GetPrivateProfileIntA("engine", "dlshadow_off", 0, ini);
    g_shd_far = (int)GetPrivateProfileIntA("engine", "shadow_far", 0, ini);
    g_shd_split = (int)GetPrivateProfileIntA("engine", "shadow_split", 100, ini);
    if (g_shd_far < 0) g_shd_far = 0;
    if (g_shd_split >= 100 || g_shd_split <= 0) g_shd_split = 0; else if (g_shd_split < 10) g_shd_split = 10;
    g_base = (unsigned char *)GetModuleHandleA(NULL);
    if (!g_base || ((IMAGE_DOS_HEADER *)g_base)->e_magic != IMAGE_DOS_SIGNATURE) return;
    g_image_size = ((IMAGE_NT_HEADERS64 *)(g_base + ((IMAGE_DOS_HEADER *)g_base)->e_lfanew))->OptionalHeader.SizeOfImage;
    if (v[0]) parse_lb(v);
    {   /* we stutter probe: logging only */
        int dl = (int)GetPrivateProfileIntA("engine", "dev_log", 0, ini);
        int io = (int)GetPrivateProfileIntA("engine", "io_log", 0, ini);
        int dc = (int)GetPrivateProfileIntA("engine", "dev_cache", 0, ini);
        if (dl > 0 || dc > 0) sek_stutter_install(host, dl, (int)GetPrivateProfileIntA("engine", "dev_poke", 0, ini), dc);
        char pv[24]; uint64_t pin = 0; const char *q;
        GetPrivateProfileStringA("engine", "io_pin", "", pv, sizeof pv, ini);   /* a CPU mask in hex, 0x optional */
        for (q = pv + ((pv[0] == '0' && (pv[1] | 32) == 'x') ? 2 : 0); *q; q++) {
            int d = *q >= '0' && *q <= '9' ? *q - '0' : (*q | 32) >= 'a' && (*q | 32) <= 'f' ? (*q | 32) - 'a' + 10 : -1;
            if (d < 0) { pin = 0; break; } pin = pin << 4 | (uint64_t)d;
        }
        if (io > 0) sek_io_trace((int)GetPrivateProfileIntA("engine", "io_trace", 0, ini));
        if (io > 0) sek_io_install(host, io, (int)GetPrivateProfileIntA("engine", "io_slow", 8, ini),
                                   (int)GetPrivateProfileIntA("engine", "io_names", 0, ini), pin);
    }
    sek_mist_install(host, (int)GetPrivateProfileIntA("engine", "low_mist", 1, ini));   /* default 1 = drawn; 0 chains onto the OodleLZ_Decompress import slot (io_log's hook chains too, either order) */
    sek_geo_install(host, (int)GetPrivateProfileIntA("engine", "visb_wait", 0, ini));   /* 0 = nothing searched or written */
    sek_geo_rings(host, (int)GetPrivateProfileIntA("engine", "ring_wait", 0, ini), (int)GetPrivateProfileIntA("engine", "ring_wait_ms", 0, ini), (int)GetPrivateProfileIntA("engine", "ring_log", 0, ini));   /* 0 = nothing searched or written */
    sek_close_install(host, (int)GetPrivateProfileIntA("engine", "cl_census", 0, ini));   /* logging only; before w1_events, which must stay the outer hook (test) */
    sek_main_firstuse(host);   /* [fix] wine_first_use, off by default; under w1_census and w1_events, which name callers by return address */
    w1 = (int)GetPrivateProfileIntA("engine", "w1_census", 0, ini);
    {
        int wl = (int)GetPrivateProfileIntA("engine", "w1_long", 0, ini);   /* logging only: main's long waits, one line each */
        if (w1 > 0 || wl > 0) sek_w1_install(host, w1 > 0 ? w1 : 0, wl);   /* logging only; needs no pattern */
        w1 = w1 > 0 || wl > 0;   /* 1: hooks in, the same import slots as the W1 fixes below */
    }
    {
        int ev = (int)GetPrivateProfileIntA("engine", "w1_events", 1, ini)   /* default ON (our notes) */, cu = (int)GetPrivateProfileIntA("engine", "w1_cursor", 0, ini);
        int gs = (int)GetPrivateProfileIntA("engine", "gx_spin", 0, ini), sp = (int)GetPrivateProfileIntA("engine", "w2_spin", 0, ini);
        int wt = (int)GetPrivateProfileIntA("engine", "w2_time", 0, ini);   /* logging only */
        if ((ev > 0 || cu > 0 || sp > 0 || wt > 0) && w1 > 0) elog("engine: w1_events / w1_cursor / w2_spin / w2_time: off while w1_census or w1_long is on (same import slots)");
        else if (ev > 0 || cu > 0 || gs > 0 || sp > 0 || wt > 0) {
            sek_w1fix_age((int)GetPrivateProfileIntA("engine", "w1_age_ms", 0, ini));   /* 0: count-only reuse (as before) */
            sek_w1fix_bgclose((int)GetPrivateProfileIntA("engine", "w1_bgclose", 0, ini), (int)GetPrivateProfileIntA("engine", "w1_used", 0, ini));   /* off by default until the Thor A-B */
            sek_w1fix_pool((int)GetPrivateProfileIntA("engine", "w1_pool", 24576, ini));
            sek_w1fix_list((int)GetPrivateProfileIntA("engine", "w1_pool_list", 0, ini), (int)GetPrivateProfileIntA("engine", "w1_who", 0, ini));   /* off until it has run in the game: closes of the pool's events take no lock; the count is logging only */
            sek_w1fix_sleep((int)GetPrivateProfileIntA("engine", "w1_sleep", 0, ini));   /* logging only: who sets / releases / resets with a waiter or not */
            sek_w1fix_ec((int)GetPrivateProfileIntA("engine", "w1_ec", 0, ini));       /* 1: ARM64EC hot hooks if sek_ev_ec.dll is beside the stub (off until the Thor A-B) */
            sek_w1fix_install(host, ev > 0, cu > 0, gs > 0, sp, wt);
        }
    }
    {   /* fd_fill=N (2026-12-24, TEST ONLY, off by default): make and hold N events, each set once, at start. On the phone
         * (esync) each is an eventfd in the game and in the Wine server, so N pushes a load's peak towards the 32768 limit: which call
         * fails there and how the game ends. Never in a player's ini. */
        int n = (int)GetPrivateProfileIntA("engine", "fd_fill", 0, ini), k = 0;
        if (n > 0) {
            char l[120], *p;
            for (; k < n && k < 30000; k++) { HANDLE e = CreateEventW(NULL, TRUE, FALSE, NULL); if (!e) break; SetEvent(e); }   /* held to the end */
            p = e_cat(l, "engine: fd_fill: holding "); p = e_dec(p, (uint64_t)k); p = e_cat(p, " extra events (TEST: pushes the descriptor peak)");
            if (k < n) { p = e_cat(p, ", stopped at a failure, error "); p = e_dec(p, GetLastError()); }
            elog(l);
        }
    }
    sek_main_install(host);   /* off unless its own [engine] key is set */
    sek_crash_install(host, (int)GetPrivateProfileIntA("engine", "crash_info", 0, ini));   /* logging at a fault only (test) */
    sek_aff_install(host, (int)GetPrivateProfileIntA("engine", "aff_log", 0, ini),      /* the game's thread pins: log / remap to */
                    (int)GetPrivateProfileIntA("engine", "aff_remap", 0, ini),    /* the mid + big cores (A-B 2026-12-22: no gain, off) */
                    (int)GetPrivateProfileIntA("engine", "aff_cpus", 0, ini));    /* the CPU count the game is told (test) */
    if (!g_dls_off && !g_lb_mask && !g_cloth_max && !g_cloth_dist && !g_shd_far && !g_shd_split) return;   /* all off: nothing patched, no thread */
#ifndef SEK_ENGINE_PATTERNS
    elog("engine: built without patterns_engine_gen.h (build.sh): every lever off"); return;
#endif

    if (g_shd_far || g_shd_split) shd_install();
    if (g_dls_off) dls_apply();
    if (g_lb_mask) {
        unsigned char *at = e_find("engine: eng_lb (lb_off)", k_eng_lb_pat, EPAT_LEN(k_eng_lb_pat));
        if (at) { g_gx_global = (unsigned char **)rip_target(at + 13, at + 17); g_lb_off_in_gx = *(uint32_t *)(at + 49);
                  if (g_lb_off_in_gx > 0x100000) { elog("engine: lb_off: implausible balancer offset: lever off"); g_lb_mask = 0; } }
        else g_lb_mask = 0;
    }
    if (g_cloth_max || g_cloth_dist) {
        unsigned char *at = e_find("engine: eng_cloth (cloth)", k_eng_cloth_pat, EPAT_LEN(k_eng_cloth_pat));
        if (at) { g_cloth_global = (unsigned char **)rip_target(at + 3, at + 7); g_cloth_dist_off = at[19]; g_cloth_count_off = at[23]; }
        else g_cloth_max = g_cloth_dist = 0;
    }
    if (g_lb_mask || g_cloth_max || g_cloth_dist) {
        HANDLE t = CreateThread(NULL, 64 * 1024, watcher, NULL, 0, NULL);
        if (t) { SetThreadPriority(t, THREAD_PRIORITY_LOWEST); CloseHandle(t); elog("engine: watcher started"); }
        else elog("engine: watcher thread failed: lb_off / cloth off");
    }
}
