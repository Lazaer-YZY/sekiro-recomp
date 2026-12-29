/* Second-screen reader for the Sekiro port, built into the Steam stub.
 * steam_stub.c calls sek_second_init once from SteamAPI_Init (outside the loader lock) with its own helpers. build.sh builds
 * this in and defines SEK_SECOND when this header exists.
 *
 * Off (no thread, no pattern search, nothing written) unless a state file is named: the environment variable SEK_SECOND
 * (the app sets it only on a device with a second display), else steam_stub.ini [second] file= (desk tests). */
#ifndef SEK_SECOND_H
#define SEK_SECOND_H

typedef void (*sek_second_log_fn)(const char *line);
typedef unsigned char *(*sek_second_find_fn)(const char *what, const short *pat, int n);

typedef int (*sek_second_write_fn)(const char *what, unsigned char *at, const unsigned char *bytes, int n);

void sek_second_init(sek_second_log_fn log, sek_second_find_fn find, sek_second_write_fn write, const char *dir);

/* sek_second_art.c: the one-time art step (sek_second_init calls it once the state path is known). */
void sek_second_art_start(sek_second_log_fn log, const char *state, unsigned long long cpus);

/* sek_second_hide.c: "Hide HUD on main screen" ([second] hide=0: not even hooked); turn = once a round of the reader's thread */
void sek_second_hide_init(sek_second_log_fn log, sek_second_find_fn find, sek_second_write_fn write, const char *ini);
void sek_second_hide_turn(const char *state, int player);

#endif
