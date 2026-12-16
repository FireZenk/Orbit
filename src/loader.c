#include "loader.h"
#include "games.h"
#include "image.h"
#include "util.h"
#include "audio.h"

#include <pspkernel.h>
#include <pspiofilemgr.h>
#include <stdio.h>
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

static volatile int g_detail_req = -1;
static int g_detail_done = -1;
static volatile int g_dbox_full;
static DetailResult g_dbox;

static int g_snd_done = -1;

/* Background check of the cached list: 0 idle, 1 new list waiting for the
 * UI to adopt it (loader paused), 2 adopted. */
static volatile int g_swap;
static volatile int g_verified;
static volatile int g_recheck;
static GameList g_fresh;

/* ------------------------------------------------------------ icon cache */

/* Finished icons are kept in ORBIT/icons/, so the next start shows them
 * without digging ICON0.PNG out of a large ISO (slow on FAT) and decoding it.
 * File: "OIC1", u16 w, u16 h, u32 accent, then w*h RGBA pixels.
 * w = h = 0 records that the game has no icon. */

#define ICON_MAGIC 0x3143494F   /* "OIC1" */

static char g_icon_dir[300];

static void icon_cache_path(const Game *g, char *out, int cap)
{
    u32 h = 2166136261u;   /* FNV-1a over path, size and date */
    for (const char *c = g->path; *c; c++) h = (h ^ (u8)*c) * 16777619u;
    h = (h ^ g->file_size) * 16777619u;
    h = (h ^ g->file_mtime) * 16777619u;
    snprintf(out, cap, "%s/%08lx.ico", g_icon_dir, (unsigned long)h);
}

static int icon_cache_load(Game *g)
{
    if (!g_icon_dir[0]) return 0;
    char path[340];
    icon_cache_path(g, path, sizeof(path));
    int size = 0;
    u8 *buf = file_read_all(path, &size);
    if (!buf) return 0;
    int ok = 0;
    if (size >= 12 && *(u32 *)buf == ICON_MAGIC) {
        int w = buf[4] | buf[5] << 8, h = buf[6] | buf[7] << 8;
        u32 accent = buf[8] | buf[9] << 8 | buf[10] << 16 | (u32)buf[11] << 24;
        if (w == 0 && h == 0) {
            g->icon_accent = accent;
            g->icon = NULL;
            g->icon_state = ICON_MISSING;
            ok = 1;
        } else if (size >= 12 + w * h * 4) {
            Texture *t = tex_create(w, h);
            if (t) {
                const u8 *px = buf + 12;
                for (int y = 0; y < h; y++) memcpy(t->data + y * t->tw, px + y * w * 4, w * 4);
                tex_commit(t);
                g->icon_accent = accent;
                g->icon = t;
                g->icon_state = ICON_READY;
                ok = 1;
            }
        }
    }
    xfree(buf);
    return ok;
}

static void icon_cache_save(const Game *g, const Texture *t, u32 accent)
{
    if (!g_icon_dir[0]) return;
    int w = t ? t->w : 0, h = t ? t->h : 0;
    int size = 12 + w * h * 4;
    u8 *buf = xmalloc(size);
    if (!buf) return;
    *(u32 *)buf = ICON_MAGIC;
    buf[4] = w; buf[5] = w >> 8; buf[6] = h; buf[7] = h >> 8;
    buf[8] = accent; buf[9] = accent >> 8; buf[10] = accent >> 16; buf[11] = accent >> 24;
    for (int y = 0; y < h; y++) memcpy(buf + 12 + y * w * 4, t->data + y * t->tw, w * 4);
    char path[340];
    icon_cache_path(g, path, sizeof(path));
    file_write_all(path, buf, size);
    xfree(buf);
}

/* ---------------------------------------------------------------- jobs */

static int g_icons_logged;

static void load_icon(Game *g)
{
    int first = !g_icons_logged++;
    if (first) boot_mark("icon start");
    if (icon_cache_load(g)) { if (first) boot_mark("icon cached"); return; }
    if (first) boot_mark("icon miss");
    int size = 0;
    void *png = games_load_asset(g, ASSET_ICON0, &size);
    Texture *tex = NULL;
    u32 accent = game_system_color(g);
    if (png) {
        int w, h;
        u8 *rgba = png_decode_rgba(png, size, &w, &h);
        xfree(png);
        /* box art can be large: an icon never needs more than this, and up to
         * 40 of them stay in memory */
        rgba = image_fit(rgba, &w, &h, 224, 128);
        if (rgba) {
            tex = image_make_icon(rgba, w, h, h * 0.09f);
            accent = image_accent(rgba, w, h);
            xfree(rgba);
        }
    }
    /* only cache what was really decoded: a NULL read may be a passing error */
    if (tex) icon_cache_save(g, tex, accent);
    g->icon_accent = accent;
    g->icon = tex;
    g->icon_state = tex ? ICON_READY : ICON_MISSING;
}

