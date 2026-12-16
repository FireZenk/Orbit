#include "games.h"
#include "iso.h"
#include "util.h"

#include <pspkernel.h>
#include <psprtc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

GameList g_games;
static GameList *L = &g_games;   /* list being filled by a scan */

#define MAX_ASSET (1024 * 1024)

/* The FAT driver fills SceIoFatDirentPrivate when passed through
 * SceIoDirent.d_private: it gives the 8.3 short name, which the ISO drivers
 * handle most reliably (same trick ARK's own menu uses). */
typedef SceIoFatDirentPrivate MsPrivDirent;

/* --------------------------------------------------------------- list utils */

static Game *list_push(void)
{
    if (L->count == L->cap) {
        int ncap = L->cap ? L->cap * 2 : 64;
        Game *n = xmalloc(ncap * sizeof(Game));
        if (!n) return NULL;
        if (L->items) {
            memcpy(n, L->items, L->count * sizeof(Game));
            xfree(L->items);
        }
        L->items = n;
        L->cap = ncap;
    }
    Game *g = &L->items[L->count++];
    memset(g, 0, sizeof(*g));
    return g;
}

/* -------------------------------------------------------------------- cache */

typedef struct {
    char path[256];
    char title[128];
    char disc_id[16];
    char launch[256];
    u32  size, mtime;
    u8   type, store;
    u8   full;      /* has every field games_load_cached needs */
} CacheEntry;

static CacheEntry *g_cache;
static int g_cache_n;

static void cache_load(const char *path)
{
    int size = 0;
    char *txt = file_read_all(path, &size);
    if (!txt) return;
    int lines = 0;
    for (int i = 0; i < size; i++) if (txt[i] == '\n') lines++;
    g_cache = xcalloc(lines + 1, sizeof(CacheEntry));
    if (!g_cache) { xfree(txt); return; }

    char *save = NULL;
    for (char *line = strtok_r(txt, "\n", &save); line; line = strtok_r(NULL, "\n", &save)) {
        /* size \t mtime \t type \t disc_id \t title \t path [\t store \t launch_path] */
        char *f[8];
        int nf = 0;
        char *p = line;
        while (nf < 8) {
            f[nf++] = p;
            char *t = strchr(p, '\t');
            if (!t) break;
            *t = 0;
            p = t + 1;
        }
        if (nf != 6 && nf != 8) continue;
        CacheEntry *e = &g_cache[g_cache_n++];
        if (nf == 8) {
            e->store = (u8)atoi(f[6]);
            str_copy(e->launch, f[7], sizeof(e->launch));
            e->full = e->launch[0] != 0;
        }
        e->size = strtoul(f[0], NULL, 10);
        e->mtime = strtoul(f[1], NULL, 10);
        e->type = (u8)atoi(f[2]);
        str_copy(e->disc_id, f[3], sizeof(e->disc_id));
        str_copy(e->title, f[4], sizeof(e->title));
        str_copy(e->path, f[5], sizeof(e->path));
    }
    xfree(txt);
}

static const CacheEntry *cache_find(const char *path, u32 size, u32 mtime)
{
    for (int i = 0; i < g_cache_n; i++)
        if (g_cache[i].size == size && g_cache[i].mtime == mtime && strcmp(g_cache[i].path, path) == 0)
            return &g_cache[i];
    return NULL;
}

static void cache_save(const char *path)
{
    int cap = L->count * 700 + 16;
    char *buf = xmalloc(cap);
    if (!buf) return;
    int n = 0;
    for (int i = 0; i < L->count; i++) {
        const Game *g = &L->items[i];
        n += snprintf(buf + n, cap - n, "%lu\t%lu\t%d\t%s\t%s\t%s\t%d\t%s\n", (unsigned long)g->file_size,
                      (unsigned long)g->file_mtime, g->type, g->disc_id, g->title, g->path, g->store,
                      g->launch_path);
        if (n >= cap) { n = cap - 1; break; }
    }
    file_write_all(path, buf, n);
    xfree(buf);
}

/* ---------------------------------------------------------------- PARAM.SFO */

static void sanitize(char *s)
{
    for (; *s; s++)
        if (*s == '\t' || *s == '\n' || *s == '\r') *s = ' ';
}

