/*
 * the game's own thread pins (affinity), built into the Steam stub (x86-64 Windows, no C runtime).
 *
 * The exe pins its loader and worker threads to fixed CPU numbers as on a PC (SetThreadAffinityMask, imported). On a phone CPU
 * numbers are core types: on the Thor (burst_oodle, 2026-12-22, out/logs/burst_oodle_masks.txt) Core.Res.PostPr sits on CPU 3
 * and 4-5, LoadProcess_M1-M3 and three EzWorkPool threads on 0-3 (the little cores 0-2). Wine applies the masks literally
 * (wineserver: sched_setaffinity on the Linux thread). Evidence and the A-B: our notes.
 *
 * steam_stub.ini, [engine] section (all 0 by default: no hook; the cost is two ini reads at load and one at SteamAPI_Init):
 *   aff_log=0     1: log every SetThreadAffinityMask / SetThreadIdealProcessor / SetProcessAffinityMask / SetThreadPriority
 *                 call of the exe (thread, values, the exe's call site), changing nothing. The Windows thread ids join the
 *                 io_log thread census (names, start addresses).
 *   aff_remap=0   1 "widen": a narrow pin the game sets (at most half the CPUs) becomes that mask plus every core faster
 *                 than the slowest type (the mid and big cores); 2 "move": a narrow pin becomes the mid and big cores only;
 *                 3 "widen, mid only": the pin plus the mid cores (not the fastest type, when there are three or more
 *                 types: the prime core costs power). Wide masks (main's "all but one", "all") stay as the
 *                 game sets them. Same for the process mask. The core types are read at run time
 *                 (GetLogicalProcessorInformationEx's EfficiencyClass, else Linux's cpu_capacity, else cpuinfo_max_freq per
 *                 CPU), never a fixed phone layout; one core type only (a PC) = nothing to remap. Never the prime core
 *                 alone: the added set always holds the mid cores.
 *                 Priorities are never changed; ideal processors are only logged. Implies the log.
 *   aff_cpus=0    N (1-64 2026-12-22, test): the game's own CPU-count questions get N: GetSystemInfo (number,
 *                 active mask), GetProcessAffinityMask (both masks 0..N-1), GetLogicalProcessorInformation (N cores, one
 *                 package, the real caches over all N). Wine and the thread masks stay as they are (WINE_CPU_TOPOLOGY confines
 *                 every thread: a closed route). A pin the game then makes to CPUs that the process does not have (more
 *                 CPUs than Wine saw at launch, a parked core) is not passed on: the thread keeps its mask (unpinned), and
 *                 SetThreadIdealProcessor / SetProcessAffinityMask to such CPUs are skipped; partly missing masks keep the
 *                 CPUs that exist. Why: Wine fixes the count at launch from the cores online then (6-8 on the Thor). Implies the log.
 *                 Never more than Wine saw: N above the process mask's count is lowered to it (logged). The game's CPU i is
 *                 the process's i-th CPU (with 0x5f, game CPU 5 is Linux 6), so narrow pins and ideal processors are moved
 *                 onto real CPUs; a mask that holds all N told CPUs passes through as the game set it.
 *                 The game sizes its pools before SteamAPI_Init (PC 2026-12-22: told 6 or 12 from SteamAPI_Init on, the same 42
 *                 pins and 51 threads), so with aff_cpus (or aff_log=2) the hooks go in when the stub loads (DllMain:
 *                 sek_aff_early; the exe's imports are bound by then, no game code has run); what they see before
 *                 SteamAPI_Init is counted and logged then.
 */
#include <windows.h>
#include <stdint.h>
#include "sek_engine.h"

static const struct sek_host *a_host;
static unsigned char *a_base;
static uint64_t a_size;
static int a_mode, a_lines, a_cpus, a_hooked, a_early;
static DWORD_PTR a_vmask;   /* aff_cpus: the CPUs the game is told about */
static int a_cpus_asked, a_real[64];   /* aff_cpus as set; the game's CPU i -> the process's i-th CPU */
static DWORD_PTR a_fast, a_slow, a_proc, a_top;
static int a_ncpu;
static SRWLOCK a_lock = SRWLOCK_INIT;
static volatile LONG a_calls[8];
#define A_MAX_LINES 400

