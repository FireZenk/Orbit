#include "config.h"
#include "util.h"

#include <ctype.h>
#include <pspiofilemgr.h>
#include <psputility.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>

Config g_cfg;
static char g_dir[256] = "ms0:/PSP/GAME/ORBIT";

void config_set_dir(const char *dir) { str_copy(g_dir, dir, sizeof(g_dir)); }
const char *config_dir(void) { return g_dir; }

static void path_in_dir(char *out, size_t cap, const char *file)
{
    snprintf(out, cap, "%s/%s", g_dir, file);
}

/* Tab index saved before the GB and GBA tabs went in after PS1. */
static int old_tab(int t)
{
    static const int map[] = { 0, 1, 2, 3, 6, 7 };
    return t >= 0 && t < 6 ? map[t] : 1;
}

void config_load(void)
{
    memset(&g_cfg, 0, sizeof(g_cfg));
    g_cfg.category = 1;
    g_cfg.sounds = 1;
    g_cfg.music = 1;
    char p[300];
    path_in_dir(p, sizeof(p), "orbit.cfg");
    char *txt = file_read_all(p, NULL);
    if (!txt) return;
    char *save = NULL;
    for (char *l = strtok_r(txt, "\r\n", &save); l; l = strtok_r(NULL, "\r\n", &save)) {
        char *eq = strchr(l, '=');
        if (!eq) continue;
        *eq = 0;
        const char *k = l, *v = eq + 1;
        if (!strcmp(k, "background")) g_cfg.bg_mode = atoi(v) % 3;
        else if (!strcmp(k, "sort")) g_cfg.sort_mode = atoi(v) % 3;
        else if (!strcmp(k, "category")) g_cfg.category = old_tab(atoi(v) + 1);   /* before the Continuar tab */
        else if (!strcmp(k, "tab")) g_cfg.category = old_tab(atoi(v));             /* before GB / GBA */
        else if (!strcmp(k, "tabs")) g_cfg.category = atoi(v);
        else if (!strcmp(k, "clock")) g_cfg.clock_style = atoi(v) & 3;
        else if (!strcmp(k, "sounds")) g_cfg.sounds = atoi(v) != 0;
        else if (!strcmp(k, "music")) g_cfg.music = atoi(v) != 0;
        else if (!strcmp(k, "hidden")) g_cfg.show_hidden = atoi(v) != 0;
        else if (!strcmp(k, "lang")) g_cfg.lang = atoi(v) % 3;
        else if (!strcmp(k, "night")) g_cfg.night = atoi(v) % 3;
        else if (!strcmp(k, "last")) str_copy(g_cfg.last_path, v, sizeof(g_cfg.last_path));
        else if (!strncmp(k, "core_", 5)) {
            for (int i = 0; i < SYS_COUNT; i++)
                if (!strcasecmp(k + 5, g_systems[i].id)) str_copy(g_cfg.core[i], v, sizeof(g_cfg.core[i]));
        }
    }
    xfree(txt);
}

const char *config_core(int sys)
{
    if (sys < 0 || sys >= SYS_COUNT) return NULL;
    if (g_cfg.core[sys][0]) return g_cfg.core[sys];
    for (int i = 0; i < sys; i++)
        if (g_systems[i].tab == g_systems[sys].tab && g_cfg.core[i][0]) return g_cfg.core[i];
    return NULL;
}

void config_save(void)
{
    static char buf[1024 + SYS_COUNT * 140];   /* static: config_save runs on small stacks too */
    char p[300];
    path_in_dir(p, sizeof(p), "orbit.cfg");
    int n = snprintf(buf, sizeof(buf),
                     "background=%d\nsort=%d\ntabs=%d\nclock=%d\nsounds=%d\nmusic=%d\nhidden=%d\nlang=%d\nnight=%d\nlast=%s\n",
                     g_cfg.bg_mode, g_cfg.sort_mode, g_cfg.category, g_cfg.clock_style, g_cfg.sounds,
                     g_cfg.music, g_cfg.show_hidden, g_cfg.lang, g_cfg.night, g_cfg.last_path);
    for (int i = 0; i < SYS_COUNT && n < (int)sizeof(buf); i++) {
        if (!g_cfg.core[i][0]) continue;
        char id[16];
        str_copy(id, g_systems[i].id, sizeof(id));
        for (char *c = id; *c; c++) *c = (char)tolower((unsigned char)*c);
        n += snprintf(buf + n, sizeof(buf) - n, "core_%s=%s\n", id, g_cfg.core[i]);
    }
    if (n >= (int)sizeof(buf)) n = sizeof(buf) - 1;
    file_write_all(p, buf, n);
}

