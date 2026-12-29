/*
 * we stutter probes (our notes), built into the Steam stub (x86-64 Windows, no C runtime).
 * Logging only: nothing the game does is changed. Off by default; with dev_log=0 nothing is hooked and no thread runs.
 *
 * steam_stub.ini, [engine] section:
 *   dev_log=0     N > 0: the device-enumeration probe (PC mod lore: the engine re-scans its input devices on every
 *                 WM_DEVICECHANGE). Logs, through the stub's log (needs log=1):
 *                 - every IDirectInput8 EnumDevices / CreateDevice / FindDevice / EnumDevicesBySemantics call: time (us of
 *                   QueryPerformanceCounter, Wine: CLOCK_MONOTONIC, the frame log's clock), thread (main or not), duration,
 *                   devices listed, the exe call site (rva) - found through the IDirectInput8 vtable, which Wine shares
 *                   between all instances (patched once from our own instance, and again for any other vtable the game's
 *                   DirectInput8Create import returns);
 *                 - every WM_DEVICECHANGE / WM_INPUT_DEVICE_CHANGE the game's window receives (the game's own window
 *                   procedure is subclassed once it exists): wParam and how long the game took to handle it;
 *                 - every N s (minimum 5): the counts in that interval and XInputGetState per pad (calls, "not connected",
 *                   mean and largest us; the exe's XINPUT1_3 ordinal-2 import).
 *   dev_poke=0    test only, with dev_log: every N s (minimum 5) our thread sends the game window WM_DEVICECHANGE
 *                 (DBT_DEVNODES_CHANGED), as Windows broadcasts on any device change, to see whether the game re-scans and
 *                 what that costs.
 *   dev_cache=0   1 (the fix, test lever): the game's first EnumDevices of each kind runs as usual; every later one with the same
 *                 device type and flags is answered from that first call's device list (the same DIDEVICEINSTANCE records,
 *                 replayed to the game's callback) instead of a new scan of every HID device. The game's re-scan on
 *                 WM_DEVICECHANGE (4 EnumDevices on its main thread, 35-60 ms each on a PC) then costs microseconds. A
 *                 DirectInput pad plugged in after the first scan is not seen until the game restarts (XInput pads are
 *                 not DirectInput's). Needs no dev_log; with dev_log the replays are counted.
 *   io_log=0      N > 0: the file-read probe (asset streaming through Android's FUSE /sdcard vs app storage). The exe's
 *                 ReadFile and GetOverlappedResult imports are timed; every N s (minimum 5) per interval: reads, MB, total and
 *                 largest ms, on the init (main) thread and on the others; waits in GetOverlappedResult(wait=TRUE). Each read
 *                 or wait of io_slow ms or more (default 8) is logged on its own: t (us), thread, ms, bytes, file name.
 *                 Per interval also reads / MB / mean us per archive (Data1-5.bdt, other), and the exe's OodleLZ_Decompress
 *                 calls (oo2core_6_win64.dll, x64: run by FEX's JIT) per thread (tid, name): calls, MB in / out, total and
 *                 largest ms; and at ~1 and ~3 min every thread once: tid, name, the module its start address is in.
 *   io_names=0    1, with io_log: a thread that calls OodleLZ_Decompress is named "sek_oodle" and one that reads a DataN.bdt
 *                 "sek_read" (SetThreadDescription, once per thread, only if the game gave it no name). Wine passes the name
 *                 on to Linux (/proc/<pid>/task/<tid>/comm), so a sampler outside the game can tell those threads apart.
 *                 The name is the only change; a thread the game names later takes the game's name.
 *   io_trace=0    1, with io_log (2026-12-25, for our O_DIRECT question):
 *                 one line per read of a DataN.bdt into sek_io_trace.txt beside the stub (written by the io reporter every io_log s,
 *                 from a ring of 32768 records): t (us), tid, archive 1-5, overlapped 0/1, file offset, bytes asked, bytes got (a
 *                 synchronous read; 0 for an overlapped one), the buffer address's low 12 bits, us in ReadFile. A synchronous read's
 *                 offset is the file pointer, asked for once before the read (SetFilePointerEx, one more Wine call per read).
 *                 Report: python -I tools/analysis/io_trace_report.py <file>. Off: nothing allocated, no file.
 *   io_pin=       test lever, with io_log: a CPU mask in hex (e.g. 0x7 = CPUs 0-2): the same threads (the ones that call
 *                 OodleLZ_Decompress or read a DataN.bdt) get SetThreadAffinityMask(mask) at their first such call, logged
 *                 with the mask they had. Empty / 0 (default): nothing pinned. The game may pin them again later.
 * No pattern: the DirectInput and XInput slots are found by import name / ordinal, the window by its procedure being in the
 * exe. A missing piece is logged and only that part stays off.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>
#include "sek_engine.h"

void sek_stutter_install(const struct sek_host *host, int seconds, int poke, int cache);
void sek_io_install(const struct sek_host *host, int seconds, int slow_ms, int names, uint64_t pin);

static const struct sek_host *s_host;
static unsigned char *s_base;
static uint64_t s_size;
static DWORD s_main_tid;
static LARGE_INTEGER s_freq;
static int s_secs, s_poke, s_log, s_cache;

static char *t_cat(char *d, const char *s) { while (*s) *d++ = *s++; *d = 0; return d; }
static char *t_dec(char *d, uint64_t v) { char t[24]; int n = 0; do { t[n++] = (char)('0' + v % 10); v /= 10; } while (v); while (n) *d++ = t[--n]; *d = 0; return d; }
static char *t_hex(char *d, uint64_t v) { int i, s = 0; *d++ = '0'; *d++ = 'x'; for (i = 60; i >= 0; i -= 4) { int x = (int)(v >> i) & 15; if (x || s || !i) { *d++ = "0123456789abcdef"[x]; s = 1; } } *d = 0; return d; }
static void t_log(const char *s) { if (s_host && s_host->log) s_host->log(s); }
static uint64_t now_us(void) { LARGE_INTEGER c; QueryPerformanceCounter(&c); return (uint64_t)(c.QuadPart / s_freq.QuadPart) * 1000000u + (uint64_t)(c.QuadPart % s_freq.QuadPart) * 1000000u / (uint64_t)s_freq.QuadPart; }
static uint64_t rva_of(void *p) { unsigned char *q = (unsigned char *)p; return (q >= s_base && q < s_base + s_size) ? (uint64_t)(q - s_base) : 0; }

/* ---- import slots ---- */
static int dll_is(const char *dn, const char *dll)
{
    while (*dll) { char c = *dn++; if (c >= 'A' && c <= 'Z') c += 32; if (c != *dll++) return 0; }
    return !*dn || *dn == '.';
}
/* the exe's IAT slot of dll!name (name) or dll!#ord (name NULL) */
static uint64_t *slot_of(const char *dll, const char *name, int ord)
{
    IMAGE_NT_HEADERS64 *nt = (IMAGE_NT_HEADERS64 *)(s_base + ((IMAGE_DOS_HEADER *)s_base)->e_lfanew);
    IMAGE_DATA_DIRECTORY dd = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    IMAGE_IMPORT_DESCRIPTOR *id;
    if (!dd.VirtualAddress) return NULL;
    for (id = (IMAGE_IMPORT_DESCRIPTOR *)(s_base + dd.VirtualAddress); id->Name; id++) {
        IMAGE_THUNK_DATA64 *names; uint64_t *slots; int n;
        if (!dll_is((const char *)(s_base + id->Name), dll)) continue;
        names = (IMAGE_THUNK_DATA64 *)(s_base + (id->OriginalFirstThunk ? id->OriginalFirstThunk : id->FirstThunk));
        slots = (uint64_t *)(s_base + id->FirstThunk);
        for (n = 0; names[n].u1.AddressOfData; n++) {
            if (IMAGE_SNAP_BY_ORDINAL64(names[n].u1.Ordinal)) {
                if (!name && (int)IMAGE_ORDINAL64(names[n].u1.Ordinal) == ord) return &slots[n];
                continue;
            }
            if (name) {
                const char *fn = (const char *)((IMAGE_IMPORT_BY_NAME *)(s_base + names[n].u1.AddressOfData))->Name, *p = name;
                while (*fn && *fn == *p) { fn++; p++; }
                if (!*fn && !*p) return &slots[n];
            }
        }
    }
    return NULL;
}
static int put_ptr(void **at, void *v)   /* a data pointer write (IAT slot, vtable entry) */
{
    DWORD old;
    if (!VirtualProtect(at, 8, PAGE_READWRITE, &old)) return 0;
    *(void *volatile *)at = v;
    VirtualProtect(at, 8, old, &old);
    return 1;
}

