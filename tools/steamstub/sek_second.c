/* Second-screen reader: publishes the player's HUD values for the app's lower-screen view.
 * Design and field evidence: our notes (section "Data").
 *
 * What it reads (read only; never writes game memory):
 *   WorldChrMan static: found by AOB pattern (our rule: no fixed RVAs), the rel32 of
 *       48 8B 35 <rel32> 44 0F 28 18   (mov rsi,[rip+WorldChrMan]; movaps xmm11,[rax]: one match in the 1.06 exe)
 *   PlayerIns        = [WorldChrMan + 0x88]          checked by RTTI name (.?AVPlayerIns@NS_SPRJ@@), once per new pointer
 *   data module      = [[PlayerIns + 0x1FF8] + 0x18]  checked by RTTI name (SprjChrDataModule): HP +0x130, max +0x134,
 *                                                     posture +0x148, max +0x14C
 *   PlayerGameData   = [PlayerIns + 0x2000]          checked by RTTI name (PlayerGameData): Sen +0x7C, skill XP +0x160,
 *                                                     XP for the next skill point +0x9E8, most resurrections +0x168,
 *                                                     the used resurrection's recharge +0x150 (float, 0-100);
 *                                                     quick slots +0x520 (10 x {handle, index}), selected +0x570;
 *                                                     prosthetic tools +0x5EC / +0x5F4 / +0x5FC (EquipParamWeapon ids,
 *                                                     110000 = none), selected +0x31C; combat arts +0x5F0 / +0x5F8 /
 *                                                     +0x600 (the odd places of the same array), selected +0x320;
 *                                                     ninjutsu [+0x5B8] + 0x18: {handle, index}, one slot; inventory from +0xA30 (16-byte
 *                                                     records {handle, item id, quantity, index}). The game keeps these
 *                                                     counts as goods: Spirit Emblems 1000, resurrections left 1100, the
 *                                                     extra resurrection 1110, skill points 1200
 * Every read goes through ReadProcessMemory on our own process: a stale pointer during a load fails the read instead of
 * faulting, and no lock of the game's is taken.
 *
 * Output: a small file (the path from SEK_SECOND / [second] file=), rewritten in one WriteFile when the values change and
 * at least once a second (the app treats a file older than ~3 s as "game not running"):
 *   "SEK2 <seq> <tick_ms>\n<key=value;...>\n<seq>\n"   (the reader accepts a record only when both seqs agree)
 * Keys: w (world), p (player), ps (player serial: a new PlayerIns object), hp, hpmax, post, postmax, sen, xp, sp, em
 * (Spirit Emblems), rv / rm / rt (resurrections left, most, extra), rc (0-100: the used one's way back), xn (XP for the next skill point), q (quick slots:
 * id:qty per slot, comma list), qs (selected quick slot), a (tool id per slot, comma list), as (selected tool),
 * ca (combat art in use, weapon id), nj (ninjutsu, goods id); both 0 = none.
 * Rate: every 100 ms with a player, 250 ms without; the thread runs at normal priority (it takes no lock of the game's)
 * on the little cores when the system allows it ([second] cpus=, a hex mask, default 7). */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>
#include "sek_second.h"

static sek_second_log_fn g_log;
static char g_path[MAX_PATH];
static unsigned char **g_wcm_static;     /* the address of the WorldChrMan pointer */
static DWORD_PTR g_cpus = 7;

/* ---- tiny helpers (the stub has no C runtime) ---- */
static int ss_len(const char *s) { int n = 0; while (s[n]) n++; return n; }
static char *ss_cat(char *d, const char *s) { while (*s) *d++ = *s++; *d = 0; return d; }
static char *ss_dec(char *d, int64_t v)
{
    char t[24]; int n = 0; uint64_t u = v < 0 ? (uint64_t)(-v) : (uint64_t)v;
    if (v < 0) *d++ = '-';
    do { t[n++] = (char)('0' + u % 10); u /= 10; } while (u);
    while (n) *d++ = t[--n];
    *d = 0; return d;
}
static int ss_eqn(const char *a, const char *b, int n) { int i; for (i = 0; i < n; i++) if (a[i] != b[i]) return 0; return 1; }
static void say(const char *a, const char *b)
{
    char l[MAX_PATH + 96], *p = ss_cat(l, "second: "); p = ss_cat(p, a); if (b) ss_cat(p, b);
    if (g_log) g_log(l);
}

