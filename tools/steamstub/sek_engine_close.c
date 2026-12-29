/* 2026-12-23: cl_census=N (test, off by default): who closes handles in bursts (the fast travel's ~810 ms frame, which
 * is main closing many handles through Wine: our notes).
 *
 * With the key on, the exe's kernel32!CloseHandle import slot is wrapped BEFORE w1_events hooks it (the pool checks its
 * caller's return address, so it must stay the outer hook; closes it parks never reach Wine and are not counted here): every call is counted by its return address in the game and the return address one frame up, and the first
 * handle of each caller in a window is named by type (NtQueryObject, one query per caller per window). A logger thread prints
 * every 250 ms window with >= N closes (N = the key's value; 1 = 50): "engine: cl: t=<us> closes <n> | exe+<ret> <- exe+<up>
 * x<count> <type> tid <tid> ...", the time on the QPC clock in us (Wine: CLOCK_MONOTONIC, the clock of the app's frame log).
 * Logging only: every close still goes to the original function unchanged. Off: nothing is hooked, no thread.
 * Not by address: the import slot is found by name in the exe's import table.
 */
#include <windows.h>
#include <winternl.h>
#include <stdint.h>
#include "sek_engine.h"

static const struct sek_host *k_host;
static unsigned char *k_base;
static uint32_t k_size;
typedef BOOL (WINAPI *close_fn)(HANDLE);
static close_fn k_orig;
typedef LONG (NTAPI *nqo_fn)(HANDLE, int, void *, ULONG, ULONG *);
static nqo_fn k_nqo;
static int k_min = 50;

#define KT 512   /* open-addressing table of callers per window */
struct kent { volatile LONG64 key; volatile LONG n; volatile LONG named; DWORD tid; char type[24]; };
static struct kent k_tab[2][KT];
static volatile LONG k_cur, k_total[2], k_lost[2];

static char *k_cat(char *d, const char *s) { while (*s) *d++ = *s++; *d = 0; return d; }
static char *k_hex(char *d, uint64_t v) { char t[17]; int n = 0; do { t[n++] = "0123456789abcdef"[v & 15]; v >>= 4; } while (v); while (n) *d++ = t[--n]; *d = 0; return d; }
static char *k_dec(char *d, uint64_t v) { char t[24]; int n = 0; do { t[n++] = (char)('0' + v % 10); v /= 10; } while (v); while (n) *d++ = t[--n]; *d = 0; return d; }
static uint32_t k_rva(void *p) { uint64_t a = (uint64_t)p - (uint64_t)k_base; return a < k_size ? (uint32_t)a : 0xffffffffu; }

static void k_type(HANDLE h, char *out)   /* the object type's name, ASCII, at most 23 chars */
{
    union { UNICODE_STRING s; unsigned char b[512]; } u; ULONG got = 0; int i;
    out[0] = '?'; out[1] = 0;
    if (!k_nqo || k_nqo(h, 2 /* ObjectTypeInformation */, &u, sizeof u, &got) < 0 || !u.s.Buffer) return;
    for (i = 0; i < 23 && i < u.s.Length / 2; i++) { WCHAR c = u.s.Buffer[i]; out[i] = (char)(c < 128 && c > 32 ? c : '_'); }
    out[i] = 0;
}

static BOOL WINAPI k_close(HANDLE h)
{
    void *bt[8] = { 0 }; USHORT n = RtlCaptureStackBackTrace(0, 8, bt, NULL), q; uint32_t r0 = 0xffffffffu, r1 = 0xffffffffu;
    for (q = 0; q < n; q++) { uint32_t r = k_rva(bt[q]); if (r == 0xffffffffu) continue; if (r0 == 0xffffffffu) r0 = r; else { r1 = r; break; } }
    uint64_t key = ((uint64_t)r0 << 32) | r1;   /* the first two return addresses inside the exe (w1_events' hook may sit between) */
    LONG w = k_cur & 1; struct kent *t = k_tab[w]; uint32_t i = (uint32_t)((key * 0x9E3779B97F4A7C15ull) >> 55) % KT, j;
    InterlockedIncrement(&k_total[w]);
    for (j = 0; j < 16; j++, i = (i + 1) % KT) {
        LONG64 k = t[i].key;
        if (k == (LONG64)key || (k == 0 && InterlockedCompareExchange64(&t[i].key, (LONG64)key, 0) == 0) || t[i].key == (LONG64)key) {
            InterlockedIncrement(&t[i].n);
            if (!InterlockedExchange(&t[i].named, 1)) { t[i].tid = GetCurrentThreadId(); k_type(h, t[i].type); }   /* before the close */
            break;
        }
    }
    if (j == 16) InterlockedIncrement(&k_lost[w]);
    return k_orig(h);
}

