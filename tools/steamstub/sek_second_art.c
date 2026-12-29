/* Second screen: the one-time art step inside the game process (our notes, "Art").
 * The app copies a few files, as stored, out of the player's own archives into <state dir>\second_art\in\ (DCX: Oodle
 * Kraken, which only the game's own oo2core_6_win64.dll decodes, and that DLL runs only in the game process). When that
 * folder exists at SteamAPI_Init, this thread waits for in\ready (written by the app last), decompresses every file into
 * out\ (name without ".dcx"; plain files are copied), deletes the inputs and writes out\done. Nothing runs when the
 * folder is absent (every start after the first, and always with the second screen off). Below-normal priority, on the
 * reader's cores. Never touches game memory. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>
#include "sek_second.h"

typedef int64_t (WINAPI *oodle_fn)(const void *, int64_t, void *, int64_t, int, int, int, void *, int64_t, void *, void *,
                                   void *, int64_t, int);

static sek_second_log_fn a_log;
static char a_dir[MAX_PATH];        /* ...\second_art\ */
static DWORD_PTR a_cpus;

static char *a_cat(char *d, const char *s) { while (*s) *d++ = *s++; *d = 0; return d; }
static void a_say(const char *a, const char *b)
{
    char t[MAX_PATH + 96]; char *p = a_cat(t, "[second-art] "); p = a_cat(p, a); if (b) a_cat(p, b);
    if (a_log) a_log(t);
}
static int a_exists(const char *p) { return GetFileAttributesA(p) != INVALID_FILE_ATTRIBUTES; }
static uint32_t be32(const unsigned char *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }

static unsigned char *a_read(const char *path, DWORD *size)
{
    HANDLE f = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    unsigned char *b = NULL; DWORD n = 0, got = 0;
    if (f == INVALID_HANDLE_VALUE) return NULL;
    n = GetFileSize(f, NULL);
    if (n != INVALID_FILE_SIZE && n > 0) b = VirtualAlloc(NULL, n, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (b && (!ReadFile(f, b, n, &got, NULL) || got != n)) { VirtualFree(b, 0, MEM_RELEASE); b = NULL; }
    CloseHandle(f);
    *size = n;
    return b;
}

static int a_write(const char *path, const void *b, DWORD n)
{
    char tmp[MAX_PATH + 8]; HANDLE f; DWORD put = 0; int ok;
    a_cat(a_cat(tmp, path), ".tmp");
    f = CreateFileA(tmp, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f == INVALID_HANDLE_VALUE) return 0;
    ok = WriteFile(f, b, n, &put, NULL) && put == n;
    CloseHandle(f);
    return ok && MoveFileExA(tmp, path, MOVEFILE_REPLACE_EXISTING);
}

static int one(oodle_fn oodle, const char *name)
{
    char in[MAX_PATH], out[MAX_PATH], *e; DWORD n; int ok = 0;
    unsigned char *b;
    a_cat(a_cat(a_cat(in, a_dir), "in\\"), name);
    e = a_cat(a_cat(a_cat(out, a_dir), "out\\"), name);
    if (e - out > 4 && e[-4] == '.' && (e[-3] | 32) == 'd' && (e[-2] | 32) == 'c' && (e[-1] | 32) == 'x') e[-4] = 0;
    b = a_read(in, &n);
    if (!b) { a_say("cannot read ", name); return 0; }
    if (n > 0x4C && b[0] == 'D' && b[1] == 'C' && b[2] == 'X' && b[3] == 0) {
        uint32_t usize = be32(b + 0x1C), csize = be32(b + 0x20);
        unsigned char *raw;
        if (b[0x28] != 'K' || b[0x29] != 'R' || b[0x2A] != 'A' || b[0x2B] != 'K' || !oodle || csize > n - 0x4C) {
            a_say("not Kraken (or no Oodle): ", name);
        } else if ((raw = VirtualAlloc(NULL, usize, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE)) != NULL) {
            int64_t got = oodle(b + 0x4C, csize, raw, usize, 0, 0, 0, NULL, 0, NULL, NULL, NULL, 0, 3);
            ok = got == (int64_t)usize && a_write(out, raw, usize);
            VirtualFree(raw, 0, MEM_RELEASE);
            if (!ok) a_say("decompress failed: ", name);
        }
    } else {
        ok = a_write(out, b, n);
    }
    VirtualFree(b, 0, MEM_RELEASE);
    if (ok) DeleteFileA(in);
    return ok;
}

static DWORD WINAPI art(void *arg)
{
    char p[MAX_PATH]; int i, n = 0, bad = 0;
    HMODULE m; oodle_fn oodle = NULL; WIN32_FIND_DATAA fd; HANDLE h;
    (void)arg;
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
    if (a_cpus) SetThreadAffinityMask(GetCurrentThread(), a_cpus);
    a_cat(a_cat(p, a_dir), "in\\ready");
    for (i = 0; i < 600 && !a_exists(p); i++) Sleep(500);   /* the app writes ready last; give up after 5 minutes */
    if (!a_exists(p)) { a_say("no in\\ready: nothing done", NULL); return 0; }
    m = GetModuleHandleA("oo2core_6_win64.dll");
    if (!m) m = LoadLibraryA("oo2core_6_win64.dll");
    if (m) oodle = (oodle_fn)(void *)GetProcAddress(m, "OodleLZ_Decompress");
    if (!oodle) a_say("no OodleLZ_Decompress", NULL);
    a_cat(a_cat(p, a_dir), "out");
    CreateDirectoryA(p, NULL);
    a_cat(a_cat(p, a_dir), "in\\*");
    h = FindFirstFileA(p, &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            const char *s = fd.cFileName;
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
            if (s[0] == 'r' && s[1] == 'e' && s[2] == 'a' && s[3] == 'd' && s[4] == 'y' && !s[5]) continue;
            if (one(oodle, s)) n++; else bad++;
        } while (FindNextFileA(h, &fd));
        FindClose(h);
    }
    a_cat(a_cat(p, a_dir), "out\\done");
    a_write(p, bad ? "failed\n" : "ok\n", bad ? 7 : 3);
    a_cat(a_cat(p, a_dir), "in\\ready");
    DeleteFileA(p);
    a_say(bad ? "done with failures" : "done", NULL);
    (void)n;
    return 0;
}

/* state: the state file's path (its folder holds second_art\). */
void sek_second_art_start(sek_second_log_fn log, const char *state, unsigned long long cpus)
{
    char *e, *slash = NULL, p[MAX_PATH + 16];
    a_log = log; a_cpus = cpus;
    e = a_cat(a_dir, state);
    for (; e > a_dir; e--) if (e[-1] == '\\' || e[-1] == '/') { slash = e; break; }
    if (!slash || slash - a_dir > MAX_PATH - 32) return;
    a_cat(slash, "second_art\\");
    a_cat(a_cat(p, a_dir), "in");
    if (!a_exists(p)) return;   /* the usual case: art already made, or the second screen off */
    if (!CreateThread(NULL, 64 * 1024, art, NULL, 0, NULL)) { a_say("no thread", NULL); return; }
    a_say("waiting for the app's files in ", p);
}
