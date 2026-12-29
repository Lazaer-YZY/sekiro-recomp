/* we (2026-12-25): the reading window for the game's archives (our notes). No system calls and no C library in here: the same file runs in the
 * phone's ARM64EC library (below it io_submit with O_DIRECT) and in the PC test (tools/steamstub/sek_rd/test). One thread at a time: the caller holds a lock.
 *
 * An archive is read in pieces of RD_PIECE bytes on their own boundary; the last RD_KEEP are kept. A read of the game is copied out of them. When it goes on where the last read of that
 * archive ended, the next piece is asked for ahead. rd_read answers what a synchronous ReadFile would: the bytes that are there (fewer or none at the end of the file), or RD_FAIL: nothing was
 * promised, the caller lets ReadFile do this read and leaves the archive to it from then on. dst may be partly written then; ReadFile writes it anew. */
#ifndef SEK_RD_CORE_H
#define SEK_RD_CORE_H
#include <stdint.h>

#define RD_PIECE (256u * 1024u)
#define RD_KEEP 16
#define RD_FILES 8
#define RD_FAIL (-1)
#define RD_LOST (-1000000)   /* wait's answer when the read never came back: it may still write into its buffer, so the whole window ends for good */

/* start: begins reading len bytes at off (both whole blocks) into buf, answers 1, or 0 when it cannot. wait: until that slot is there; the bytes read, or a negative number. */
struct rd_io { int (*start)(void *u, int slot, int file, uint64_t off, uint32_t len, void *buf); long (*wait)(void *u, int slot); void *u; };
enum { RD_EMPTY, RD_COMING, RD_HERE };
struct rd_slot { int state, file, ahead; uint64_t piece; uint32_t have; uint64_t used; };
struct rd {
    struct rd_io io; unsigned char *mem;          /* RD_KEEP * RD_PIECE bytes on a 4 KB boundary, the caller's */
    struct rd_slot s[RD_KEEP]; uint64_t clock;
    uint64_t next[RD_FILES], size[RD_FILES];      /* where the last read ended; the file's length */
    unsigned char bad[RD_FILES];                  /* left to ReadFile */
    int dead;                                     /* a read was lost: no buffer is touched any more, no archive opened again */
    uint64_t n_reads, n_nowait, n_real, n_bytes;  /* for the log */
};

static void rd_init(struct rd *r, const struct rd_io *io, void *mem)
{
    int i; r->dead = 0; r->io = *io; r->mem = (unsigned char *)mem; r->clock = 0; r->n_reads = r->n_nowait = r->n_real = r->n_bytes = 0;
    for (i = 0; i < RD_KEEP; i++) { r->s[i].state = RD_EMPTY; r->s[i].used = 0; }
    for (i = 0; i < RD_FILES; i++) { r->next[i] = ~0ull; r->size[i] = 0; r->bad[i] = 1; }
}
static void rd_copy(unsigned char *d, const unsigned char *s, uint32_t n)
{
    while (n >= 16) { uint64_t a, b; __builtin_memcpy(&a, s, 8); __builtin_memcpy(&b, s + 8, 8); __builtin_memcpy(d, &a, 8); __builtin_memcpy(d + 8, &b, 8); d += 16; s += 16; n -= 16; }
    while (n--) *d++ = *s++;
}
static void rd_settle(struct rd *r, int i)        /* a slot that is coming: wait for it */
{
    struct rd_slot *q = &r->s[i]; uint64_t off = q->piece * RD_PIECE, left = r->size[q->file] - off, want = left < RD_PIECE ? left : RD_PIECE; long got;
    if (q->state != RD_COMING || r->dead) return;
    got = r->io.wait(r->io.u, i);
    if (got == RD_LOST) { int f; r->dead = 1; for (f = 0; f < RD_FILES; f++) r->bad[f] = 1; return; }
    /* fewer bytes than the file has there is a fault, not the end of the file */
    if (got < 0 || (uint64_t)got < want) { q->state = RD_EMPTY; r->bad[q->file] = 1; return; }
    q->have = (uint32_t)want; q->state = RD_HERE;
}
static void rd_close(struct rd *r, int file)      /* the archive goes: nothing of it may be on its way any more */
{
    int i; for (i = 0; i < RD_KEEP; i++) if (r->s[i].state != RD_EMPTY && r->s[i].file == file) { rd_settle(r, i); r->s[i].state = RD_EMPTY; }
    r->bad[file] = 1; r->next[file] = ~0ull;
}
static void rd_open(struct rd *r, int file, uint64_t size) { r->size[file] = size; r->bad[file] = (unsigned char)(r->dead != 0); r->next[file] = ~0ull; }

