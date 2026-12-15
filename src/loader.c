#include "loader.h"
#include "games.h"
#include "image.h"
#include "util.h"

#include <pspkernel.h>
#include <string.h>

#define WANT_MAX 40
#define WANT_URGENT 5   /* focus and closest neighbours beat background art */

static SceUID g_thread = -1;
static volatile int g_quit;
static volatile int g_scan_done;
static volatile int g_scan_progress;

static char g_cache_path[300];
static char g_self_path[300];

static volatile int g_want[WANT_MAX];
static volatile int g_want_n;

static volatile int g_art_req = -1;
static int g_art_done = -1;

static volatile int g_box_full;
static ArtResult g_box;

/* ---------------------------------------------------------------- jobs */

static void load_icon(Game *g)
{
    int size = 0;
    void *png = games_load_asset(g, ASSET_ICON0, &size);
    Texture *tex = NULL;
    u32 accent = RGBA(90, 140, 255, 255);
    if (png) {
        int w, h;
        u8 *rgba = png_decode_rgba(png, size, &w, &h);
        xfree(png);
        if (rgba) {
            tex = image_make_icon(rgba, w, h, h * 0.09f);
            accent = image_accent(rgba, w, h);
            xfree(rgba);
        }
    }
    g->icon_accent = accent;
    g->icon = tex;
    g->icon_state = tex ? ICON_READY : ICON_MISSING;
}

static void load_art(int idx)
{
    Game *g = &g_games.items[idx];
    ArtResult r = { idx, NULL, NULL, RGBA(90, 140, 255, 255) };

    int size = 0;
    void *png = games_load_asset(g, ASSET_PIC1, &size);
    int from_icon = 0;
    if (!png) {
        png = games_load_asset(g, ASSET_ICON0, &size);
        from_icon = 1;
    }
    if (png) {
        int w, h;
        u8 *rgba = png_decode_rgba(png, size, &w, &h);
        xfree(png);
        if (rgba) {
            if (!from_icon) r.art = image_make_art(rgba, w, h);
            r.ambient = image_make_ambient(rgba, w, h);
            r.accent = image_accent(rgba, w, h);
            xfree(rgba);
        }
    }

    /* hand over through the single-slot mailbox */
    while (g_box_full && !g_quit) sceKernelDelayThread(4000);
    if (g_quit) {
        tex_free(r.art);
        tex_free(r.ambient);
        return;
    }
    g_box = r;
    g_box_full = 1;
}

static int pick_icon(int from, int to)
{
    int n = g_want_n;
    if (to > n) to = n;
    for (int i = from; i < to; i++) {
        int idx = g_want[i];
        if (idx < 0 || idx >= g_games.count) continue;
        Game *g = &g_games.items[idx];
        if (g->icon_state == ICON_NONE) {
            g->icon_state = ICON_LOADING;
            return idx;
        }
    }
    return -1;
}

static int loader_thread(SceSize args, void *argp)
{
    (void)args; (void)argp;
    games_scan(g_cache_path, g_self_path, &g_scan_progress);
    g_scan_done = 1;

    while (!g_quit) {
        int idx = pick_icon(0, WANT_URGENT);
        if (idx >= 0) { load_icon(&g_games.items[idx]); continue; }

        int art = g_art_req;
        if (art >= 0 && art != g_art_done && art < g_games.count) {
            g_art_done = art;
            load_art(art);
            continue;
        }

        idx = pick_icon(WANT_URGENT, WANT_MAX);
        if (idx >= 0) { load_icon(&g_games.items[idx]); continue; }

        sceKernelDelayThread(8000);
    }
    return 0;
}

/* ---------------------------------------------------------------- API */

void loader_start(const char *cache_path, const char *self_path)
{
    str_copy(g_cache_path, cache_path, sizeof(g_cache_path));
    str_copy(g_self_path, self_path, sizeof(g_self_path));
    g_thread = sceKernelCreateThread("orbit_loader", loader_thread, 0x28, 0x20000, PSP_THREAD_ATTR_USER, NULL);
    if (g_thread >= 0) sceKernelStartThread(g_thread, 0, NULL);
    else {
        /* no thread: scan synchronously so the app still works */
        games_scan(g_cache_path, g_self_path, &g_scan_progress);
        g_scan_done = 1;
    }
}

int loader_scan_done(void) { return g_scan_done; }
int loader_scan_progress(void) { return g_scan_progress; }

void loader_set_focus(const int *order, int count, int pos)
{
    /* nearest first: pos, pos+1, pos-1, pos+2, ... */
    int n = 0;
    if (count > 0) {
        g_want[n++] = order[pos];
        for (int d = 1; n < WANT_MAX && d < count; d++) {
            if (pos + d < count) g_want[n++] = order[pos + d];
            if (n < WANT_MAX && pos - d >= 0) g_want[n++] = order[pos - d];
            if (pos + d >= count && pos - d < 0) break;
        }
    }
    g_want_n = n;
}

void loader_request_art(int game) { g_art_req = game; }

int loader_take_art(ArtResult *out)
{
    if (!g_box_full) return 0;
    *out = g_box;
    g_box_full = 0;
    return 1;
}

void loader_evict_icons(const int *order, int count, int pos, int radius)
{
    static u8 *keep;
    static int keep_n;
    if (keep_n != g_games.count) {
        xfree(keep);
        keep = xcalloc(g_games.count + 1, 1);
        keep_n = keep ? g_games.count : 0;
        if (!keep) return;
    }
    memset(keep, 0, keep_n);
    for (int j = pos - radius; j <= pos + radius; j++)
        if (j >= 0 && j < count) keep[order[j]] = 1;

    for (int i = 0; i < g_games.count; i++) {
        Game *g = &g_games.items[i];
        if (!keep[i] && g->icon_state == ICON_READY) {
            Texture *t = g->icon;
            g->icon = NULL;
            g->icon_state = ICON_NONE;
            tex_free(t);
        }
    }
}

void loader_stop(void)
{
    if (g_thread < 0) return;
    g_quit = 1;
    SceUInt timeout = 2000000;
    sceKernelWaitThreadEnd(g_thread, &timeout);
    sceKernelDeleteThread(g_thread);
    g_thread = -1;
}