/* meta.txt: "<flags>\t<last_played>\t<path>" per line. flags: bit 0 favourite,
 * bit 1 hidden, bits 2-3 CPU clock (older files only have 0 or 1 there). */
/* meta.txt read once at start-up, before the loader starts using the
 * storage, so applying it never waits behind the background scan */
static char *g_meta_txt;
static int g_meta_read;

void meta_preload(void)
{
    char p[300];
    path_in_dir(p, sizeof(p), "meta.txt");
    g_meta_txt = file_read_all(p, NULL);
    g_meta_read = 1;
}

/* titles.txt: "<path>\t<custom title>" per line */
static void titles_apply(void)
{
    char p[300];
    path_in_dir(p, sizeof(p), "titles.txt");
    char *txt = file_read_all(p, NULL);
    if (!txt) return;
    char *save = NULL;
    for (char *l = strtok_r(txt, "\r\n", &save); l; l = strtok_r(NULL, "\r\n", &save)) {
        char *t = strchr(l, '\t');
        if (!t || !t[1]) continue;
        *t = 0;
        for (int i = 0; i < g_games.count; i++) {
            Game *g = &g_games.items[i];
            if (strcmp(g->path, l) != 0) continue;
            if (!g->orig_title[0]) str_copy(g->orig_title, g->title, sizeof(g->orig_title));
            str_copy(g->title, t + 1, sizeof(g->title));
            break;
        }
    }
    xfree(txt);
}

void title_set(Game *g, const char *title)
{
    if (title && !g->orig_title[0] && !strcmp(title, g->title)) return;   /* unchanged */
    if (!title || !title[0] || (g->orig_title[0] && !strcmp(title, g->orig_title))) {
        if (g->orig_title[0]) str_copy(g->title, g->orig_title, sizeof(g->title));
        g->orig_title[0] = 0;
    } else {
        if (!g->orig_title[0]) str_copy(g->orig_title, g->title, sizeof(g->orig_title));
        str_copy(g->title, title, sizeof(g->title));
    }
    int cap = g_games.count * 400 + 16, n = 0;
    char *buf = xmalloc(cap);
    if (!buf) return;
    for (int i = 0; i < g_games.count; i++) {
        const Game *x = &g_games.items[i];
        if (x->orig_title[0]) n += snprintf(buf + n, cap - n, "%s\t%s\n", x->path, x->title);
        if (n >= cap) { n = cap - 1; break; }
    }
    char p[300];
    path_in_dir(p, sizeof(p), "titles.txt");
    if (n) file_write_all(p, buf, n);
    else sceIoRemove(p);
    xfree(buf);
}

/* playtime.txt: "<seconds>\t<path>" per line, the total each game has been
 * played, kept by path so a game whose card is out keeps its time. */
typedef struct { char *path; u32 secs; } PlayTime;
static PlayTime *g_pt;
static int g_pt_count, g_pt_cap;

/* One session longer than this means the suspend was not left out. */
#define PLAYTIME_MAX_SESSION (24u * 3600u)

static void pt_add(const char *path, u32 secs)
{
    if (!path[0] || !secs) return;
    for (int i = 0; i < g_pt_count; i++)
        if (!strcmp(g_pt[i].path, path)) {
            g_pt[i].secs = g_pt[i].secs + secs < g_pt[i].secs ? 0xFFFFFFFFu : g_pt[i].secs + secs;
            return;
        }
    if (g_pt_count == g_pt_cap) {
        int ncap = g_pt_cap ? g_pt_cap * 2 : 32;
        PlayTime *n = xmalloc(ncap * sizeof(PlayTime));
        if (!n) return;
        if (g_pt) memcpy(n, g_pt, g_pt_count * sizeof(PlayTime));
        xfree(g_pt);
        g_pt = n;
        g_pt_cap = ncap;
    }
    char *copy = xmalloc(strlen(path) + 1);
    if (!copy) return;
    strcpy(copy, path);
    g_pt[g_pt_count].path = copy;
    g_pt[g_pt_count].secs = secs;
    g_pt_count++;
}

