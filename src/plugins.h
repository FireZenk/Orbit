#ifndef ORBIT_PLUGINS_H
#define ORBIT_PLUGINS_H

#include "games.h"

/* Per-game plugins for PRO's seplugins/game.txt and pops.txt.
 *
 * The CFW only knows one list for every game, so Orbit keeps per-game
 * changes in plugins.txt and, right before launching, rewrites the CFW's
 * file with them after saving a copy. Orbit puts the copy back the next
 * time it starts (which is when the game exits). orbitboot.prx itself is
 * never listed nor touched. */

#define PLUGINS_MAX 16

typedef struct {
    char path[128];   /* as written in the CFW file: "ms0:/seplugins/cwcheat.prx" */
    char name[40];    /* "cwcheat" */
    u8   global;      /* state in the CFW file */
    u8   on;          /* state for this game */
} Plugin;

/* Plugins of the list the game uses, with its own state. Returns the count. */
int  plugins_for_game(const Game *g, Plugin *out, int max);
/* Remember a state for this game (back to the CFW's when equal to it). */
void plugins_set(const Game *g, const char *plugin_path, int on);
/* Rewrite the CFW's file for this launch, if the game has its own states. */
void plugins_prepare_launch(const Game *g);
/* Put back the CFW's files saved by the last launch. Call at start-up. */
void plugins_restore(void);

#endif
