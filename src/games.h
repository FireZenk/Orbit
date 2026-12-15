#ifndef ORBIT_GAMES_H
#define ORBIT_GAMES_H

#include <psptypes.h>
#include "gfx.h"

typedef enum {
    GAME_ISO = 0,      /* UMD image (.iso / .cso)        */
    GAME_PSN,          /* PSP EBOOT from PSN (EG)        */
    GAME_PS1,          /* PS1 classic, POPS (ME)         */
    GAME_HOMEBREW,     /* homebrew / apps (MG and other) */
} GameType;

typedef enum { STORE_MS0 = 0, STORE_EF0 = 1 } GameStore;

typedef enum { ASSET_ICON0 = 0, ASSET_PIC1 = 1 } GameAsset;

/* Loader <-> main thread handshake for the icon texture. */
enum { ICON_NONE = 0, ICON_LOADING, ICON_READY, ICON_MISSING };

typedef struct Game {
    char  path[256];        /* full path to .iso/.cso or EBOOT.PBP     */
    char  launch_path[256]; /* path handed to the CFW (8.3 for ISOs)   */
    char  title[128];
    char  disc_id[16];
    u8    type;
    u8    store;
    u8    favorite;
    u8    pad;
    u32   last_played;      /* unix time, 0 = never                    */
    u32   file_size;
    u32   file_mtime;       /* packed date, used for the scan cache    */

    /* runtime, shared with the loader thread */
    volatile int   icon_state;
    Texture       *volatile icon;
    volatile u32   icon_accent;
} Game;

typedef struct {
    Game *items;
    int   count;
    int   cap;
} GameList;

extern GameList g_games;

/* Scan ms0:/ef0: for ISO/CSO and EBOOTs. cache_path speeds up repeat scans.
 * self_path is the launcher's own EBOOT (excluded from the list). */
void  games_scan(const char *cache_path, const char *self_path, volatile int *progress);
/* Fetch ICON0/PIC1 bytes for a game (xfree the result). */
void *games_load_asset(const Game *g, GameAsset which, int *size);

const char *game_type_label(const Game *g);
const char *game_store_label(const Game *g);

#endif