/* ---- counters (interval; reset by the reporter) ---- */
static volatile LONG c_cached, c_enum, c_create, c_find, c_sem, c_devchg, c_enum_all;
#define PADS 4
static volatile LONG64 x_calls[PADS], x_absent[PADS], x_us[PADS], x_max[PADS];

/* ---- DirectInput: IDirectInput8 vtable slots 3 CreateDevice, 4 EnumDevices, 8 FindDevice, 9 EnumDevicesBySemantics ---- */
typedef HRESULT (WINAPI *create_fn)(void *self, const GUID *g, void **dev, void *outer);
typedef HRESULT (WINAPI *enum_fn)(void *self, DWORD type, void *cb, void *ref, DWORD flags);
typedef HRESULT (WINAPI *find_fn)(void *self, const GUID *cls, const void *name, GUID *out);
typedef HRESULT (WINAPI *sem_fn)(void *self, const void *user, void *fmt, void *cb, void *ref, DWORD flags);
typedef BOOL (CALLBACK *enumcb_fn)(const void *inst, void *ref);
#define VTS 4
#define DI_OK_ ((HRESULT)0)
static struct { void **vt; create_fn create; enum_fn enumd; find_fn find; sem_fn sem; } g_vt[VTS];
static volatile LONG g_nvt;
static int vt_index(void *self) { void **vt = *(void ***)self; int i; for (i = 0; i < g_nvt; i++) if (g_vt[i].vt == vt) return i; return -1; }