/* ---- guarded reads ---- */
static int rd(const void *at, void *out, SIZE_T n)
{
    SIZE_T got = 0;
    if ((uintptr_t)at < 0x10000) return 0;
    return ReadProcessMemory(GetCurrentProcess(), at, out, n, &got) && got == n;
}
static unsigned char *rdp(const void *at) { unsigned char *v = NULL; return rd(at, &v, 8) ? v : NULL; }
static int rd32(const void *at, int32_t *v) { return rd(at, v, 4); }

/* RTTI: does the object's vtable belong to a class whose decorated name starts with ".?AV<name>@"? (x64 COL: signature 1,
 * type descriptor RVA at +12; the name at type descriptor + 16.) */
static int class_is(const unsigned char *obj, const char *name)
{
    unsigned char *vt, *col, *base = (unsigned char *)GetModuleHandleA(NULL);
    uint32_t sig = 0, td = 0; char buf[64]; int n = ss_len(name);
    if (!(vt = rdp(obj)) || !(col = rdp(vt - 8))) return 0;
    if (!rd(col, &sig, 4) || sig != 1 || !rd(col + 12, &td, 4)) return 0;
    if (n + 5 > (int)sizeof buf || !rd(base + td + 16, buf, (SIZE_T)(n + 5))) return 0;
    return ss_eqn(buf, ".?AV", 4) && ss_eqn(buf + 4, name, n) && buf[4 + n] == '@';
}

/* A pointer checked once by class: re-checked only when it changes. */
struct checked { unsigned char *ptr; int ok; };
static unsigned char *check(struct checked *c, unsigned char *p, const char *name)
{
    if (!p) { c->ptr = NULL; c->ok = 0; return NULL; }
    if (p != c->ptr) { c->ptr = p; c->ok = class_is(p, name); }
    return c->ok ? p : NULL;
}

/* ---- inventory: the records {handle, id, quantity, index} inline in PlayerGameData ---- */
#define INV_FROM 0xA30
#define INV_TO   0x7A30

static int inv_qty(const unsigned char *pgd, uint32_t id, uint32_t handle, int *cache)
{
    static unsigned char buf[4096];   /* the reader thread only */
    uint32_t r[4]; int off;
    if (*cache && rd(pgd + *cache, r, 16) && r[1] == id && (!handle || r[0] == handle)) return (int)r[2];
    for (off = INV_FROM; off < INV_TO; off += (int)sizeof buf) {
        int n = INV_TO - off < (int)sizeof buf ? INV_TO - off : (int)sizeof buf, i;
        if (!rd(pgd + off, buf, (SIZE_T)n)) return -1;
        for (i = 0; i + 16 <= n; i += 16) {
            uint32_t *e = (uint32_t *)(buf + i);
            if (e[1] == id && (!handle || e[0] == handle)) { *cache = off + i; return (int)e[2]; }
        }
    }
    *cache = 0;
    return -1;
}

/* ---- one sample ---- */
static struct checked c_pi, c_dm, c_pgd;
static unsigned char *g_last_pi;
static int g_serial;
static int g_em_cache, g_q_cache[10], g_rv_cache, g_rt_cache, g_sp_cache;

/* a count the game keeps as goods; no record = 0 */
static int goods(const unsigned char *pgd, uint32_t id, int *cache) { int n = inv_qty(pgd, 0x40000000u | id, 0, cache); return n >= 0 ? n : 0; }

static char *kv(char *p, const char *k, int64_t v) { p = ss_cat(p, k); p = ss_cat(p, "="); p = ss_dec(p, v); return ss_cat(p, ";"); }

