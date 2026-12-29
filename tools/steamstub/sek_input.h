/* the game's button prompts (steam_stub.ini [input] prompts=); sek_input.c, called once from SteamAPI_Init. */
#ifndef SEK_INPUT_H
#define SEK_INPUT_H
typedef void (*sek_input_log_fn)(const char *line);
typedef unsigned char *(*sek_input_find_fn)(const char *what, const short *pat, int n);
void sek_input_init(sek_input_log_fn log, sek_input_find_fn find, const char *dir);
#endif
