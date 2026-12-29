/*
 * the game's button prompts (our notes §9). Off unless steam_stub.ini says otherwise.
 *
 * Sekiro shows keyboard/mouse or controller icons by a setting of its own, not by the device used: Options > Input Device
 * Options, "Set the device to display buttons for the Controls Guide." (Controller / Keyboard/Mouse). It is kept with the
 * player's saved options. The value is byte +0x717 of the key-config manager (0 = Controller, 1 = Keyboard/Mouse; PC test
 * 2026-12-22: setting it at run time switches the icons at once). The game sets it once, when the title loads the saved
 * options (about 27 s after start on the PC), and not again at Continue.
 *     [input]
 *     prompts=controller      or keyboard; anything else or no key: the game's own setting, nothing touched
 *     prompts_window=300      seconds after the manager exists in which the value is set to the wanted one
 * The app writes prompts= from its Menu ("Button prompts": Auto = controller unless a real keyboard is the only input).
 * Within the window the value is set whenever it differs (this covers the saved options loading over it); with
 * prompts=controller the first correction ends the watch, so a change the player makes in the game's menu afterwards stays
 * for the session. The game may write the corrected value into the save when it saves: that is the player's own save and
 * the value they asked for in our Menu.
 * The manager is found by pattern (patterns.txt "kgicon": the icon remap's "mov rax,[rip+manager]; cmp byte [rax+0x717],0").
 */
#include <windows.h>
#include <stdint.h>
#include "sek_input.h"
#include "patterns_gen.h"

static sek_input_log_fn s_log;
static volatile unsigned char *volatile *s_mgr;   /* the exe's global holding the key-config manager */
static int s_off, s_want, s_window;

static char *cat(char *p, const char *s) { while (*s) *p++ = *s++; *p = 0; return p; }
static char *dec(char *p, int64_t v)
{
    char t[24]; int n = 0;
    if (v < 0) { *p++ = '-'; v = -v; }
    do { t[n++] = (char)('0' + v % 10); v /= 10; } while (v);
    while (n) *p++ = t[--n];
    *p = 0; return p;
}
static void logs(const char *a, const char *b) { char l[220], *p; if (!s_log) return; p = cat(l, "input: "); p = cat(p, a); if (b) cat(p, b); s_log(l); }
static const char *name_of(int v) { return v ? "Keyboard/Mouse" : "Controller"; }

static DWORD WINAPI watch(void *arg)
{
    DWORD t0 = 0;
    int sets = 0;
    (void)arg;
    for (;;) {
        volatile unsigned char *m;
        Sleep(200);
        m = *s_mgr;
        if (!m) continue;
        if (!t0) t0 = GetTickCount();
        if (m[s_off] != (unsigned char)s_want) {
            char l[160], *p;
            unsigned char was = m[s_off];
            m[s_off] = (unsigned char)s_want;
            sets++;
            p = cat(l, "Controls Guide icons set to "); p = cat(p, name_of(s_want)); p = cat(p, " (the game had ");
            p = cat(p, name_of(was)); p = cat(p, ") after "); p = dec(p, (GetTickCount() - t0) / 1000); cat(p, " s");
            logs(l, NULL);
            if (s_want == 0) return 0;   /* the saved options were corrected: later changes are the player's */
        }
        if (GetTickCount() - t0 > (DWORD)s_window * 1000u) {
            logs(sets ? "Controls Guide watch ended: later changes in the game's menu stay" : "Controls Guide already as wanted: nothing set", NULL);
            return 0;
        }
    }
}

void sek_input_init(sek_input_log_fn log, sek_input_find_fn find, const char *dir)
{
    char ini[MAX_PATH + 32], v[32], *p;
    unsigned char *at;
    s_log = log;
    p = cat(ini, dir); cat(p, "steam_stub.ini");
    GetPrivateProfileStringA("input", "prompts", "", v, sizeof v, ini);
    if (!lstrcmpiA(v, "controller")) s_want = 0;
    else if (!lstrcmpiA(v, "keyboard")) s_want = 1;
    else return;
    s_window = (int)GetPrivateProfileIntA("input", "prompts_window", 300, ini);
    at = find("kgicon", k_kgicon_pat, (int)(sizeof k_kgicon_pat / sizeof k_kgicon_pat[0]));
    if (!at) { logs("Controls Guide pattern not found: the game's own setting stays", NULL); return; }
    s_mgr = (volatile unsigned char *volatile *)(at + 7 + *(int32_t *)(at + 3));
    s_off = *(int32_t *)(at + 9);
    if (s_off <= 0 || s_off > 0x10000) { logs("Controls Guide offset implausible: nothing set", NULL); return; }
    CloseHandle(CreateThread(NULL, 0, watch, NULL, 0, NULL));
    logs("Controls Guide icons wanted: ", name_of(s_want));
}
