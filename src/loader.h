#ifndef ORBIT_LOADER_H
#define ORBIT_LOADER_H

#include "gfx.h"

/* Background thread: first scans the storage, then streams icons and
 * background art around the focused game so the UI never stalls. */

typedef struct {
    int      game;     /* index into g_games, -1 = empty */
    Texture *art;      /* PIC1 full res (may be NULL) */
    Texture *ambient;  /* blurred backdrop (from PIC1, else ICON0) */
    u32      accent;
} ArtResult;

void loader_start(const char *cache_path, const char *self_path);
int  loader_scan_done(void);
int  loader_scan_progress(void);

/* Main thread tells the loader where the user is looking. */
void loader_set_focus(const int *order, int count, int focus_pos);
/* Request background art for a game (after focus settles). */
void loader_request_art(int game);
/* Main thread polls for finished art; returns 1 and fills out if any. */
int  loader_take_art(ArtResult *out);
/* Free icons far from the focus (call from main thread). */
void loader_evict_icons(const int *order, int count, int focus_pos, int keep_radius);

void loader_stop(void);

#endif
