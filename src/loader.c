#include "loader.h"
#include "games.h"
#include "image.h"
#include "util.h"
#include "audio.h"
#include "config.h"

#include <pspkernel.h>
#include <pspiofilemgr.h>
#include <stdio.h>
#include <stdlib.h>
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
static volatile int g_paused, g_idle;   /* USB mode: hands off the storage */
static GameList g_fresh;

/* ------------------------------------------------------------ icon cache */

/* Finished icons are kept in ORBIT/icons/, so the next start shows them
 * without digging ICON0.PNG out of a large ISO (slow on FAT) and decoding it.
 * File: "OIC1", u16 w, u16 h, u32 accent, then w*h RGBA pixels.
 * w = h = 0 records that the game has no icon. */

#define ICON_MAGIC 0x3143494F   /* "OIC1" */

static char g_icon_dir[300], g_art_dir[300], g_snd_dir[300];

static u32 cache_key(const Game *g)
{
    u32 h = 2166136261u;   /* FNV-1a over path, size and date */
    for (const char *c = g->path; *c; c++) h = (h ^ (u8)*c) * 16777619u;
    h = (h ^ g->file_size) * 16777619u;
    h = (h ^ g->file_mtime) * 16777619u;
    return h;
}

static void icon_cache_path(const Game *g, char *out, int cap)
{
    snprintf(out, cap, "%s/%08lx.ico", g_icon_dir, (unsigned long)cache_key(g));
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

/* Decode ICON0 into an icon texture (NULL if there is none) and cache it. */
static Texture *icon_build(Game *g, u32 *accent_out)
{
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
    *accent_out = accent;
    return tex;
}

static void load_icon(Game *g)
{
    int first = !g_icons_logged++;
    if (first) boot_mark("icon start");
    if (icon_cache_load(g)) { if (first) boot_mark("icon cached"); return; }
    if (first) boot_mark("icon miss");
    u32 accent;
    Texture *tex = icon_build(g, &accent);
    g->icon_accent = accent;
    g->icon = tex;
    g->icon_state = tex ? ICON_READY : ICON_MISSING;
}

/* ------------------------------------------------------------- art cache */

/* The background of a game (PIC1 at full size plus its blurred ambient) is
 * kept ready in ORBIT/art/ so focusing a game does not mean reading PIC1 out
 * of a CSO, decoding the PNG and blurring it again.
 * File: "OAR1", u16 art w, h, u16 ambient w, h, u32 accent, then the art in
 * RGB565 (half the size; it is drawn dimmed behind everything) and the
 * ambient in RGBA8888. Sizes of 0 mean "none". */

#define ART_MAGIC 0x3152414F   /* "OAR1" */

static void art_cache_path(const Game *g, char *out, int cap)
{
    snprintf(out, cap, "%s/%08lx.art", g_art_dir, (unsigned long)cache_key(g));
}

static void art_cache_save(const Game *g, const ArtResult *r)
{
    if (!g_art_dir[0]) return;
    int aw = r->art ? r->art->w : 0, ah = r->art ? r->art->h : 0;
    int mw = r->ambient ? r->ambient->w : 0, mh = r->ambient ? r->ambient->h : 0;
    int size = 16 + aw * ah * 2 + mw * mh * 4;
    u8 *buf = xmalloc(size);
    if (!buf) return;
    *(u32 *)buf = ART_MAGIC;
    u16 *hd = (u16 *)(buf + 4);
    hd[0] = aw; hd[1] = ah; hd[2] = mw; hd[3] = mh;
    *(u32 *)(buf + 12) = r->accent;
    u16 *px = (u16 *)(buf + 16);
    for (int y = 0; y < ah; y++) {
        const u32 *src = r->art->data + y * r->art->tw;
        for (int x = 0; x < aw; x++) {
            u32 c = src[x];   /* ABGR in memory: R low byte */
            *px++ = (u16)(((c >> 3) & 0x1F) << 11 | ((c >> 10) & 0x3F) << 5 | ((c >> 19) & 0x1F));
        }
    }
    u8 *amb = buf + 16 + aw * ah * 2;
    for (int y = 0; y < mh; y++) memcpy(amb + y * mw * 4, r->ambient->data + y * r->ambient->tw, mw * 4);
    char path[340];
    art_cache_path(g, path, sizeof(path));
    file_write_all(path, buf, size);
    xfree(buf);
}

static int art_cache_load(const Game *g, ArtResult *r)
{
    if (!g_art_dir[0]) return 0;
    char path[340];
    art_cache_path(g, path, sizeof(path));
    int size = 0;
    u8 *buf = file_read_all(path, &size);
    if (!buf) return 0;
    int ok = 0;
    if (size >= 16 && *(u32 *)buf == ART_MAGIC) {
        const u16 *hd = (const u16 *)(buf + 4);
        int aw = hd[0], ah = hd[1], mw = hd[2], mh = hd[3];
        if (size >= 16 + aw * ah * 2 + mw * mh * 4) {
            ok = 1;
            r->accent = *(u32 *)(buf + 12);
            if (aw && ah && (r->art = tex_create(aw, ah))) {
                const u16 *px = (const u16 *)(buf + 16);
                for (int y = 0; y < ah; y++) {
                    u32 *dst = r->art->data + y * r->art->tw;
                    for (int x = 0; x < aw; x++) {
                        u16 c = *px++;
                        u32 R = (c >> 11) & 0x1F, G = (c >> 5) & 0x3F, B = c & 0x1F;
                        dst[x] = RGBA(R << 3 | R >> 2, G << 2 | G >> 4, B << 3 | B >> 2, 255);
                    }
                }
                tex_commit(r->art);
            }
            if (mw && mh && (r->ambient = tex_create(mw, mh))) {
                const u8 *amb = buf + 16 + aw * ah * 2;
                for (int y = 0; y < mh; y++) memcpy(r->ambient->data + y * r->ambient->tw, amb + y * mw * 4, mw * 4);
                tex_commit(r->ambient);
            }
        }
    }
    xfree(buf);
    return ok;
}

/* Build the background from the game itself (PIC1, else ICON0). Returns 1 if
 * the game could be read, so a "none" result is worth caching. */
static int art_build(Game *g, ArtResult *r)
{
    int size = 0;
    void *png = games_load_asset(g, ASSET_PIC1, &size);
    int from_icon = 0;
    if (!png) {
        png = games_load_asset(g, ASSET_ICON0, &size);
        from_icon = 1;
    }
    if (!png) return 0;
    int w, h;
    u8 *rgba = png_decode_rgba(png, size, &w, &h);
    xfree(png);
    if (!rgba) return 0;
    if (!from_icon) r->art = image_make_art(rgba, w, h);
    r->ambient = image_make_ambient(rgba, w, h);
    r->accent = image_accent(rgba, w, h);
    xfree(rgba);
    return 1;
}

static void load_art(int idx)
{
    Game *g = &g_games.items[idx];
    ArtResult r = { idx, NULL, NULL, game_system_color(g) };
    if (!art_cache_load(g, &r) && art_build(g, &r)) art_cache_save(g, &r);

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

/* ----------------------------------------------------------- music cache */

/* SND0.AT3 copied out of the game into ORBIT/snd/ (an empty file = the game
 * has none), and the two neighbours of the focus kept in RAM, so the music
 * starts as soon as the focus lands. */

#define SND_SLOTS 2
static int g_snd_gen;   /* bumped when the list changes */
static struct { int game; void *data; int size; } g_snd_pre[SND_SLOTS] = { { -1, 0, 0 }, { -1, 0, 0 } };

static void snd_cache_path(const Game *g, char *out, int cap)
{
    snprintf(out, cap, "%s/%08lx.at3", g_snd_dir, (unsigned long)cache_key(g));
}

/* From the cache only; *known = 1 if the cache answered (data or "none"). */
static void *snd_cache_read(const Game *g, int *size, int *known)
{
    *known = 0;
    if (!g_snd_dir[0]) return NULL;
    char path[340];
    snd_cache_path(g, path, sizeof(path));
    void *data = file_read_all(path, size);
    if (!data) return NULL;
    *known = 1;
    if (*size <= 0) { xfree(data); return NULL; }
    return data;
}

/* From the game, saving a copy (or the "none" mark) in the cache. */
static void *snd_build(Game *g, int *size)
{
    void *at3 = games_load_asset(g, ASSET_SND0, size);
    if (g_snd_dir[0]) {
        char path[340];
        snd_cache_path(g, path, sizeof(path));
        file_write_all(path, at3 ? at3 : "", at3 ? *size : 0);
    }
    return at3;
}

static void snd_slots_clear(void)
{
    for (int i = 0; i < SND_SLOTS; i++) {
        xfree(g_snd_pre[i].data);
        g_snd_pre[i].data = NULL;
        g_snd_pre[i].game = -1;
    }
}

static void load_snd(int idx)
{
    int size = 0, known;
    void *at3 = NULL;
    for (int i = 0; i < SND_SLOTS; i++)
        if (g_snd_pre[i].game == idx) {   /* already in RAM */
            at3 = g_snd_pre[i].data;
            size = g_snd_pre[i].size;
            g_snd_pre[i].data = NULL;
            g_snd_pre[i].game = -1;
            known = 1;
        }
    if (!at3) {
        at3 = snd_cache_read(&g_games.items[idx], &size, &known);
        if (!at3 && !known) at3 = snd_build(&g_games.items[idx], &size);
    }
    if (at3) audio_music_submit(idx, at3, size);
}

/* Keep the music of the focus' neighbours in RAM. One file per call;
 * returns 1 if it did something. Only from the cache: reading a CSO here
 * would hold up the icons. */
static int snd_prefetch(void)
{
    static int settled = -1, gen = -1;   /* focus whose neighbours are all handled */
    if (gen != g_snd_gen) { gen = g_snd_gen; settled = -1; }
    if (audio_music_wanted() < 0 || g_want_n < 2 || g_want[0] == settled) return 0;
    int n = g_want_n < 1 + SND_SLOTS ? g_want_n - 1 : SND_SLOTS;
    for (int k = 1; k <= n; k++) {
        int idx = g_want[k];
        if (idx < 0 || idx >= g_games.count) continue;
        int have = 0;
        for (int i = 0; i < SND_SLOTS; i++) have |= g_snd_pre[i].game == idx;
        if (have) continue;
        /* a slot that holds none of the wanted neighbours */
        int slot = -1;
        for (int i = 0; i < SND_SLOTS && slot < 0; i++) {
            int keep = 0;
            for (int j = 1; j <= n; j++) keep |= g_snd_pre[i].game == g_want[j];
            if (!keep) slot = i;
        }
        if (slot < 0) return 0;
        int size = 0, known;
        void *data = snd_cache_read(&g_games.items[idx], &size, &known);
        if (!known) { xfree(data); continue; }   /* not cached yet: the precache will get it */
        xfree(g_snd_pre[slot].data);
        g_snd_pre[slot].game = idx;
        g_snd_pre[slot].data = data;   /* NULL = the game has no music */
        g_snd_pre[slot].size = size;
        return 1;
    }
    settled = g_want[0];
    return 0;
}

/* --------------------------------------------------------------- precache */

/* After the list is checked, every game gets its icon, background and music
 * prepared in the background (one item per step, only while the focus is
 * still), so even the first time through the list nothing is decoded on the
 * spot. Files of games no longer in the list are removed at the end. */

static int g_pre_next;          /* game * 3 + item */
static int g_pre_done;
static volatile u64 g_focus_tick;
static int g_pre_made[3];
static u64 g_pre_start;

static void cache_dir_prune(const char *dir, const char *ext)
{
    SceUID d = sceIoDopen(dir);
    if (d < 0) return;
    SceIoDirent *ent = xcalloc(1, sizeof(SceIoDirent));
    if (!ent) { sceIoDclose(d); return; }
    while (memset(ent, 0, sizeof(*ent)), sceIoDread(d, ent) > 0) {
        const char *n = ent->d_name;
        if (strlen(n) != 12 || strcmp(n + 8, ext) != 0) continue;
        unsigned long key = strtoul(n, NULL, 16);
        int used = 0;
        for (int i = 0; i < g_games.count && !used; i++) used = cache_key(&g_games.items[i]) == key;
        if (used) continue;
        char p[340];
        snprintf(p, sizeof(p), "%s/%s", dir, n);
        sceIoRemove(p);
    }
    xfree(ent);
    sceIoDclose(d);
}

static void precache_finish(void)
{
    if (g_icon_dir[0]) cache_dir_prune(g_icon_dir, ".ico");
    if (g_art_dir[0]) cache_dir_prune(g_art_dir, ".art");
    if (g_snd_dir[0]) cache_dir_prune(g_snd_dir, ".at3");
    if (g_pre_made[0] + g_pre_made[1] + g_pre_made[2] == 0) return;
    char log[160], p[340];
    snprintf(log, sizeof(log), "games %d\nicons %d\nart %d\nmusic %d\nseconds %d\n", g_games.count,
             g_pre_made[0], g_pre_made[1], g_pre_made[2], (int)((sceKernelGetSystemTimeWide() - g_pre_start) / 1000000));
    snprintf(p, sizeof(p), "%s/precache.log", config_dir());
    file_write_all(p, log, strlen(log));
}

/* One item; returns 1 if it did work (or skipped one), 0 when idle. */
static int precache_step(void)
{
    if (g_pre_done || !g_verified) return 0;
    if (sceKernelGetSystemTimeWide() - g_focus_tick < 400000) return 0;   /* user is moving */
    if (g_pre_next == 0) g_pre_start = sceKernelGetSystemTimeWide();
    if (g_pre_next >= g_games.count * 3) {
        g_pre_done = 1;
        precache_finish();
        return 1;
    }
    Game *g = &g_games.items[g_pre_next / 3];
    int item = g_pre_next++ % 3;
    char path[340];
    if (item == 0 && g_icon_dir[0]) {
        icon_cache_path(g, path, sizeof(path));
        if (file_exists(path)) return 1;
        u32 accent;
        Texture *t = icon_build(g, &accent);
        if (t) g_pre_made[0]++;
        tex_free(t);
    } else if (item == 1 && g_art_dir[0]) {
        art_cache_path(g, path, sizeof(path));
        if (file_exists(path)) return 1;
        ArtResult r = { 0, NULL, NULL, game_system_color(g) };
        if (art_build(g, &r)) { art_cache_save(g, &r); g_pre_made[1]++; }
        tex_free(r.art);
        tex_free(r.ambient);
    } else if (item == 2 && g_snd_dir[0]) {
        snd_cache_path(g, path, sizeof(path));
        if (file_exists(path)) return 1;
        int size = 0;
        void *at3 = snd_build(g, &size);
        if (at3) g_pre_made[2]++;
        xfree(at3);
    }
    return 1;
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
    snd_slots_clear();
    g_pre_next = g_pre_done = 0;
    g_snd_gen++;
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
        if (g_paused) { g_idle = 1; sceKernelDelayThread(20000); continue; }
        g_idle = 0;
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

        if (snd_prefetch()) continue;
        if (precache_step()) continue;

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
        snprintf(g_art_dir, sizeof(g_art_dir), "%.*s/art", (int)(slash - g_icon_dir), g_icon_dir);
        snprintf(g_snd_dir, sizeof(g_snd_dir), "%.*s/snd", (int)(slash - g_icon_dir), g_icon_dir);
        sceIoMkdir(g_art_dir, 0777);
        sceIoMkdir(g_snd_dir, 0777);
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
void loader_pause(int on) { g_paused = on; }
int loader_idle(void) { return g_paused && g_idle; }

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
    if (count > 0 && (g_want_n == 0 || g_want[0] != order[pos])) g_focus_tick = sceKernelGetSystemTimeWide();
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