static int sample(char *out)
{
    unsigned char *wcm, *pi, *bag, *dm, *pgd;
    char *p = out;
    int32_t v[4];
    *p = 0;
    wcm = rdp(g_wcm_static);
    p = kv(p, "w", wcm != NULL);
    pi = wcm ? check(&c_pi, rdp(wcm + 0x88), "PlayerIns") : NULL;
    p = kv(p, "p", pi != NULL);
    if (!pi) { g_last_pi = NULL; return 0; }
    if (pi != g_last_pi) { g_last_pi = pi; g_serial++; g_em_cache = g_rv_cache = g_rt_cache = g_sp_cache = 0; memset(g_q_cache, 0, sizeof g_q_cache); }
    p = kv(p, "ps", g_serial);
    bag = rdp(pi + 0x1FF8);
    dm = bag ? check(&c_dm, rdp(bag + 0x18), "SprjChrDataModule") : NULL;
    if (dm && rd(dm + 0x130, v, 8) && v[1] > 0 && v[0] >= 0 && v[0] <= v[1]) { p = kv(p, "hp", v[0]); p = kv(p, "hpmax", v[1]); }
    if (dm && rd(dm + 0x148, v, 8) && v[1] > 0 && v[0] >= 0 && v[0] <= v[1]) { p = kv(p, "post", v[0]); p = kv(p, "postmax", v[1]); }
    pgd = check(&c_pgd, rdp(pi + 0x2000), "PlayerGameData");
    if (pgd) {
        int32_t sen, xp, rm, sel, qs[20], tl[6]; float rc; int i; unsigned char *nj;
        if (rd32(pgd + 0x7C, &sen) && sen >= 0) p = kv(p, "sen", sen);
        if (rd32(pgd + 0x160, &xp) && xp >= 0) p = kv(p, "xp", xp);
        if (rd32(pgd + 0x9E8, &xp) && xp > 0) p = kv(p, "xn", xp);
        p = kv(p, "sp", goods(pgd, 1200, &g_sp_cache));
        p = kv(p, "em", goods(pgd, 1000, &g_em_cache));
        p = kv(p, "rv", goods(pgd, 1100, &g_rv_cache));
        if (rd32(pgd + 0x168, &rm) && rm >= 0 && rm < 100) p = kv(p, "rm", rm);
        p = kv(p, "rt", goods(pgd, 1110, &g_rt_cache));
        if (rd(pgd + 0x150, &rc, 4) && rc >= 0.0f && rc <= 100.0f) p = kv(p, "rc", (int)rc);   /* the game's most is 100 */
        if (rd(pgd + 0x5EC, tl, sizeof tl)) {
            p = ss_cat(p, "a=");
            for (i = 0; i < 3; i++) {
                if (i) p = ss_cat(p, ",");
                if (tl[2 * i] > 0 && tl[2 * i] != 110000) p = ss_dec(p, tl[2 * i]);
            }
            p = ss_cat(p, ";");
        }
        if (rd32(pgd + 0x31C, &sel) && sel >= 0 && sel < 3) p = kv(p, "as", sel);
        if (rd32(pgd + 0x320, &sel) && sel >= 0 && sel < 3 && rd(pgd + 0x5EC, tl, sizeof tl))
            p = kv(p, "ca", tl[2 * sel + 1] > 5000 && tl[2 * sel + 1] < 8000 ? tl[2 * sel + 1] : 0);
        if ((nj = rdp(pgd + 0x5B8)) != NULL && rd(nj + 0x18, v, 8)) {
            uint32_t h = (uint32_t)v[0];
            p = kv(p, "nj", v[1] >= 0 && h && h != 0xFFFFFFFFu ? (int64_t)(h & 0x0FFFFFFFu) : 0);
        }
        if (rd(pgd + 0x520, qs, sizeof qs)) {
            p = ss_cat(p, "q=");
            for (i = 0; i < 10; i++) {
                uint32_t h = (uint32_t)qs[2 * i];
                int qty = (h && h != 0xFFFFFFFFu) ? inv_qty(pgd, (h & 0x0FFFFFFFu) | 0x40000000u, h, &g_q_cache[i]) : -1;
                if (i) p = ss_cat(p, ",");
                if (qty >= 0) { p = ss_dec(p, (int64_t)(h & 0x0FFFFFFFu)); p = ss_cat(p, ":"); p = ss_dec(p, qty); }
            }
            p = ss_cat(p, ";");
        }
        if (rd32(pgd + 0x570, &sel) && sel >= 0 && sel < 10) p = kv(p, "qs", sel);
    }
    return 1;
}