static void load_art(int idx)
{
    Game *g = &g_games.items[idx];
    ArtResult r = { idx, NULL, NULL, game_system_color(g) };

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

static Texture *png_to_icon(void *png, int size, float radius)
{
    if (!png) return NULL;
    int w, h;
    u8 *rgba = png_decode_rgba(png, size, &w, &h);
    xfree(png);
    if (!rgba) return NULL;
    Texture *t = image_make_icon(rgba, w, h, radius);
    xfree(rgba);
    return t;
}

static void load_detail(int idx)
{
    Game *g = &g_games.items[idx];
    DetailResult r;
    memset(&r, 0, sizeof(r));
    r.game = idx;
    int size = 0;
    r.pic0 = png_to_icon(games_load_asset(g, ASSET_PIC0, &size), size, game_is_rom(g->type) ? 6 : 0);

    SaveInfo si;
    if (games_find_save(g, &si)) {
        r.has_save = 1;
        str_copy(r.save_title, si.title, sizeof(r.save_title));
        str_copy(r.save_detail, si.detail, sizeof(r.save_detail));
        r.save_tick = si.tick;
        r.save_icon = png_to_icon(si.icon_png, si.icon_size, 6);
    }

    while (g_dbox_full && !g_quit) sceKernelDelayThread(4000);
    if (g_quit || g_detail_req != idx) {
        tex_free(r.pic0);
        tex_free(r.save_icon);
        return;
    }
    g_dbox = r;
    g_dbox_full = 1;
}

static void load_snd(int idx)
{
    int size = 0;
    void *at3 = games_load_asset(&g_games.items[idx], ASSET_SND0, &size);
    if (at3) audio_music_submit(idx, at3, size);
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

/* Scan the storage for real and compare with the list drawn from the cache.
 * Only if something changed does the UI swap lists (rare: games added,
 * removed or renamed since the last run). */
static void verify_list(void)
{
    memset(&g_fresh, 0, sizeof(g_fresh));
    games_scan_into(&g_fresh, g_cache_path, g_self_path, NULL);
    if (games_same(&g_fresh, &g_games)) {
        xfree(g_fresh.items);
        memset(&g_fresh, 0, sizeof(g_fresh));
        return;
    }
    g_swap = 1;
    while (g_swap == 1 && !g_quit) sceKernelDelayThread(4000);
    /* jobs referred to indices of the old list */
    g_art_done = g_detail_done = g_snd_done = -1;
}

static int loader_thread(SceSize args, void *argp)
{
    (void)args; (void)argp;
    int verified = 0, waited = 0;
    if (games_load_cached(g_cache_path) >= 0) {
        g_scan_done = 1;                 /* the UI can draw right away */
    } else {
        games_scan(g_cache_path, g_self_path, &g_scan_progress);
        g_scan_done = 1;
        verified = 1;
        g_verified = 1;
    }

    while (!g_quit) {
        int idx = pick_icon(0, WANT_URGENT);
        if (idx >= 0) { load_icon(&g_games.items[idx]); continue; }

        if (!verified) {
            /* give the UI a moment to say what is focused, so the first
             * icons come before the (slower) storage check */
            if (g_want_n == 0 && waited++ < 20) { sceKernelDelayThread(8000); continue; }
            verified = 1;
            verify_list();
            boot_mark(g_swap ? "list changed" : "list checked");
            g_verified = 1;
            continue;
        }

        if (g_recheck) {
            g_recheck = 0;
            verify_list();
            continue;
        }

        int art = g_art_req;
        if (art >= 0 && art != g_art_done && art < g_games.count) {
            g_art_done = art;
            load_art(art);
            continue;
        }

        int det = g_detail_req;
        if (det >= 0 && det != g_detail_done && det < g_games.count) {
            g_detail_done = det;
            load_detail(det);
            continue;
        }

        int snd = audio_music_wanted();
        if (snd != g_snd_done) {
            g_snd_done = snd;
            if (snd >= 0 && snd < g_games.count) load_snd(snd);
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
    str_copy(g_icon_dir, cache_path, sizeof(g_icon_dir));
    char *slash = strrchr(g_icon_dir, '/');
    if (slash) {
        str_copy(slash, "/icons", sizeof(g_icon_dir) - (slash - g_icon_dir));
        sceIoMkdir(g_icon_dir, 0777);
    } else {
        g_icon_dir[0] = 0;
    }
    g_thread = sceKernelCreateThread("orbit_loader", loader_thread, 0x28, 0x20000, PSP_THREAD_ATTR_USER, NULL);
    if (g_thread >= 0) sceKernelStartThread(g_thread, 0, NULL);
    else {
        /* no thread: scan synchronously so the app still works */
        games_scan(g_cache_path, g_self_path, &g_scan_progress);
        g_scan_done = 1;
    }
}

int loader_scan_done(void) { return g_scan_done; }

int loader_list_changed(void) { return g_swap == 1; }
int loader_list_verified(void) { return g_verified; }
void loader_recheck(void) { g_recheck = 1; }

void loader_adopt_list(void)
{
    if (g_swap != 1) return;
    /* the loader is paused: nothing is loading, free the old list */
    for (int i = 0; i < g_games.count; i++)
        if (g_games.items[i].icon) tex_free(g_games.items[i].icon);
    xfree(g_games.items);
    g_games = g_fresh;
    memset(&g_fresh, 0, sizeof(g_fresh));
    g_want_n = 0;
    g_art_req = -1;
    g_detail_req = -1;
    if (g_box_full) {
        tex_free(g_box.art);
        tex_free(g_box.ambient);
        g_box_full = 0;
    }
    if (g_dbox_full) {
        tex_free(g_dbox.pic0);
        tex_free(g_dbox.save_icon);
        g_dbox_full = 0;
    }
    g_swap = 2;
}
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

void loader_request_detail(int game)
{
    g_detail_req = game;
    if (game < 0) g_detail_done = -1;
}

int loader_take_detail(DetailResult *out)
{
    if (!g_dbox_full) return 0;
    *out = g_dbox;
    g_dbox_full = 0;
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
