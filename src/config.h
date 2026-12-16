#ifndef ORBIT_CONFIG_H
#define ORBIT_CONFIG_H

#include "games.h"

typedef struct {
    int  bg_mode;        /* 0 dynamic art, 1 ambient, 2 minimal */
    int  sort_mode;      /* 0 A-Z, 1 recently played, 2 recently added */
    int  category;       /* tab index (0 = Continuar) */
    int  clock_style;    /* closed-slider clock: 0 strokes, 1 analog, 2 flip, 3 minimal */
    int  sounds;         /* navigation sounds on/off */
    int  music;          /* SND0 preview on/off */
    int  show_hidden;    /* list games the user hid */
    int  lang;           /* 0 = system language, 1 = Spanish, 2 = English */
    int  night;          /* closed-slider night mode: 0 auto (22-7 h), 1 always, 2 off */
    char last_path[256]; /* focused game on exit/launch */
    char core[SYS_COUNT][128]; /* "core_<id>=" RetroArch core per console; empty = look in */
                               /* PSP/GAME/<any>/CORES for the ones in systems.c          */
} Config;

extern Config g_cfg;

void config_set_dir(const char *dir);
const char *config_dir(void);
void config_load(void);
/* Resolve g_cfg.lang into g_lang_en (the system language for "auto"). */
void lang_apply(void);
void config_save(void);
/* Core chosen in orbit.cfg for a console, or NULL. A console without one
 * takes the one of its tab partner (GBC uses core_gb, NGPC core_ngp...). */
const char *config_core(int sys);
/* Favourites and last-played stamps, keyed by game path. */
void meta_preload(void);
void meta_apply(void);
void meta_save(void);
/* When each game first showed up (seen.txt): fills Game.added and stamps the
 * ones never listed before. Returns how many are new (0 the first time, when
 * the whole library counts as already there). */
int  seen_apply(void);
/* Custom display title (titles.txt); NULL or "" goes back to the scanned one. */
void title_set(Game *g, const char *title);
/* Play time. playtime_ingest() runs once at start-up: it adds the sessions
 * orbitboot.prx left in playtime.pending to playtime.txt and deletes it.
 * meta_apply() then fills Game.playtime. playing_request() tells the plugin
 * which game is about to start (NULL drops the request). */
void playtime_ingest(void);
void playing_request(const Game *g);
/* Tell orbitboot.prx the CPU clock for the game about to start (CPU_AUTO
 * removes the request, so the CFW's own setting applies). */
void cpu_request(int cpu);

#endif
