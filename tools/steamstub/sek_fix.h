/* Fixes for faults of the game itself, built into the Steam stub: sek_fix*.c, called once from SteamAPI_Init. */
#ifndef SEK_FIX_H
#define SEK_FIX_H
typedef void (*sek_fix_log_fn)(const char *line);
typedef unsigned char *(*sek_fix_find_fn)(const char *what, const short *pat, int n);
typedef int (*sek_fix_write_fn)(const char *what, unsigned char *at, const unsigned char *bytes, int n);
void sek_read_init(sek_fix_log_fn log, sek_fix_write_fn write, const char *ini);   /* sek_fix_read.c, called by sek_fix_init */
void sek_oldmap_init(sek_fix_log_fn log, sek_fix_find_fn find, sek_fix_write_fn write, const char *ini);   /* sek_fix_oldmap.c, called by sek_fix_init */
typedef char *(CDECL *sek_unix_fn)(LPCWSTR);
HMODULE sek_ec_lib(const WCHAR *name, sek_unix_fn *unixname);   /* sek_fix_read.c: an ARM64EC library of ours beside the stub or one folder up; NULL on a PC */
uint32_t sek_read_quiet(void);     /* ms since the last archive read; 0 until Data5.bdt has been read */
int sek_read_watched(void); int sek_oldmap_hooked(void);
int sek_read_past(void);           /* 1: this session reads the archives past the file cache */
int sek_sekfile(const WCHAR *name);   /* 1: there is a file of that name in C:\sek (after sek_read_init) */
extern volatile LONG sek_drop_loads, sek_drop_stop;             /* sek_fix_drop.c */
void sek_swap_init(sek_fix_log_fn log, const char *ini); void sek_swap_turn(void); void sek_swap_after(void);   /* sek_fix_swap.c: title_swap, TEST, off; called by sek_fix_drop.c */
void sek_drop_init(sek_fix_log_fn log, const char *ini);        /* sek_fix_drop.c, called by sek_fix_init after the two above */
void sek_fix_init(sek_fix_log_fn log, sek_fix_find_fn find, sek_fix_write_fn write, const char *dir);
#endif
