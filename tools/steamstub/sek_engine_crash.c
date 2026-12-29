/* 2026-12-22: crash_info=1 (test, off by default): what the game's pooled object looked like when it crashed.
 *
 * The crash sekiro.exe+0x26959a5 (our notes): a load job takes one of 6 objects from a global
 * pool (getter / give-back both correct under the pool's lock) and calls its vtable +8, but the object is already freed.
 * The pool does not own the objects: at start-up it copies 6 pointers from another global's array (+0x70). The minidumps
 * hold no heap, so this handler logs, at the fault only, the pool (count, slots, flags, each slot object's first word), the
 * owner's array and whether the two still agree; then the crash goes on as before (EXCEPTION_CONTINUE_SEARCH).
 *
 * Cost: one vectored exception handler, run only when an exception is raised; nothing else (no hook, no thread, no patch).
 * Patterns, not addresses: k_ci_fn = the crashing function's entry (rip disp32 of the pool global at +18, next
 * insn +22; the faulting call *8(rax) at +0x115); k_ci_own = the pool's builder reading the owner global (disp32 at +16, next +20).
 */
#include <windows.h>
#include <stdint.h>
#include "sek_engine.h"

static const short k_ci_fn[45] = { 0x48, 0x89, 0x5C, 0x24, 0x08, 0x48, 0x89, 0x74, 0x24, 0x10, 0x57, 0x48, 0x83, 0xEC, 0x40,
    0x48, 0x8B, 0x35, -1, -1, -1, -1, 0x48, 0x8B, 0xFA, 0x48, 0x8B, 0xD9, 0x48, 0x85, 0xF6, 0x0F, 0x84, -1, -1, -1, -1,
    0x48, 0x8B, 0x89, 0x30, 0x01, 0x00, 0x00 };
static const short k_ci_own[27] = { 0x48, 0x8B, 0xF1, 0x83, 0x79, 0x70, 0x00, 0x0F, 0x84, -1, -1, -1, -1, 0x48, 0x8B, 0x3D,
    -1, -1, -1, -1, 0x33, 0xDB, 0x48, 0x85, 0xFF, 0x75, -1 };
#define CI_LEN(p) ((int)(sizeof(p) / sizeof((p)[0])))

static const struct sek_host *c_host;
static unsigned char *c_fn, *c_base;
static uint64_t *c_pool_g, *c_own_g;
static volatile LONG c_done;

static char *c_cat(char *d, const char *s) { while (*s) *d++ = *s++; *d = 0; return d; }
static char *c_hex(char *d, uint64_t v) { char t[17]; int n = 0; do { t[n++] = "0123456789abcdef"[v & 15]; v >>= 4; } while (v); *d++ = '0'; *d++ = 'x'; while (n) *d++ = t[--n]; *d = 0; return d; }
static char *c_dec(char *d, int64_t v) { char t[24]; int n = 0; if (v < 0) { *d++ = '-'; v = -v; } do { t[n++] = (char)('0' + v % 10); v /= 10; } while (v); while (n) *d++ = t[--n]; *d = 0; return d; }

static int c_ok(const void *p, size_t n)   /* readable without faulting again */
{
    MEMORY_BASIC_INFORMATION m;
    if ((uintptr_t)p < 0x10000 || !VirtualQuery(p, &m, sizeof m) || m.State != MEM_COMMIT) return 0;
    if (m.Protect & (PAGE_NOACCESS | PAGE_GUARD)) return 0;
    return (uintptr_t)p + n <= (uintptr_t)m.BaseAddress + m.RegionSize;
}
static uint64_t c_q(uint64_t a, int *ok) { if (!c_ok((void *)a, 8)) { *ok = 0; return 0; } *ok = 1; return *(uint64_t *)a; }
static char *c_word(char *d, uint64_t a)   /* "<value>" or "?" ; values inside the exe as exe+off */
{
    int ok; uint64_t v = c_q(a, &ok);
    if (!ok) return c_cat(d, "?");
    if (c_base && v >= (uint64_t)c_base && v < (uint64_t)c_base + 0x5000000) { d = c_cat(d, "exe+"); return c_hex(d, v - (uint64_t)c_base); }
    return c_hex(d, v);
}