static void sfo_parse(const u8 *sfo, int size, char *title, char *cat, char *disc_id)
{
    if (size < 20 || memcmp(sfo, "\0PSF", 4) != 0) return;
    u32 key_tab, data_tab, n;
    memcpy(&key_tab, sfo + 8, 4);
    memcpy(&data_tab, sfo + 12, 4);
    memcpy(&n, sfo + 16, 4);
    if (20 + n * 16 > (u32)size) return;

    for (u32 i = 0; i < n; i++) {
        const u8 *e = sfo + 20 + i * 16;
        u16 key_off = e[0] | (e[1] << 8);
        u16 fmt = e[2] | (e[3] << 8);
        u32 len, off;
        memcpy(&len, e + 4, 4);
        memcpy(&off, e + 12, 4);
        if (key_tab + key_off >= (u32)size || data_tab + off + len > (u32)size) continue;
        const char *key = (const char *)sfo + key_tab + key_off;
        const char *val = (const char *)sfo + data_tab + off;
        if (fmt != 0x0204 && fmt != 0x0004) continue; /* utf-8 strings only */
        char tmp[128];
        int l = len < sizeof(tmp) - 1 ? (int)len : (int)sizeof(tmp) - 1;
        memcpy(tmp, val, l);
        tmp[l] = 0;
        if (strcmp(key, "TITLE") == 0 && title) str_copy(title, tmp, 128);
        else if (strcmp(key, "CATEGORY") == 0 && cat) str_copy(cat, tmp, 4);
        else if (strcmp(key, "DISC_ID") == 0 && disc_id) str_copy(disc_id, tmp, 16);
    }
}

static int pbp_offsets(SceUID fd, u32 off[8])
{
    u8 hdr[40];
    sceIoLseek(fd, 0, PSP_SEEK_SET);
    if (sceIoRead(fd, hdr, 40) != 40 || memcmp(hdr, "\0PBP", 4) != 0) return -1;
    memcpy(off, hdr + 8, 32);
    return 0;
}

static int read_pbp_info(const char *path, Game *g)
{
    SceUID fd = sceIoOpen(path, PSP_O_RDONLY, 0);
    if (fd < 0) return -1;
    u32 off[8];
    int ok = -1;
    if (pbp_offsets(fd, off) == 0 && off[1] > off[0] && off[1] - off[0] < 64 * 1024) {
        int sz = off[1] - off[0];
        u8 *sfo = xmalloc(sz);
        if (sfo) {
            sceIoLseek(fd, off[0], PSP_SEEK_SET);
            if (sceIoRead(fd, sfo, sz) == sz) {
                char cat[4] = { 0 };
                sfo_parse(sfo, sz, g->title, cat, g->disc_id);
                if (strcmp(cat, "EG") == 0) g->type = GAME_PSN;
                else if (strcmp(cat, "ME") == 0) g->type = GAME_PS1;
                else g->type = GAME_HOMEBREW;
                ok = 0;
            }
            xfree(sfo);
        }
    }
    sceIoClose(fd);
    return ok;
}

static int read_iso_info(const char *path, Game *g)
{
    IsoImage *img = iso_open(path);
    if (!img) return -1;
    int sz = 0;
    u8 *sfo = iso_load(img, "PSP_GAME/PARAM.SFO", 64 * 1024, &sz);
    iso_close(img);
    if (!sfo) return -1;
    sfo_parse(sfo, sz, g->title, NULL, g->disc_id);
    xfree(sfo);
    return 0;
}

/* ------------------------------------------------------------------ scanning */

static u32 pack_time(const ScePspDateTime *t)
{
    return ((u32)(t->year - 1980) << 25) | ((u32)t->month << 21) | ((u32)t->day << 16) |
           ((u32)t->hour << 11) | ((u32)t->minute << 5) | ((u32)t->second >> 1);
}

static void title_from_filename(Game *g, const char *name)
{
    str_copy(g->title, name, sizeof(g->title));
    char *dot = strrchr(g->title, '.');
    if (dot && dot != g->title) *dot = 0;
}

static const char *g_self;

/* Path without its "ms0:"/"ef0:" prefix. */
static const char *dev_rel(const char *p)
{
    const char *c = strchr(p, ':');
    return c ? c + 1 : p;
}

static int is_self(const char *path)
{
    return g_self && strcasecmp(dev_rel(path), dev_rel(g_self)) == 0;
}

/* On a PSP Go booted from internal storage the CFW maps ms0: onto ef0:, so the
 * second pass sees the same files again. Treat a file with the same relative
 * path and size as an already listed one as that same game. */
static int is_alias_dup(const char *path, u32 size)
{
    const char *rel = dev_rel(path);
    for (int i = 0; i < L->count; i++) {
        const Game *g = &L->items[i];
        if (g->file_size == size && strcasecmp(dev_rel(g->path), rel) == 0) return 1;
    }
    return 0;
}

