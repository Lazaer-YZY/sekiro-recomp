/*
 * which memory do the draw phases (88-102) and the next frame's update phases (0-87) share? PC measurement for the design study
 * our notes. TEST BUILDS ONLY (tools/pc/main_rwmap_build.sh); without SEK_RWMAP this file is empty.
 *
 * Reads only: no page is protected, nothing of the game is changed. Written pages: Windows' write watch (every VirtualAlloc call through kernel32 gets MEM_WRITE_WATCH, hooked in DllMain);
 * the exe's .data by comparing copies. Touched pages (read or written): the working set is emptied when a window starts, and the pages that are back at its end were touched.
 * One frame every rw_every seconds is measured; the frame before and after it are slow. Windows: D1 = phases 88-97, D2 = 98-102, U = the next frame's 0-87 in six groups
 * (0-23, 24-35, 36-53, 54-68, 69-76, 77-87; the time between two schedules counts to the first). Other threads' memory traffic is in the same windows: too much rather than too little.
 *
 * [engine] rw_every=N (seconds, 0 = off), rw_out=<file>: one record a measured frame: "RWMP", u32 pages, then per page u64 address, u16 flags, u16 groups, u32 0, u64 changed 64-byte lines,
 * 4096 bytes as they were before the update phases. Flags: 1 touched in D1, 2 touched in D2 outside the recording step, 32 touched in the recording step (GXSgCompositeScene v12, rva 0x1fb470: drawing lists from the collected scene), 4 written in D1-D2, 8 touched in U, 16 written in U. Read it with tools/analysis/main_rwmap.py.
 */
#ifdef SEK_RWMAP
#include <windows.h>
#include <psapi.h>
#include <stdint.h>
#define MAXR 65536
#define MAXP (24u << 20)   /* pages tracked: 96 GB of address space */
#define KEEP 120000u       /* pages of the draw windows kept for comparing */
typedef LPVOID (WINAPI *va_fn)(LPVOID, SIZE_T, DWORD, DWORD);
typedef BOOL (WINAPI *vf_fn)(LPVOID, SIZE_T, DWORD);
static va_fn o_va; static vf_fn o_vf;
static struct { char *b; SIZE_T n; uint32_t off; int ww; } R[MAXR]; static volatile LONG rn; static uint32_t r_pages; static SRWLOCK r_l = SRWLOCK_INIT;
static unsigned char *F, *G; static volatile LONG r_fail, r_over;
static void (*r_log)(const char *); static char r_out[MAX_PATH]; static int r_every; static ULONGLONG r_next; static int r_s, r_prev = -1, r_n;
static char *d_b, *d_c1, *d_c2; static SIZE_T d_n; static int d_i = -1;
static void **W; static char *K; static uint32_t *KI; static uint64_t *KM; static uint32_t kn;

