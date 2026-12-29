/* Lets go of cached copies of our own files (2026-12-25). Linux calls only, no C runtime; the includer brings DSYS(number, a, b, c, d) and the arch's numbers.
 * posix_fadvise(DONTNEED) writes and changes nothing: clean cached pages nobody has mapped go, all others stay. Links are never followed, so nothing outside the folder given is reached. */
#include <stdint.h>
/* The includer says which numbers it needs. Never by __x86_64__: the ARM64EC compiler defines that too, and with the PC's numbers Android ended the game (S10, 12-25: "disallowed arm64 system call 257"). */
#if defined(DROP_PC) && !defined(_WIN32)          /* the PC test in WSL */
enum { D_openat = 257, D_close = 3, D_getdents = 217, D_fadvise = 221, D_DIR = 0200000, D_NOFOLLOW = 0400000 };
#elif defined(DROP_ARM64)  /* the phone library */
enum { D_openat = 56, D_close = 57, D_getdents = 61, D_fadvise = 223, D_DIR = 040000, D_NOFOLLOW = 0100000 };
#else
#error "DROP_ARM64 or DROP_PC"
#endif
enum { D_CLOEXEC = 02000000, D_NONBLOCK = 04000, D_DEPTH = 24, D_BUF = 8192, D_DONTNEED = 4 };
struct drop_n { uint64_t files, refused, folders; };

static int64_t drop_at(int64_t dir, const char *name, struct drop_n *n)
{
    int64_t r, f = DSYS(D_openat, dir, (int64_t)(uintptr_t)name, D_NOFOLLOW | D_CLOEXEC | D_NONBLOCK, 0);
    if (f < 0) { n->refused++; return f; }
    r = DSYS(D_fadvise, f, 0, 0, D_DONTNEED); DSYS(D_close, f, 0, 0, 0);
    if (r) n->refused++; else n->files++;
    return r;
}
/* every plain file below root; ends early when *stop is not 0. 0: all of it, 1: stopped, below 0: root cannot be opened */
static int64_t drop_tree(const char *root, const volatile int32_t *stop, struct drop_n *n)
{
    static char buf[D_DEPTH][D_BUF]; static int64_t fd[D_DEPTH], have[D_DEPTH], at[D_DEPTH]; int d = 0, stopped = 0;
    fd[0] = DSYS(D_openat, -100, (int64_t)(uintptr_t)root, D_DIR | D_NOFOLLOW | D_CLOEXEC, 0); have[0] = at[0] = 0;
    if (fd[0] < 0) return fd[0];
    while (d >= 0) {
        char *e; const char *name; int type;
        if (*stop) stopped = 1;
        if (!stopped && at[d] >= have[d]) { have[d] = DSYS(D_getdents, fd[d], (int64_t)(uintptr_t)buf[d], D_BUF, 0); at[d] = 0; }
        if (stopped || have[d] <= 0) { DSYS(D_close, fd[d], 0, 0, 0); n->folders++; d--; continue; }
        e = buf[d] + at[d]; at[d] += (unsigned char)e[16] | (unsigned char)e[17] << 8; type = e[18]; name = e + 19;     /* struct linux_dirent64: ino 8, off 8, reclen 2, type 1, name */
        if (type == 8) drop_at(fd[d], name, n);
        else if (type == 4 && !(name[0] == '.' && (!name[1] || (name[1] == '.' && !name[2]))) && d + 1 < D_DEPTH) {
            int64_t f = DSYS(D_openat, fd[d], (int64_t)(uintptr_t)name, D_DIR | D_NOFOLLOW | D_CLOEXEC, 0);
            if (f < 0) n->refused++; else { d++; fd[d] = f; have[d] = at[d] = 0; }
        }
    }
    return stopped;
}