static LONG CALLBACK c_veh(EXCEPTION_POINTERS *e)
{
    unsigned char *at = (unsigned char *)e->ExceptionRecord->ExceptionAddress;
    if (e->ExceptionRecord->ExceptionCode != EXCEPTION_ACCESS_VIOLATION || at < c_fn || at >= c_fn + 0x200) return EXCEPTION_CONTINUE_SEARCH;
    if (InterlockedExchange(&c_done, 1)) return EXCEPTION_CONTINUE_SEARCH;
    char l[512], *d; int ok, i; CONTEXT *x = e->ContextRecord;
    uint64_t pool = c_q((uint64_t)c_pool_g, &ok), own = c_q((uint64_t)c_own_g, &ok), cnt, objs, fl, oa = 0;
    d = c_cat(l, "engine: crash_info: fault at fn+"); d = c_hex(d, (uint64_t)(at - c_fn)); d = c_cat(d, " thread ");
    d = c_dec(d, GetCurrentThreadId()); d = c_cat(d, " task(rbx) "); d = c_hex(d, x->Rbx); d = c_cat(d, " +0x138 ");
    d = c_word(d, x->Rbx + 0x138); d = c_cat(d, " pool "); d = c_hex(d, pool); d = c_cat(d, " owner "); d = c_hex(d, own); c_host->log(l);
    if (!pool) return EXCEPTION_CONTINUE_SEARCH;
    cnt = c_q(pool + 8, &ok) & 0xffffffff; objs = c_q(pool + 0x28, &ok); fl = c_q(pool + 0x48, &ok);
    if (own) oa = c_q(own + 0x70, &ok);
    d = c_cat(l, "engine: crash_info: pool count "); d = c_dec(d, (int64_t)cnt); d = c_cat(d, " objs "); d = c_hex(d, objs);
    d = c_cat(d, " flags "); d = c_hex(d, fl); d = c_cat(d, " owner+0x70 "); d = c_hex(d, oa); c_host->log(l);
    for (i = 0; i < 8 && objs; i++) {
        uint64_t o = c_q(objs + 8 * i, &ok), w = oa ? c_q(oa + 8 * i, &ok) : 0;
        d = c_cat(l, "engine: crash_info: slot "); d = c_dec(d, i); d = c_cat(d, " obj "); d = c_hex(d, o);
        d = c_cat(d, " flag "); d = fl ? c_word(d, fl + 4 * i) : c_cat(d, "-"); d = c_cat(d, " vtbl "); d = o ? c_word(d, o) : c_cat(d, "-");
        d = c_cat(d, " | owner "); d = c_hex(d, w); d = c_cat(d, " vtbl "); d = w ? c_word(d, w) : c_cat(d, "-");
        d = c_cat(d, o == w ? " same" : " DIFFERENT"); c_host->log(l);
    }
    return EXCEPTION_CONTINUE_SEARCH;
}

void sek_crash_install(const struct sek_host *host, int on)
{
    if (!on) return;
    c_host = host; c_base = (unsigned char *)GetModuleHandleA(NULL);
    unsigned char *f = host->find("engine: crash_info fn", k_ci_fn, CI_LEN(k_ci_fn)), *o = host->find("engine: crash_info owner", k_ci_own, CI_LEN(k_ci_own));
    if (!f || !o) { host->log("engine: crash_info: pattern missing: off"); return; }
    c_fn = f; c_pool_g = (uint64_t *)(f + 22 + *(int32_t *)(f + 18)); c_own_g = (uint64_t *)(o + 20 + *(int32_t *)(o + 16));
    if (!AddVectoredExceptionHandler(1, c_veh)) { host->log("engine: crash_info: no handler: off"); return; }
    char l[160], *d = c_cat(l, "engine: crash_info: on (fn exe+"); d = c_hex(d, (uint64_t)(f - c_base)); d = c_cat(d, ", pool global exe+");
    d = c_hex(d, (uint64_t)((unsigned char *)c_pool_g - c_base)); d = c_cat(d, ", owner global exe+"); d = c_hex(d, (uint64_t)((unsigned char *)c_own_g - c_base));
    c_cat(d, ")"); host->log(l);
}