static void call_line_(const char *what, uint64_t t0, uint64_t dt, void *site, HRESULT hr, int devs, DWORD a1)
{
    char l[200], *p = t_cat(l, "engine: dev: ");
    p = t_cat(p, what); p = t_cat(p, " t="); p = t_dec(p, t0); p = t_cat(p, " us, ");
    p = t_cat(p, GetCurrentThreadId() == s_main_tid ? "init thread" : "tid "); if (GetCurrentThreadId() != s_main_tid) p = t_dec(p, GetCurrentThreadId());
    p = t_cat(p, ", "); p = t_dec(p, dt); p = t_cat(p, " us, site rva "); p = t_hex(p, rva_of(site));
    p = t_cat(p, ", hr "); p = t_hex(p, (uint32_t)hr);
    if (devs >= 0) { p = t_cat(p, ", type "); p = t_hex(p, a1); p = t_cat(p, ", devices "); p = t_dec(p, (uint64_t)devs); }
    t_log(l);
}
static void call_line(const char *what, uint64_t t0, uint64_t dt, void *site, HRESULT hr, int devs, DWORD a1)
{
    if (s_log) call_line_(what, t0, dt, site, hr, devs, a1);
}
/* dev_cache: per (vtable, type, flags) the first call's device records */
#define CKEYS 8
#define CDEVS 16
#define CREC 0x600
static struct ckey { int used, full, bad, vt; DWORD type, flags; int n; } g_ck[CKEYS];
static unsigned char g_crec[CKEYS][CDEVS][CREC];
struct enum_ctx { enumcb_fn cb; void *ref; int n; struct ckey *k; int key; };
static BOOL CALLBACK enum_cb(const void *inst, void *ref)
{
    struct enum_ctx *c = (struct enum_ctx *)ref;
    if (c->k && !c->k->bad) {
        DWORD sz = inst ? *(const DWORD *)inst : 0;
        if (c->n >= CDEVS || sz < 8 || sz > CREC) c->k->bad = 1;
        else { const unsigned char *q = (const unsigned char *)inst; DWORD j; for (j = 0; j < sz; j++) g_crec[c->key][c->n][j] = q[j]; }
    }
    c->n++;
    return c->cb(inst, c->ref);
}
static HRESULT WINAPI h_enum(void *self, DWORD type, void *cb, void *ref, DWORD flags)
{
    int i = vt_index(self); uint64_t t0 = now_us(); HRESULT hr; struct enum_ctx c;
    void *site = __builtin_return_address(0);
    if (i < 0) return E_FAIL;   /* not reached: our entry is only in vtables we patched */
    c.cb = (enumcb_fn)cb; c.ref = ref; c.n = 0; c.k = NULL; c.key = -1;
    if (s_cache && cb) {
        int j, fr = -1;
        for (j = 0; j < CKEYS; j++) {
            if (g_ck[j].used && g_ck[j].vt == i && g_ck[j].type == type && g_ck[j].flags == flags) break;
            if (!g_ck[j].used && fr < 0) fr = j;
        }
        if (j < CKEYS && g_ck[j].full) {   /* a repeat scan: replay the first call's records */
            int d; LONG k = InterlockedIncrement(&c_cached);
            for (d = 0; d < g_ck[j].n; d++) if (!((enumcb_fn)cb)(g_crec[j][d], ref)) break;
            InterlockedIncrement(&c_enum_all);
            if (k <= 3 || k % 100 == 0) {
                char l[160], *p = t_cat(l, "engine: dev_cache: EnumDevices answered from the cache (");
                p = t_dec(p, (uint64_t)k); p = t_cat(p, " so far), type "); p = t_hex(p, type); p = t_cat(p, ", devices ");
                p = t_dec(p, (uint64_t)g_ck[j].n); p = t_cat(p, ", "); p = t_dec(p, now_us() - t0); t_cat(p, " us"); t_log(l);
            }
            return DI_OK_;
        }
        if (j == CKEYS && fr >= 0) { j = fr; g_ck[j].used = 1; g_ck[j].vt = i; g_ck[j].type = type; g_ck[j].flags = flags; g_ck[j].bad = 0; g_ck[j].n = 0; }
        if (j < CKEYS && !g_ck[j].full) { c.k = &g_ck[j]; c.key = j; g_ck[j].bad = 0; }
    }
    hr = g_vt[i].enumd(self, type, cb ? (void *)enum_cb : NULL, cb ? (void *)&c : ref, flags);
    if (c.k && hr >= 0 && !c.k->bad) { c.k->n = c.n; c.k->full = 1; }
    InterlockedIncrement(&c_enum); InterlockedIncrement(&c_enum_all);
    call_line("EnumDevices", t0, now_us() - t0, site, hr, c.n, type);
    return hr;
}
static HRESULT WINAPI h_create(void *self, const GUID *g, void **dev, void *outer)
{
    int i = vt_index(self); uint64_t t0 = now_us(); HRESULT hr; void *site = __builtin_return_address(0);
    if (i < 0) return E_FAIL;
    hr = g_vt[i].create(self, g, dev, outer);
    InterlockedIncrement(&c_create);
    call_line("CreateDevice", t0, now_us() - t0, site, hr, -1, 0);
    return hr;
}
static HRESULT WINAPI h_find(void *self, const GUID *cls, const void *name, GUID *out)
{
    int i = vt_index(self); uint64_t t0 = now_us(); HRESULT hr; void *site = __builtin_return_address(0);
    if (i < 0) return E_FAIL;
    hr = g_vt[i].find(self, cls, name, out);
    InterlockedIncrement(&c_find);
    call_line("FindDevice", t0, now_us() - t0, site, hr, -1, 0);
    return hr;
}
static HRESULT WINAPI h_sem(void *self, const void *user, void *fmt, void *cb, void *ref, DWORD flags)
{
    int i = vt_index(self); uint64_t t0 = now_us(); HRESULT hr; void *site = __builtin_return_address(0);
    if (i < 0) return E_FAIL;
    hr = g_vt[i].sem(self, user, fmt, cb, ref, flags);
    InterlockedIncrement(&c_sem);
    call_line("EnumDevicesBySemantics", t0, now_us() - t0, site, hr, -1, 0);
    return hr;
}
static void vt_patch(void *obj, const char *who)
{
    void **vt = *(void ***)obj; int i; LONG n;
    char l[120], *p;
    for (i = 0; i < g_nvt; i++) if (g_vt[i].vt == vt) return;
    if (vt[4] == (void *)h_enum) return;
    n = g_nvt;
    if (n >= VTS) { t_log("engine: dev: too many IDirectInput8 vtables: one not patched"); return; }
    g_vt[n].vt = vt; g_vt[n].create = (create_fn)vt[3]; g_vt[n].enumd = (enum_fn)vt[4]; g_vt[n].find = (find_fn)vt[8]; g_vt[n].sem = (sem_fn)vt[9];
    g_nvt = n + 1;   /* published before the entries point at us */
    if (!put_ptr(&vt[3], (void *)h_create) || !put_ptr(&vt[4], (void *)h_enum) || !put_ptr(&vt[8], (void *)h_find) || !put_ptr(&vt[9], (void *)h_sem)) {
        t_log("engine: dev: an IDirectInput8 vtable could not be written"); return;
    }
    p = t_cat(l, "engine: dev: IDirectInput8 vtable patched ("); p = t_cat(p, who); t_cat(p, ")"); t_log(l);
}
typedef HRESULT (WINAPI *di8_fn)(HINSTANCE, DWORD, const GUID *, void **, void *);
static di8_fn o_di8;
static const GUID IID_DI8W = { 0xBF798031, 0x483A, 0x4DA2, { 0xAA, 0x99, 0x5D, 0x64, 0xED, 0x36, 0x97, 0x00 } };
static const GUID IID_DI8A = { 0xBF798030, 0x483A, 0x4DA2, { 0xAA, 0x99, 0x5D, 0x64, 0xED, 0x36, 0x97, 0x00 } };
static HRESULT WINAPI h_di8(HINSTANCE hi, DWORD ver, const GUID *riid, void **out, void *outer)
{
    uint64_t t0 = now_us(); HRESULT hr = o_di8(hi, ver, riid, out, outer);
    char l[160], *p = t_cat(l, "engine: dev: DirectInput8Create t="); p = t_dec(p, t0); p = t_cat(p, " us, version ");
    p = t_hex(p, ver); p = t_cat(p, ", hr "); p = t_hex(p, (uint32_t)hr); p = t_cat(p, ", site rva "); t_hex(p, rva_of(__builtin_return_address(0)));
    t_log(l);
    if (hr >= 0 && out && *out) vt_patch(*out, "the game's DirectInput8Create");
    return hr;
}
static void di_install(void)
{
    uint64_t *slot = slot_of("dinput8", "DirectInput8Create", 0);
    HMODULE m = LoadLibraryA("dinput8.dll");
    di8_fn real = m ? (di8_fn)(void *)GetProcAddress(m, "DirectInput8Create") : NULL;
    void *obj;
    if (!real) { t_log("engine: dev: no dinput8!DirectInput8Create: DirectInput part off"); return; }
    /* the shared vtables, from our own instances (the game may have created its own before SteamAPI_Init) */
    obj = NULL; if (real(GetModuleHandleA(NULL), 0x0800, &IID_DI8W, &obj, NULL) >= 0 && obj) { vt_patch(obj, "own W"); ((ULONG (WINAPI *)(void *))(*(void ***)obj)[2])(obj); }
    obj = NULL; if (real(GetModuleHandleA(NULL), 0x0800, &IID_DI8A, &obj, NULL) >= 0 && obj) { vt_patch(obj, "own A"); ((ULONG (WINAPI *)(void *))(*(void ***)obj)[2])(obj); }
    if (slot) { o_di8 = (di8_fn)(void *)*slot; if (!put_ptr((void **)slot, (void *)h_di8)) { o_di8 = NULL; t_log("engine: dev: DirectInput8Create import not hooked"); } }
    else t_log("engine: dev: the exe does not import DirectInput8Create by name");
}

/* ---- XInputGetState (XINPUT1_3 ordinal 2) ---- */
typedef DWORD (WINAPI *xget_fn)(DWORD pad, void *state);
static xget_fn o_xget;
static DWORD WINAPI h_xget(DWORD pad, void *state)
{
    uint64_t t0 = now_us(); DWORD r = o_xget(pad, state); LONG64 dt = (LONG64)(now_us() - t0), m;
    if (pad < PADS) {
        InterlockedIncrement64(&x_calls[pad]);
        if (r == ERROR_DEVICE_NOT_CONNECTED) InterlockedIncrement64(&x_absent[pad]);
        InterlockedAdd64(&x_us[pad], dt);
        while ((m = x_max[pad]) < dt && InterlockedCompareExchange64(&x_max[pad], dt, m) != m) {}
    }
    return r;
}
static void xi_install(void)
{
    uint64_t *slot = slot_of("xinput1_3", NULL, 2);
    if (!slot) { t_log("engine: dev: no XINPUT1_3 #2 import: XInput part off"); return; }
    o_xget = (xget_fn)(void *)*slot;
    if (!put_ptr((void **)slot, (void *)h_xget)) { o_xget = NULL; t_log("engine: dev: XInputGetState import not hooked"); }
}