static char *a_cat(char *d, const char *s) { while (*s) *d++ = *s++; *d = 0; return d; }
static char *a_dec(char *d, uint64_t v) { char t[24]; int n = 0; do { t[n++] = (char)('0' + v % 10); v /= 10; } while (v); while (n) *d++ = t[--n]; *d = 0; return d; }
static char *a_hex(char *d, uint64_t v) { int i, s = 0; *d++ = '0'; *d++ = 'x'; for (i = 60; i >= 0; i -= 4) { int x = (int)(v >> i) & 15; if (x || s || !i) { *d++ = "0123456789abcdef"[x]; s = 1; } } *d = 0; return d; }
static void a_log(const char *s) { if (!a_host || !a_host->log) return; AcquireSRWLockExclusive(&a_lock); a_host->log(s); ReleaseSRWLockExclusive(&a_lock); }
static uint64_t a_rva(void *p) { unsigned char *q = (unsigned char *)p; return (q >= a_base && q < a_base + a_size) ? (uint64_t)(q - a_base) : 0; }

/* ---- import slots (as in sek_engine_stutter.c) ---- */
static int a_dll_is(const char *dn, const char *dll)
{
    while (*dll) { char c = *dn++; if (c >= 'A' && c <= 'Z') c += 32; if (c != *dll++) return 0; }
    return !*dn || *dn == '.';
}
static uint64_t *a_slot(const char *dll, const char *name)
{
    IMAGE_NT_HEADERS64 *nt = (IMAGE_NT_HEADERS64 *)(a_base + ((IMAGE_DOS_HEADER *)a_base)->e_lfanew);
    IMAGE_DATA_DIRECTORY dd = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    IMAGE_IMPORT_DESCRIPTOR *id;
    if (!dd.VirtualAddress) return NULL;
    for (id = (IMAGE_IMPORT_DESCRIPTOR *)(a_base + dd.VirtualAddress); id->Name; id++) {
        IMAGE_THUNK_DATA64 *names; uint64_t *slots; int n;
        if (!a_dll_is((const char *)(a_base + id->Name), dll)) continue;
        names = (IMAGE_THUNK_DATA64 *)(a_base + (id->OriginalFirstThunk ? id->OriginalFirstThunk : id->FirstThunk));
        slots = (uint64_t *)(a_base + id->FirstThunk);
        for (n = 0; names[n].u1.AddressOfData; n++) {
            const char *fn, *p = name;
            if (IMAGE_SNAP_BY_ORDINAL64(names[n].u1.Ordinal)) continue;
            fn = (const char *)((IMAGE_IMPORT_BY_NAME *)(a_base + names[n].u1.AddressOfData))->Name;
            while (*fn && *fn == *p) { fn++; p++; }
            if (!*fn && !*p) return &slots[n];
        }
    }
    return NULL;
}
static int a_put(uint64_t *at, void *v)
{
    DWORD old;
    if (!VirtualProtect(at, 8, PAGE_READWRITE, &old)) return 0;
    *(void *volatile *)at = v;
    VirtualProtect(at, 8, old, &old);
    return 1;
}

