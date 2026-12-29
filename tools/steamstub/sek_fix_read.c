/* The game's archives read past the phone's file cache (2026-12-25). All reads of DataN.bdt are synchronous and come from one thread (PC recording: 44,494 of 44,494).
 * They go through a window of our own (sek_rd/sek_rd_core.h) that reads whole pieces asynchronously with O_DIRECT; that leaves no pages in the memory zone the phone's graphics needs.
 *
 * steam_stub.ini, [fix] section:
 *   direct_read=-1  the default: as 1 where the app has found it allowed and useful and left the file C:\sek\direct_read_ok
 *                      (app patch 0075), else as 0: nothing is hooked. After a fault the stub leaves C:\sek\direct_read_fault, and the app turns it off until the next version.
 *                   0: ReadFile as always. 1: on where the ARM64EC library sek_rd_ec.dll lies beside this stub and loads (phones only); anything it cannot do goes to ReadFile, per archive, for good.
 *                   2: TEST: every read is made both ways and compared (bytes, count, position); the first difference is logged and ends the window's part. On a PC the window reads through a second handle
 *                      without buffering, which has O_DIRECT's rules.
 *                   3: TEST, on a PC: as 1 with the PC's second handle. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>
#include "sek_fix.h"
#include "sek_rd/sek_rd_core.h"

typedef BOOL (WINAPI *read_fn)(HANDLE, LPVOID, DWORD, LPDWORD, LPOVERLAPPED);
typedef BOOL (WINAPI *close_fn)(HANDLE);
typedef long (WINAPI *ec_init_fn)(int, void *); typedef long (WINAPI *ec_open_fn)(int, const char *, uint64_t); typedef long long (WINAPI *ec_read_fn)(int, uint64_t, uint32_t, void *); typedef void (WINAPI *ec_counts_fn)(uint64_t *);
static sek_fix_log_fn d_log; static int d_mode; static read_fn o_read; static close_fn o_close;
static ec_open_fn ec_open; static ec_read_fn ec_read; static ec_counts_fn ec_counts; static sek_unix_fn k_unix;
static SRWLOCK d_lock = SRWLOCK_INIT; static unsigned char *d_mem, *d_cmp; static uint64_t d_same, d_bytes, d_back; static int d_broken; static ULONGLONG d_said;
static char *d_cat(char *d, const char *s) { while (*s) *d++ = *s++; *d = 0; return d; }
static char *d_num(char *d, const char *what, uint64_t v) { char b[24]; int n = 0; d = d_cat(d, what); do b[n++] = (char)('0' + v % 10); while (v /= 10); while (n) *d++ = b[--n]; *d = 0; return d; }

/* the PC's storage below the window: a second handle without buffering, overlapped */
static struct rd P; static HANDLE p_h[RD_FILES]; static OVERLAPPED p_ov[RD_KEEP]; static int p_file[RD_KEEP];
static int p_start(void *u, int s, int f, uint64_t off, uint32_t len, void *buf)
{
    (void)u; p_ov[s].Offset = (DWORD)off; p_ov[s].OffsetHigh = (DWORD)(off >> 32); p_ov[s].Internal = p_ov[s].InternalHigh = 0; ResetEvent(p_ov[s].hEvent); p_file[s] = f;
    return o_read(p_h[f], buf, len, NULL, &p_ov[s]) || GetLastError() == ERROR_IO_PENDING;
}
static long p_wait(void *u, int s) { DWORD n = 0; (void)u; return GetOverlappedResult(p_h[p_file[s]], &p_ov[s], &n, TRUE) ? (long)n : -5; }

