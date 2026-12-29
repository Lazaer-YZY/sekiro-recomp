/* 2026-12-24: low_mist=0 leaves the maps' ambient mist out (our notes, "Low mist").
 *
 * The rule is a placement in the map file: an SFX region (MSB, POINT_PARAM_ST, type 5) whose effect is one of the nine haze
 * and valley fog effects below (the designers' labels: moya, kiri) and that has no entity ID. Without an entity ID no event
 * script can switch it, so it is scenery only: 551 placements in the nine maps. The seven with an entity ID (m11_01, switched
 * by its events) stay, and so does mist that cutscenes start. Fire, smoke, poison, sulphur, spray, snow, the bosses' fog and
 * the cloud sea are other effects.
 * The game unpacks a map file with OodleLZ_Decompress (hooked by its name in the exe's import table), as blocks of 256 KB that
 * do not depend on each other, one after the other into one buffer. After the last block (shorter than 256 KB) those placements get
 * effect 0, as one placement of the game's own has (m17_00, a water drip). Only the unpacked copy in memory changes: no game
 * file, no game code. A file that does not look exactly as expected is left alone. Default 1: nothing is hooked.
 * Takes effect at the next load of a map.
 */
#include <windows.h>
#include <stdint.h>
#include "sek_engine.h"

typedef int64_t (WINAPI *mz_fn)(uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t,
                                uint64_t, uint64_t, uint64_t, uint64_t);
static mz_fn m_orig;
static const struct sek_host *m_host;
static const uint32_t MIST[] = { 839520, 839521, 839540, 839541, 839547, 839580, 839581, 839582, 839583 };

static uint32_t rd(const unsigned char *p) { return *(const uint32_t *)p; }
static char *m_dec(char *d, uint64_t v) { char t[24]; int n = 0; do { t[n++] = (char)('0' + v % 10); v /= 10; } while (v); while (n) *d++ = t[--n]; *d = 0; return d; }
static char *m_cat(char *d, const char *s) { while (*s) *d++ = *s++; *d = 0; return d; }

#define M_MAX (64u << 20)

static uint64_t rq(const unsigned char *p) { return *(const uint64_t *)p; }

/* MSB: params chained from 0x10: i32, i32 count, i64 name, i64 entry[count] (the last one is the next param, 0 at the end). A region:
 * +0x00 i64 name, +0x08 i32 type (5 = SFX), +0x50 i64 -> { i32 part, i32 entity ID }, +0x58 i64 -> { i32 effect, .. } from the entry */
static int msb_mist(unsigned char *b, uint64_t n, int *kept)
{
    static const char NAME[] = "POINT_PARAM_ST";
    uint64_t o = 0x10; int out = 0, hops = 0; *kept = 0;
    while (o) {
        uint32_t c, i; uint64_t nm; unsigned k;
        if (++hops > 16 || (o & 7) || o + 16 > n) return -1;
        c = rd(b + o + 4); nm = rq(b + o + 8);
        if (!c || c > 100000 || o + 16 + 8ull * c > n || nm + 2 * sizeof NAME > n) return -1;
        for (k = 0; k < sizeof NAME; k++) if (*(const uint16_t *)(b + nm + 2 * k) != (uint8_t)NAME[k]) break;
        if (k == sizeof NAME) for (i = 0; i + 1 < c; i++) {
            uint64_t e = rq(b + o + 16 + 8ull * i), pe, pf; uint32_t *fx; unsigned m;
            if ((e & 7) || e + 0x60 > n) return -1;
            if (rd(b + e + 8) != 5) continue;
            pe = rq(b + e + 0x50); pf = rq(b + e + 0x58);
            if (pe < 0x60 || pf < 0x60 || pe > 0x1000 || pf > 0x1000 || (pe & 3) || (pf & 3) || e + pe + 8 > n || e + pf + 8 > n) return -1;
            fx = (uint32_t *)(b + e + pf);
            for (m = 0; m < sizeof MIST / sizeof *MIST; m++) if (*fx == MIST[m]) {
                if (*(const int32_t *)(b + e + pe + 4) > 0) ++*kept; else { *fx = 0; out++; }
                break;
            }
        }
        o = rq(b + o + 16 + 8ull * (c - 1));
    }
    return out;
}

#define M_BLOCK 0x40000
static struct { uint64_t base, next; } m_run[8];   /* map files being unpacked: start, where the next block goes */
static volatile LONG m_lock; static unsigned m_turn;