/* ---- the core layout ---- */
static DWORD a_read_sys(int cpu, const char *leaf)   /* a number from /sys/devices/system/cpu/cpuN/<leaf> through Wine's unix path, 0 if not there (a PC) */
{
    static const char *const roots[] = { "\\\\?\\unix\\sys\\devices\\system\\cpu\\cpu", "Z:\\sys\\devices\\system\\cpu\\cpu" };
    char path[96], buf[24], *p; DWORD got = 0, v = 0; int r, k;
    for (r = 0; r < 2; r++) {
        HANDLE f;
        p = a_cat(path, roots[r]); p = a_dec(p, (uint64_t)cpu); *p++ = '\\'; a_cat(p, leaf);
        f = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
        if (f == INVALID_HANDLE_VALUE) continue;
        if (!ReadFile(f, buf, sizeof buf - 1, &got, NULL)) got = 0;
        CloseHandle(f);
        for (k = 0, v = 0; k < (int)got && buf[k] >= '0' && buf[k] <= '9'; k++) v = v * 10 + (DWORD)(buf[k] - '0');
        if (v) return v;
    }
    return 0;
}
/* Wine's CPU i is host CPU host[i]: the identity, or WINE_CPU_TOPOLOGY "<n>:<host>,<host>,..." (Proton) when it is set */
static void a_hostmap(int *host)
{
    char v[256]; DWORD n = GetEnvironmentVariableA("WINE_CPU_TOPOLOGY", v, sizeof v); int i = 0, x = -1; const char *p;
    for (i = 0; i < 64; i++) host[i] = i;
    if (!n || n >= sizeof v) return;
    for (p = v; *p && *p != ':'; p++) ;
    if (!*p) return;
    for (p++, i = 0; ; p++) {
        if (*p >= '0' && *p <= '9') { x = (x < 0 ? 0 : x * 10) + (*p - '0'); continue; }
        if (x >= 0 && i < 64) host[i++] = x;
        x = -1;
        if (!*p) break;
    }
}
/* fills a_fast (every core above the slowest type) and a_slow; logs what it saw. 0: one core type or nothing readable */
static int a_layout(void)
{
    static unsigned char buf[16384];
    DWORD len = sizeof buf, cls[64], frq[64], cap[64], lo, top, n = 0, i; int host[64];
    int src = 0; char l[640], *p;
    for (i = 0; i < 64; i++) cls[i] = frq[i] = cap[i] = 0;
    {   /* 1: EfficiencyClass per core (Windows; Wine fills it from the max frequencies where it can) */
        typedef BOOL (WINAPI *glpi_fn)(LOGICAL_PROCESSOR_RELATIONSHIP, PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX, PDWORD);
        glpi_fn g = (glpi_fn)(void *)GetProcAddress(GetModuleHandleA("kernel32.dll"), "GetLogicalProcessorInformationEx");
        if (g && g(RelationProcessorCore, (PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX)buf, &len)) {
            DWORD off = 0, hi = 0;
            while (off + 8 <= len) {
                SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX *e = (SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX *)(buf + off);
                if (!e->Size) break;
                if (e->Relationship == RelationProcessorCore && e->Processor.GroupCount >= 1 && e->Processor.GroupMask[0].Group == 0)
                    for (i = 0; i < 64; i++) if (e->Processor.GroupMask[0].Mask & ((KAFFINITY)1 << i)) { cls[i] = (DWORD)e->Processor.EfficiencyClass + 1; if (cls[i] > hi) hi = cls[i]; }
                off += e->Size;
            }
            for (i = 0; i < 64; i++) if (cls[i] && cls[i] != hi) { src = 1; break; }   /* more than one class seen */
        }
    }
    a_hostmap(host);
    for (i = 0; i < 64; i++) if (a_proc & ((DWORD_PTR)1 << i)) { n++; frq[i] = a_read_sys(host[i], "cpufreq\\cpuinfo_max_freq"); cap[i] = a_read_sys(host[i], "cpu_capacity"); }
    if (!src) { for (i = 0; i < 64; i++) if (cap[i]) { cls[i] = cap[i]; src = 3; } }
    if (!src) { for (i = 0; i < 64; i++) if (frq[i]) { cls[i] = frq[i]; src = 2; } }
    p = a_cat(l, "engine: aff: "); p = a_dec(p, n); p = a_cat(p, " CPUs (process mask "); p = a_hex(p, a_proc); p = a_cat(p, "), max kHz:");
    for (i = 0; i < 64 && p < l + 300; i++) if (a_proc & ((DWORD_PTR)1 << i)) { *p++ = ' '; p = a_dec(p, frq[i]); }
    p = a_cat(p, "; capacity:");
    for (i = 0; i < 64 && p < l + 420; i++) if (a_proc & ((DWORD_PTR)1 << i)) { *p++ = ' '; p = a_dec(p, cap[i]); }
    if (GetEnvironmentVariableA("WINE_CPU_TOPOLOGY", NULL, 0)) { p = a_cat(p, "; host CPUs:"); for (i = 0; i < 64 && p < l + 470; i++) if (a_proc & ((DWORD_PTR)1 << i)) { *p++ = ' '; p = a_dec(p, (uint64_t)host[i]); } }
    p = a_cat(p, src == 1 ? "; core types from EfficiencyClass" : src == 3 ? "; core types from cpu_capacity" : src == 2 ? "; core types from the max frequencies" : "; one core type");
    a_log(l);
    if (!src) return 0;
    lo = 0xffffffffu; top = 0; a_ncpu = (int)n;
    for (i = 0; i < 64; i++) if ((a_proc & ((DWORD_PTR)1 << i)) && cls[i]) { if (cls[i] < lo) lo = cls[i]; if (cls[i] > top) top = cls[i]; }
    a_fast = a_slow = a_top = 0;
    for (i = 0; i < 64; i++) if (a_proc & ((DWORD_PTR)1 << i)) {
        if (cls[i] > lo) a_fast |= (DWORD_PTR)1 << i; else a_slow |= (DWORD_PTR)1 << i;
        if (cls[i] == top && top > lo) a_top |= (DWORD_PTR)1 << i;
    }
    if (a_top == a_fast) a_top = 0;   /* two types only: the fast set is the "mid" set */
    p = a_cat(l, "engine: aff: slowest cores "); p = a_hex(p, a_slow); p = a_cat(p, ", mid + big "); p = a_hex(p, a_fast);
    p = a_cat(p, ", fastest type "); a_hex(p, a_top); a_log(l);
    return a_fast != 0 && a_slow != 0;
}
static DWORD_PTR a_map(DWORD_PTR m)
{
    DWORD_PTR n, x = m & a_proc; int bits = 0;
    if (!a_mode || !a_fast || !m) return m;
    while (x) { bits++; x &= x - 1; }
    if (bits * 2 > a_ncpu) return m;   /* a wide mask (main's "all but one", "all"): as the game sets it */
    n = (a_mode == 2 ? a_fast : a_mode == 3 ? (m | (a_fast & ~a_top)) : (m | a_fast)) & a_proc;
    return n ? n : m;
}

