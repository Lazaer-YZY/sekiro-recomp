/* we (2026-12-25): sek_rd_ec.dll, ARM64EC code beside the x64 stub (our notes): reads the game's archives with asynchronous O_DIRECT reads, which leave no pages in the
 * phone's file cache. Android's /sdcard layer hands ordinary reads on without the O_DIRECT flag, asynchronous ones with it. The Linux calls are made here directly (svc): Wine has no way to ask for them.
 * An app's system call filter ENDS the process at a call it does not allow; these four are on Android's list for apps (12 and 13), and the stub only loads this library when its key is set.
 * Called by the stub under its lock, one thread at a time. No C runtime. Build: tools/steamstub/sek_rd/build_ec.sh */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "sek_rd_core.h"
#define RD_VERSION 1

void *memset(void *d, int c, size_t n) { unsigned char *p = d; while (n--) { *p++ = (unsigned char)c; __asm__ volatile("" ::: "memory"); } return d; }
typedef int64_t w64;   /* a register: long has 32 bits here (Windows) */
static w64 sys(w64 n, w64 a, w64 b, w64 c, w64 d, w64 e)
{
    register w64 x8 __asm__("x8") = n; register w64 x0 __asm__("x0") = a; register w64 x1 __asm__("x1") = b; register w64 x2 __asm__("x2") = c; register w64 x3 __asm__("x3") = d; register w64 x4 __asm__("x4") = e;
    __asm__ volatile("svc #0" : "+r"(x0) : "r"(x8), "r"(x1), "r"(x2), "r"(x3), "r"(x4) : "memory", "cc");
    return x0;
}
enum { SYS_io_setup = 0, SYS_io_submit = 2, SYS_io_getevents = 4, SYS_openat = 56, SYS_close = 57, L_EINTR = 4 };   /* arm64 numbers */
struct iocb_ { uint64_t data; uint32_t key, rw_flags; uint16_t op; int16_t prio; uint32_t fd; uint64_t buf, nbytes; int64_t off; uint64_t r2; uint32_t flags, resfd; };
#define RSYS_GETEVENTS(ctx, min, max, ev, ts) sys(SYS_io_getevents, (w64)(ctx), min, max, (w64)(uintptr_t)(ev), (w64)(uintptr_t)(ts))
#include "sek_rd_wait.h"

static struct rd R; static uint64_t ctx; static int fd_[RD_FILES]; static struct iocb_ cb[RD_KEEP]; static int ready;
static int st(void *u, int s, int f, uint64_t off, uint32_t len, void *buf)
{
    struct iocb_ *c = &cb[s], *q = c; w64 r; (void)u;
    c->data = (uint64_t)s; c->key = 0; c->rw_flags = 0; c->op = 0 /* pread */; c->prio = 0; c->fd = (uint32_t)fd_[f]; c->buf = (uint64_t)(uintptr_t)buf; c->nbytes = len; c->off = (int64_t)off; c->r2 = 0; c->flags = 0; c->resfd = 0;
    do r = sys(SYS_io_submit, (w64)ctx, 1, (w64)(uintptr_t)&q, 0, 0); while (r == -L_EINTR);
    if (r != 1) return 0;
    rd_on[s] = 1; return 1;
}
static long wt(void *u, int s) { (void)u; return rd_wait_slot(ctx, s); }   /* at most RD_WAIT_S seconds of silence, then RD_LOST */
/* mem: RD_KEEP * RD_PIECE bytes on a page boundary. 0: ready; else the kernel's answer, or 1 for another version */
__declspec(dllexport) long WINAPI sek_rd_init(int version, void *mem)
{
    static const struct rd_io io = { st, wt, 0 }; w64 r; int i;
    if (version != RD_VERSION) return 1;
    if (ready) return 0;
    for (i = 0; i < RD_FILES; i++) fd_[i] = -1;
    r = sys(SYS_io_setup, RD_KEEP, (w64)(uintptr_t)&ctx, 0, 0, 0);
    if (r) return (long)r;
    rd_init(&R, &io, mem); ready = 1; return 0;
}
/* the archive once more, for this library alone; 0 or the kernel's answer. It stays open to the end of the game */
__declspec(dllexport) long WINAPI sek_rd_open(int file, const char *path, uint64_t size)
{
    w64 r; if (!ready || file < 0 || file >= RD_FILES) return -22;
    if (R.dead) return -110;   /* ETIMEDOUT: a read was lost, the window is over */
    if (fd_[file] >= 0) return 0;
    do r = sys(SYS_openat, -100, (w64)(uintptr_t)path, 0200000 /* O_DIRECT on arm64 */ | 02000000 /* O_CLOEXEC */ | 0400000 /* O_LARGEFILE */, 0, 0); while (r == -L_EINTR);
    if (r < 0) return (long)r;
    fd_[file] = (int)r; rd_open(&R, file, size); return 0;
}
__declspec(dllexport) long long WINAPI sek_rd_read(int file, uint64_t off, uint32_t n, void *dst) { return ready ? rd_read(&R, file, off, n, dst) : RD_FAIL; }
__declspec(dllexport) void WINAPI sek_rd_counts(uint64_t *c) { c[0] = R.n_reads; c[1] = R.n_nowait; c[2] = R.n_real; c[3] = R.n_bytes; }
BOOL WINAPI DllMainCRTStartup(HINSTANCE h, DWORD why, LPVOID p) { (void)h; (void)why; (void)p; return TRUE; }
