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
/* The list shown at start comes from the cache; once the storage has been
 * checked, a changed list waits here until the UI adopts it (main thread). */
int  loader_list_changed(void);
void loader_adopt_list(void);
int  loader_list_verified(void);
/* Scan the storage again (after deleting a game): a changed list comes back
 * through loader_list_changed() like the start-up check. */
void loader_recheck(void);
/* Stop touching the storage (USB mode): the thread finishes its current job
 * and waits; loader_idle() says when it is parked. loader_pause(0) resumes. */
void loader_pause(int on);
int  loader_idle(void);

/* Main thread tells the loader where the user is looking. */
void loader_set_focus(const int *order, int count, int focus_pos);
/* Request background art for a game (after focus settles). */
void loader_request_art(int game);
/* Main thread polls for finished art; returns 1 and fills out if any. */
int  loader_take_art(ArtResult *out);
/* Free icons far from the focus (call from main thread). */
void loader_evict_icons(const int *order, int count, int focus_pos, int keep_radius);

/* Info sheet data: PIC0 and the latest save. */
typedef struct {
    int      game;
    Texture *pic0;        /* may be NULL */
    Texture *save_icon;   /* may be NULL */
    int      has_save;
    char     save_title[128];
    char     save_detail[256];
    u64      save_tick;
} DetailResult;

void loader_request_detail(int game);
int  loader_take_detail(DetailResult *out);

void loader_stop(void);

#endif