/* ---- hooks ---- */
typedef DWORD_PTR (WINAPI *stam_fn)(HANDLE, DWORD_PTR);
typedef DWORD (WINAPI *stip_fn)(HANDLE, DWORD);
typedef BOOL (WINAPI *spam_fn)(HANDLE, DWORD_PTR);
typedef BOOL (WINAPI *stp_fn)(HANDLE, int);
typedef void (WINAPI *gsi_fn)(LPSYSTEM_INFO);
typedef BOOL (WINAPI *gpam_fn)(HANDLE, PDWORD_PTR, PDWORD_PTR);
typedef BOOL (WINAPI *glpi_fn0)(PSYSTEM_LOGICAL_PROCESSOR_INFORMATION, PDWORD);
static stam_fn o_stam; static stip_fn o_stip; static spam_fn o_spam; static stp_fn o_stp; static gsi_fn o_gsi; static gpam_fn o_gpam; static glpi_fn0 o_glpi;
typedef HRESULT (WINAPI *gtd_fn)(HANDLE, PWSTR *);
static gtd_fn a_gtd;

static int a_take_line(int k)   /* every call up to A_MAX_LINES lines, then every 256th of each kind */
{
    LONG c = InterlockedIncrement(&a_calls[k]);
    if (InterlockedIncrement((volatile LONG *)&a_lines) <= A_MAX_LINES) return 1;
    return (c & 255) == 0;
}
static char *a_thread(char *p, HANDLE h)
{
    DWORD tid = GetThreadId(h); PWSTR w = NULL; int k;
    p = a_cat(p, "tid "); p = a_dec(p, tid);
    if (a_gtd && SUCCEEDED(a_gtd(h, &w)) && w && w[0]) { *p++ = ' '; *p++ = '"'; for (k = 0; w[k] && k < 24; k++) *p++ = (char)(w[k] < 128 ? w[k] : '?'); *p++ = '"'; *p = 0; }
    if (w) LocalFree(w);
    return p;
}
static void a_line(int k, const char *fn, HANDLE h, uint64_t from, uint64_t to, int mapped, uint64_t ret, void *caller)
{
    char l[256], *p;
    p = a_cat(l, "engine: aff: "); p = a_cat(p, fn); *p++ = ' '; p = a_thread(p, h);
    p = a_cat(p, k == 3 ? " priority " : k == 1 ? " cpu " : " mask ");
    if (k == 3) { if ((int)from < 0) { *p++ = '-'; p = a_dec(p, (uint64_t)(-(int64_t)(int)from)); } else p = a_dec(p, from); }
    else if (k == 1) p = a_dec(p, from); else p = a_hex(p, from);
    if (mapped) { p = a_cat(p, " -> "); p = a_hex(p, to); }
    p = a_cat(p, " (returned "); p = a_hex(p, ret); p = a_cat(p, ") from "); p = a_hex(p, a_rva(caller));
    p = a_cat(p, " call "); a_dec(p, (uint64_t)a_calls[k]);
    a_log(l);
}
static DWORD_PTR a_vtr(DWORD_PTR m)   /* aff_cpus: a mask in the game's CPUs -> real CPUs; 0 = none of them */
{
    DWORD_PTR n = 0; int i;
    if (!a_cpus || (m & a_vmask) == a_vmask) return m;   /* all told CPUs (main's wide masks): as the game set it */
    for (i = 0; i < a_cpus; i++) if (m & ((DWORD_PTR)1 << i)) n |= (DWORD_PTR)1 << a_real[i];
    return n;
}
static DWORD_PTR WINAPI h_stam(HANDLE h, DWORD_PTR m)
{
    DWORD_PTR n, r, v = a_vtr(m);
    if (!v) {   /* only CPUs the game was not told about: not passed on, the thread keeps its mask */
        if (a_take_line(0)) a_line(0, "SetThreadAffinityMask (skipped: no such CPU here)", h, m, 0, 0, a_vmask, __builtin_return_address(0));
        return a_vmask;
    }
    n = a_map(v); r = o_stam(h, n);
    if (a_take_line(0)) a_line(0, "SetThreadAffinityMask", h, m, n, n != m, r, __builtin_return_address(0));
    return r;
}
static DWORD WINAPI h_stip(HANDLE h, DWORD cpu)
{
    DWORD r, c = cpu;
    if (a_cpus && cpu != MAXIMUM_PROCESSORS) {
        if (cpu >= (DWORD)a_cpus) {
            if (a_take_line(1)) a_line(1, "SetThreadIdealProcessor (skipped: no such CPU here)", h, cpu, cpu, 0, 0, __builtin_return_address(0));
            return 0;
        }
        c = (DWORD)a_real[cpu];
    }
    r = o_stip(h, c);
    if (a_take_line(1)) a_line(1, "SetThreadIdealProcessor", h, cpu, c, c != cpu, r, __builtin_return_address(0));
    return r;
}
static BOOL WINAPI h_spam(HANDLE h, DWORD_PTR m)
{
    DWORD_PTR n = a_map(a_vtr(m)); BOOL r; char l[160], *p;
    if (a_cpus && !n) { if (a_take_line(2)) a_log("engine: aff: SetProcessAffinityMask skipped: no such CPU here"); return TRUE; }
    r = o_spam(h, n);
    if (!a_take_line(2)) return r;
    p = a_cat(l, "engine: aff: SetProcessAffinityMask mask "); p = a_hex(p, m);
    if (n != m) { p = a_cat(p, " -> "); p = a_hex(p, n); }
    p = a_cat(p, r ? " ok" : " failed"); p = a_cat(p, " from "); a_hex(p, a_rva(__builtin_return_address(0)));
    a_log(l);
    return r;
}
static BOOL WINAPI h_stp(HANDLE h, int pri)
{
    BOOL r = o_stp(h, pri);
    if (a_take_line(3)) a_line(3, "SetThreadPriority", h, (uint64_t)(int64_t)pri, 0, 0, (uint64_t)r, __builtin_return_address(0));
    return r;
}

