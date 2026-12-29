/* we (2026-12-25): sek_drop_ec.dll, ARM64EC code beside the x64 stub: lets go of cached copies of our own files at the title (our notes; the walk: sek_drop_core.h).
 * Its four Linux calls (openat, close, getdents64, fadvise64) are ones every app's C library uses. No C runtime. Build: tools/steamstub/sek_rd/build_drop_ec.sh */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>
static int64_t sys4(int64_t n, int64_t a, int64_t b, int64_t c, int64_t d)
{
    register int64_t x8 __asm__("x8") = n; register int64_t x0 __asm__("x0") = a; register int64_t x1 __asm__("x1") = b; register int64_t x2 __asm__("x2") = c; register int64_t x3 __asm__("x3") = d;
    __asm__ volatile("svc #0" : "+r"(x0) : "r"(x8), "r"(x1), "r"(x2), "r"(x3) : "memory", "cc");
    return x0;
}
#define DSYS(n, a, b, c, d) sys4(n, a, b, c, d)
#define DROP_ARM64
#include "sek_drop_core.h"
_Static_assert(D_openat == 56 && D_close == 57 && D_getdents == 61 && D_fadvise == 223, "arm64 call numbers");
/* tree 0: the one file path; 1: every plain file below it. n: files, refused, folders (added to). One thread at a time */
__declspec(dllexport) long long WINAPI sek_drop_run(int tree, const char *path, const volatile int32_t *stop, uint64_t *n) { return tree ? drop_tree(path, stop, (struct drop_n *)n) : drop_at(-100, path, (struct drop_n *)n); }
BOOL WINAPI DllMainCRTStartup(HINSTANCE h, DWORD why, LPVOID p) { (void)h; (void)why; (void)p; return TRUE; }