static void add_iso(const char *dir, const char *name, const char *short_name, const SceIoStat *st,
                    int store, volatile int *progress)
{
    char full[256];
    snprintf(full, sizeof(full), "%s/%s", dir, name);
    if (is_alias_dup(full, (u32)st->st_size)) return;

    Game *g = list_push();
    if (!g) return;
    str_copy(g->path, full, sizeof(g->path));
    if (short_name && short_name[0])
        snprintf(g->launch_path, sizeof(g->launch_path), "%s/%s", dir, short_name);
    else
        str_copy(g->launch_path, g->path, sizeof(g->launch_path));
    g->type = GAME_ISO;
    g->store = store;
    g->file_size = (u32)st->st_size;
    g->file_mtime = pack_time(&st->sce_st_mtime);

    const CacheEntry *c = cache_find(g->path, g->file_size, g->file_mtime);
    if (c) {
        str_copy(g->title, c->title, sizeof(g->title));
        str_copy(g->disc_id, c->disc_id, sizeof(g->disc_id));
    } else if (read_iso_info(g->path, g) < 0 || !g->title[0]) {
        title_from_filename(g, name);
    }
    sanitize(g->title);
    if (progress) (*progress)++;
}

static void scan_iso_dir(const char *dir, int store, int depth, volatile int *progress)
{
    SceUID d = sceIoDopen(dir);
    if (d < 0) return;

    SceIoDirent *ent = xcalloc(1, sizeof(SceIoDirent));
    MsPrivDirent *priv = xcalloc(1, sizeof(MsPrivDirent));
    if (!ent || !priv) { xfree(ent); xfree(priv); sceIoDclose(d); return; }

    for (;;) {
        memset(ent, 0, sizeof(*ent));
        memset(priv, 0, sizeof(*priv));
        priv->size = sizeof(*priv);
        ent->d_private = priv;
        if (sceIoDread(d, ent) <= 0) break;
        const char *name = ent->d_name;
        if (name[0] == '.') continue;

        if (FIO_S_ISDIR(ent->d_stat.st_mode)) {
            /* one level of sub-folders (user categories), never the video folder */
            if (depth == 0 && strcasecmp(name, "VIDEO") != 0) {
                char sub[256];
                snprintf(sub, sizeof(sub), "%s/%s", dir, name);
                scan_iso_dir(sub, store, depth + 1, progress);
            }
            continue;
        }
        if (str_ends_with_ci(name, ".iso") || str_ends_with_ci(name, ".cso"))
            add_iso(dir, name, priv->s_name, &ent->d_stat, store, progress);
    }
    xfree(ent);
    xfree(priv);
    sceIoDclose(d);
}

static void scan_eboot_dir(const char *dir, int store, volatile int *progress)
{
    SceUID d = sceIoDopen(dir);
    if (d < 0) return;
    SceIoDirent *ent = xcalloc(1, sizeof(SceIoDirent));
    if (!ent) { sceIoDclose(d); return; }

    while (memset(ent, 0, sizeof(*ent)), sceIoDread(d, ent) > 0) {
        const char *name = ent->d_name;
        if (name[0] == '.' || !FIO_S_ISDIR(ent->d_stat.st_mode)) continue;
        if (strchr(name, '%') || strcasecmp(name, "UPDATE") == 0) continue; /* 1.50 kxploit / updater */

        char eboot[256];
        snprintf(eboot, sizeof(eboot), "%s/%s/EBOOT.PBP", dir, name);
        if (is_self(eboot)) continue;

        SceIoStat st;
        if (sceIoGetstat(eboot, &st) < 0) continue;
        if (is_alias_dup(eboot, (u32)st.st_size)) continue;

        Game *g = list_push();
        if (!g) break;
        str_copy(g->path, eboot, sizeof(g->path));
        str_copy(g->launch_path, eboot, sizeof(g->launch_path));
        g->store = store;
        g->file_size = (u32)st.st_size;
        g->file_mtime = pack_time(&st.sce_st_mtime);

        const CacheEntry *c = cache_find(g->path, g->file_size, g->file_mtime);
        if (c) {
            str_copy(g->title, c->title, sizeof(g->title));
            str_copy(g->disc_id, c->disc_id, sizeof(g->disc_id));
            g->type = c->type;
        } else if (read_pbp_info(eboot, g) < 0) {
            L->count--; /* not a valid PBP */
            continue;
        }
        if (!g->title[0]) str_copy(g->title, name, sizeof(g->title));
        sanitize(g->title);
        if (progress) (*progress)++;
    }
    xfree(ent);
    sceIoDclose(d);
}

/* -------------------------------------------------------------------- ROMs */

/* ROMs live under <dev>:/ROMS in any layout (ROMS/NES, ROMS/GB/Eris Games, ...).
 * A folder named after a console (systems.c) decides for the files inside it,
 * which is how shared extensions (.bin, .zip, .dsk) are told apart; elsewhere
 * the extension alone says the console. Folders holding artwork are skipped. */

static int is_art_dir(const char *name)
{
    static const char *const names[] = { "boxart", "snap", "snaps", "media", "Named_Boxarts", "Named_Snaps",
                                         "Named_Titles" };
    for (unsigned i = 0; i < sizeof(names) / sizeof(names[0]); i++)
        if (strcasecmp(name, names[i]) == 0) return 1;
    return 0;
}