static DWORD WINAPI k_thread(void *unused)
{
    LARGE_INTEGER f, c; QueryPerformanceFrequency(&f); (void)unused;
    for (;;) {
        Sleep(250);
        LONG w = k_cur & 1; InterlockedIncrement(&k_cur); Sleep(2);   /* writers move to the other table; let stragglers finish */
        QueryPerformanceCounter(&c);
        LONG tot = InterlockedExchange(&k_total[w], 0), lost = InterlockedExchange(&k_lost[w], 0);
        struct kent *t = k_tab[w]; int i, k;
        if (tot >= k_min) {
            char l[1400], *d = k_cat(l, "engine: cl: t="); d = k_dec(d, (uint64_t)(c.QuadPart * 1000000.0 / f.QuadPart)); d = k_cat(d, " closes ");
            d = k_dec(d, (uint64_t)tot); if (lost) { d = k_cat(d, " (untracked "); d = k_dec(d, (uint64_t)lost); d = k_cat(d, ")"); }
            for (k = 0; k < 8; k++) {   /* the 8 biggest callers */
                int b = -1; for (i = 0; i < KT; i++) if (t[i].key && t[i].n > 0 && (b < 0 || t[i].n > t[b].n)) b = i;
                if (b < 0) break;
                uint64_t key = (uint64_t)t[b].key;
                d = k_cat(d, " | exe+"); d = k_hex(d, key >> 32); d = k_cat(d, " <- exe+"); d = k_hex(d, key & 0xffffffffu);
                d = k_cat(d, " x"); d = k_dec(d, (uint64_t)t[b].n); d = k_cat(d, " "); d = k_cat(d, t[b].type); d = k_cat(d, " tid "); d = k_dec(d, t[b].tid);
                t[b].n = -t[b].n;   /* printed */
                if (d - l > 1250) break;
            }
            k_host->log(l);
        }
        for (i = 0; i < KT; i++) { t[i].n = 0; t[i].named = 0; t[i].type[0] = 0; t[i].key = 0; }
    }
    return 0;
}

static uint64_t *k_slot(const char *dll, const char *name)   /* the exe's import slot of dll!name, or NULL */
{
    IMAGE_NT_HEADERS64 *nt = (IMAGE_NT_HEADERS64 *)(k_base + ((IMAGE_DOS_HEADER *)k_base)->e_lfanew);
    IMAGE_DATA_DIRECTORY dd = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    IMAGE_IMPORT_DESCRIPTOR *id;
    if (!dd.VirtualAddress) return NULL;
    for (id = (IMAGE_IMPORT_DESCRIPTOR *)(k_base + dd.VirtualAddress); id->Name; id++) {
        const char *a = (const char *)(k_base + id->Name), *b = dll;
        IMAGE_THUNK_DATA64 *names; uint64_t *slots; int n;
        while (*b) { char ch = *a++; if (ch >= 'A' && ch <= 'Z') ch += 32; if (ch != *b++) break; }
        if (*b || (*a && *a != '.')) continue;
        names = (IMAGE_THUNK_DATA64 *)(k_base + (id->OriginalFirstThunk ? id->OriginalFirstThunk : id->FirstThunk));
        slots = (uint64_t *)(k_base + id->FirstThunk);
        for (n = 0; names[n].u1.AddressOfData; n++) {
            const char *fn, *p = name;
            if (IMAGE_SNAP_BY_ORDINAL64(names[n].u1.Ordinal)) continue;
            fn = (const char *)((IMAGE_IMPORT_BY_NAME *)(k_base + names[n].u1.AddressOfData))->Name;
            while (*fn && *fn == *p) { fn++; p++; }
            if (!*fn && !*p) return &slots[n];
        }
    }
    return NULL;
}

void sek_close_install(const struct sek_host *host, int on)
{
    uint64_t *slot, v; HANDLE th;
    if (on <= 0) return;
    k_host = host; k_base = (unsigned char *)GetModuleHandleA(NULL); if (on > 1) k_min = on;
    k_size = ((IMAGE_NT_HEADERS64 *)(k_base + ((IMAGE_DOS_HEADER *)k_base)->e_lfanew))->OptionalHeader.SizeOfImage;
    k_nqo = (nqo_fn)(void *)GetProcAddress(GetModuleHandleA("ntdll.dll"), "NtQueryObject");
    if (!(slot = k_slot("kernel32", "CloseHandle"))) { host->log("engine: cl_census: CloseHandle import not found: off"); return; }
    k_orig = (close_fn)(uintptr_t)*slot; v = (uint64_t)(uintptr_t)k_close;
    if (!(th = CreateThread(NULL, 0, k_thread, NULL, 0, NULL))) { host->log("engine: cl_census: no thread: off"); return; }
    CloseHandle(th);   /* the stub's own import, not the exe's slot */
    if (!host->write("engine: cl_census import slot", (unsigned char *)slot, (const unsigned char *)&v, 8)) { host->log("engine: cl_census: slot write failed: off"); return; }
    char l[96], *d = k_cat(l, "engine: cl_census: on (windows of 250 ms with >= "); d = k_dec(d, (uint64_t)k_min); k_cat(d, " closes logged)");
    host->log(l);
}