/* Adds every "<seconds>\t<path>" line of a file; sessions from
 * playtime.pending longer than a day are dropped. */
static void pt_read(const char *file, int pending)
{
    char p[300];
    path_in_dir(p, sizeof(p), file);
    char *txt = file_read_all(p, NULL);
    if (!txt) return;
    char *save = NULL;
    for (char *l = strtok_r(txt, "\r\n", &save); l; l = strtok_r(NULL, "\r\n", &save)) {
        char *t = strchr(l, '\t');
        if (!t || t == l) continue;
        *t = 0;
        char *end = NULL;
        unsigned long secs = strtoul(l, &end, 10);
        if (*end) continue;
        if (pending && secs > PLAYTIME_MAX_SESSION) continue;
        pt_add(t + 1, (u32)secs);
    }
    xfree(txt);
}

void playtime_ingest(void)
{
    char p[300];
    path_in_dir(p, sizeof(p), "playing.txt");
    sceIoRemove(p);   /* left by a launch that failed */
    pt_read("playtime.txt", 0);
    path_in_dir(p, sizeof(p), "playtime.pending");
    int size = 0;
    char *pending = file_read_all(p, &size);
    if (!pending) return;
    pt_read("playtime.pending", 1);

    int cap = 16, n = 0;
    for (int i = 0; i < g_pt_count; i++) cap += strlen(g_pt[i].path) + 13;
    char *buf = xmalloc(cap);
    if (buf) {
        for (int i = 0; i < g_pt_count && n < cap; i++)
            n += snprintf(buf + n, cap - n, "%lu\t%s\n", (unsigned long)g_pt[i].secs, g_pt[i].path);
        if (n >= cap) n = cap - 1;
        char q[300];
        path_in_dir(q, sizeof(q), "playtime.txt");
        if (file_write_all(q, buf, n) >= 0) {
            /* the last sessions stay readable in playtime.last */
            path_in_dir(q, sizeof(q), "playtime.last");
            file_write_all(q, pending, size);
            sceIoRemove(p);
        }
        xfree(buf);
    }
    xfree(pending);
}

static void playtime_apply(void)
{
    for (int i = 0; i < g_games.count; i++) g_games.items[i].playtime = 0;
    for (int k = 0; k < g_pt_count; k++)
        for (int i = 0; i < g_games.count; i++)
            if (!strcmp(g_games.items[i].path, g_pt[k].path)) { g_games.items[i].playtime = g_pt[k].secs; break; }
}

void playing_request(const Game *g)
{
    char p[300];
    path_in_dir(p, sizeof(p), "playing.txt");
    if (!g) { sceIoRemove(p); return; }
    file_write_all(p, g->path, strlen(g->path));
}

void meta_apply(void)
{
    titles_apply();
    playtime_apply();
    if (!g_meta_read) meta_preload();
    if (!g_meta_txt) return;
    char *txt = xmalloc(strlen(g_meta_txt) + 1);
    if (!txt) return;
    strcpy(txt, g_meta_txt);
    char *save = NULL;
    for (char *l = strtok_r(txt, "\r\n", &save); l; l = strtok_r(NULL, "\r\n", &save)) {
        char *t1 = strchr(l, '\t');
        if (!t1) continue;
        char *t2 = strchr(t1 + 1, '\t');
        if (!t2) continue;
        *t1 = 0; *t2 = 0;
        const char *path = t2 + 1;
        for (int i = 0; i < g_games.count; i++) {
            Game *g = &g_games.items[i];
            if (strcmp(g->path, path) == 0) {
                int f = atoi(l);
                g->favorite = f & 1;
                g->hidden = (f >> 1) & 1;
                g->cpu = (f >> 2) & 3;
                g->last_played = strtoul(t1 + 1, NULL, 10);
                break;
            }
        }
    }
    xfree(txt);
}