/* a block went to [at, at + n): returns the start of the map file it completes, or 0 */
static uint64_t m_block(uint64_t at, uint64_t n)
{
    uint64_t base = 0; int i, k = -1;
    while (InterlockedExchange(&m_lock, 1)) YieldProcessor();
    for (i = 0; i < 8; i++) {
        if (m_run[i].base && m_run[i].next == at) k = i;
        else if (m_run[i].base && at < m_run[i].next && at + n > m_run[i].base) m_run[i].base = 0;   /* its buffer is in use for something else */
    }
    if (n >= 0x100 && !(at & 7) && rd((unsigned char *)at) == 0x2042534Du /* "MSB " */ && rd((unsigned char *)at + 4) == 1 && rd((unsigned char *)at + 8) == 0x10) {
        if (k < 0) { k = 0; while (k < 8 && m_run[k].base) k++; if (k == 8) k = (int)(m_turn++ & 7); }
        m_run[k].base = m_run[k].next = at;
    }
    if (k >= 0) {
        m_run[k].next += n;
        if (m_run[k].next - m_run[k].base > M_MAX) m_run[k].base = 0;
        else if (n < M_BLOCK) { base = m_run[k].base; m_run[k].base = 0; }
    }
    InterlockedExchange(&m_lock, 0);
    return base;
}

static int64_t WINAPI m_hook(uint64_t a1, uint64_t a2, uint64_t a3, uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7, uint64_t a8,
                             uint64_t a9, uint64_t a10, uint64_t a11, uint64_t a12, uint64_t a13, uint64_t a14)
{
    int64_t r = m_orig(a1, a2, a3, a4, a5, a6, a7, a8, a9, a10, a11, a12, a13, a14);
    char l[200], *p; int kept, x; uint64_t b, n;
    if (!a3 || r <= 0 || (uint64_t)r != a4 || !(b = m_block(a3, (uint64_t)r))) return r;
    n = a3 + (uint64_t)r - b; x = msb_mist((unsigned char *)b, n, &kept);
    p = m_dec(m_cat(l, "engine: low_mist: map file of "), n);
    if (x < 0) m_cat(p, " bytes not as expected: reading stopped there");
    else { p = m_dec(m_cat(p, " bytes: mist placements left out "), (uint64_t)x); p = m_dec(m_cat(p, ", kept for events "), (uint64_t)kept); }
    if (m_host->log) m_host->log(l);
    return r;
}

static uint64_t *m_slot(const char *dll, const char *name)
{
    unsigned char *base = (unsigned char *)GetModuleHandleA(NULL);
    IMAGE_NT_HEADERS64 *nt; IMAGE_IMPORT_DESCRIPTOR *id; DWORD at;
    if (!base) return NULL;
    nt = (IMAGE_NT_HEADERS64 *)(base + ((IMAGE_DOS_HEADER *)base)->e_lfanew);
    if (!(at = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress)) return NULL;
    for (id = (IMAGE_IMPORT_DESCRIPTOR *)(base + at); id->Name; id++) {
        const char *d = (const char *)(base + id->Name), *w = dll; IMAGE_THUNK_DATA64 *nm; uint64_t *sl; int i;
        while (*w && ((*d >= 'A' && *d <= 'Z') ? *d + 32 : *d) == *w) { d++; w++; }
        if (*w) continue;
        nm = (IMAGE_THUNK_DATA64 *)(base + (id->OriginalFirstThunk ? id->OriginalFirstThunk : id->FirstThunk)); sl = (uint64_t *)(base + id->FirstThunk);
        for (i = 0; nm[i].u1.AddressOfData; i++) {
            const char *f, *p = name;
            if (IMAGE_SNAP_BY_ORDINAL64(nm[i].u1.Ordinal)) continue;
            f = (const char *)((IMAGE_IMPORT_BY_NAME *)(base + nm[i].u1.AddressOfData))->Name;
            while (*f && *f == *p) { f++; p++; }
            if (!*f && !*p) return &sl[i];
        }
    }
    return NULL;
}

void sek_mist_install(const struct sek_host *host, int drawn)
{
    uint64_t *s; DWORD old;
    if (drawn) return;
    m_host = host; s = m_slot("oo2core_6_win64", "OodleLZ_Decompress");
    if (!s) { if (host->log) host->log("engine: low_mist: OodleLZ_Decompress is not imported: the mist stays"); return; }
    m_orig = (mz_fn)(void *)*s;
    if (!VirtualProtect(s, 8, PAGE_READWRITE, &old)) return;
    *(void *volatile *)s = (void *)m_hook; VirtualProtect(s, 8, old, &old);
    if (host->log) host->log("engine: low_mist=0: the maps' ambient mist is left out");
}
