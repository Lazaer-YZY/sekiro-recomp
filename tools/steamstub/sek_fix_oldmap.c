/* The memory peak of a travel (2026-12-25; our notes, "The load peak").
 *
 * While a load runs, CSRapidReentryHelper keeps references to the old map's files, so that files both areas share are not read twice. When the load makes
 * the new map (om_load) the game drops what the new place's file list does not name (om_trim), or everything when there is no list. A travel into a memory fight
 * (Reflection of Strength) still carries the old idol as its place: the list is the old area's, nearly all of it stays (about 750 MB of models and textures nothing
 * draws with) until the new area is ready, then om_clear drops it at once. The game itself drops everything here for a few such pairs it knows (map m11_01 with
 * places 2500000 to 2509999 or 2002953).
 *
 * steam_stub.ini, [fix] section:
 *   old_map=0      1: when the place does not belong to the new map (place 1112957 = m11_01, map m11_00), treat it as "no list": the game's own path, it drops
 *                  everything the helper holds before the new area is loaded. Files both areas share are then read again.
 *                  Only with a large event pool in use (sek_engine_w1fix.c, w1_pool=24576): the old area's ~23,150 events are then dropped at the start of the load; a small pool
 *                  closes them right there, before the new area makes its locks (our notes). 2: without that condition, for tests.
 *   oldmap_log=0   1 (logging only): what the load step decides, what the helper holds before and after, every release of it. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>
#include "sek_fix.h"
#include "patterns_fix_gen.h"

#ifdef SEK_ENGINE
uint32_t sek_w1fix_pool_in_use(void);      /* 0 = no pool installed */
#else
static uint32_t sek_w1fix_pool_in_use(void) { return 0; }
#endif
#define OM_POOL 24576
static sek_fix_log_fn m_log;
static int m_on, m_dbg;
static uint32_t m_map, m_place; static int m_in;     /* the load step that runs now (main thread) */
static unsigned char **m_helper, **m_game;      /* the singletons' places */
static char *m_cat(char *d, const char *s) { while (*s) *d++ = *s++; *d = 0; return d; }
static char *m_hex(char *d, uint64_t v) { int i, on = 0; for (i = 60; i >= 0; i -= 4) { int c = (int)(v >> i) & 15; if (c || on || !i) { on = 1; *d++ = "0123456789abcdef"[c]; } } *d = 0; return d; }
static char *m_num(char *d, const char *name, uint64_t v) { d = m_cat(d, name); return m_hex(d, v); }

typedef uint64_t (*any_fn)(void *, void *, void *, void *);
static any_fn o_load, o_clear, o_trim;
static uint64_t held(unsigned char *h) { return h ? *(uint64_t *)(h + 0x28) << 32 | *(uint32_t *)(h + 0x40) : 0; }
static char *say_held(char *e, uint64_t n) { e = m_num(e, " ", n >> 32); return m_num(e, "+", (uint32_t)n); }

static uint64_t h_load(void *step, void *b, void *c, void *d)
{
    static uint64_t last = ~0ull; unsigned char *s = step, *h = *m_helper, *g = m_game ? *m_game : 0;
    uint64_t n0 = held(h), n1, r, key; uint32_t mode = h ? *(uint32_t *)(h + 0xC) : 0; char l[400], *e;
    sek_drop_loads = 1; sek_drop_stop = 1;
    m_map = *(uint32_t *)(s + 0x50); m_place = *(uint32_t *)(s + 0x58); m_in = 1;
    r = o_load(step, b, c, d); m_in = 0; if (!m_dbg) return r;
    n1 = held(*m_helper);
    key = n1 ^ (uint64_t)*(uint32_t *)(s + 0x50) << 8 ^ (uint64_t)mode << 60;
    if (n0 == n1 && key == last) return r;                       /* called every frame until the new map can be made */
    last = key;
    e = m_num(l, "oldmap: load step: map ", *(uint32_t *)(s + 0x50)); e = m_num(e, ", place ", *(uint32_t *)(s + 0x58)); e = m_num(e, ", made ", *(uint64_t *)(s + 0x68) != 0);
    e = m_num(e, "; helper mode ", mode); e = m_cat(e, ", held"); e = say_held(e, n0); e = m_cat(e, " ->"); e = say_held(e, n1);
    if (g) { e = m_num(e, "; memory fight ", g[0xB44]); e = m_num(e, ", row ", g[0xBA6]); e = m_num(e, ", id ", *(uint32_t *)(g + 0xB14)); e = m_num(e, ", back ", *(uint64_t *)(g + 0xDF0) != 0); e = m_num(e, "/", g[0xE08]); }
    m_log(l); return r;
}
static uint64_t h_clear(void *h, void *b, void *c, void *d)
{
    uint64_t n = held(h), r = o_clear(h, b, c, d);
    if (n && m_dbg) { char l[160], *e = m_cat(l, "oldmap: helper lets go of everything:"); e = say_held(e, n); m_num(e, ", called from rva ", (uint64_t)((uintptr_t)__builtin_return_address(0) - (uintptr_t)GetModuleHandleW(NULL))); m_log(l); }
    return r;
}
/* place 1112957 = area 11, block 1: map 0B010000h. Only for places written that way, seven digits, area 10 and up */
static int foreign(uint32_t map, uint32_t place) { return place >= 1000000 && place < 10000000 && place / 10000 != (map >> 24) * 10 + (map >> 16 & 255); }
static uint64_t h_trim(void *h, void *list, void *c, void *d)
{
    uint64_t n = held(h), r; int drop = m_on && m_in && list && foreign(m_map, m_place); char l[200], *e;
    r = o_trim(h, drop ? NULL : list, c, d);
    if (drop) { e = m_num(l, "oldmap: travel to map ", m_map); e = m_num(e, " with a place of another map (", m_place); e = m_cat(e, "): the old area is let go of before the load:"); e = say_held(e, n); e = m_cat(e, " ->"); say_held(e, held(h)); m_log(l); return r; }
    if (!m_dbg) return r;
    e = m_cat(l, list ? "oldmap: helper keeps what the new map's list names:" : "oldmap: no list for the new map:"); e = say_held(e, n); e = m_cat(e, " ->"); say_held(e, held(h)); m_log(l);
    return r;
}

