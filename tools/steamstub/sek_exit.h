/* How the process ended: sek_exit.c, built into the Steam stub. */
#ifndef SEK_EXIT_H
#define SEK_EXIT_H
#include <windows.h>
void sek_exit_init(HANDLE log, const char *dir);   /* from SteamAPI_Init; log = steam_stub.log or INVALID_HANDLE_VALUE */
void sek_exit_detach(void *reserved);              /* from DllMain's DLL_PROCESS_DETACH, before the log is closed */
#endif