/* ---- the game window: subclassed for WM_DEVICECHANGE (0x219) / WM_INPUT_DEVICE_CHANGE (0xFE) ---- */
typedef LONG_PTR (WINAPI *getwl_fn)(HWND, int);
typedef LONG_PTR (WINAPI *setwl_fn)(HWND, int, LONG_PTR);
typedef LRESULT (WINAPI *callwp_fn)(WNDPROC, HWND, UINT, WPARAM, LPARAM);
typedef BOOL (WINAPI *enumw_fn)(WNDENUMPROC, LPARAM);
typedef DWORD (WINAPI *wtpid_fn)(HWND, LPDWORD);
typedef LRESULT (WINAPI *smto_fn)(HWND, UINT, WPARAM, LPARAM, UINT, UINT, PDWORD_PTR);
static getwl_fn u_getwl; static setwl_fn u_setwl; static callwp_fn u_callwp; static enumw_fn u_enumw; static wtpid_fn u_wtpid; static smto_fn u_smto;
static WNDPROC o_wndproc;
static HWND g_hwnd;
static LRESULT CALLBACK h_wndproc(HWND h, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == 0x219 || msg == 0xFE) {
        uint64_t t0 = now_us(); LONG e0 = c_enum_all; LRESULT r = u_callwp(o_wndproc, h, msg, wp, lp);
        char l[160], *p = t_cat(l, msg == 0x219 ? "engine: dev: WM_DEVICECHANGE" : "engine: dev: WM_INPUT_DEVICE_CHANGE");
        p = t_cat(p, " t="); p = t_dec(p, t0); p = t_cat(p, " us, wParam "); p = t_hex(p, (uint64_t)wp);
        p = t_cat(p, ", handled in "); p = t_dec(p, now_us() - t0); p = t_cat(p, " us, EnumDevices inside "); t_dec(p, (uint64_t)(c_enum_all - e0));
        InterlockedIncrement(&c_devchg);
        t_log(l);
        return r;
    }
    return u_callwp(o_wndproc, h, msg, wp, lp);
}
static BOOL CALLBACK find_game_window(HWND h, LPARAM lp)
{
    DWORD pid = 0; (void)lp;
    u_wtpid(h, &pid);
    if (pid == GetCurrentProcessId() && rva_of((void *)u_getwl(h, GWLP_WNDPROC))) { g_hwnd = h; return FALSE; }
    return TRUE;
}
static int wnd_try(void)
{
    char l[120], *p;
    g_hwnd = NULL;
    u_enumw(find_game_window, 0);
    if (!g_hwnd) return 0;
    o_wndproc = (WNDPROC)u_getwl(g_hwnd, GWLP_WNDPROC);
    u_setwl(g_hwnd, GWLP_WNDPROC, (LONG_PTR)h_wndproc);
    p = t_cat(l, "engine: dev: game window subclassed, its procedure at rva "); t_hex(p, rva_of((void *)o_wndproc)); t_log(l);
    return 1;
}

/* ---- the reporter thread: window search, pokes, interval lines ---- */
static DWORD WINAPI reporter(LPVOID arg)
{
    uint64_t last = now_us(), last_poke = now_us(); int have_wnd = 0, i;
    (void)arg;
    for (;;) {
        Sleep(have_wnd ? 1000 : 250);
        if (!have_wnd && u_enumw) have_wnd = wnd_try();
        if (have_wnd && s_poke && now_us() - last_poke >= (uint64_t)s_poke * 1000000u) {
            DWORD_PTR res; uint64_t t0 = now_us(); char l[120], *p;
            last_poke = t0;
            u_smto(g_hwnd, 0x219, 7 /* DBT_DEVNODES_CHANGED */, 0, SMTO_NORMAL, 5000, &res);
            p = t_cat(l, "engine: dev: poke sent t="); p = t_dec(p, t0); p = t_cat(p, " us, returned after "); p = t_dec(p, now_us() - t0); t_cat(p, " us"); t_log(l);
        }
        if (now_us() - last >= (uint64_t)s_secs * 1000000u) {
            char l[400], *p = t_cat(l, "engine: dev: "); last = now_us();
            p = t_dec(p, (uint64_t)s_secs); p = t_cat(p, " s: EnumDevices "); p = t_dec(p, (uint64_t)InterlockedExchange(&c_enum, 0));
            p = t_cat(p, ", CreateDevice "); p = t_dec(p, (uint64_t)InterlockedExchange(&c_create, 0));
            p = t_cat(p, ", FindDevice "); p = t_dec(p, (uint64_t)InterlockedExchange(&c_find, 0));
            p = t_cat(p, ", BySemantics "); p = t_dec(p, (uint64_t)InterlockedExchange(&c_sem, 0));
            p = t_cat(p, ", from the cache "); p = t_dec(p, (uint64_t)InterlockedExchange(&c_cached, 0));
            p = t_cat(p, ", device messages "); p = t_dec(p, (uint64_t)InterlockedExchange(&c_devchg, 0));
            p = t_cat(p, have_wnd ? "" : " (no window yet)");
            for (i = 0; i < PADS && o_xget; i++) {
                LONG64 n = InterlockedExchange64(&x_calls[i], 0), ab = InterlockedExchange64(&x_absent[i], 0), us = InterlockedExchange64(&x_us[i], 0), mx = InterlockedExchange64(&x_max[i], 0);
                if (!n) continue;
                p = t_cat(p, "; xinput pad"); p = t_dec(p, (uint64_t)i); p = t_cat(p, " "); p = t_dec(p, (uint64_t)n); p = t_cat(p, " calls (");
                p = t_dec(p, (uint64_t)ab); p = t_cat(p, " absent), mean "); p = t_dec(p, (uint64_t)(us / n)); p = t_cat(p, " max "); p = t_dec(p, (uint64_t)mx); p = t_cat(p, " us");
            }
            t_log(l);
        }
    }
}

