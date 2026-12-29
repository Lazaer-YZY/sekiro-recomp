/* Engine levers for the Sekiro port, built into the Steam stub (sek_engine.c).
 * steam_stub.c fills a sek_host with its own helpers and calls sek_engine_init once from SteamAPI_Init, after the
 * scene patches (outside the loader lock). build.sh builds this in when this header exists (SEK_ENGINE). */
#ifndef SEK_ENGINE_H
#define SEK_ENGINE_H

struct sek_host {
    void (*log)(const char *line);                                         /* the stub's log (writes only with log=1) */
    unsigned char *(*find)(const char *what, const short *pat, int n);     /* the single match in the exe's code, or NULL (logged) */
    int (*write)(const char *what, unsigned char *at, const unsigned char *bytes, int n);   /* write game code + flush */
    const char *ini;                                                       /* full path of steam_stub.ini */
    const char *dir;                                                       /* the stub's folder, trailing backslash */
};

/* Reads [engine] of host->ini; with no lever on it returns without a patch or a thread. */
void sek_engine_init(const struct sek_host *host);

/* From the stub's DllMain: installs only what must be in before the game's own start-up (aff_cpus); ini = steam_stub.ini's path. */
void sek_engine_early(const char *ini);

#endif