static unsigned char *m_near(unsigned char *at)   /* a page within 2 GB of at */
{
    uintptr_t base = (uintptr_t)at & ~(uintptr_t)0xFFFF, d; void *p;
    for (d = 0x10000; d < 0x70000000; d += 0x10000) {
        if (base > d && (p = VirtualAlloc((void *)(base - d), 4096, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE))) return p;
        if ((p = VirtualAlloc((void *)(base + d), 4096, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE))) return p;
    }
    return NULL;
}
static void m_abs(unsigned char *m, const void *to)   /* 14 bytes: jmp [rip+0]; address */
{
    uint64_t v = (uint64_t)(uintptr_t)to; int i;
    m[0] = 0xFF; m[1] = 0x25; m[2] = m[3] = m[4] = m[5] = 0; for (i = 0; i < 8; i++) m[6 + i] = (unsigned char)(v >> (8 * i));
}
static unsigned char *m_rel(unsigned char *next) { return next + *(int32_t *)(next - 4); }
/* the function at `at` goes to `to`; its first n bytes (whole instructions without relative operands) move to pg, which becomes the original */
static any_fn detour(const char *what, sek_fix_write_fn write, unsigned char *at, int n, unsigned char *pg, any_fn to)
{
    unsigned char b[5]; int32_t r; int i;
    for (i = 0; i < n; i++) pg[i] = at[i];
    m_abs(pg + n, at + n); m_abs(pg + 48, (void *)(uintptr_t)to);
    r = (int32_t)(pg + 48 - (at + 5)); b[0] = 0xE9; for (i = 0; i < 4; i++) b[1 + i] = (unsigned char)((uint32_t)r >> (8 * i));
    return write(what, at, b, 5) ? (any_fn)(uintptr_t)pg : 0;
}

static int m_hooked; int sek_oldmap_hooked(void) { return m_hooked; }
void sek_oldmap_init(sek_fix_log_fn log, sek_fix_find_fn find, sek_fix_write_fn write, const char *ini)
{
    unsigned char *load, *clear, *trim, *pg, *f; m_log = log;
    m_on = GetPrivateProfileIntA("fix", "old_map", 1, ini); m_dbg = (int)GetPrivateProfileIntA("fix", "oldmap_log", 0, ini);
    if (m_on != 1 && m_on != 2) m_on = 0;
    if (m_on == 1 && sek_w1fix_pool_in_use() < OM_POOL) { char l[160]; m_num(l, "oldmap: off: it needs the event pool at 24576 or more, in use is (hex) ", sek_w1fix_pool_in_use()); log(l); m_on = 0; }
    if (!m_on && !m_dbg && GetPrivateProfileIntA("fix", "title_drop", 0, ini) != 1) return;
    load = find("fix: om_load", k_om_load_pat, (int)(sizeof k_om_load_pat / sizeof k_om_load_pat[0]));
    clear = find("fix: om_clear", k_om_clear_pat, (int)(sizeof k_om_clear_pat / sizeof k_om_clear_pat[0]));
    trim = find("fix: om_trim", k_om_trim_pat, (int)(sizeof k_om_trim_pat / sizeof k_om_trim_pat[0]));
    /* +12Dh: mov rcx,[helper]; +216h: call <memory fight?>, which starts with mov rax,[game manager] */
    if (!load || !clear || !trim || load[0x12D] != 0x48 || load[0x12E] != 0x8B || load[0x12F] != 0x0D || load[0x216] != 0xE8 || !(pg = m_near(load))) { log("oldmap: not installed"); return; }
    m_helper = (unsigned char **)m_rel(load + 0x12D + 7); f = m_rel(load + 0x216 + 5);
    if (f[0] == 0x48 && f[1] == 0x8B && f[2] == 0x05) m_game = (unsigned char **)m_rel(f + 7);
    o_clear = (any_fn)(uintptr_t)(pg + 128); o_trim = (any_fn)(uintptr_t)(pg + 256); o_load = (any_fn)(uintptr_t)pg;   /* set before the jumps are written */
    if (detour("oldmap: clear", write, clear, 5, pg + 128, h_clear) && detour("oldmap: trim", write, trim, 8, pg + 256, h_trim) && detour("oldmap: load step", write, load, 5, pg, h_load)) m_hooked = 1, log(m_on ? "oldmap: on: a travel with another map's place lets go of the old area before the load" : m_dbg ? "oldmap: logging only" : "oldmap: only tells when a load begins");
}