/* ---- file reads (io_log) ---- */
typedef BOOL (WINAPI *readfile_fn)(HANDLE, LPVOID, DWORD, LPDWORD, LPOVERLAPPED);
typedef BOOL (WINAPI *ovres_fn)(HANDLE, LPOVERLAPPED, LPDWORD, BOOL);
typedef DWORD (WINAPI *fpath_fn)(HANDLE, LPWSTR, DWORD, DWORD);
static readfile_fn o_read; static ovres_fn o_ovres; static fpath_fn k_fpath;
/* io_trace: a ring of archive-read records, flushed by the io reporter */
struct io_rec { uint64_t t, off; uint32_t tid, n, got, dt; uint16_t al; uint8_t cls, ov; volatile LONG done; };
#define IOT_N 32768
static int io_trace; static struct io_rec *iot; static volatile LONG iot_i; static LONG iot_out, iot_stall; static HANDLE iot_f;
static volatile LONG64 iot_lost;
void sek_io_trace(int on) { io_trace = on > 0; }   /* before sek_io_install */
static int io_secs, io_slow_us, io_names; static uint64_t io_pin;
typedef HRESULT (WINAPI *std_fn)(HANDLE, PCWSTR);
static std_fn k_std;
static char *thread_name(char *p, DWORD tid);   /* below */
#define NT 32
static volatile LONG n_tid[NT];   /* threads already looked at (named or not) */
static void name_once(const WCHAR *name)   /* first such call on a thread: the name (io_names) and the pin (io_pin) */
{
    LONG me = (LONG)GetCurrentThreadId(); int i;
    for (i = 0; i < NT; i++) {
        LONG cur = n_tid[i];
        if (cur == me) return;
        if (cur == 0 && InterlockedCompareExchange(&n_tid[i], me, 0) == 0) break;
    }
    if (i == NT) return;   /* table full: no more names */
    if (io_pin) {
        DWORD_PTR old = SetThreadAffinityMask(GetCurrentThread(), (DWORD_PTR)io_pin);
        char l[160], *p = t_cat(l, "engine: io: pinned tid "); p = t_dec(p, (uint64_t)me); p = t_cat(p, name[4] == 'o' ? " (oodle)" : " (read)");
        p = t_cat(p, " to "); p = t_hex(p, io_pin); p = t_cat(p, old ? ", it had " : ", refused"); if (old) t_hex(p, (uint64_t)old); t_log(l);
    }
    if (io_names) {
        char c[48], *e = thread_name(c, (DWORD)me);
        if (e == c && k_std) k_std(GetCurrentThread(), name);   /* not if the game named it already */
    }
}
/* [0] init thread, [1] others */
static volatile LONG64 r_n[2], r_bytes[2], r_us[2], r_max[2], w_n[2], w_us[2], w_max[2];
static char *oodle_part(char *p);   /* below: the OodleLZ_Decompress hook */
static void *volatile o_oodle_set;
/* per archive: class 1..5 = DataN.bdt, 0 = any other file; handles classified once (GetFinalPathNameByHandleW) */
#define HCLS 64
static HANDLE h_tab[HCLS]; static volatile LONG h_cls[HCLS]; static volatile LONG h_used;
static volatile LONG64 f_n[6], f_bytes[6], f_us[6];
static int file_class(HANDLE h)
{
    LONG i, n = h_used; WCHAR w[160]; DWORD len; int c = 0;
    for (i = 0; i < n && i < HCLS; i++) if (h_tab[i] == h) return (int)h_cls[i];
    len = k_fpath ? k_fpath(h, w, 159, 0) : 0;
    if (len >= 9 && len < 159) {   /* ...DataN.bdt, any case */
        const WCHAR *e = w + len - 9;
        if ((e[0] | 32) == 'd' && (e[1] | 32) == 'a' && (e[2] | 32) == 't' && (e[3] | 32) == 'a' && e[4] >= '1' && e[4] <= '5'
            && e[5] == '.' && (e[6] | 32) == 'b' && (e[7] | 32) == 'd' && (e[8] | 32) == 't') c = e[4] - '0';
    }
    i = InterlockedIncrement(&h_used) - 1;
    if (i < HCLS) { h_cls[i] = c; h_tab[i] = h; }   /* a racing reader may miss it once and classify again: harmless */
    return c;
}
static void io_max(volatile LONG64 *m, LONG64 v) { LONG64 o; while ((o = *m) < v && InterlockedCompareExchange64(m, v, o) != o) {} }
static void slow_line(const char *what, uint64_t t0, uint64_t dt, uint64_t bytes, HANDLE h)
{
    char l[400], *p = t_cat(l, "engine: io: slow "); WCHAR w[160]; DWORD n = 0, i;
    p = t_cat(p, what); p = t_cat(p, " t="); p = t_dec(p, t0); p = t_cat(p, " us, ");
    p = t_cat(p, GetCurrentThreadId() == s_main_tid ? "init thread" : "tid "); if (GetCurrentThreadId() != s_main_tid) p = t_dec(p, GetCurrentThreadId());
    p = t_cat(p, ", "); p = t_dec(p, dt / 1000); p = t_cat(p, "."); p = t_dec(p, (dt % 1000) / 100); p = t_cat(p, " ms, ");
    p = t_dec(p, bytes); p = t_cat(p, " bytes, ");
    if (k_fpath) n = k_fpath(h, w, 159, 0);
    if (n && n < 159) { DWORD st = n > 100 ? n - 100 : 0; for (i = st; i < n; i++) *p++ = w[i] < 128 ? (char)w[i] : '?'; *p = 0; }
    else t_cat(p, "?");
    t_log(l);
}
/* Busy thread-microseconds of the hooked Oodle calls [0] and archive reads [1] up to now, for the wait loggers (w1_long,
 * our late-frame census): done = finished calls' us; in-flight calls add now - start. Busy over a window = the
 * difference of two calls. Three interlocked adds per call; 0 when io_log is off (no hooks). */
