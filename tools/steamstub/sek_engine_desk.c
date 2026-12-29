/* we (2026-12-27): w1_desk: the calls that only a mouse and a keyboard need, answered without Wine's server while nobody uses either (our notes).
 *
 * steam_stub.ini, [engine]:
 *   w1_desk=0    1: every frame the game reads the pointer, puts it back to the middle, clips it, hides it and polls five keys. Under Wine that is about 12 round trips to the server process a frame, and main sleeps in each.
 *                "Idle" = for 10 s no message of a mouse or a keyboard and no change of the window in front (focus messages are sent, not posted: the pump never sees them, so that is asked every frame; Wine answers it from memory),
 *                and the pump has looked within the last 200 ms. Then:
 *                  GetAsyncKeyState   asked for real four times a second, "not down" in between; one key down and it is no longer idle
 *                  GetCursorPos       the last place it had; never asked for real: a pointer that moves sends a message, and the pump below still runs every frame
 *                  SetCursorPos       done already when the pointer is there; anything else goes to Windows
 *                  ClipCursor         done already for the rectangle it had last, asked for real once a second; anything else goes to Windows
 *                Not idle: every call goes to Windows, as without the key.
 *                  ShowCursor         idle or not: counted here, passed on only when the pointer would appear or vanish; the game gets the count it expects. (Passing it on again after a long idle time would make the pointer flicker
 *                                     once for every frame played: the game hides it once a frame and shows it in a loop.)
 *                So a real mouse or keyboard has the original from the frame in which its first message arrives, at once and not after a delay.
 *                The message pump itself is not touched. Touch controls and pads come by XInput, never by these calls.
 *                The pointer put back every frame makes a mouse move of its own, at exactly the place it was put: that one does not count as input. Nor does a move to the place the pointer has (the game sends one every 50 s), nor any message that is no key and no mouse.
 * Hooks the exe's import slots by name, no fixed address, main thread only (the thread that starts the stub). Off beside w1_cursor, w1_census and w1_long (same slots). */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>
#include "sek_engine.h"

#define DESK_HOLD 10000   /* ms with everything original after the last input */
#define DESK_KEYS 250     /* ms between two real looks at a key while idle */
#define DESK_CLIP 1000    /* ms between two real ClipCursor calls while idle */
#define DESK_PUMP 200     /* ms without a look for messages after which nothing is answered from memory */

typedef BOOL (WINAPI *d_get_t)(MSG *, HWND, UINT, UINT); typedef BOOL (WINAPI *d_peek_t)(MSG *, HWND, UINT, UINT, UINT); typedef SHORT (WINAPI *d_key_t)(int); typedef BOOL (WINAPI *d_gpos_t)(POINT *);
typedef BOOL (WINAPI *d_spos_t)(int, int); typedef BOOL (WINAPI *d_clip_t)(const RECT *); typedef int (WINAPI *d_show_t)(BOOL); typedef HWND (WINAPI *d_fore_t)(void);
static d_get_t d_get; static d_peek_t d_peek; static d_key_t d_key; static d_gpos_t d_gpos; static d_spos_t d_spos; static d_clip_t d_clip; static d_show_t d_show; static d_fore_t d_fore;
static const struct sek_host *d_host; static DWORD d_tid; static int d_off;      /* d_off: test builds switch the lever in blocks */
static ULONGLONG d_until, d_lookt, d_clipt; static HWND d_front; static uint32_t d_inputs, d_other; static UINT d_otherm; static uint64_t d_mem, d_real;
static POINT d_pos, d_set; static int d_haspos, d_hasset; static RECT d_rect; static int d_clipst;      /* 0 unknown, 1 no clip, 2 d_rect */
static ULONGLONG d_kt[256]; static int d_seen, d_cnt, d_known;                                            /* ShowCursor: the count the game was told, Windows' own */

