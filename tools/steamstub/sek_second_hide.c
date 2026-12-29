/* "Hide HUD on main screen": the game's own HUD parts that the lower screen shows are
 * not drawn on the main screen.
 *
 * Once a frame the menu step (rva 0xd884f0 in 1.06) calls one function (0xe32330) that fills the front end's data block (menu manager + 1E0h):
 * values and one "show" byte per HUD part, all 1 in play. The game itself then clears the same bytes for its HUD option, for menus and for its
 * auto-hide, and the HUD's view reads them right after, on the same thread. The call is redirected here: the game's function runs, then the
 * bytes of the wanted parts are cleared, as the game does. Only 0 is ever written and only for this frame, so nothing has to be put back:
 * without a request the next frame shows the part again (with the game's own fade). Scaleform itself is not touched.
 *
 * The request is a file beside the state file, <state>.hide: a hex mask of the parts the lower screen draws right now (enum below), written and
 * removed by the app. The reader's thread looks at it and passes it on only while it has a player; it also resets g_since at each turn, and
 * after 240 frames without a turn the hook stops hiding (counted in frames: a paused game does not count). */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>
#include "sek_second.h"

static const struct { unsigned bit; unsigned short at; } k_part[] = {
    { 0, 0x1C },                 /* vitality */
    { 1, 0x54 },                 /* posture (the player's own) */
    { 2, 0x600 },                /* resurrection */
    { 3, 0x208 },                /* quick item */
    { 4, 0x2C8 },                /* prosthetic tool */
    { 5, 0x118 },                /* spirit emblems */
    { 6, 0x124 },                /* sen */
    { 7, 0x128 },                /* experience, skill points */
    { 8, 0x211 },                /* combat art */
    { 9, 0x2D1 },                /* ninjutsu */
};
typedef void (*fill_fn)(float, void *, unsigned char *);
static fill_fn o_fill;
static sek_second_log_fn h_log;
static volatile LONG g_mask, g_since;
static int h_on;

static char *hc(char *d, const char *s) { while (*s) *d++ = *s++; *d = 0; return d; }
static char *hx(char *d, unsigned v) { int i, on = 0; for (i = 28; i >= 0; i -= 4) { int c = (int)(v >> i) & 15; if (c || on || !i) { on = 1; *d++ = "0123456789abcdef"[c]; } } *d = 0; return d; }

static void h_fill(float dt, void *step, unsigned char *fe)
{
    unsigned m, i;
    o_fill(dt, step, fe);
    m = (unsigned)g_mask;
    if (!m || InterlockedIncrement(&g_since) > 240) return;
    for (i = 0; i < sizeof k_part / sizeof k_part[0]; i++) if (m >> k_part[i].bit & 1) fe[k_part[i].at] = 0;
    /* the bar's two halves and marks follow this time left on screen (-1 while there is posture damage), not the show byte; 0 = gone, as the
     * game's auto-hide writes it. The game sets it again from the values. */
    if (m & 2) *(volatile uint32_t *)(fe + 0x50) = 0;
}

/* the reader's thread: every turn; player = the reader has values the lower screen can show */
void sek_second_hide_turn(const char *state, int player)
{
    static char path[MAX_PATH + 8]; static int turn, lines; static unsigned want;
    unsigned m;
    if (!h_on) return;
    g_since = 0;
    if (!path[0]) hc(hc(path, state), ".hide");
    if (turn++ % 3 == 0) {
        want = 0;
        if (GetFileAttributesA(path) != INVALID_FILE_ATTRIBUTES) {
            HANDLE f = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
            char b[16]; DWORD n = 0, i;
            if (f != INVALID_HANDLE_VALUE) {
                if (!ReadFile(f, b, 15, &n, NULL)) n = 0;
                CloseHandle(f);
            }
            for (i = 0; i < n; i++) {
                int c = b[i]; c = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
                if (c < 0) break;
                want = want * 16 + (unsigned)c;
            }
        }
    }
    m = player ? want & 0x3FF : 0;
    if (m != (unsigned)g_mask) {
        g_mask = (LONG)m;
        if (lines++ < 60) {
            char l[120], *e = hc(l, "second: main screen HUD: ");
            if (m) { e = hc(e, "hidden, parts "); hx(e, m); } else hc(e, want ? "shown (no player)" : "shown (no request)");
            h_log(l);
        }
    }
}

void sek_second_hide_init(sek_second_log_fn log, sek_second_find_fn find, sek_second_write_fn write, const char *ini)
{
    /* movzx eax,[r15+1C3h]; mov [r15+4231h],al; lea r8,[r15+1E0h] (the block); lea rdx,[rsp+20h]; movaps xmm0,xmm6; call fill; mov byte [r15+1D9h],1 */
    static const short pat[] = { 0x41,0x0F,0xB6,0x87,-1,-1,0,0, 0x41,0x88,0x87,-1,-1,0,0, 0x4D,0x8D,0x87,0xE0,0x01,0,0, 0x48,0x8D,0x54,0x24,-1,
                                 0x0F,0x28,0xC6, 0xE8,-1,-1,-1,-1, 0x41,0xC6,0x87,-1,-1,0,0,1 };
    unsigned char *at, *pg = NULL, b[4]; uintptr_t base, d; uint64_t v; int32_t r; int i;
    h_log = log;
    if (GetPrivateProfileIntA("second", "hide", 1, ini) == 0) return;   /* 0: nothing hooked */
    if (!(at = find("second_hide", pat, (int)(sizeof pat / sizeof pat[0])))) { log("second: main screen HUD: not found, it stays as it is"); return; }
    at += 30;   /* the call */
    base = (uintptr_t)at & ~(uintptr_t)0xFFFF;
    for (d = 0x10000; d < 0x70000000 && !pg; d += 0x10000) {
        if (base > d) pg = VirtualAlloc((void *)(base - d), 4096, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE);
        if (!pg) pg = VirtualAlloc((void *)(base + d), 4096, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE);
    }
    if (!pg) { log("second: main screen HUD: no memory near the game, it stays as it is"); return; }
    o_fill = (fill_fn)(uintptr_t)(at + 5 + *(int32_t *)(at + 1));
    v = (uint64_t)(uintptr_t)h_fill;
    pg[0] = 0xFF; pg[1] = 0x25; pg[2] = pg[3] = pg[4] = pg[5] = 0; for (i = 0; i < 8; i++) pg[6 + i] = (unsigned char)(v >> (8 * i));
    r = (int32_t)(pg - (at + 5)); for (i = 0; i < 4; i++) b[i] = (unsigned char)((uint32_t)r >> (8 * i));
    if (!write("second: main screen HUD", at + 1, b, 4)) { log("second: main screen HUD: write failed, it stays as it is"); return; }
    h_on = 1;
    log("second: main screen HUD: parts can be hidden (on request of the app)");
}
