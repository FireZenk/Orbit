#ifndef ORBIT_GAMES_H
#define ORBIT_GAMES_H

#include <psptypes.h>
#include "gfx.h"
#include "systems.h"

typedef enum {
    GAME_ISO = 0,      /* UMD image (.iso / .cso)        */
    GAME_PSN,          /* PSP EBOOT from PSN (EG)        */
    GAME_PS1,          /* PS1 classic, POPS (ME)         */
    GAME_HOMEBREW,     /* homebrew / apps (MG and other) */
    GAME_ROM_FIRST,    /* ROMs: GAME_ROM_FIRST + SYS_* (systems.h), run in RetroArch */
} GameType;

/* ROMs run in an emulator instead of being booted by the CFW. */
static inline int game_is_rom(int type) { return type >= GAME_ROM_FIRST && type < GAME_ROM_FIRST + SYS_COUNT; }
/* The console of a ROM (SYS_*), or -1. */
static inline int game_system(int type) { return game_is_rom(type) ? type - GAME_ROM_FIRST : -1; }

typedef enum { STORE_MS0 = 0, STORE_EF0 = 1 } GameStore;

/* Per-game CPU clock, applied by orbitboot.prx when the game starts. */
enum { CPU_AUTO = 0, CPU_222, CPU_266, CPU_333, CPU_COUNT };

typedef enum { ASSET_ICON0 = 0, ASSET_PIC1 = 1, ASSET_PIC0 = 2, ASSET_SND0 = 3 } GameAsset;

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
    u8    hidden;           /* left out of every tab unless shown      */
    u8    cpu;              /* CPU_AUTO, CPU_222, CPU_266 or CPU_333   */
    u8    deleted;          /* removed from the storage this run       */
    char  orig_title[128];  /* the scanned title while a custom one is shown, else "" */
    u32   last_played;      /* unix time, 0 = never                    */
    u32   added;            /* unix time Orbit first listed it (seen.txt), 1 = before that existed */
    u32   playtime;         /* seconds played, measured by orbitboot.prx (playtime.txt) */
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

/* Scan ms0:/ef0: for ISO/CSO, EBOOTs and ROMs (under /ROMS). cache_path speeds up repeat scans.
 * self_path is the launcher's own EBOOT (excluded from the list). */
void  games_scan(const char *cache_path, const char *self_path, volatile int *progress);
/* Same, filling another list (used to check the cached list in the background). */
void  games_scan_into(GameList *out, const char *cache_path, const char *self_path, volatile int *progress);
/* Fill g_games straight from the cache file, without touching the storage.
 * Returns the number of games, or -1 if the cache is missing or too old. */
int   games_load_cached(const char *cache_path);
int   games_same(const GameList *a, const GameList *b);
/* Fetch ICON0/PIC1 bytes for a game (xfree the result). */
void *games_load_asset(const Game *g, GameAsset which, int *size);

/* Latest save of a game (PSP/SAVEDATA/<disc id>*), for the info sheet. */
typedef struct {
    char title[128];     /* SAVEDATA_TITLE, e.g. "Chapter 4" */
    char detail[256];    /* SAVEDATA_DETAIL, may hold several lines */
    u64  tick;           /* local RTC tick of the last write, 0 = none */
    void *icon_png;      /* ICON0.PNG of the save (xfree), may be NULL */
    int  icon_size;
} SaveInfo;

/* Returns 1 if a save was found. */
int games_find_save(const Game *g, SaveInfo *out);

const char *game_type_label(const Game *g);
const char *game_region_label(const Game *g);
const char *game_store_label(const Game *g);

/* Delete a game from the storage: the ISO/CSO or ROM file, or the whole
 * PSP/GAME/<folder> of an EBOOT. Saves are kept. Returns 0 or an error < 0. */
int games_delete(const Game *g);
/* What games_delete removes, for the confirmation ("ms0:/PSP/GAME/FOO"). */
void games_delete_target(const Game *g, char *out, int cap);
/* Colour that stands for the game's console (ROM placeholders and tint). */
u32 game_system_color(const Game *g);

#endif