/* Handles already looked at, by number (Windows: multiples of 4): 0 not yet, 1 none of our business, else archive + 1. Every CloseHandle of the game passes here, 22,000 and more in a load or travel, so there is
 * no lock: a close looks at one byte and goes on (12-26: with a lock a close waited for a thread that had been taken off its core).
 * Why that is enough: a mark is set only by the first read of a handle, which comes back before the game can close it; a close takes the mark out BEFORE the handle is closed, so whoever gets the number next finds 0;
 * a duplicate is another number and is looked at by itself (the game never lets DuplicateHandle close the source: 4 places, options 0 or 2). Two first reads at once find the same answer.
 * A number too high for the table (none seen: 15,500 handles in use at most) is left to ReadFile. */
#define HN 65536
static volatile unsigned char d_h[HN]; static unsigned char d_open[RD_FILES];   /* d_open, under d_lock: 0 not tried, 1 in the window, 2 left to ReadFile */
static unsigned at_h(HANDLE h) { uintptr_t i = (uintptr_t)h >> 2; return i < HN ? (unsigned)i : 0; }   /* 0: no handle has it */
static int which(HANDLE h)
{
    WCHAR w[300]; DWORD n; int f; unsigned i = at_h(h);
    if (!i) return 0; if ((f = d_h[i])) return f - 1;
    n = GetFinalPathNameByHandleW(h, w, 299, 0);
    if (n >= 9 && n < 299) { const WCHAR *e = w + n - 9;
        if ((e[0] | 32) == 'd' && (e[1] | 32) == 'a' && (e[2] | 32) == 't' && (e[3] | 32) == 'a' && e[4] >= '1' && e[4] <= '5' && e[5] == '.' && (e[6] | 32) == 'b' && (e[7] | 32) == 'd' && (e[8] | 32) == 't') f = e[4] - '0'; }
    d_h[i] = (unsigned char)(f + 1); return f;
}
static void open_it(HANDLE h, int f)          /* an archive's first read, under d_lock */
{
    WCHAR w[300]; DWORD n = GetFinalPathNameByHandleW(h, w, 299, 0); LARGE_INTEGER sz; long r = -1; d_open[f] = 2; sz.QuadPart = 0;
    if (n && n < 299 && GetFileSizeEx(h, &sz)) {
        if (ec_open) { const WCHAR *q = w; char *u; if (n > 4 && w[0] == '\\' && w[1] == '\\' && w[2] == '?') q += 4; u = k_unix(q); if (u) { r = ec_open(f, u, (uint64_t)sz.QuadPart); HeapFree(GetProcessHeap(), 0, u); } }
        else { p_h[f] = CreateFileW(w, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, FILE_FLAG_NO_BUFFERING | FILE_FLAG_OVERLAPPED, NULL); if (p_h[f] != INVALID_HANDLE_VALUE) { rd_open(&P, f, (uint64_t)sz.QuadPart); r = 0; } }
    }
    if (!r) d_open[f] = 1;
    { char l[160], *p = d_num(l, "direct_read: Data", (uint64_t)f); p = d_cat(p, r ? ".bdt cannot be opened that way (" : ".bdt opened, "); p = d_num(p, "", r ? (uint64_t)-r : (uint64_t)sz.QuadPart >> 20); d_cat(p, r ? "): left to ReadFile" : " MB"); d_log(l); }
}
static WCHAR d_dir[MAX_PATH];                 /* the folder above the stub's: C:\sek\ */
static int sekfile(const WCHAR *name, int make)   /* there? / made */
{
    WCHAR p[MAX_PATH + 32]; int n = 0; HANDLE f; if (!d_dir[0]) return 0;
    while (d_dir[n]) { p[n] = d_dir[n]; n++; } while (*name) p[n++] = *name++; p[n] = 0;
    if (!make) return GetFileAttributesW(p) != INVALID_FILE_ATTRIBUTES;
    f = CreateFileW(p, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL); if (f != INVALID_HANDLE_VALUE) o_close ? o_close(f) : CloseHandle(f); return f != INVALID_HANDLE_VALUE;
}
static void fell(int f) { char l[100], *p = d_num(l, "direct_read: a fault: Data", (uint64_t)f); d_cat(p, ".bdt is left to ReadFile"); d_log(l); d_back++; d_open[f] = 2; sekfile(L"direct_read_fault", 1); }
static void say(int now)
{
    uint64_t c[4]; char l[260], *p; ULONGLONG t = GetTickCount64();
    if (!now && t - d_said < 30000) return;
    d_said = t; if (ec_counts) ec_counts(c); else { c[0] = P.n_reads; c[1] = P.n_nowait; c[2] = P.n_real; c[3] = P.n_bytes; }
    p = d_num(l, "direct_read: ", c[0]); p = d_num(p, " reads, ", d_bytes >> 20); p = d_num(p, " MB; without a wait ", c[1]); p = d_num(p, "; real reads ", c[2]); p = d_num(p, ", ", c[3] >> 20); p = d_num(p, " MB; given to ReadFile ", d_back);
    if (d_mode == 2) p = d_num(p, "; compared and equal ", d_same); d_log(l);
}
static volatile DWORD d_last; static volatile int d_five; static int d_hooked;
uint32_t sek_read_quiet(void) { DWORD l = d_last; return d_five ? GetTickCount() - l : 0; }
int sek_read_watched(void) { return d_hooked; }
int sek_read_past(void) { return d_hooked && d_mode == 1; }
int sek_sekfile(const WCHAR *name) { return sekfile(name, 0); }
static BOOL WINAPI h_read(HANDLE h, LPVOID buf, DWORD n, LPDWORD got, LPOVERLAPPED ov)
{
    LARGE_INTEGER z, at, to; int f; long long r; BOOL ok; DWORD g = 0, e;
    if (ov || !got || d_broken) return o_read(h, buf, n, got, ov);
    f = which(h); if (!f) return o_read(h, buf, n, got, ov);
    d_last = GetTickCount(); if (f == 5) d_five = 1; sek_drop_stop = 1; if (d_mode == 4) return o_read(h, buf, n, got, ov);
    AcquireSRWLockExclusive(&d_lock); z.QuadPart = 0; if (!d_open[f]) open_it(h, f);
    if (d_open[f] != 1 || n > 0x400000 || !SetFilePointerEx(h, z, &at, FILE_CURRENT)) { ReleaseSRWLockExclusive(&d_lock); return o_read(h, buf, n, got, ov); }
    if (d_mode == 2) {
        r = ec_read ? ec_read(f, (uint64_t)at.QuadPart, n, d_cmp) : rd_read(&P, f, (uint64_t)at.QuadPart, n, d_cmp);
        ok = o_read(h, buf, n, &g, NULL); e = GetLastError(); *got = g; SetFilePointerEx(h, z, &to, FILE_CURRENT);
        if (r == RD_FAIL) fell(f);
        else { DWORD i = 0; if (ok && (uint64_t)r == g) while (i < g && d_cmp[i] == ((unsigned char *)buf)[i]) i++;
            if (!ok || (uint64_t)r != g || i < g || to.QuadPart != at.QuadPart + r) { char l[300], *p = d_num(l, "direct_read: DIFFERENT: archive ", (uint64_t)f); p = d_num(p, " at ", (uint64_t)at.QuadPart); p = d_num(p, ", asked ", n); p = d_num(p, ", ReadFile ", g); p = d_num(p, ", window ", (uint64_t)r);
                p = d_num(p, ", first different byte ", i); d_num(p, ", position after ", (uint64_t)to.QuadPart); d_log(l); d_broken = 1; }
            else { d_same++; d_bytes += g; } }
        if (!d_broken) say(0); ReleaseSRWLockExclusive(&d_lock); SetLastError(e); return ok;
    }
    r = ec_read ? ec_read(f, (uint64_t)at.QuadPart, n, buf) : rd_read(&P, f, (uint64_t)at.QuadPart, n, buf);
    to.QuadPart = at.QuadPart + r;
    if (r == RD_FAIL || !SetFilePointerEx(h, to, NULL, FILE_BEGIN)) { fell(f); ReleaseSRWLockExclusive(&d_lock); return o_read(h, buf, n, got, ov); }
    *got = (DWORD)r; d_bytes += (uint64_t)r; say(0); ReleaseSRWLockExclusive(&d_lock); return TRUE;
}
static BOOL WINAPI h_close(HANDLE h)
{
    unsigned i = at_h(h); if (d_h[i]) d_h[i] = 0;
    __attribute__((musttail)) return o_close(h);      /* a jump, never a call: the event pool below (w1_events) knows the game's closes by their return address */
}
static uint64_t *slot(const char *name)       /* the exe's import slot of a kernel32 function */
{
    unsigned char *b = (unsigned char *)GetModuleHandleA(NULL); IMAGE_NT_HEADERS64 *nt = (IMAGE_NT_HEADERS64 *)(b + ((IMAGE_DOS_HEADER *)b)->e_lfanew); IMAGE_IMPORT_DESCRIPTOR *d; DWORD rva = nt->OptionalHeader.DataDirectory[1].VirtualAddress;
    if (!rva) return NULL;
    for (d = (IMAGE_IMPORT_DESCRIPTOR *)(b + rva); d->Name; d++) { const char *n = (const char *)(b + d->Name), *k = "kernel32.dll"; uint64_t *o, *t; while (*k && (*n | 32) == (*k | 32)) n++, k++; if (*k || !d->OriginalFirstThunk) continue;
        for (o = (uint64_t *)(b + d->OriginalFirstThunk), t = (uint64_t *)(b + d->FirstThunk); *o; o++, t++) if (!(*o >> 63)) { const char *a = (const char *)(b + *o + 2), *c = name; while (*c && *a == *c) a++, c++; if (!*c && !*a) return t; } }
    return NULL;
}
HMODULE sek_ec_lib(const WCHAR *nm, sek_unix_fn *unixname)
{
    WCHAR path[MAX_PATH]; HMODULE self = NULL; DWORD n; int i; typedef BOOL (WINAPI *w64p2_fn)(HANDLE, USHORT *, USHORT *); USHORT pm = 0, m = 0;
    w64p2_fn w = (w64p2_fn)(void *)GetProcAddress(GetModuleHandleA("kernel32.dll"), "IsWow64Process2");
    if (!w || !w(GetCurrentProcess(), &pm, &m) || m != IMAGE_FILE_MACHINE_ARM64) return NULL;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCWSTR)(void *)sek_ec_lib, &self)) return NULL;
    n = GetModuleFileNameW(self, path, MAX_PATH - 24); if (!n || n >= MAX_PATH - 24) return NULL;
    while (n && path[n - 1] != L'\\' && path[n - 1] != L'/') n--;
    for (i = 0; nm[i]; i++) path[n + i] = nm[i]; path[n + i] = 0;
    if (GetFileAttributesW(path) == INVALID_FILE_ATTRIBUTES) { path[n] = path[n + 1] = L'.'; path[n + 2] = L'\\'; for (i = 0; nm[i]; i++) path[n + 3 + i] = nm[i]; path[n + 3 + i] = 0; }   /* or one folder up: C:\sek, where the app puts them */
    *unixname = (sek_unix_fn)(void *)GetProcAddress(GetModuleHandleA("kernel32.dll"), "wine_get_unix_file_name");
    return GetFileAttributesW(path) == INVALID_FILE_ATTRIBUTES ? NULL : LoadLibraryW(path);
}
static int load_ec(void)
{
    HMODULE ec = sek_ec_lib(L"sek_rd_ec.dll", &k_unix); long r; ec_init_fn init;
    if (!ec) { d_log("direct_read: sek_rd_ec.dll is not there or does not load"); return 0; }
    init = (ec_init_fn)(void *)GetProcAddress(ec, "sek_rd_init"); ec_open = (ec_open_fn)(void *)GetProcAddress(ec, "sek_rd_open"); ec_read = (ec_read_fn)(void *)GetProcAddress(ec, "sek_rd_read"); ec_counts = (ec_counts_fn)(void *)GetProcAddress(ec, "sek_rd_counts");
    r = init && ec_open && ec_read && ec_counts && k_unix ? init(1, d_mem) : -1;
    if (r) { char l[120]; d_num(l, "direct_read: the phone's library cannot start: ", (uint64_t)(r < 0 ? -r : r)); d_log(l); ec_open = NULL; ec_read = NULL; ec_counts = NULL; return 0; }
    return 1;
}
void sek_read_init(sek_fix_log_fn log, sek_fix_write_fn write, const char *ini)
{
    static const struct rd_io io = { p_start, p_wait, 0 }; uint64_t *rs, *cs, v; int i, ec = 0, watch = GetPrivateProfileIntA("fix", "title_drop", 0, ini) == 1;   /* sek_fix_drop.c wants to know when archives are read, also with direct_read off */
    d_log = log; d_mode = (int)GetPrivateProfileIntA("fix", "direct_read", -1, ini); if (d_mode < -1 || d_mode > 3) d_mode = 0;
    {   /* two folders up from the stub's own path */
        HMODULE self = NULL; DWORD n; int k; if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCWSTR)(void *)sek_read_init, &self) && (n = GetModuleFileNameW(self, d_dir, MAX_PATH - 1)) > 0 && n < MAX_PATH - 1) {
            for (k = 0; k < 2; k++) { while (n && d_dir[n - 1] != L'\\') n--; if (n && !k) n--; } d_dir[n] = 0; } else d_dir[0] = 0;
    }
    if (!d_mode && !watch) return;            /* the folder is known by now: title_drop asks for its file too and gives the reason in the log */
    if (d_mode == -1) { if (!sekfile(L"direct_read_ok", 0)) { log("direct_read: as always (no C:\\sek\\direct_read_ok)"); if (!watch) return; d_mode = 0; } else d_mode = 1; }
    rs = slot("ReadFile"); cs = slot("CloseHandle"); if (!rs || !cs) { log("direct_read: ReadFile / CloseHandle not imported: off"); return; }
    if (d_mode) d_mem = VirtualAlloc(NULL, (SIZE_T)RD_KEEP * RD_PIECE, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE); if (d_mode == 2) d_cmp = VirtualAlloc(NULL, 0x400000, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE); if ((d_mode && !d_mem) || (d_mode == 2 && !d_cmp)) return;
    o_read = (read_fn)(uintptr_t)*rs; o_close = (close_fn)(uintptr_t)*cs; if (d_mode) ec = load_ec();
    if (!ec && d_mode == 1) { log("direct_read: off, ReadFile as before"); if (!watch) return; d_mode = 0; }
    if (!d_mode) d_mode = 4;                  /* only looked at: every read goes to ReadFile */
    if (!ec && d_mode < 4) { rd_init(&P, &io, d_mem); for (i = 0; i < RD_KEEP; i++) p_ov[i].hEvent = CreateEventW(NULL, TRUE, FALSE, NULL); }
    v = (uint64_t)(uintptr_t)h_close; if (!write("direct_read: CloseHandle slot", (unsigned char *)cs, (const unsigned char *)&v, 8)) return;
    v = (uint64_t)(uintptr_t)h_read; if (!write("direct_read: ReadFile slot", (unsigned char *)rs, (const unsigned char *)&v, 8)) return;
    d_hooked = 1; if (d_mode == 4) return;
    log(d_mode == 2 ? "direct_read: TEST: every archive read made both ways and compared" : "direct_read: on: the archives are read past the file cache"); if (!ec) log("direct_read: with the PC's second handle");
}