/* ---- publishing ---- */
static HANDLE g_file = INVALID_HANDLE_VALUE;
static uint32_t g_seq;

static void publish(const char *body)
{
    char rec[2048], *p = rec; DWORD w;
    g_seq++;
    p = ss_cat(p, "SEK2 "); p = ss_dec(p, g_seq); p = ss_cat(p, " "); p = ss_dec(p, (int64_t)GetTickCount64()); p = ss_cat(p, "\n");
    p = ss_cat(p, body); p = ss_cat(p, "\n"); p = ss_dec(p, g_seq); p = ss_cat(p, "\n");
    while (p < rec + 1024) *p++ = ' ';   /* a fixed length, so an older longer record never leaves a tail */
    SetFilePointer(g_file, 0, NULL, FILE_BEGIN);
    WriteFile(g_file, rec, (DWORD)(p - rec), &w, NULL);
}

static DWORD WINAPI reader(void *arg)
{
    static char body[1024], last[1024];
    ULONGLONG last_write = 0;
    char off[MAX_PATH + 8]; int idle = 0;
    (void)arg;
    ss_cat(ss_cat(off, g_path), ".off");   /* the app's setting, live: while this file exists nothing of the game is read */
    if (g_cpus) SetThreadAffinityMask(GetCurrentThread(), g_cpus);
    for (;;) {
        int player; ULONGLONG now;
        if (GetFileAttributesA(off) != INVALID_FILE_ATTRIBUTES) {
            if (!idle) { publish("w=0;p=0;"); idle = 1; last[0] = 0; }   /* no old values to show when it comes back */
            sek_second_hide_turn(g_path, 0);
            Sleep(1000);
            continue;
        }
        idle = 0;
        player = sample(body);
        sek_second_hide_turn(g_path, player);
        now = GetTickCount64();
        if (ss_len(body) != ss_len(last) || !ss_eqn(body, last, ss_len(body)) || now - last_write >= 1000) {
            publish(body);
            { int i = 0; while ((last[i] = body[i]) != 0) i++; }
            last_write = now;
        }
        Sleep(player ? 100 : 250);
    }
}

void sek_second_init(sek_second_log_fn log, sek_second_find_fn find, sek_second_write_fn write, const char *dir)
{
    static const short pat[11] = { 0x48, 0x8B, 0x35, -1, -1, -1, -1, 0x44, 0x0F, 0x28, 0x18 };
    char ini[MAX_PATH + 32], v[32]; unsigned char *at; int32_t rel;
    DWORD n;
    g_log = log;
    ss_cat(ss_cat(ini, dir), "steam_stub.ini");
    n = GetEnvironmentVariableA("SEK_SECOND", g_path, MAX_PATH);
    if (n == 0 || n >= MAX_PATH) GetPrivateProfileStringA("second", "file", "", g_path, MAX_PATH, ini);
    if (!g_path[0]) return;   /* off: nothing else runs */
    if (GetPrivateProfileStringA("second", "cpus", "", v, sizeof v, ini) && v[0]) {
        DWORD_PTR m = 0; char *c = v;
        for (; *c; c++) m = m * 16 + (DWORD_PTR)(*c >= 'a' ? *c - 'a' + 10 : *c >= 'A' ? *c - 'A' + 10 : *c - '0');
        g_cpus = m;
    }
    sek_second_art_start(log, g_path, g_cpus);   /* only when the app left files for it (first start with the art missing) */
    at = find("second_wcm", pat, 11);
    if (!at) { say("no WorldChrMan pattern: off", NULL); return; }
    rel = *(int32_t *)(at + 3);
    g_wcm_static = (unsigned char **)(at + 7 + rel);
    g_file = CreateFileA(g_path, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, CREATE_ALWAYS,
                         FILE_ATTRIBUTE_NORMAL, NULL);
    if (g_file == INVALID_HANDLE_VALUE) { say("cannot create ", g_path); return; }
    sek_second_hide_init(log, find, write, ini);
    if (!CreateThread(NULL, 64 * 1024, reader, NULL, 0, NULL)) { say("no thread", NULL); return; }
    say("publishing to ", g_path);
}