/* "0123 - Pokemon - Edicion Roja (Spain) [!].gb" -> "Pokemon - Edicion Roja" */
static void rom_title(char *out, int cap, const char *name)
{
    char tmp[256];
    str_copy(tmp, name, sizeof(tmp));
    char *dot = strrchr(tmp, '.');
    if (dot && dot != tmp) *dot = 0;
    if (str_ends_with_ci(tmp, ".p8")) tmp[strlen(tmp) - 3] = 0;   /* PICO-8 "cart.p8.png" */

    const char *p = tmp;
    const char *q = p;
    while (*q >= '0' && *q <= '9') q++;
    if (q - p >= 3 && strncmp(q, " - ", 3) == 0) p = q + 3;   /* release-number prefix */

    int n = 0, depth = 0;
    for (; *p && n < cap - 1; p++) {
        char c = *p;
        if (c == '(' || c == '[') { depth++; continue; }
        if (c == ')' || c == ']') { if (depth) depth--; continue; }
        if (depth) continue;
        if (c == '_') c = ' ';
        if (c == ' ' && (n == 0 || out[n - 1] == ' ')) continue;
        out[n++] = c;
    }
    while (n && (out[n - 1] == ' ' || out[n - 1] == '-')) n--;
    out[n] = 0;
    if (!n) str_copy(out, tmp, cap);
}