/* ---- aff_cpus: the game's CPU-count questions ---- */
static void a_qline(int k, const char *what, uint64_t real, uint64_t told, void *caller)
{
    char l[200], *p;
    if (!a_take_line(k)) return;
    p = a_cat(l, "engine: aff: "); p = a_cat(p, what); p = a_cat(p, " "); p = a_hex(p, real);
    if (told != real) { p = a_cat(p, " -> told "); p = a_hex(p, told); }
    p = a_cat(p, " from "); p = a_hex(p, a_rva(caller)); p = a_cat(p, " call "); a_dec(p, (uint64_t)a_calls[k]);
    a_log(l);
}
static void WINAPI h_gsi(LPSYSTEM_INFO si)
{
    DWORD n0;
    o_gsi(si);
    n0 = si->dwNumberOfProcessors;
    if (a_cpus) { si->dwNumberOfProcessors = (DWORD)a_cpus; si->dwActiveProcessorMask = a_vmask; }
    a_qline(4, "GetSystemInfo CPUs", n0, si->dwNumberOfProcessors, __builtin_return_address(0));
}
static BOOL WINAPI h_gpam(HANDLE h, PDWORD_PTR pm, PDWORD_PTR sm)
{
    BOOL r = o_gpam(h, pm, sm); DWORD_PTR m0 = (r && pm) ? *pm : 0;
    if (r && a_cpus && pm && sm && GetProcessId(h) == GetCurrentProcessId()) { *pm = a_vmask; *sm = a_vmask; }
    a_qline(5, "GetProcessAffinityMask", m0, (r && pm) ? *pm : 0, __builtin_return_address(0));
    return r;
}
static BOOL WINAPI h_glpi(PSYSTEM_LOGICAL_PROCESSOR_INFORMATION buf, PDWORD len)
{
    static SYSTEM_LOGICAL_PROCESSOR_INFORMATION real[256], out[320];
    DWORD rl = sizeof real, need, i, n = 0, cores = 0;
    if (!a_cpus) {
        BOOL r = o_glpi(buf, len);
        if (r && buf && len) for (i = 0; i < *len / sizeof *buf; i++) if (buf[i].Relationship == RelationProcessorCore) cores++;
        a_qline(6, "GetLogicalProcessorInformation cores", cores, cores, __builtin_return_address(0));
        return r;
    }
    if (!len) { SetLastError(ERROR_INVALID_PARAMETER); return FALSE; }
    if (!o_glpi(real, &rl)) rl = 0;
    for (i = 0; i < (DWORD)a_cpus && n < 320; i++) {   /* N cores, one logical processor each */
        ZeroMemory(&out[n], sizeof out[n]); out[n].Relationship = RelationProcessorCore; out[n].ProcessorMask = (ULONG_PTR)1 << i; n++;
    }
    if (n < 320) { ZeroMemory(&out[n], sizeof out[n]); out[n].Relationship = RelationProcessorPackage; out[n].ProcessorMask = a_vmask; n++; }
    for (i = 0; i < rl / sizeof *real && n < 320; i++) {   /* the real caches and NUMA nodes, over all N */
        if (real[i].Relationship == RelationProcessorCore || real[i].Relationship == RelationProcessorPackage) { cores += real[i].Relationship == RelationProcessorCore; continue; }
        out[n] = real[i]; out[n].ProcessorMask = a_vmask; n++;
    }
    need = n * (DWORD)sizeof *out;
    a_qline(6, "GetLogicalProcessorInformation cores", cores, (uint64_t)a_cpus, __builtin_return_address(0));
    if (!buf || *len < need) { *len = need; SetLastError(ERROR_INSUFFICIENT_BUFFER); return FALSE; }
    CopyMemory(buf, out, need); *len = need;
    return TRUE;
}