static volatile LONG64 b_done[2], b_in_n[2], b_in_sum[2];
static void busy_in(int w, uint64_t t0) { InterlockedIncrement64(&b_in_n[w]); InterlockedAdd64(&b_in_sum[w], (LONG64)t0); }
static void busy_out(int w, uint64_t t0, LONG64 dt) { InterlockedAdd64(&b_done[w], dt); InterlockedAdd64(&b_in_sum[w], -(LONG64)t0); InterlockedDecrement64(&b_in_n[w]); }
uint64_t sek_io_busy(int which, uint64_t now, int *in_flight)
{
    LONG64 d, n, sm, t; int k = which & 1, tries;
    for (tries = 0; tries < 8; tries++) {   /* three counters moved by other threads: read until two reads agree */
        d = b_done[k]; n = b_in_n[k]; sm = b_in_sum[k];
        if (d == b_done[k] && n == b_in_n[k] && sm == b_in_sum[k]) break;
    }
    t = n > 0 ? n * (LONG64)now - sm : 0;
    if (t < 0 || n < 0) t = 0;   /* a call that began after 'now' (or a torn read): no in-flight time */
    if (in_flight) *in_flight = n > 0 ? (int)n : 0;
    return (uint64_t)(d + t);
}
uint64_t sek_io_now_us(void) { return s_freq.QuadPart ? now_us() : 0; }
static BOOL WINAPI h_read(HANDLE h, LPVOID buf, DWORD n, LPDWORD got, LPOVERLAPPED ov)
{
    uint64_t t0 = now_us(), off = 0; BOOL r; LONG64 dt; int k = GetCurrentThreadId() != s_main_tid, cl = file_class(h);
    if (cl && iot) {
        if (ov) off = ((uint64_t)ov->OffsetHigh << 32) | ov->Offset;
        else { LARGE_INTEGER z, pos; z.QuadPart = 0; pos.QuadPart = 0; if (SetFilePointerEx(h, z, &pos, FILE_CURRENT)) off = (uint64_t)pos.QuadPart; }
        t0 = now_us();
    }
    if (cl) busy_in(1, t0);
    r = o_read(h, buf, n, got, ov); dt = (LONG64)(now_us() - t0);
    if (cl) busy_out(1, t0, dt);
    if (cl && iot) {
        struct io_rec *e = &iot[(uint32_t)(InterlockedIncrement(&iot_i) - 1) & (IOT_N - 1)];
        if (InterlockedOr(&e->done, 0)) InterlockedIncrement64(&iot_lost);   /* not yet written out: the ring is full (never seen) */
        else { e->t = t0; e->off = off; e->tid = GetCurrentThreadId(); e->n = n; e->got = (!ov && r && got) ? *got : 0; e->dt = (uint32_t)dt;
               e->al = (uint16_t)((uintptr_t)buf & 0xfff); e->cls = (uint8_t)cl; e->ov = ov ? 1 : 0; InterlockedExchange(&e->done, 1); }
    }
    InterlockedIncrement64(&r_n[k]); InterlockedAdd64(&r_bytes[k], n); InterlockedAdd64(&r_us[k], dt); io_max(&r_max[k], dt);
    InterlockedIncrement64(&f_n[cl]); InterlockedAdd64(&f_bytes[cl], n); InterlockedAdd64(&f_us[cl], dt);
    if (dt >= io_slow_us) slow_line(ov ? "ReadFile (overlapped)" : "ReadFile", t0, (uint64_t)dt, n, h);
    if ((io_names || io_pin) && cl) name_once(L"sek_read");
    return r;
}
static BOOL WINAPI h_ovres(HANDLE h, LPOVERLAPPED ov, LPDWORD got, BOOL wait)
{
    uint64_t t0; BOOL r; LONG64 dt; int k;
    if (!wait) return o_ovres(h, ov, got, wait);
    t0 = now_us(); r = o_ovres(h, ov, got, wait); dt = (LONG64)(now_us() - t0); k = GetCurrentThreadId() != s_main_tid;
    InterlockedIncrement64(&w_n[k]); InterlockedAdd64(&w_us[k], dt); io_max(&w_max[k], dt);
    if (dt >= io_slow_us) slow_line("GetOverlappedResult wait", t0, (uint64_t)dt, got ? *got : 0, h);
    return r;
}
static char *io_part(char *p, const char *who, int k)
{
    LONG64 n = InterlockedExchange64(&r_n[k], 0), b = InterlockedExchange64(&r_bytes[k], 0), us = InterlockedExchange64(&r_us[k], 0), mx = InterlockedExchange64(&r_max[k], 0);
    LONG64 wn = InterlockedExchange64(&w_n[k], 0), wus = InterlockedExchange64(&w_us[k], 0), wmx = InterlockedExchange64(&w_max[k], 0);
    p = t_cat(p, who); p = t_cat(p, " reads "); p = t_dec(p, (uint64_t)n); p = t_cat(p, ", ");
    p = t_dec(p, (uint64_t)(b >> 20)); p = t_cat(p, " MB, "); p = t_dec(p, (uint64_t)(us / 1000)); p = t_cat(p, " ms (max ");
    p = t_dec(p, (uint64_t)(mx / 1000)); p = t_cat(p, "."); p = t_dec(p, (uint64_t)((mx % 1000) / 100)); p = t_cat(p, "), waits ");
    p = t_dec(p, (uint64_t)wn); p = t_cat(p, " "); p = t_dec(p, (uint64_t)(wus / 1000)); p = t_cat(p, " ms (max ");
    p = t_dec(p, (uint64_t)(wmx / 1000)); p = t_cat(p, "."); p = t_dec(p, (uint64_t)((wmx % 1000) / 100)); return t_cat(p, ")");
}
static int io_reports;
static void thread_census(void);
static void iot_flush(void)   /* the io reporter's thread only */
{
    static char b[65536]; DWORD w; int n = 0;
    for (;;) {
        struct io_rec *e = &iot[(uint32_t)iot_out & (IOT_N - 1)]; char *p;
        if (!InterlockedOr(&e->done, 0)) {   /* a slot taken but not filled: wait one round, then skip it (a dropped record) */
            if (iot_out == InterlockedOr(&iot_i, 0)) break;
            if (iot_stall != iot_out + 1) { iot_stall = iot_out + 1; break; }
            InterlockedIncrement64(&iot_lost); iot_out++; continue;
        }
        p = b + n; p = t_dec(p, e->t); *p++ = ' '; p = t_dec(p, e->tid); *p++ = ' '; p = t_dec(p, e->cls); *p++ = ' '; p = t_dec(p, e->ov); *p++ = ' ';
        p = t_dec(p, e->off); *p++ = ' '; p = t_dec(p, e->n); *p++ = ' '; p = t_dec(p, e->got); *p++ = ' '; p = t_dec(p, e->al); *p++ = ' ';
        p = t_dec(p, e->dt); *p++ = '\n'; n = (int)(p - b);
        InterlockedExchange(&e->done, 0); iot_out++;
        if (n > (int)sizeof b - 200) { WriteFile(iot_f, b, (DWORD)n, &w, NULL); n = 0; }
    }
    if (n) WriteFile(iot_f, b, (DWORD)n, &w, NULL);
    if (iot_lost) { static LONG64 said; if (iot_lost != said) { char l[100], *q = t_cat(l, "engine: io_trace: records lost "); t_dec(q, (uint64_t)iot_lost); t_log(l); said = iot_lost; } }
}
static DWORD WINAPI io_reporter(LPVOID arg)
{
    (void)arg;
    for (;;) {
        char l[800], *p;
        Sleep((DWORD)io_secs * 1000);
        if (iot) iot_flush();
        p = t_cat(l, "engine: io: "); p = t_dec(p, (uint64_t)io_secs); p = t_cat(p, " s to t="); p = t_dec(p, now_us()); p = t_cat(p, " us: ");
        p = io_part(p, "init thread", 0); p = t_cat(p, "; "); p = io_part(p, "others", 1);
        {   /* per archive: reads / MB / mean us per read */
            int c;
            for (c = 0; c < 6; c++) {
                LONG64 fn = InterlockedExchange64(&f_n[c], 0), fb = InterlockedExchange64(&f_bytes[c], 0), fu = InterlockedExchange64(&f_us[c], 0);
                if (!fn) continue;
                p = t_cat(p, c ? "; Data" : "; other"); if (c) p = t_dec(p, (uint64_t)c); p = t_cat(p, " ");
                p = t_dec(p, (uint64_t)fn); p = t_cat(p, " reads "); p = t_dec(p, (uint64_t)(fb >> 20)); p = t_cat(p, " MB mean ");
                p = t_dec(p, (uint64_t)(fu / fn)); p = t_cat(p, " us");
            }
        }
        if (o_oodle_set) p = oodle_part(p);
        t_log(l);
        if (++io_reports == 60 / io_secs || io_reports == 180 / io_secs) thread_census();   /* at ~1 and ~3 min */
    }
}
/* OodleLZ_Decompress (14 integer/pointer arguments in the x64 ABI): timed per call */
typedef int64_t (WINAPI *oodle_fn)(uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t,
                                   uint64_t, uint64_t, uint64_t, uint64_t);