/* Header facts: GBA game code, and whether a .gb is really a colour game. */
static void rom_header(const char *path, Game *g)
{
    SceUID fd = sceIoOpen(path, PSP_O_RDONLY, 0);
    if (fd < 0) return;
    u8 h[0x150];
    int n = sceIoRead(fd, h, sizeof(h));
    sceIoClose(fd);
    if (g->type == GAME_ROM_FIRST + SYS_GBA) {
        if (n < 0xC0 || h[0xB2] != 0x96) return;   /* fixed byte of every GBA header */
        char code[5];
        for (int i = 0; i < 4; i++) {
            char c = (char)h[0xAC + i];
            if (!((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9'))) return;
            code[i] = c;
        }
        code[4] = 0;
        snprintf(g->disc_id, sizeof(g->disc_id), "AGB-%s", code);
    } else if (n >= 0x150 && g->type == GAME_ROM_FIRST + SYS_GB && (h[0x143] == 0x80 || h[0x143] == 0xC0)) {
        g->type = GAME_ROM_FIRST + SYS_GBC;
    }
}

static void add_rom(const char *dir, const char *name, int type, const SceIoStat *st, int store,
                    volatile int *progress)
{
    char full[256];
    snprintf(full, sizeof(full), "%s/%s", dir, name);
    if (is_alias_dup(full, (u32)st->st_size)) return;

    Game *g = list_push();
    if (!g) return;
    str_copy(g->path, full, sizeof(g->path));
    str_copy(g->launch_path, full, sizeof(g->launch_path));
    g->type = type;
    g->store = store;
    g->file_size = (u32)st->st_size;
    g->file_mtime = pack_time(&st->sce_st_mtime);

    const CacheEntry *c = cache_find(g->path, g->file_size, g->file_mtime);
    if (c) {
        str_copy(g->title, c->title, sizeof(g->title));
        str_copy(g->disc_id, c->disc_id, sizeof(g->disc_id));
        g->type = c->type;
    } else {
        rom_title(g->title, sizeof(g->title), name);
        int sys = game_system(type);
        if (sys == SYS_GB || sys == SYS_GBA) rom_header(g->path, g);
    }
    sanitize(g->title);
    if (progress) (*progress)++;
}

static void scan_rom_dir(const char *dir, int store, int depth, int folder_sys, volatile int *progress)
{
    SceUID d = sceIoDopen(dir);
    if (d < 0) return;
    SceIoDirent *ent = xcalloc(1, sizeof(SceIoDirent));
    if (!ent) { sceIoDclose(d); return; }

    while (memset(ent, 0, sizeof(*ent)), sceIoDread(d, ent) > 0) {
        const char *name = ent->d_name;
        if (name[0] == '.') continue;
        if (FIO_S_ISDIR(ent->d_stat.st_mode)) {
            if (depth < 3 && !is_art_dir(name)) {
                char sub[256];
                snprintf(sub, sizeof(sub), "%s/%s", dir, name);
                int s = system_for_folder(name);
                scan_rom_dir(sub, store, depth + 1, s >= 0 ? s : folder_sys, progress);
            }
            continue;
        }
        int sys = system_for_file(name, folder_sys);
        if (sys >= 0) add_rom(dir, name, GAME_ROM_FIRST + sys, &ent->d_stat, store, progress);
    }
    xfree(ent);
    sceIoDclose(d);
}

void games_scan_into(GameList *out, const char *cache_path, const char *self_path, volatile int *progress)
{
    L = out;
    g_self = self_path;
    g_cache = NULL;
    g_cache_n = 0;
    if (cache_path) cache_load(cache_path);

    static const struct { const char *root; int store; } roots[] = {
        { "ef0:", STORE_EF0 },  /* PSP Go internal storage */
        { "ms0:", STORE_MS0 },  /* Memory Stick / M2 */
    };
    for (unsigned i = 0; i < sizeof(roots) / sizeof(roots[0]); i++) {
        char p[64];
        snprintf(p, sizeof(p), "%s/ISO", roots[i].root);
        scan_iso_dir(p, roots[i].store, 0, progress);
        snprintf(p, sizeof(p), "%s/PSP/GAME", roots[i].root);
        scan_eboot_dir(p, roots[i].store, progress);
        snprintf(p, sizeof(p), "%s/ROMS", roots[i].root);
        scan_rom_dir(p, roots[i].store, 0, -1, progress);
    }

    if (cache_path) cache_save(cache_path);
    xfree(g_cache);
    g_cache = NULL;
    g_cache_n = 0;
    L = &g_games;
}

void games_scan(const char *cache_path, const char *self_path, volatile int *progress)
{
    games_scan_into(&g_games, cache_path, self_path, progress);
}

int games_load_cached(const char *cache_path)
{
    g_cache = NULL;
    g_cache_n = 0;
    cache_load(cache_path);
    int ok = g_cache_n > 0;
    for (int i = 0; i < g_cache_n; i++) ok &= g_cache[i].full;
    if (ok) {
        L = &g_games;
        for (int i = 0; i < g_cache_n; i++) {
            const CacheEntry *e = &g_cache[i];
            Game *g = list_push();
            if (!g) break;
            str_copy(g->path, e->path, sizeof(g->path));
            str_copy(g->launch_path, e->launch, sizeof(g->launch_path));
            str_copy(g->title, e->title, sizeof(g->title));
            str_copy(g->disc_id, e->disc_id, sizeof(g->disc_id));
            g->type = e->type;
            g->store = e->store;
            g->file_size = e->size;
            g->file_mtime = e->mtime;
        }
    }
    xfree(g_cache);
    g_cache = NULL;
    g_cache_n = 0;
    return ok ? g_games.count : -1;
}

int games_same(const GameList *a, const GameList *b)
{
    if (a->count != b->count) return 0;
    for (int i = 0; i < a->count; i++) {
        const Game *x = &a->items[i], *y = &b->items[i];
        if (x->file_size != y->file_size || x->file_mtime != y->file_mtime || x->type != y->type ||
            strcmp(x->path, y->path) || strcmp(x->launch_path, y->launch_path) ||
            strcmp(x->orig_title[0] ? x->orig_title : x->title, y->orig_title[0] ? y->orig_title : y->title))
            return 0;
    }
    return 1;
}

/* ------------------------------------------------------------------- assets */

/* ROM folder and file name without extension: "ms0:/ROMS/GBA", "Zelda (Europe)". */
static void rom_split(const Game *g, char *dir, int dcap, char *base, int bcap)
{
    str_copy(dir, g->path, dcap);
    char *slash = strrchr(dir, '/');
    str_copy(base, slash ? slash + 1 : g->path, bcap);
    if (slash) *slash = 0;
    char *dot = strrchr(base, '.');
    if (dot && dot != base) *dot = 0;
}

static void *read_capped(const char *path, int max, int *size)
{
    SceIoStat st;
    if (sceIoGetstat(path, &st) < 0 || FIO_S_ISDIR(st.st_mode) || st.st_size <= 0 || st.st_size > max)
        return NULL;
    return file_read_all(path, size);
}

/* Box art and screenshots next to the ROM, named like it (the libretro
 * thumbnail packs use the same names, with '&' turned into '_'):
 *   boxart/<name>.png  Named_Boxarts/<name>.png  <name>.png   -> icon
 *   snap/<name>.png    Named_Snaps/<name>.png                 -> info sheet */
static void *rom_load_asset(const Game *g, GameAsset which, int *size)
{
    static const char *const box_dirs[] = { "boxart", "Named_Boxarts", "" };
    static const char *const snap_dirs[] = { "snap", "Named_Snaps", "Named_Titles" };
    const char *const *dirs;
    int ndirs;
    if (which == ASSET_ICON0) { dirs = box_dirs; ndirs = 3; }
    else if (which == ASSET_PIC0) { dirs = snap_dirs; ndirs = 3; }
    else return NULL;

    char dir[256], base[160], alt[160];
    rom_split(g, dir, sizeof(dir), base, sizeof(base));
    str_copy(alt, base, sizeof(alt));
    for (char *c = alt; *c; c++) if (*c == '&') *c = '_';
    int has_alt = strcmp(alt, base) != 0;

    for (int i = 0; i < ndirs; i++) {
        for (int v = 0; v < 1 + has_alt; v++) {
            char p[512];
            if (dirs[i][0]) snprintf(p, sizeof(p), "%s/%s/%s.png", dir, dirs[i], v ? alt : base);
            else snprintf(p, sizeof(p), "%s/%s.png", dir, v ? alt : base);
            void *d = read_capped(p, 2 * MAX_ASSET, size);
            if (d) return d;
        }
    }
    return NULL;
}

void *games_load_asset(const Game *g, GameAsset which, int *size)
{
    if (game_is_rom(g->type)) return rom_load_asset(g, which, size);
    if (g->type == GAME_ISO) {
        IsoImage *img = iso_open(g->path);
        if (!img) return NULL;
        static const char *const names[] = { "PSP_GAME/ICON0.PNG", "PSP_GAME/PIC1.PNG",
                                             "PSP_GAME/PIC0.PNG", "PSP_GAME/SND0.AT3" };
        void *d = iso_load(img, names[which], MAX_ASSET, size);
        iso_close(img);
        return d;
    }

    SceUID fd = sceIoOpen(g->path, PSP_O_RDONLY, 0);
    if (fd < 0) return NULL;
    u32 off[8];
    void *buf = NULL;
    if (pbp_offsets(fd, off) == 0) {
        static const int slot[] = { 1, 4, 3, 5 }; /* ICON0, PIC1, PIC0, SND0 in the PBP header */
        int a = slot[which];
        u32 start = off[a], end = off[a + 1];
        if (end > start && end - start <= MAX_ASSET) {
            int sz = end - start;
            buf = xmalloc(sz);
            if (buf) {
                sceIoLseek(fd, start, PSP_SEEK_SET);
                if (sceIoRead(fd, buf, sz) != sz) { xfree(buf); buf = NULL; }
                else if (size) *size = sz;
            }
        }
    }
    sceIoClose(fd);
    return buf;
}

/* ---------------------------------------------------------------- saves */

static void sfo_save_fields(const u8 *sfo, int size, SaveInfo *out)
{
    if (size < 20 || memcmp(sfo, "\0PSF", 4) != 0) return;
    u32 key_tab, data_tab, n;
    memcpy(&key_tab, sfo + 8, 4);
    memcpy(&data_tab, sfo + 12, 4);
    memcpy(&n, sfo + 16, 4);
    if (20 + n * 16 > (u32)size) return;
    for (u32 i = 0; i < n; i++) {
        const u8 *e = sfo + 20 + i * 16;
        u16 key_off = e[0] | (e[1] << 8);
        u32 len, off;
        memcpy(&len, e + 4, 4);
        memcpy(&off, e + 12, 4);
        if (key_tab + key_off >= (u32)size || data_tab + off + len > (u32)size) continue;
        const char *key = (const char *)sfo + key_tab + key_off;
        const char *val = (const char *)sfo + data_tab + off;
        char *dst = NULL;
        int cap = 0;
        if (strcmp(key, "SAVEDATA_TITLE") == 0) { dst = out->title; cap = sizeof(out->title); }
        else if (strcmp(key, "SAVEDATA_DETAIL") == 0) { dst = out->detail; cap = sizeof(out->detail); }
        if (!dst) continue;
        int l = len < (u32)cap - 1 ? (int)len : cap - 1;
        memcpy(dst, val, l);
        dst[l] = 0;
    }
}

/* RetroArch keeps cartridge saves in <dev>:/PSP/RETROARCH/SAVEFILES and states
 * in SAVESTATES (the device it was started from), or next to the ROM, maybe
 * in a per-core sub-folder. The newest file found is the latest save. */
/* Newest of <dir>/<base>.<ext> and <dir>/<core>/<base>.<ext>: RetroArch keeps
 * a folder per core name, so every subfolder is looked at. */
static void save_check(const char *p, char *best, int cap, u64 *best_tick, int *best_state, int kind)
{
    SceIoStat st;
    if (sceIoGetstat(p, &st) < 0 || FIO_S_ISDIR(st.st_mode)) return;
    u64 tick = 0;
    sceRtcGetTick(&st.sce_st_mtime, &tick);
    if (tick <= *best_tick) return;
    *best_tick = tick;
    *best_state = kind;
    str_copy(best, p, cap);
}

static int rom_find_save(const Game *g, SaveInfo *out)
{
    char dir[256], base[160];
    rom_split(g, dir, sizeof(dir), base, sizeof(base));

    static const char *const roots[] = { "ef0:/PSP/RETROARCH", "ms0:/PSP/RETROARCH" };
    char best[512] = "";
    u64 best_tick = 0;
    int best_state = 0;
    SceIoDirent *ent = xcalloc(1, sizeof(SceIoDirent));

    for (int kind = 0; kind < 2; kind++) {               /* 0 .srm, 1 .state */
        const char *ext = kind ? "state" : "srm";
        char p[512];
        snprintf(p, sizeof(p), "%s/%s.%s", dir, base, ext);
        save_check(p, best, sizeof(best), &best_tick, &best_state, kind);
        for (int r = 0; r < 2; r++) {
            char top[64];
            snprintf(top, sizeof(top), "%s/%s", roots[r], kind ? "SAVESTATES" : "SAVEFILES");
            snprintf(p, sizeof(p), "%s/%s.%s", top, base, ext);
            save_check(p, best, sizeof(best), &best_tick, &best_state, kind);
            SceUID d = ent ? sceIoDopen(top) : -1;
            if (d < 0) continue;
            while (memset(ent, 0, sizeof(*ent)), sceIoDread(d, ent) > 0) {
                if (ent->d_name[0] == '.' || !FIO_S_ISDIR(ent->d_stat.st_mode)) continue;
                snprintf(p, sizeof(p), "%s/%s/%s.%s", top, ent->d_name, base, ext);
                save_check(p, best, sizeof(best), &best_tick, &best_state, kind);
            }
            sceIoDclose(d);
        }
    }
    xfree(ent);
    if (!best_tick) return 0;
    str_copy(out->title, best_state ? TR("Estado guardado", "Save state") : TR("Partida del cartucho", "Cartridge save"), sizeof(out->title));
    str_copy(out->detail, best_state ? TR("RetroArch  \xC2\xB7  ranura 0", "RetroArch  \xC2\xB7  slot 0") : TR("RetroArch  \xC2\xB7  memoria .srm", "RetroArch  \xC2\xB7  .srm memory"),
             sizeof(out->detail));
    if (best_state) {   /* state thumbnail, when RetroArch saves one */
        char p[520];
        snprintf(p, sizeof(p), "%s.png", best);
        out->icon_png = read_capped(p, MAX_ASSET, &out->icon_size);
    }
    out->tick = best_tick;
    return 1;
}

int games_find_save(const Game *g, SaveInfo *out)
{
    memset(out, 0, sizeof(*out));
    if (game_is_rom(g->type)) return rom_find_save(g, out);
    int idlen = strlen(g->disc_id);
    if (idlen < 4) return 0;

    static const char *const roots[] = { "ef0:/PSP/SAVEDATA", "ms0:/PSP/SAVEDATA" };
    char best[160] = "";
    u64 best_tick = 0;
    SceIoDirent *ent = xcalloc(1, sizeof(SceIoDirent));
    if (!ent) return 0;
    for (int r = 0; r < 2; r++) {
        SceUID d = sceIoDopen(roots[r]);
        if (d < 0) continue;
        while (memset(ent, 0, sizeof(*ent)), sceIoDread(d, ent) > 0) {
            if (!FIO_S_ISDIR(ent->d_stat.st_mode) || strncasecmp(ent->d_name, g->disc_id, idlen) != 0) continue;
            char sfo[160];
            snprintf(sfo, sizeof(sfo), "%s/%s/PARAM.SFO", roots[r], ent->d_name);
            SceIoStat st;
            if (sceIoGetstat(sfo, &st) < 0) continue;
            u64 tick = 0;
            sceRtcGetTick(&st.sce_st_mtime, &tick);
            if (tick > best_tick) {
                best_tick = tick;
                snprintf(best, sizeof(best), "%s/%s", roots[r], ent->d_name);
            }
        }
        sceIoDclose(d);
    }
    xfree(ent);
    if (!best_tick) return 0;

    char path[180];
    int size = 0;
    snprintf(path, sizeof(path), "%s/PARAM.SFO", best);
    u8 *sfo = file_read_all(path, &size);
    if (sfo) { sfo_save_fields(sfo, size, out); xfree(sfo); }
    snprintf(path, sizeof(path), "%s/ICON0.PNG", best);
    out->icon_png = file_read_all(path, &out->icon_size);
    out->tick = best_tick;
    return 1;
}

/* No-Intro / GoodTools tags in the file name: "(Spain)", "(Europe)", "(U)"... */
static const char *rom_region(const Game *g)
{
    static const struct { const char *tag, *es, *en; } tags[] = {
        { "(Spain", "España", "Spain" }, { "(S)", "España", "Spain" }, { "(Europe", "Europa", "Europe" }, { "(E)", "Europa", "Europe" },
        { "(USA", "EE. UU.", "USA" }, { "(U)", "EE. UU.", "USA" }, { "(Japan", "Japón", "Japan" }, { "(J)", "Japón", "Japan" },
        { "(World", "Mundial", "World" }, { "(W)", "Mundial", "World" }, { "(France", "Francia", "France" }, { "(F)", "Francia", "France" },
        { "(Germany", "Alemania", "Germany" }, { "(G)", "Alemania", "Germany" }, { "(Italy", "Italia", "Italy" }, { "(I)", "Italia", "Italy" },
    };
    const char *name = strrchr(g->path, '/');
    name = name ? name + 1 : g->path;
    for (unsigned i = 0; i < sizeof(tags) / sizeof(tags[0]); i++)
        if (strstr(name, tags[i].tag)) return TR(tags[i].es, tags[i].en);
    if (g->type == GAME_ROM_FIRST + SYS_GBA && strlen(g->disc_id) == 8) {   /* AGB-XXXR: last letter is the region */
        switch (g->disc_id[7]) {
        case 'S': return TR("España", "Spain");
        case 'P': return TR("Europa", "Europe");
        case 'E': return TR("EE. UU.", "USA");
        case 'J': return TR("Japón", "Japan");
        case 'F': return TR("Francia", "France");
        case 'D': return TR("Alemania", "Germany");
        case 'I': return TR("Italia", "Italy");
        }
    }
    return "";
}

const char *game_region_label(const Game *g)
{
    if (game_is_rom(g->type)) return rom_region(g);
    if (strlen(g->disc_id) < 4) return "";
    switch (g->disc_id[2]) {
    case 'E': return TR("Europa", "Europe");
    case 'U': return TR("EE. UU.", "USA");
    case 'J': case 'P': return TR("Japón", "Japan");
    case 'A': case 'H': return "Asia";
    case 'K': return TR("Corea", "Korea");
    default:  return "";
    }
}

const char *game_type_label(const Game *g)
{
    switch (g->type) {
    case GAME_ISO: return "PSP";
    case GAME_PSN: return "PSN";
    case GAME_PS1: return "PS1";
    default:
        if (game_is_rom(g->type)) return g_systems[game_system(g->type)].label;
        return "Homebrew";
    }
}

u32 game_system_color(const Game *g)
{
    if (game_is_rom(g->type)) return g_systems[game_system(g->type)].color;
    return RGBA(90, 140, 255, 255);
}

const char *game_store_label(const Game *g)
{
    return g->store == STORE_EF0 ? TR("Memoria interna", "Internal storage") : "Memory Stick";
}

/* ------------------------------------------------------------------ delete */

/* "<dev>:/PSP/GAME/<folder>/EBOOT.PBP" -> "<dev>:/PSP/GAME/<folder>", else "" */
static void eboot_folder(const char *path, char *out, int cap)
{
    out[0] = 0;
    const char *e = strrchr(path, '/');
    if (!e || strcasecmp(e, "/EBOOT.PBP") != 0) return;
    int n = (int)(e - path);
    if (n <= 0 || n >= cap) return;
    memcpy(out, path, n);
    out[n] = 0;
    const char *f = strrchr(out, '/');   /* the folder must sit right in PSP/GAME */
    if (!f || f - out < 9 || strncasecmp(f - 9, "/PSP/GAME", 9) != 0 || !f[1]) out[0] = 0;
}

void games_delete_target(const Game *g, char *out, int cap)
{
    if (g->type == GAME_ISO || game_is_rom(g->type)) { str_copy(out, g->path, cap); return; }
    eboot_folder(g->path, out, cap);
}

static int remove_tree(const char *dir, int depth)
{
    if (depth > 8) return -1;
    SceUID d = sceIoDopen(dir);
    if (d < 0) return d;
    SceIoDirent *ent = xcalloc(1, sizeof(SceIoDirent));
    if (!ent) { sceIoDclose(d); return -1; }
    int err = 0;
    while (memset(ent, 0, sizeof(*ent)), sceIoDread(d, ent) > 0) {
        if (!strcmp(ent->d_name, ".") || !strcmp(ent->d_name, "..")) continue;
        char p[256];
        snprintf(p, sizeof(p), "%s/%s", dir, ent->d_name);
        int r = FIO_S_ISDIR(ent->d_stat.st_mode) ? remove_tree(p, depth + 1) : sceIoRemove(p);
        if (r < 0) err = r;
    }
    xfree(ent);
    sceIoDclose(d);
    int r = sceIoRmdir(dir);
    return err < 0 ? err : r;
}

int games_delete(const Game *g)
{
    if (g->type == GAME_ISO || game_is_rom(g->type)) return sceIoRemove(g->path);
    char dir[256];
    eboot_folder(g->path, dir, sizeof(dir));
    if (!dir[0]) return -1;   /* not where we expect an EBOOT: refuse */
    return remove_tree(dir, 0);
}