static int a_hook_all(void)   /* the seven import slots, once */
{
    uint64_t *s; int hooked = 0;
    if (a_hooked) return a_hooked;
    if ((s = a_slot("kernel32", "SetThreadAffinityMask")) != NULL) { o_stam = (stam_fn)(uintptr_t)*s; hooked += a_put(s, (void *)h_stam); }
    if ((s = a_slot("kernel32", "SetThreadIdealProcessor")) != NULL) { o_stip = (stip_fn)(uintptr_t)*s; hooked += a_put(s, (void *)h_stip); }
    if ((s = a_slot("kernel32", "SetProcessAffinityMask")) != NULL) { o_spam = (spam_fn)(uintptr_t)*s; hooked += a_put(s, (void *)h_spam); }
    if ((s = a_slot("kernel32", "SetThreadPriority")) != NULL) { o_stp = (stp_fn)(uintptr_t)*s; hooked += a_put(s, (void *)h_stp); }
    if ((s = a_slot("kernel32", "GetSystemInfo")) != NULL) { o_gsi = (gsi_fn)(uintptr_t)*s; hooked += a_put(s, (void *)h_gsi); }
    if ((s = a_slot("kernel32", "GetProcessAffinityMask")) != NULL) { o_gpam = (gpam_fn)(uintptr_t)*s; hooked += a_put(s, (void *)h_gpam); }
    if ((s = a_slot("kernel32", "GetLogicalProcessorInformation")) != NULL) { o_glpi = (glpi_fn0)(uintptr_t)*s; hooked += a_put(s, (void *)h_glpi); }
    a_hooked = hooked ? hooked : -1;
    return a_hooked;
}
static int a_setup(int cpus)   /* base, the process mask, the count to tell; 0 if no process mask */
{
    DWORD_PTR sys = 0;
    a_base = (unsigned char *)GetModuleHandleA(NULL);
    if (!a_base) return 0;
    a_size = ((IMAGE_NT_HEADERS64 *)(a_base + ((IMAGE_DOS_HEADER *)a_base)->e_lfanew))->OptionalHeader.SizeOfImage;
    if (!GetProcessAffinityMask(GetCurrentProcess(), &a_proc, &sys) || !a_proc) return 0;
    a_gtd = (gtd_fn)(void *)GetProcAddress(GetModuleHandleA("kernel32.dll"), "GetThreadDescription");
    if (cpus >= 1 && cpus <= 64) {
        int k = 0, i;
        for (i = 0; i < 64; i++) if (a_proc & ((DWORD_PTR)1 << i)) a_real[k++] = i;   /* the process's CPUs in order */
        a_cpus_asked = cpus; a_cpus = cpus > k ? k : cpus;   /* never more than Wine saw */
        a_vmask = a_cpus == 64 ? ~(DWORD_PTR)0 : (((DWORD_PTR)1 << a_cpus) - 1);
    }
    return 1;
}
/* from the stub's DllMain (no log there): the hooks before the game's first question */
void sek_aff_early(int cpus)
{
    if (a_hooked || !a_setup(cpus)) return;
    a_early = 1;
    a_hook_all();
}