static char *d_cat(char *d, const char *s) { while (*s) *d++ = *s++; *d = 0; return d; }
static char *d_dec(char *d, uint64_t v) { char b[24]; int n = 0; do b[n++] = (char)('0' + v % 10); while (v /= 10); while (n) *d++ = b[--n]; *d = 0; return d; }
static int d_me(void) { return GetCurrentThreadId() == d_tid; }
static int d_idle(ULONGLONG t) { return !d_off && t >= d_until && t - d_lookt < DESK_PUMP; }
static void d_said(void)
{
    char l[160], *p = d_cat(l, "engine: w1_desk: calls answered from memory "); p = d_dec(p, d_mem); p = d_cat(p, ", asked "); p = d_dec(p, d_real); p = d_cat(p, ", times input was seen "); p = d_dec(p, d_inputs); p = d_cat(p, ", other messages "); p = d_dec(p, d_other); p = d_cat(p, " (last "); p = d_dec(p, d_otherm); d_cat(p, ")"); d_host->log(l);
}
static void d_answered(void) { if (++d_mem % 200000 == 1000) d_said(); }
static void d_input(ULONGLONG t, const char *what, unsigned v)
{
    if (t >= d_until && d_inputs++ < 40) { char l[160], *p = d_cat(l, "engine: w1_desk: input seen ("); p = d_cat(p, what); p = d_cat(p, " "); p = d_dec(p, v); d_cat(p, "): every call goes to Windows for 10 s"); d_host->log(l); }
    d_until = t + DESK_HOLD;
}
static void d_look(const MSG *m)      /* a message main has taken: only keys, mouse, raw input and touch are input; paint, timers and the system's own messages are not (on a PC one of those comes all the time) */
{
    UINT k = m->message;
    if (!((k >= WM_KEYFIRST && k <= WM_KEYLAST) || (k >= WM_MOUSEFIRST && k <= WM_MOUSELAST) || (k >= WM_NCMOUSEMOVE && k <= 0x00AD) || k == 0x00FF || (k >= 0x0240 && k <= 0x024F))) { d_other++; d_otherm = k; return; }
    if ((m->message == WM_MOUSEMOVE || m->message == WM_NCMOUSEMOVE) && ((d_hasset && m->pt.x == d_set.x && m->pt.y == d_set.y) || (d_haspos && m->pt.x == d_pos.x && m->pt.y == d_pos.y))) return;      /* made by the game's own SetCursorPos, or a move that moved nothing */
    d_input(GetTickCount64(), "message", m->message);
}
static void d_pump(void)      /* main looks for messages: once a frame, before the cursor step and the key poll */
{
    ULONGLONG t = GetTickCount64(); HWND f; d_lookt = t; if (!d_fore) return;
    f = d_fore(); if (f != d_front) { d_front = f; d_clipst = 0; d_input(t, "window in front", (unsigned)(uintptr_t)f); }
}
static BOOL WINAPI h_dget(MSG *m, HWND w, UINT a, UINT z) { BOOL r = d_get(m, w, a, z); if (m && r != -1 && d_me()) { d_real++; d_look(m); } return r; }
static BOOL WINAPI h_dpeek(MSG *m, HWND w, UINT a, UINT z, UINT rm) { BOOL r = d_peek(m, w, a, z, rm); if (d_me()) { d_pump(); if (r && m && (rm & PM_REMOVE)) d_look(m); } return r; }
static SHORT WINAPI h_dkey(int k)
{
    ULONGLONG t; SHORT v; if (!d_me()) return d_key(k);
    t = GetTickCount64(); if (d_idle(t) && t - d_kt[k & 255] < DESK_KEYS) { d_answered(); return 0; }
    v = d_key(k); d_real++; d_kt[k & 255] = t; if (v) d_input(t, "key", (unsigned)k & 255); return v;
}
static BOOL WINAPI h_dgpos(POINT *p)
{
    BOOL r; if (!p || !d_me()) return d_gpos(p);
    if (d_haspos && d_idle(GetTickCount64())) { *p = d_pos; d_answered(); return TRUE; }
    r = d_gpos(p); d_real++; if (r) { d_pos = *p; d_haspos = 1; } return r;
}
static BOOL WINAPI h_dspos(int x, int y)
{
    BOOL r; if (!d_me()) return d_spos(x, y);
    if (d_haspos && d_pos.x == x && d_pos.y == y && d_idle(GetTickCount64())) { d_answered(); return TRUE; }
    r = d_spos(x, y); d_real++; if (r) { d_pos.x = d_set.x = x; d_pos.y = d_set.y = y; d_haspos = d_hasset = 1; } else d_haspos = 0; return r;
}
static BOOL WINAPI h_dclip(const RECT *r)
{
    BOOL ok; int same; ULONGLONG t; if (!d_me()) return d_clip(r);
    same = r ? d_clipst == 2 && r->left == d_rect.left && r->top == d_rect.top && r->right == d_rect.right && r->bottom == d_rect.bottom : d_clipst == 1;
    t = GetTickCount64(); if (same && d_idle(t) && t - d_clipt < DESK_CLIP) { d_answered(); return TRUE; }
    ok = d_clip(r); d_clipt = t; d_real++; if (!ok) d_clipst = 0; else if (r) { d_rect = *r; d_clipst = 2; } else d_clipst = 1; return ok;
}
static int WINAPI h_dshow(BOOL s)
{
    int n, k; if (!d_me()) return d_show(s);
    n = d_seen + (s ? 1 : -1);
    if (d_known && !d_off && (n >= 0) == (d_seen >= 0)) { d_seen = n; d_answered(); return n; }
    d_cnt = d_show(s); d_real++; d_seen = d_known ? n : d_cnt; d_known = 1;
    for (k = 0; k < 64 && (d_cnt >= 0) != (d_seen >= 0); k++) { d_cnt = d_show(d_seen >= 0); d_real++; }      /* Windows' count is behind by the calls kept here: only its sign shows. Somebody else may have counted as well: at most 64 steps, the rest at the next change */
    return d_seen;
}
static uint64_t *d_slot(const char *name)       /* the exe's import slot of a user32 function */
{
    unsigned char *e = (unsigned char *)GetModuleHandleA(NULL); IMAGE_NT_HEADERS64 *nt = (IMAGE_NT_HEADERS64 *)(e + ((IMAGE_DOS_HEADER *)e)->e_lfanew); IMAGE_IMPORT_DESCRIPTOR *d; DWORD rva = nt->OptionalHeader.DataDirectory[1].VirtualAddress;
    if (!rva) return NULL;
    for (d = (IMAGE_IMPORT_DESCRIPTOR *)(e + rva); d->Name; d++) {
        const char *n = (const char *)(e + d->Name), *k = "user32"; uint64_t *o, *t; while (*k && (*n | 32) == *k) { n++; k++; }
        if (*k || (*n && *n != '.') || !d->OriginalFirstThunk) continue;
        for (o = (uint64_t *)(e + d->OriginalFirstThunk), t = (uint64_t *)(e + d->FirstThunk); *o; o++, t++) if (!(*o >> 63)) { const char *a = (const char *)(e + *o + 2), *c = name; while (*c && *a == *c) { a++; c++; } if (!*c && !*a) return t; }
    }
    return NULL;
}
void sek_desk_install(const struct sek_host *host)
{
    static const struct { const char *name; void *fn; void **orig; } H[] = {      /* the two that see input first: nothing is answered from memory before they are in */
        { "GetMessageW", (void *)h_dget, (void **)&d_get }, { "PeekMessageW", (void *)h_dpeek, (void **)&d_peek }, { "GetAsyncKeyState", (void *)h_dkey, (void **)&d_key }, { "GetCursorPos", (void *)h_dgpos, (void **)&d_gpos },
        { "SetCursorPos", (void *)h_dspos, (void **)&d_spos }, { "ClipCursor", (void *)h_dclip, (void **)&d_clip }, { "ShowCursor", (void *)h_dshow, (void **)&d_show } };
    enum { N = sizeof H / sizeof *H }; uint64_t *sl[N]; char l[160]; int i;
    if ((int)GetPrivateProfileIntA("engine", "w1_desk", 0, host->ini) <= 0) return;
    if (GetPrivateProfileIntA("engine", "w1_cursor", 0, host->ini) > 0 || GetPrivateProfileIntA("engine", "w1_census", 0, host->ini) > 0 || GetPrivateProfileIntA("engine", "w1_long", 0, host->ini) > 0) { host->log("engine: w1_desk: off beside w1_cursor, w1_census or w1_long (same import slots)"); return; }
    for (i = 0; i < N; i++) if (!(sl[i] = d_slot(H[i].name))) { d_cat(d_cat(l, "engine: w1_desk: not imported, off: "), H[i].name); host->log(l); return; }
    d_host = host; d_tid = GetCurrentThreadId(); d_until = GetTickCount64() + DESK_HOLD; { HMODULE u = GetModuleHandleA("user32.dll"); d_fore = u ? (d_fore_t)(void *)GetProcAddress(u, "GetForegroundWindow") : NULL; }
    if (!d_fore) { host->log("engine: w1_desk: no GetForegroundWindow: off"); return; }
    for (i = 0; i < N; i++) {
        uint64_t v = (uint64_t)(uintptr_t)H[i].fn; *H[i].orig = (void *)(uintptr_t)*sl[i];
        if (!host->write("engine: w1_desk: import slot", (unsigned char *)sl[i], (const unsigned char *)&v, 8)) { d_off = 1; host->log("engine: w1_desk: a slot could not be written: off (what is hooked passes everything on)"); return; }
    }
    host->log("engine: w1_desk: on (key poll and cursor calls answered from memory while no mouse or keyboard is used)");
}