static oodle_fn o_oodle;
/* per decompressing thread: up to ZT threads by Windows tid (the first come keep their slots) */
#define ZT 16
static volatile LONG z_tid[ZT];
static volatile LONG64 z_n[ZT], z_comp[ZT], z_raw[ZT], z_us[ZT], z_max[ZT];
static int64_t WINAPI h_oodle(uint64_t a1, uint64_t a2, uint64_t a3, uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7, uint64_t a8,
                              uint64_t a9, uint64_t a10, uint64_t a11, uint64_t a12, uint64_t a13, uint64_t a14)
{
    uint64_t t0 = now_us(); int64_t r; LONG64 dt; LONG me = (LONG)GetCurrentThreadId(); int k;
    busy_in(0, t0);
    r = o_oodle(a1, a2, a3, a4, a5, a6, a7, a8, a9, a10, a11, a12, a13, a14);
    dt = (LONG64)(now_us() - t0); busy_out(0, t0, dt);
    for (k = 0; k < ZT; k++) {
        LONG cur = z_tid[k];
        if (cur == 0) cur = InterlockedCompareExchange(&z_tid[k], me, 0) == 0 ? me : z_tid[k];
        if (cur == me) break;
    }
    if (k == ZT) k = ZT - 1;   /* overflow: counted in the last slot */
    InterlockedIncrement64(&z_n[k]); InterlockedAdd64(&z_comp[k], (LONG64)a2); InterlockedAdd64(&z_raw[k], (LONG64)a4);
    InterlockedAdd64(&z_us[k], dt); io_max(&z_max[k], dt);
    if (io_names || io_pin) name_once(L"sek_oodle");
    return r;
}
typedef HRESULT (WINAPI *gtd_fn)(HANDLE, PWSTR *);
static gtd_fn k_gtd;
static char *thread_name(char *p, DWORD tid)
{
    HANDLE h; PWSTR w = NULL; int i;
    if (k_gtd && (h = OpenThread(THREAD_QUERY_LIMITED_INFORMATION, FALSE, tid))) {
        if (k_gtd(h, &w) >= 0 && w) { for (i = 0; w[i] && i < 40; i++) *p++ = w[i] < 128 && w[i] >= 32 ? (char)w[i] : '?'; *p = 0; LocalFree(w); }
        CloseHandle(h);
    }
    return p;
}
static char *oodle_part(char *p)
{
    int k;
    for (k = 0; k < ZT; k++) {
        LONG64 n, comp, raw, us, mx;
        if (!z_tid[k] || !z_n[k]) continue;
        n = InterlockedExchange64(&z_n[k], 0); comp = InterlockedExchange64(&z_comp[k], 0); raw = InterlockedExchange64(&z_raw[k], 0);
        us = InterlockedExchange64(&z_us[k], 0); mx = InterlockedExchange64(&z_max[k], 0);
        p = t_cat(p, "; oodle tid "); p = t_dec(p, (uint64_t)z_tid[k]);
        p = t_cat(p, (DWORD)z_tid[k] == s_main_tid ? " (init thread) " : " ("); if ((DWORD)z_tid[k] != s_main_tid) { p = thread_name(p, (DWORD)z_tid[k]); p = t_cat(p, ") "); }
        p = t_dec(p, (uint64_t)n); p = t_cat(p, " calls "); p = t_dec(p, (uint64_t)(comp >> 20)); p = t_cat(p, " MB in ");
        p = t_dec(p, (uint64_t)(raw >> 20)); p = t_cat(p, " MB out "); p = t_dec(p, (uint64_t)(us / 1000)); p = t_cat(p, " ms (max ");
        p = t_dec(p, (uint64_t)(mx / 1000)); p = t_cat(p, "."); p = t_dec(p, (uint64_t)((mx % 1000) / 100)); p = t_cat(p, ")");
    }
    return p;
}
/* every thread of the process once: Windows tid, name, and the module its start address is in (+ offset) */
typedef HANDLE (WINAPI *snap_fn)(DWORD, DWORD);
typedef BOOL (WINAPI *t32_fn)(HANDLE, void *);
typedef LONG (WINAPI *ntqit_fn)(HANDLE, int, PVOID, ULONG, PULONG);
struct te32 { DWORD dwSize, cntUsage, th32ThreadID, th32OwnerProcessID; LONG tpBasePri, tpDeltaPri; DWORD dwFlags; };
static void thread_census(void)
{
    HMODULE k = GetModuleHandleA("kernel32.dll"), nt = GetModuleHandleA("ntdll.dll");
    snap_fn snap = k ? (snap_fn)(void *)GetProcAddress(k, "CreateToolhelp32Snapshot") : NULL;
    t32_fn first = k ? (t32_fn)(void *)GetProcAddress(k, "Thread32First") : NULL, next = k ? (t32_fn)(void *)GetProcAddress(k, "Thread32Next") : NULL;
    ntqit_fn q = nt ? (ntqit_fn)(void *)GetProcAddress(nt, "NtQueryInformationThread") : NULL;
    HANDLE s; struct te32 te;
    if (!snap || !first || !next || !q) { t_log("engine: io: thread census not available"); return; }
    s = snap(4 /* TH32CS_SNAPTHREAD */, 0);
    if (s == INVALID_HANDLE_VALUE) return;
    te.dwSize = sizeof te;
    for (BOOL ok = first(s, &te); ok; te.dwSize = sizeof te, ok = next(s, &te)) {
        char l[400], *p; HANDLE h; void *start = NULL; HMODULE mod = NULL; WCHAR mp[MAX_PATH]; DWORD ml = 0, i, st = 0;
        if (te.th32OwnerProcessID != GetCurrentProcessId()) continue;
        if ((h = OpenThread(THREAD_QUERY_INFORMATION, FALSE, te.th32ThreadID))) { q(h, 9 /* ThreadQuerySetWin32StartAddress */, &start, sizeof start, NULL); CloseHandle(h); }
        if (start && GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCWSTR)start, &mod))
            ml = GetModuleFileNameW(mod, mp, MAX_PATH);
        p = t_cat(l, "engine: io: thread "); p = t_dec(p, te.th32ThreadID); p = t_cat(p, " \"");
        p = thread_name(p, te.th32ThreadID); p = t_cat(p, "\" starts in ");
        if (ml) { for (i = 0; i < ml; i++) if (mp[i] == '\\' || mp[i] == '/') st = i + 1; for (i = st; i < ml; i++) *p++ = mp[i] < 128 ? (char)mp[i] : '?'; *p = 0;
                  p = t_cat(p, "+"); p = t_hex(p, (uint64_t)((unsigned char *)start - (unsigned char *)mod)); }
        else { p = t_cat(p, "? "); p = t_hex(p, (uint64_t)(uintptr_t)start); }
        t_log(l);
    }
    CloseHandle(s);
}
static void io_common(const struct sek_host *host);
void sek_io_install(const struct sek_host *host, int seconds, int slow_ms, int names, uint64_t pin)
{
    uint64_t *rs, *ws; HANDLE t; HMODULE k;
    io_common(host);
    if (!s_freq.QuadPart) return;
    io_secs = seconds < 5 ? (seconds == 1 ? 20 : 5) : seconds;
    io_slow_us = (slow_ms > 0 ? slow_ms : 8) * 1000;
    k = GetModuleHandleA("kernel32.dll");
    k_fpath = k ? (fpath_fn)(void *)GetProcAddress(k, "GetFinalPathNameByHandleW") : NULL;
    k_gtd = k ? (gtd_fn)(void *)GetProcAddress(k, "GetThreadDescription") : NULL;
    if (!k_gtd) { HMODULE kb = GetModuleHandleA("kernelbase.dll"); k_gtd = kb ? (gtd_fn)(void *)GetProcAddress(kb, "GetThreadDescription") : NULL; }
    if (names) {
        k_std = k ? (std_fn)(void *)GetProcAddress(k, "SetThreadDescription") : NULL;
        if (!k_std) { HMODULE kb = GetModuleHandleA("kernelbase.dll"); k_std = kb ? (std_fn)(void *)GetProcAddress(kb, "SetThreadDescription") : NULL; }
        io_names = k_std && k_gtd;
        t_log(io_names ? "engine: io: thread names on (sek_oodle, sek_read)" : "engine: io: thread names not available (no Set/GetThreadDescription)");
    }
    io_pin = pin;
    if (pin) { char l[80], *p = t_cat(l, "engine: io: io_pin "); t_hex(p, pin); t_log(l); }
    if (io_trace && s_host && s_host->dir) {
        char fp[MAX_PATH], *q = fp; const char *d = s_host->dir; DWORD w;
        while (*d && q < fp + MAX_PATH - 24) *q++ = *d++;
        t_cat(q, "sek_io_trace.txt");
        iot = (struct io_rec *)VirtualAlloc(NULL, sizeof(struct io_rec) * IOT_N, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
        iot_f = iot ? CreateFileA(fp, GENERIC_WRITE, FILE_SHARE_READ, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL) : INVALID_HANDLE_VALUE;
        if (iot_f == INVALID_HANDLE_VALUE) { if (iot) VirtualFree(iot, 0, MEM_RELEASE); iot = NULL; t_log("engine: io_trace: no file (off)"); }
        else { static const char hd[] = "# t_us tid archive ov offset asked got buf_low12 us\n"; WriteFile(iot_f, hd, sizeof hd - 1, &w, NULL);
               t_log("engine: io_trace: on (sek_io_trace.txt beside the stub, one line per archive read)"); }
    }
    rs = slot_of("kernel32", "ReadFile", 0); ws = slot_of("kernel32", "GetOverlappedResult", 0);
    if (!rs || !ws) { t_log("engine: io: ReadFile / GetOverlappedResult not imported: io_log off"); return; }
    o_read = (readfile_fn)(void *)*rs; o_ovres = (ovres_fn)(void *)*ws;
    if (!put_ptr((void **)rs, (void *)h_read) || !put_ptr((void **)ws, (void *)h_ovres)) { t_log("engine: io: import slots not written: io_log off"); return; }
    {
        uint64_t *zs = slot_of("oo2core_6_win64", "OodleLZ_Decompress", 0);
        if (zs) { o_oodle = (oodle_fn)(void *)*zs; if (!put_ptr((void **)zs, (void *)h_oodle)) o_oodle = NULL; }
        if (!o_oodle) t_log("engine: io: OodleLZ_Decompress not hooked (not imported?)"); else o_oodle_set = (void *)o_oodle;
    }
    {
        char l[120], *p = t_cat(l, "engine: io: probe on, report every "); p = t_dec(p, (uint64_t)io_secs); p = t_cat(p, " s, slow >= ");
        p = t_dec(p, (uint64_t)(io_slow_us / 1000)); p = t_cat(p, " ms, t0 "); p = t_dec(p, now_us()); t_cat(p, " us"); t_log(l);
    }
    t = CreateThread(NULL, 64 * 1024, io_reporter, NULL, 0, NULL);
    if (t) { SetThreadPriority(t, THREAD_PRIORITY_LOWEST); CloseHandle(t); } else t_log("engine: io: reporter thread failed");
}

static void io_common(const struct sek_host *host)
{
    if (s_base) return;
    s_host = host;
    s_base = (unsigned char *)GetModuleHandleA(NULL);
    if (!s_base || ((IMAGE_DOS_HEADER *)s_base)->e_magic != IMAGE_DOS_SIGNATURE) { s_base = NULL; return; }
    s_size = ((IMAGE_NT_HEADERS64 *)(s_base + ((IMAGE_DOS_HEADER *)s_base)->e_lfanew))->OptionalHeader.SizeOfImage;
    QueryPerformanceFrequency(&s_freq);
    s_main_tid = GetCurrentThreadId();
}

void sek_stutter_install(const struct sek_host *host, int seconds, int poke, int cache)
{
    HMODULE u; HANDLE t;
    io_common(host);
    if (!s_base || !s_freq.QuadPart) return;
    s_cache = cache > 0;
    if (seconds <= 0) {   /* dev_cache alone: the DirectInput hooks only, no logging per call, no thread */
        if (!s_cache) return;
        t_log("engine: dev_cache: on (repeat EnumDevices answered from the first scan)");
        di_install();
        return;
    }
    s_log = 1;
    s_secs = seconds < 5 ? (seconds == 1 ? 20 : 5) : seconds;
    s_poke = poke <= 0 ? 0 : (poke < 5 ? 5 : poke);
    {
        char l[120], *p = t_cat(l, "engine: dev: probe on, report every "); p = t_dec(p, (uint64_t)s_secs); p = t_cat(p, " s, t0 ");
        p = t_dec(p, now_us()); p = t_cat(p, " us"); if (s_cache) p = t_cat(p, ", dev_cache on"); if (s_poke) { p = t_cat(p, ", poke every "); p = t_dec(p, (uint64_t)s_poke); t_cat(p, " s"); }
        t_log(l);
    }
    di_install();
    xi_install();
    u = GetModuleHandleA("user32.dll");
    if (u) {
        u_getwl = (getwl_fn)(void *)GetProcAddress(u, "GetWindowLongPtrW"); u_setwl = (setwl_fn)(void *)GetProcAddress(u, "SetWindowLongPtrW");
        u_callwp = (callwp_fn)(void *)GetProcAddress(u, "CallWindowProcW"); u_enumw = (enumw_fn)(void *)GetProcAddress(u, "EnumWindows");
        u_wtpid = (wtpid_fn)(void *)GetProcAddress(u, "GetWindowThreadProcessId"); u_smto = (smto_fn)(void *)GetProcAddress(u, "SendMessageTimeoutW");
    }
    if (!u_getwl || !u_setwl || !u_callwp || !u_enumw || !u_wtpid || !u_smto) { u_enumw = NULL; t_log("engine: dev: user32 functions missing: window part off"); }
    t = CreateThread(NULL, 64 * 1024, reporter, NULL, 0, NULL);
    if (t) { SetThreadPriority(t, THREAD_PRIORITY_LOWEST); CloseHandle(t); }
    else t_log("engine: dev: reporter thread failed");
}