/* kernel32's own forward of a call to kernelbase: "jmp [slot]" (48 FF 25 rel32). The exe's import table is no place for a hook this early: the exe's own loader fills it again later. */
static uint64_t *slot(const char *name)
{
    unsigned char *f = (unsigned char *)GetProcAddress(GetModuleHandleA("kernel32.dll"), name);
    if (!f || f[0] != 0x48 || f[1] != 0xFF || f[2] != 0x25) return NULL;
    return (uint64_t *)(f + 7 + *(int32_t *)(f + 3));
}
static int add(char *b, SIZE_T n, int ww)
{
    LONG i; uint32_t p = (uint32_t)((n + 4095) >> 12); AcquireSRWLockExclusive(&r_l);
    for (i = 0; i < rn && R[i].b; i++) ;
    if (i >= MAXR || r_pages + p > MAXP) { ReleaseSRWLockExclusive(&r_l); InterlockedIncrement(&r_over); return -1; }
    R[i].n = n; R[i].off = r_pages; R[i].ww = ww; r_pages += p; R[i].b = b; if (i >= rn) rn = i + 1; ReleaseSRWLockExclusive(&r_l); return (int)i;
}
static LPVOID WINAPI h_va(LPVOID a, SIZE_T n, DWORD t, DWORD pr)
{
    /* the game's heaps: MEM_COMMIT | MEM_TOP_DOWN with no address, which reserves too */
    if (((t & MEM_RESERVE) || (!a && (t & MEM_COMMIT))) && !(t & (MEM_LARGE_PAGES | MEM_PHYSICAL | MEM_RESET))) {
        LPVOID r = o_va(a, n, t | MEM_RESERVE | MEM_WRITE_WATCH, pr);
        if (r) { MEMORY_BASIC_INFORMATION m; SIZE_T z = n; if (VirtualQuery(r, &m, sizeof m) && m.AllocationBase == r && m.RegionSize > z) z = m.RegionSize; add((char *)r, z, 1); return r; }
        InterlockedIncrement(&r_fail);
    }
    return o_va(a, n, t, pr);
}
static BOOL WINAPI h_vf(LPVOID a, SIZE_T n, DWORD t)
{
    if (t & MEM_RELEASE) { LONG i; AcquireSRWLockExclusive(&r_l); for (i = 0; i < rn; i++) if (R[i].b == (char *)a) { R[i].b = NULL; break; } ReleaseSRWLockExclusive(&r_l); }
    return o_vf(a, n, t);
}
static int put_slot(uint64_t *s, void *fn, void *orig)
{
    DWORD o; if (!s || !VirtualProtect(s, 8, PAGE_READWRITE, &o)) return 0;
    *(uint64_t *)orig = *s; *s = (uint64_t)(uintptr_t)fn; VirtualProtect(s, 8, o, &o); return 1;
}
void sek_rw_early(void)   /* DllMain: before the game makes its heaps */
{
    F = (unsigned char *)VirtualAlloc(NULL, MAXP, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE); G = (unsigned char *)VirtualAlloc(NULL, MAXP, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    if (F && G) { put_slot(slot("VirtualFree"), (void *)h_vf, &o_vf); put_slot(slot("VirtualAlloc"), (void *)h_va, &o_va); }
}
static DWORD r_tid; static uint32_t r_rec;
static void cpy(char *d, const char *s, SIZE_T n) { n /= 8; __asm__ volatile("rep movsq" : "+D"(d), "+S"(s), "+c"(n) : : "memory"); }
static char *dec(char *p, uint64_t v) { char t[24]; int n = 0; do { t[n++] = (char)('0' + v % 10); v /= 10; } while (v); while (n) *p++ = t[--n]; *p = 0; return p; }
static char *cat(char *p, const char *s) { while (*s) *p++ = *s++; *p = 0; return p; }

static void rec_install(void);
void sek_rw_init(const char *ini, void (*log)(const char *))
{
    char b[200], *p; IMAGE_NT_HEADERS64 *nt; IMAGE_SECTION_HEADER *sh; char *m = (char *)GetModuleHandleA(NULL); int i;
    r_log = log; r_every = (int)GetPrivateProfileIntA("engine", "rw_every", 0, ini); GetPrivateProfileStringA("engine", "rw_out", "", r_out, sizeof r_out, ini);
    if (r_every <= 0 || !r_out[0]) return;
    if (!o_va) { log("engine: rwmap: VirtualAlloc not hooked: off"); r_every = 0; return; }
    nt = (IMAGE_NT_HEADERS64 *)(m + ((IMAGE_DOS_HEADER *)m)->e_lfanew); sh = IMAGE_FIRST_SECTION(nt);
    for (i = 0; i < nt->FileHeader.NumberOfSections; i++) if (*(uint64_t *)sh[i].Name == 0x617461642eull) { d_b = m + sh[i].VirtualAddress; d_n = (sh[i].Misc.VirtualSize + 4095) & ~(SIZE_T)4095; }
    W = (void **)o_va(NULL, 8u << 21, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE); K = (char *)o_va(NULL, (SIZE_T)KEEP << 12, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    KI = (uint32_t *)o_va(NULL, KEEP * 16, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE); KM = (uint64_t *)(KI + KEEP * 2);
    if (d_b) { d_c1 = (char *)o_va(NULL, d_n * 2, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE); d_c2 = d_c1 + d_n; d_i = add(d_b, d_n, 0); }
    if (!W || !K || !KI || !d_c1 || d_i < 0) { log("engine: rwmap: no memory: off"); r_every = 0; return; }
    rec_install();
    r_next = GetTickCount64() + 60000;   /* past the title */
    p = cat(b, "engine: rwmap: on: regions "); p = dec(p, (uint64_t)rn); p = cat(p, ", MB "); p = dec(p, r_pages >> 8); p = cat(p, ", without write watch "); p = dec(p, (uint64_t)r_fail); log(b);
}
/* pages written since the last call -> F |= f, G |= g */
static void written(unsigned char f, unsigned char g)
{
    LONG i; SIZE_T k, j;
    for (i = 0; i < rn; i++) {
        char *b = R[i].b; if (!b) continue;
        if (R[i].ww) { ULONG_PTR n = 1u << 21; DWORD gr; if (GetWriteWatch(WRITE_WATCH_FLAG_RESET, b, R[i].n, W, &n, &gr)) continue;
            for (k = 0; k < n; k++) { uint32_t q = R[i].off + (uint32_t)(((char *)W[k] - b) >> 12); F[q] |= f; G[q] |= g; } }
        else for (k = 0; k < R[i].n; k += 4096) { const uint64_t *x = (uint64_t *)(b + k), *y = (uint64_t *)(d_c2 + k); for (j = 0; j < 512; j++) if (x[j] != y[j]) { F[R[i].off + (k >> 12)] |= f; G[R[i].off + (k >> 12)] |= g; cpy(d_c2 + k, b + k, 4096); break; } }
    }
}
static void fresh(void) { K32EmptyWorkingSet(GetCurrentProcess()); }
static void touched(unsigned char f)
{
    static PSAPI_WORKING_SET_EX_INFORMATION q[4096]; LONG i; SIZE_T k; int n, j;
    for (i = 0; i < rn; i++) {
        char *b = R[i].b, *a, *e; MEMORY_BASIC_INFORMATION m; if (!b) continue;
        for (a = b, e = b + R[i].n; a < e; a = (char *)m.BaseAddress + m.RegionSize) {
            char *z; if (!VirtualQuery(a, &m, sizeof m)) break; if (m.State != MEM_COMMIT) continue; z = (char *)m.BaseAddress + m.RegionSize; if (z > e) z = e;
            for (; a < z; a += (SIZE_T)n << 12) {
                n = (int)((z - a + 4095) >> 12); if (n > 4096) n = 4096; for (j = 0; j < n; j++) q[j].VirtualAddress = a + ((SIZE_T)j << 12);
                if (!K32QueryWorkingSetEx(GetCurrentProcess(), q, (DWORD)(n * sizeof q[0]))) continue;
                for (j = 0, k = R[i].off + ((a - b) >> 12); j < n; j++) if (q[j].VirtualAttributes.Valid) F[k + j] |= f;
            }
        }
    }
}
static int readable(const char *a) { MEMORY_BASIC_INFORMATION m; return VirtualQuery(a, &m, sizeof m) && m.State == MEM_COMMIT && !(m.Protect & (PAGE_NOACCESS | PAGE_GUARD)); }
static void keep(void)   /* the draw windows' pages as they are now */
{
    LONG i; uint32_t j; kn = 0;
    for (i = 0; i < rn; i++) if (R[i].b) for (j = 0; j < (uint32_t)((R[i].n + 4095) >> 12); j++) if ((F[R[i].off + j] & 39) && kn < KEEP) { char *a = R[i].b + ((SIZE_T)j << 12); if (!readable(a)) continue; cpy(K + ((SIZE_T)kn << 12), a, 4096); KI[kn * 2] = (uint32_t)i; KI[kn * 2 + 1] = j; kn++; }
}
static void save(void)
{
    HANDLE h; DWORD w; uint32_t i, c[7] = { 0 }, n = 0, tot = 0; char b[260], *p; LONG r;
    for (i = 0; i < r_pages; i++) if (F[i]) { unsigned f = F[i]; c[0] += f & 1; c[1] += f >> 1 & 1; c[2] += f >> 2 & 1; c[3] += f >> 3 & 1; c[4] += f >> 4 & 1; c[5] += (f & 39) && (f & 16); c[6] += (f & 4) && (f & 8); }
    for (i = 0; i < kn; i++) {   /* which lines of the page did the update phases change? */
        char *b0 = R[KI[i * 2]].b; uint32_t q = R[KI[i * 2]].off + KI[i * 2 + 1]; const uint64_t *x, *y = (uint64_t *)(K + ((SIZE_T)i << 12)); int l; KM[i] = 0; if (!b0 || !(F[q] & 16)) continue;
        x = (uint64_t *)(b0 + ((SIZE_T)KI[i * 2 + 1] << 12)); if (!readable((const char *)x)) continue;
        for (l = 0; l < 512; l++) if (x[l] != y[l]) KM[i] |= 1ull << (l >> 3);
    }
    for (i = 0; i < kn; i++) { unsigned f = F[R[KI[i * 2]].off + KI[i * 2 + 1]]; tot += (f & 16) || ((f & 4) && (f & 8)); }
    h = CreateFileA(r_out, FILE_APPEND_DATA, FILE_SHARE_READ, NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h != INVALID_HANDLE_VALUE) { WriteFile(h, "RWMP", 4, &w, NULL); WriteFile(h, &tot, 4, &w, NULL);
        for (i = 0; i < kn; i++) { uint32_t q = R[KI[i * 2]].off + KI[i * 2 + 1]; unsigned f = F[q]; struct { uint64_t a; uint16_t f, g; uint32_t z; uint64_t m; } e; if (!((f & 16) || ((f & 4) && (f & 8)))) continue;
            e.a = (uint64_t)(uintptr_t)(R[KI[i * 2]].b + ((SIZE_T)KI[i * 2 + 1] << 12)); e.f = (uint16_t)f; e.g = G[q]; e.z = 0; e.m = KM[i]; WriteFile(h, &e, sizeof e, &w, NULL); WriteFile(h, K + ((SIZE_T)i << 12), 4096, &w, NULL); n++; }
        CloseHandle(h); }
    p = cat(b, "engine: rwmap: frame "); p = dec(p, (uint64_t)++r_n); p = cat(p, ": pages touched D1 "); p = dec(p, c[0]); p = cat(p, ", D2 "); p = dec(p, c[1]); p = cat(p, ", written D "); p = dec(p, c[2]); p = cat(p, " | touched U "); p = dec(p, c[3]);
    p = cat(p, ", written U "); p = dec(p, c[4]); p = cat(p, " | D touches, U writes "); p = dec(p, c[5]); p = cat(p, " | D writes, U touches "); p = dec(p, c[6]); p = cat(p, " | kept "); p = dec(p, kn); p = cat(p, ", recording steps "); p = dec(p, r_rec); r_rec = 0; p = cat(p, ", saved "); p = dec(p, n); p = cat(p, ", over "); p = dec(p, (uint64_t)r_over); r_log(b);
    for (i = 0; i < r_pages; i++) F[i] = G[i] = 0; (void)r;
}
/* the recording step, on main, several times a frame: what it touches is kept apart from the rest of the draw phases */
void *sek_rw_detour(const short *pat, int n, int len, const void *fn);
typedef uint64_t (__fastcall *rec_fn)(void *, void *, void *, void *); static rec_fn o_rec;
static uint64_t __fastcall h_rec(void *a, void *b, void *c, void *d)
{
    uint64_t v; int m = r_s == 2 && GetCurrentThreadId() == r_tid;
    if (m) { touched(2); written(4, 0); fresh(); r_rec++; }
    v = o_rec(a, b, c, d);
    if (m) { touched(32); written(4, 0); fresh(); }
    return v;
}
static void rec_install(void)   /* sub rsp,38h; mov rax,[rcx+0F8h] (11 bytes, moved) ... */
{
    static const short p[33] = { 0x48,0x83,0xEC,0x38,0x48,0x8B,0x81,0xF8,0,0,0,0x48,0x8B,0x89,0xF0,0,0,0,0x44,0x88,0x4C,0x24,0x28,0x4D,0x8B,0x08,0x48,0x89,0x44,0x24,0x20,0xE8 };
    o_rec = (rec_fn)sek_rw_detour(p, 32, 11, (const void *)h_rec); r_log(o_rec ? "engine: rwmap: the recording step is kept apart" : "engine: rwmap: the recording step not found: all of D2 together");
}
static int grp(int p) { return p < 24 ? 0 : p < 36 ? 1 : p < 54 ? 2 : p < 69 ? 3 : p < 77 ? 4 : 5; }
void sek_rw_phase(int p)   /* main enters phase p; -1: every lane has left the schedule */
{
    if (!r_every) return;
    r_tid = GetCurrentThreadId();
    if (r_s == 0) { if (p < 88 || r_prev >= 88 || GetTickCount64() < r_next) { r_prev = p; return; } cpy(d_c2, d_b, d_n); written(0, 0); fresh(); r_s = 1; }
    else if (r_s == 1 && p >= 98) { touched(1); written(4, 0); fresh(); r_s = 2; }
    else if (r_s == 2 && p < 0) { touched(2); written(4, 0); keep(); written(0, 0); cpy(d_c2, d_b, d_n); fresh(); r_s = 3; }
    else if (r_s == 3 && p >= 0) {
        if (p >= 88) { written(16, (unsigned char)(1 << grp(r_prev < 0 ? 0 : r_prev))); touched(8); save(); r_s = 0; r_next = GetTickCount64() + (ULONGLONG)r_every * 1000; }
        else if (r_prev >= 0 && grp(p) != grp(r_prev)) written(16, (unsigned char)(1 << grp(r_prev)));
    }
    r_prev = p;
}
#endif
