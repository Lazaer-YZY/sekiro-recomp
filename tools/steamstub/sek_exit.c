/* 2026-12-24: say how the game ended. Two starts on the Thor ended without a word (our notes).
 *
 * Log only; every call goes on to the original with the same arguments. One record each ("exit: ..."), written with one WriteFile and flushed:
 *   ExitProcess, TerminateProcess on ourselves   code, caller, thread, short stack (the exe's own imports, found by name)
 *   unhandled exception                          code, address, read / write / execute + address, registers, short stack; then the game's own
 *                                                filter runs, or the system goes on as if there were none
 *   process detach                               an orderly end by anyone, also from inside the system (not after TerminateProcess)
 * NOT seen here, so "no record at all" is an answer too:
 *   - our FEX ends the process itself when AOT code faults (exit 0xAF / 0xAE): its line is in C:\sek\aot_status.txt, which the app deletes
 *     at the next start;
 *   - a kill from outside, a fast-fail (int 29h), a stack overflow with no room left, NtTerminateProcess called directly.
 * The game does not import RaiseFailFastException or NtTerminateProcess: there is nothing to hook by import.
 *
 * steam_stub.ini, [stub]: exit_log=1 (default) / 0. Records go to steam_stub.log; with log=0 to steam_stub_exit.log (only the last end is kept).
 * A crash in there would be gone after the next clean quit, so the next start first sets it aside as steam_stub_exit_crash.log (the last crash only; 2026-12-27).
 *
 * Test builds only (EXIT_WAIT=1 bash tools/steamstub/build.sh; not in a release stub): [stub] exit_wait=1 (default 0) starts our
 * waiter once, C:\sek\sek_exitwait.exe if that file is there (exit_wait_exe=<path>: another place). It logs the game's real exit code in
 * sek_exitwait.log beside itself, also when our FEX ends the game. No handle is passed on or kept; a failure is one log line, nothing else.
 *
 * The handler takes no lock and no heap: stack words are named with VirtualQuery and a module list made at the start. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>
#include <psapi.h>
#include "sek_exit.h"

#define RECS 4            /* exception records per process (two threads can fault at once) */
#define RCAP 2600
#define WORDS 14          /* stack words shown */
#define MODS 128

static HANDLE e_log = INVALID_HANDLE_VALUE;
static char e_path[MAX_PATH + 32];
static int e_on;
static unsigned char *e_base;
static volatile LONG e_n, e_opened;
static char e_buf[RECS + 3][RCAP];          /* exceptions, then ExitProcess, TerminateProcess, detach */
static struct { uint64_t base, size; char name[28]; } e_mod[MODS];
static int e_mods;

typedef void (WINAPI *exit_fn)(UINT);
typedef BOOL (WINAPI *term_fn)(HANDLE, UINT);
static exit_fn o_exit; static term_fn o_term;
static LPTOP_LEVEL_EXCEPTION_FILTER volatile e_game;   /* the filter the game set, or what was there before ours */

struct out { char *p, *end; };
static void c(struct out *o, const char *s) { while (*s && o->p < o->end) *o->p++ = *s++; }
static void x(struct out *o, uint64_t v) { char t[17]; int n = 0; do { t[n++] = "0123456789abcdef"[v & 15]; v >>= 4; } while (v); while (n && o->p < o->end) *o->p++ = t[--n]; }
static void u(struct out *o, uint64_t v, int w) { char t[24]; int n = 0; do { t[n++] = (char)('0' + v % 10); v /= 10; } while (v || n < w); while (n && o->p < o->end) *o->p++ = t[--n]; }