static int rd_find(struct rd *r, int file, uint64_t piece)
{
    int i; for (i = 0; i < RD_KEEP; i++) if (r->s[i].state != RD_EMPTY && r->s[i].file == file && r->s[i].piece == piece) return i;
    return -1;
}
static int rd_ask(struct rd *r, int file, uint64_t piece, int keep, int ahead)   /* a slot for the piece, not "keep"; -1: not begun */
{
    int i, best = -1; uint64_t off = piece * RD_PIECE, left; uint32_t len; struct rd_slot *q;
    if (off >= r->size[file]) return -1;
    for (i = 0; i < RD_KEEP; i++) {
        if (i == keep) continue;
        if (r->s[i].state == RD_EMPTY) { best = i; break; }
        if (r->s[i].state == RD_COMING && ahead) continue;              /* a guess does not push another guess out */
        if (best < 0 || r->s[i].used < r->s[best].used) best = i;
    }
    if (best < 0) return -1;
    q = &r->s[best]; rd_settle(r, best);                                 /* its buffer is still being written to until it is there */
    if (r->bad[file]) return -1;                                         /* that wait may just have shown a fault in this very archive */
    left = r->size[file] - off; len = left < RD_PIECE ? (uint32_t)((left + 4095) & ~4095ull) : RD_PIECE;
    q->state = RD_EMPTY;
    if (!r->io.start(r->io.u, best, file, off, len, r->mem + (uint64_t)best * RD_PIECE)) { r->bad[file] = 1; return -1; }
    q->state = RD_COMING; q->file = file; q->piece = piece; q->ahead = ahead; q->have = 0; q->used = ++r->clock; r->n_real++; r->n_bytes += len;
    return best;
}
static long long rd_read(struct rd *r, int file, uint64_t off, uint32_t n, void *dst)
{
    unsigned char *d = (unsigned char *)dst; uint64_t end, at = off; int waited = 0, i, seq;
    if (file < 0 || file >= RD_FILES || r->bad[file]) return RD_FAIL;
    if (off >= r->size[file] || !n) return 0;
    end = r->size[file] - off < n ? r->size[file] : off + n; seq = r->next[file] == off;
    while (at < end) {
        uint64_t piece = at / RD_PIECE; uint32_t in = (uint32_t)(at % RD_PIECE), len = RD_PIECE - in; if (end - at < len) len = (uint32_t)(end - at);
        i = rd_find(r, file, piece);
        if (i < 0) { waited = 1; i = rd_ask(r, file, piece, -1, 0); if (i < 0) return RD_FAIL; if (at + len < end && rd_find(r, file, piece + 1) < 0) { rd_ask(r, file, piece + 1, i, 0); if (r->bad[file]) return RD_FAIL; } }
        rd_settle(r, i);
        if (r->s[i].state != RD_HERE || r->s[i].file != file || r->s[i].piece != piece || in + len > r->s[i].have) { r->bad[file] = 1; return RD_FAIL; }
        rd_copy(d, r->mem + (uint64_t)i * RD_PIECE + in, len); r->s[i].used = ++r->clock; r->s[i].ahead = 0; d += len; at += len;
    }
    r->next[file] = end; r->n_reads++; if (!waited) r->n_nowait++;
    if (seq) { uint64_t p = (end - 1) / RD_PIECE + 1; if (rd_find(r, file, p) < 0) rd_ask(r, file, p, -1, 1); }   /* a refused guess marks the archive; this read is whole all the same */
    return (long long)(end - off);
}
#endif