void sek_aff_install(const struct sek_host *host, int log, int remap, int cpus)
{
    char l[400], *p; int hooked, k; LONG seen[8];
    if (!log && !remap && !cpus && !a_hooked) { if (host && host->log) host->log("engine: aff: off (aff_log=0, aff_remap=0, aff_cpus=0): the game's own pins and CPU count"); return; }
    for (k = 0; k < 8; k++) seen[k] = a_calls[k];   /* what the hooks saw before the log was there (installed at load) */
    a_host = host;
    if (!a_early && !a_setup(cpus)) { a_log("engine: aff: no process mask: off"); return; }
    a_mode = (remap >= 1 && remap <= 3) ? remap : 0;
    if (!a_layout() && a_mode) { a_log("engine: aff: aff_remap: nothing to remap here (one core type); logging only"); a_mode = 0; }
    hooked = a_hook_all();
    p = a_cat(l, "engine: aff: "); p = a_dec(p, (uint64_t)(hooked > 0 ? hooked : 0)); p = a_cat(p, " of 7 imports hooked");
    p = a_cat(p, a_early ? " at load; " : " at SteamAPI_Init; ");
    if (a_cpus) {
        DWORD_PTR rm = 0; int i;
        for (i = 0; i < a_cpus; i++) rm |= (DWORD_PTR)1 << a_real[i];
        p = a_cat(p, "the game is told "); p = a_dec(p, (uint64_t)a_cpus); p = a_cat(p, " CPUs");
        if (a_cpus_asked != a_cpus) { p = a_cat(p, " (aff_cpus="); p = a_dec(p, (uint64_t)a_cpus_asked); p = a_cat(p, ", lowered: Wine saw "); p = a_dec(p, (uint64_t)a_cpus); *p++ = ')'; }
        p = a_cat(p, ", its CPUs are Linux mask "); p = a_hex(p, rm); p = a_cat(p, " of process mask "); p = a_hex(p, a_proc); p = a_cat(p, "; ");
    }
    p = a_cat(p, a_mode == 1 ? "remap: widen (mask | mid + big)" : a_mode == 2 ? "remap: move (mid + big only)" : a_mode == 3 ? "remap: widen, mid only (mask | mid)" : "log only, nothing changed");
    a_log(l);
    if (a_early) {
        p = a_cat(l, "engine: aff: before SteamAPI_Init: GetSystemInfo "); p = a_dec(p, (uint64_t)seen[4]); p = a_cat(p, ", GetProcessAffinityMask ");
        p = a_dec(p, (uint64_t)seen[5]); p = a_cat(p, ", GetLogicalProcessorInformation "); p = a_dec(p, (uint64_t)seen[6]);
        p = a_cat(p, " calls; pins "); p = a_dec(p, (uint64_t)seen[0]); p = a_cat(p, ", ideal processor "); p = a_dec(p, (uint64_t)seen[1]);
        p = a_cat(p, ", priorities "); a_dec(p, (uint64_t)seen[3]); a_log(l);
    }
}