static uint64_t image_of(uint64_t a)   /* the base of the image that holds a, 0 = no image */
{
    MEMORY_BASIC_INFORMATION m;
    if (a < 0x10000 || !VirtualQuery((void *)(uintptr_t)a, &m, sizeof m) || m.State != MEM_COMMIT || m.Type != MEM_IMAGE) return 0;
    if (!(m.Protect & (PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY))) return 0;
    return (uint64_t)(uintptr_t)m.AllocationBase;
}
static void where(struct out *o, uint64_t a)   /* module+offset, or the bare address */
{
    uint64_t b = image_of(a); int i;
    for (i = 0; i < e_mods; i++) if (a >= e_mod[i].base && a < e_mod[i].base + e_mod[i].size) { c(o, e_mod[i].name); c(o, "+"); x(o, a - e_mod[i].base); return; }
    if (b) { c(o, "image "); x(o, b); c(o, "+"); x(o, a - b); return; }
    x(o, a);
}
static void stack(struct out *o, uint64_t sp)   /* the words on the stack that point into code, nearest first (also stale ones) */
{
    MEMORY_BASIC_INFORMATION m; uint64_t end, a, last = 0; int n = 0;
    c(o, "\r\nexit:   stack:"); sp &= ~7ull;
    if (!VirtualQuery((void *)(uintptr_t)sp, &m, sizeof m) || m.State != MEM_COMMIT || (m.Protect & (PAGE_NOACCESS | PAGE_GUARD))) { c(o, " not readable"); return; }
    end = (uint64_t)(uintptr_t)m.BaseAddress + m.RegionSize; if (end > sp + 0x1000) end = sp + 0x1000;
    for (a = sp; a + 8 <= end && n < WORDS; a += 8) {
        uint64_t v = *(volatile uint64_t *)(uintptr_t)a;
        if (v == last || !image_of(v)) continue;
        last = v; n++; c(o, " ["); x(o, a - sp); c(o, "]"); where(o, v);
    }
}
static void head(struct out *o, int i, const char *what)
{
    SYSTEMTIME t; o->p = e_buf[i]; o->end = e_buf[i] + RCAP - 4;
    GetLocalTime(&t); c(o, "exit: "); u(o, t.wYear, 4); c(o, "-"); u(o, t.wMonth, 2); c(o, "-"); u(o, t.wDay, 2); c(o, " ");
    u(o, t.wHour, 2); c(o, ":"); u(o, t.wMinute, 2); c(o, ":"); u(o, t.wSecond, 2); c(o, "."); u(o, t.wMilliseconds, 3);
    c(o, " thread "); u(o, GetCurrentThreadId(), 1); c(o, ": "); c(o, what);
}
static void put(struct out *o, int i)
{
    DWORD w; HANDLE f = e_log; int own = 0;
    if (!e_on) return;
    *o->p++ = '\r'; *o->p++ = '\n';
    if (f == INVALID_HANDLE_VALUE) {   /* no steam_stub.log: a file of our own, started anew by the first record of a process */
        f = CreateFileA(e_path, FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, InterlockedExchange(&e_opened, 1) ? OPEN_ALWAYS : CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
        if (f == INVALID_HANDLE_VALUE) return;
        own = 1;
    }
    WriteFile(f, e_buf[i], (DWORD)(o->p - e_buf[i]), &w, NULL); FlushFileBuffers(f);
    if (own) CloseHandle(f);
}

static void WINAPI h_exit(UINT code)
{
    struct out o; DWORD le = GetLastError(); static volatile LONG once;
    if (!InterlockedExchange(&once, 1)) {
        head(&o, RECS, "ExitProcess, code "); x(&o, code); c(&o, ", called from "); where(&o, (uint64_t)(uintptr_t)__builtin_return_address(0));
        stack(&o, (uint64_t)(uintptr_t)__builtin_frame_address(0)); put(&o, RECS);
    }
    SetLastError(le); o_exit(code);
}
static BOOL WINAPI h_term(HANDLE h, UINT code)
{
    struct out o; DWORD le = GetLastError(); static volatile LONG once;
    if ((h == GetCurrentProcess() || GetProcessId(h) == GetCurrentProcessId()) && !InterlockedExchange(&once, 1)) {
        head(&o, RECS + 1, "TerminateProcess on ourselves, code "); x(&o, code); c(&o, ", called from "); where(&o, (uint64_t)(uintptr_t)__builtin_return_address(0));
        stack(&o, (uint64_t)(uintptr_t)__builtin_frame_address(0)); put(&o, RECS + 1);
    }
    SetLastError(le); return o_term(h, code);
}
static LONG WINAPI filter(EXCEPTION_POINTERS *e)
{
    LONG n = InterlockedIncrement(&e_n) - 1; LPTOP_LEVEL_EXCEPTION_FILTER g = e_game;
    if (n < RECS && e && e->ExceptionRecord && e->ContextRecord) {
        struct out o; EXCEPTION_RECORD *r = e->ExceptionRecord; CONTEXT *k = e->ContextRecord; int i;
        const uint64_t v[16] = { k->Rax, k->Rcx, k->Rdx, k->Rbx, k->Rsp, k->Rbp, k->Rsi, k->Rdi, k->R8, k->R9, k->R10, k->R11, k->R12, k->R13, k->R14, k->R15 };
        static const char *const nm[16] = { " rax ", " rcx ", " rdx ", " rbx ", " rsp ", " rbp ", " rsi ", " rdi ", " r8 ", " r9 ", " r10 ", " r11 ", " r12 ", " r13 ", " r14 ", " r15 " };
        head(&o, n, "unhandled exception "); x(&o, r->ExceptionCode); c(&o, " at "); where(&o, (uint64_t)(uintptr_t)r->ExceptionAddress);
        if ((r->ExceptionCode == EXCEPTION_ACCESS_VIOLATION || r->ExceptionCode == EXCEPTION_IN_PAGE_ERROR) && r->NumberParameters >= 2) {
            c(&o, r->ExceptionInformation[0] == 0 ? ", read of " : r->ExceptionInformation[0] == 1 ? ", write to " : ", execute at "); x(&o, r->ExceptionInformation[1]);
        }
        c(&o, g ? "; the game's own filter follows" : "; no filter of the game"); c(&o, "\r\nexit:  ");
        for (i = 0; i < 16; i++) { c(&o, nm[i]); x(&o, v[i]); }
        stack(&o, k->Rsp); put(&o, (int)n);
    }
    return g ? g(e) : EXCEPTION_CONTINUE_SEARCH;
}
static LPTOP_LEVEL_EXCEPTION_FILTER WINAPI h_setfilter(LPTOP_LEVEL_EXCEPTION_FILTER f)   /* ours stays on top; the game gets its previous one back */
{
    return (LPTOP_LEVEL_EXCEPTION_FILTER)InterlockedExchangePointer((void *volatile *)&e_game, (void *)f);
}

void sek_exit_detach(void *reserved)
{
    struct out o;
    if (!e_on || !reserved) return;      /* reserved = NULL: the DLL is unloaded, the process goes on */
    head(&o, RECS + 2, "the process ends in order (DLL detach)"); put(&o, RECS + 2);
    e_on = 0;                            /* the log is closed next */
}

static uint64_t *slot(const char *name)   /* the exe's import slot of kernel32!name, or NULL */
{
    IMAGE_NT_HEADERS64 *nt = (IMAGE_NT_HEADERS64 *)(e_base + ((IMAGE_DOS_HEADER *)e_base)->e_lfanew);
    DWORD rva = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress; IMAGE_IMPORT_DESCRIPTOR *d;
    if (!rva) return NULL;
    for (d = (IMAGE_IMPORT_DESCRIPTOR *)(e_base + rva); d->Name; d++) {
        const char *a = (const char *)(e_base + d->Name), *b = "kernel32"; IMAGE_THUNK_DATA64 *t; int n;
        while (*b && ((*a >= 'A' && *a <= 'Z') ? *a + 32 : *a) == *b) { a++; b++; }
        if (*b || (*a && *a != '.')) continue;
        t = (IMAGE_THUNK_DATA64 *)(e_base + (d->OriginalFirstThunk ? d->OriginalFirstThunk : d->FirstThunk));
        for (n = 0; t[n].u1.AddressOfData; n++) {
            const char *f, *p = name;
            if (IMAGE_SNAP_BY_ORDINAL64(t[n].u1.Ordinal)) continue;
            f = (const char *)((IMAGE_IMPORT_BY_NAME *)(e_base + t[n].u1.AddressOfData))->Name;
            while (*f && *f == *p) { f++; p++; }
            if (!*f && !*p) return (uint64_t *)(e_base + d->FirstThunk) + n;
        }
    }
    return NULL;
}
static int put_slot(uint64_t *s, void *fn, void **orig)
{
    DWORD old;
    if (!s || !VirtualProtect(s, 8, PAGE_READWRITE, &old)) return 0;
    *orig = (void *)(uintptr_t)*s; *(volatile uint64_t *)s = (uint64_t)(uintptr_t)fn;
    VirtualProtect(s, 8, old, &old); return 1;
}
static void modules(void)
{
    static HMODULE h[MODS]; DWORD need = 0; int i, j, n; MODULEINFO mi;
    if (!K32EnumProcessModules(GetCurrentProcess(), h, sizeof h, &need)) return;
    n = (int)(need / sizeof h[0]); if (n > MODS) n = MODS;
    for (i = 0; i < n; i++) {
        char nm[MAX_PATH];
        if (!K32GetModuleInformation(GetCurrentProcess(), h[i], &mi, sizeof mi) || !K32GetModuleBaseNameA(GetCurrentProcess(), h[i], nm, sizeof nm)) continue;
        e_mod[e_mods].base = (uint64_t)(uintptr_t)mi.lpBaseOfDll; e_mod[e_mods].size = mi.SizeOfImage;
        for (j = 0; j < 27 && nm[j]; j++) e_mod[e_mods].name[j] = nm[j];
        e_mods++;
    }
}
#ifdef SEK_EXIT_TEST   /* test builds only: [stub] exit_test=1 ExitProcess, 2 TerminateProcess, 3 read of address 8, 4 both threads at once,
                         5 a fast-fail (what an abort ends in; no hook of ours sees it), 6 a stack overflow; after exit_test_s */
static int t_what, t_s;
static DWORD WINAPI t_fault(void *a) { (void)a; return *(volatile DWORD *)8; }
static __declspec(noinline) int t_deep(int n) { volatile char b[1024]; b[n & 1023] = (char)n; return t_deep(n + 1) + b[(n * 7) & 1023]; }
static DWORD WINAPI t_run(void *a)
{
    DWORD id; (void)a; Sleep((DWORD)t_s * 1000);
    if (t_what == 1) ((exit_fn)(uintptr_t)*slot("ExitProcess"))(7);
    if (t_what == 2) ((term_fn)(uintptr_t)*slot("TerminateProcess"))(GetCurrentProcess(), 0xDEAD);
    if (t_what == 5) __fastfail(7);   /* FAST_FAIL_FATAL_APP_EXIT: 0xC0000409 */
    if (t_what == 6) return (DWORD)t_deep(0);
    if (t_what == 4) CreateThread(NULL, 0, t_fault, NULL, 0, &id);
    return t_fault(NULL);
}
#endif

#ifdef SEK_EXIT_WAIT
/* On a thread of its own: a start that hangs must not hold the game up. No Windows error box for a file that is not a program: it would wait for a click. */
static char w_exe[MAX_PATH];   /* read before the thread starts: e_path is used again for the log's name */
static DWORD WINAPI waiter(LPVOID log_)
{
    HANDLE log = (HANDLE)log_; const char *exe = w_exe;
    static char cmd[MAX_PATH + 4]; static STARTUPINFOA si; PROCESS_INFORMATION pi; struct out o; DWORD w; char b[MAX_PATH + 120];
    SetThreadErrorMode(SEM_FAILCRITICALERRORS, NULL);
    o.p = b; o.end = b + sizeof b - 4; c(&o, "exit: waiter "); c(&o, exe);
    if (GetFileAttributesA(exe) == INVALID_FILE_ATTRIBUTES) c(&o, ": not there, not started");
    else {
        struct out q; q.p = cmd; q.end = cmd + sizeof cmd - 1; c(&q, "\""); c(&q, exe); c(&q, "\""); *q.p = 0;   /* no argument: it looks for sekiro.exe */
        si.cb = sizeof si;
        if (CreateProcessA(exe, cmd, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi)) {
            CloseHandle(pi.hThread); CloseHandle(pi.hProcess); c(&o, ": started, pid "); u(&o, pi.dwProcessId, 1);
        } else { w = GetLastError(); c(&o, ": not started, error "); u(&o, w, 1); }
    }
    *o.p++ = '\r'; *o.p++ = '\n'; if (log != INVALID_HANDLE_VALUE) WriteFile(log, b, (DWORD)(o.p - b), &w, NULL);
    return 0;
}
#endif

static int is_crash(const char *b, DWORD n)   /* does the file begin with a crash? A process's first record is its first exception */
{
    static const char k[] = ": unhandled exception "; DWORD i, j;
    for (i = 0; i + sizeof k - 1 <= n && b[i] != '\n'; i++) { for (j = 0; j < sizeof k - 1 && b[i + j] == k[j]; j++) {} if (j == sizeof k - 1) return 1; }
    return 0;
}
static void keep_crash(void)   /* at the start, with log=0: e_path is steam_stub_exit.log. Whatever fails, the file stays as it was */
{
    static char to[MAX_PATH + 40]; char b[200], *q = to; const char *s; DWORD n = 0;
    HANDLE f = CreateFileA(e_path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f == INVALID_HANDLE_VALUE) return;
    if (!ReadFile(f, b, sizeof b, &n, NULL)) n = 0;
    CloseHandle(f); if (!is_crash(b, n)) return;
    for (s = e_path; *s; ) *q++ = *s++;
    q -= 4; for (s = "_crash.log"; (*q++ = *s++); ) ;
    MoveFileExA(e_path, to, MOVEFILE_REPLACE_EXISTING);
}

void sek_exit_init(HANDLE log, const char *dir)
{
    char *p = e_path; const char *s; struct out o; void *u_; int a, b, d;
    for (s = dir; *s; ) *p++ = *s++;
    { char *q = p; for (s = "steam_stub.ini"; (*q++ = *s++); ) ; }
    e_base = (unsigned char *)GetModuleHandleA(NULL);
#ifdef SEK_EXIT_WAIT
    if (GetPrivateProfileIntA("stub", "exit_wait", 0, e_path) == 1) {
        DWORD id; HANDLE h;
        GetPrivateProfileStringA("stub", "exit_wait_exe", "C:\\sek\\sek_exitwait.exe", w_exe, sizeof w_exe, e_path);
        h = CreateThread(NULL, 0, waiter, log, 0, &id); if (h) CloseHandle(h);
    }
#endif
#ifdef SEK_EXIT_TEST
    t_what = (int)GetPrivateProfileIntA("stub", "exit_test", 0, e_path); t_s = (int)GetPrivateProfileIntA("stub", "exit_test_s", 30, e_path);
    if (t_what) { DWORD id; CreateThread(NULL, 0, t_run, NULL, 0, &id); }   /* also with exit_log=0: the same end without us */
#endif
    if (!GetPrivateProfileIntA("stub", "exit_log", 1, e_path)) return;
    { char *q = p; for (s = "steam_stub_exit.log"; (*q++ = *s++); ) ; }
    e_log = log; if (log == INVALID_HANDLE_VALUE) keep_crash();
    modules();
    a = put_slot(slot("ExitProcess"), (void *)h_exit, (void **)&o_exit);
    b = put_slot(slot("TerminateProcess"), (void *)h_term, (void **)&o_term);
    e_game = SetUnhandledExceptionFilter(filter);
    d = put_slot(slot("SetUnhandledExceptionFilter"), (void *)h_setfilter, &u_);
    e_on = 1;
    if (e_log != INVALID_HANDLE_VALUE) {
        DWORD w;
        o.p = e_buf[0]; o.end = o.p + RCAP - 4; c(&o, "exit: records on (ExitProcess "); u(&o, a, 1); c(&o, ", TerminateProcess "); u(&o, b, 1);
        c(&o, ", exception filter 1, kept on top "); u(&o, d, 1); c(&o, ", modules "); u(&o, e_mods, 1); c(&o, e_game ? ", a filter was there)" : ", no filter was there)");
        *o.p++ = '\r'; *o.p++ = '\n'; WriteFile(e_log, e_buf[0], (DWORD)(o.p - e_buf[0]), &w, NULL);
    }
}