void meta_save(void)
{
    /* the start-up copy is stale from now on: re-read on the next apply */
    xfree(g_meta_txt);
    g_meta_txt = NULL;
    g_meta_read = 0;
    int cap = g_games.count * 280 + 16;
    char *buf = xmalloc(cap);
    if (!buf) return;
    int n = 0;
    for (int i = 0; i < g_games.count; i++) {
        const Game *g = &g_games.items[i];
        int f = g->favorite | g->hidden << 1 | (g->cpu & 3) << 2;
        if (!f && !g->last_played) continue;
        n += snprintf(buf + n, cap - n, "%d\t%lu\t%s\n", f, (unsigned long)g->last_played, g->path);
        if (n >= cap) { n = cap - 1; break; }
    }
    char p[300];
    path_in_dir(p, sizeof(p), "meta.txt");
    file_write_all(p, buf, n);
    xfree(buf);
}

/* seen.txt: "<unix time>\t<path>" per line, the moment Orbit first listed
 * each game. Only ever appended to: a game whose card is out for a while
 * keeps its date when it comes back. */
int seen_apply(void)
{
    char p[300];
    path_in_dir(p, sizeof(p), "seen.txt");
    int size = 0;
    char *txt = file_read_all(p, &size);
    int first = !txt;
    for (int i = 0; i < g_games.count; i++) g_games.items[i].added = 0;
    if (txt) {
        char *copy = xmalloc(size + 1);
        if (copy) {
            memcpy(copy, txt, size);
            copy[size] = 0;
            char *save = NULL;
            for (char *l = strtok_r(copy, "\r\n", &save); l; l = strtok_r(NULL, "\r\n", &save)) {
                char *t = strchr(l, '\t');
                if (!t) continue;
                *t = 0;
                for (int i = 0; i < g_games.count; i++) {
                    Game *g = &g_games.items[i];
                    if (!g->added && strcmp(g->path, t + 1) == 0) { g->added = strtoul(l, NULL, 10); break; }
                }
            }
            xfree(copy);
        }
    }

    u32 now = (u32)time(NULL);
    if (now < 2) now = 2;
    int fresh = 0, extra = 0;
    for (int i = 0; i < g_games.count; i++)
        if (!g_games.items[i].added && !g_games.items[i].deleted) extra += strlen(g_games.items[i].path) + 14;
    if (!extra) { xfree(txt); return 0; }
    char *buf = xmalloc(size + extra + 1);
    if (!buf) { xfree(txt); return 0; }
    int n = 0;
    if (txt) { memcpy(buf, txt, size); n = size; }
    if (n && buf[n - 1] != '\n') buf[n++] = '\n';
    for (int i = 0; i < g_games.count; i++) {
        Game *g = &g_games.items[i];
        if (g->added || g->deleted) continue;
        g->added = first ? 1 : now;   /* first run: the library was already there */
        if (!first) fresh++;
        n += snprintf(buf + n, size + extra + 1 - n, "%lu\t%s\n", (unsigned long)g->added, g->path);
    }
    file_write_all(p, buf, n);
    xfree(buf);
    xfree(txt);
    return fresh;
}

void cpu_request(int cpu)
{
    static const int mhz[CPU_COUNT] = { 0, 222, 266, 333 };
    char p[300], b[8];
    path_in_dir(p, sizeof(p), "cpu.txt");
    if (cpu <= CPU_AUTO || cpu >= CPU_COUNT) { sceIoRemove(p); return; }
    file_write_all(p, b, snprintf(b, sizeof(b), "%d", mhz[cpu]));
}

void lang_apply(void)
{
    if (g_cfg.lang == 1) { g_lang_en = 0; return; }
    if (g_cfg.lang == 2) { g_lang_en = 1; return; }
    int l = PSP_SYSTEMPARAM_LANGUAGE_SPANISH;
    sceUtilityGetSystemParamInt(PSP_SYSTEMPARAM_ID_INT_LANGUAGE, &l);
    g_lang_en = l != PSP_SYSTEMPARAM_LANGUAGE_SPANISH;
}
