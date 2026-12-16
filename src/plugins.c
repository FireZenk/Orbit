#include "plugins.h"
#include "config.h"
#include "util.h"

#include <pspiofilemgr.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *const k_dirs[] = { "ef0:/seplugins", "ms0:/seplugins" };
#define N_DIRS 2

static const char *list_name(const Game *g) { return g->type == GAME_PS1 ? "pops.txt" : "game.txt"; }

static void orbit_file(char *out, int cap, const char *name) { snprintf(out, cap, "%s/%s", config_dir(), name); }

/* One CFW line: "path 1". Points path/state into the (modified) line;
 * returns 0 for comments, blank lines and anything without a 0/1 state. */
static int parse_line(char *line, char **path, char **state)
{
    while (*line == ' ' || *line == '\t') line++;
    if (!*line || *line == '#') return 0;
    char *end = line + strlen(line);
    while (end > line && (end[-1] == ' ' || end[-1] == '\t')) end--;
    if (end - line < 3 || (end[-1] != '0' && end[-1] != '1') || (end[-2] != ' ' && end[-2] != '\t')) return 0;
    *state = end - 1;
    char *p = end - 2;
    while (p > line && (p[-1] == ' ' || p[-1] == '\t')) p--;
    *p = 0;
    *path = line;
    return 1;
}

static int is_orbit(const char *path) { return strstr(path, "orbitboot") != NULL; }

static void plugin_name(const char *path, char *out, int cap)
{
    const char *b = strrchr(path, '/');
    str_copy(out, b ? b + 1 : path, cap);
    char *dot = strrchr(out, '.');
    if (dot && dot != out) *dot = 0;
}

/* per-game states: plugins.txt, "<game path>\t<plugin path>\t<0|1>" */
static int override_for(const char *txt, const Game *g, const char *plugin, int *on)
{
    if (!txt) return 0;
    size_t gl = strlen(g->path), pl = strlen(plugin);
    for (const char *l = txt; *l;) {
        const char *e = strchr(l, '\n');
        if (!e) e = l + strlen(l);
        if ((size_t)(e - l) > gl + pl + 2 && !strncmp(l, g->path, gl) && l[gl] == '\t' &&
            !strncmp(l + gl + 1, plugin, pl) && l[gl + 1 + pl] == '\t') {
            *on = l[gl + pl + 2] == '1';
            return 1;
        }
        l = *e ? e + 1 : e;
    }
    return 0;
}

int plugins_for_game(const Game *g, Plugin *out, int max)
{
    char op[300];
    orbit_file(op, sizeof(op), "plugins.txt");
    char *ov = file_read_all(op, NULL);
    int n = 0;
    for (int d = 0; d < N_DIRS && n < max; d++) {
        char fp[64];
        snprintf(fp, sizeof(fp), "%s/%s", k_dirs[d], list_name(g));
        char *txt = file_read_all(fp, NULL);
        if (!txt) continue;
        char *save = NULL;
        for (char *l = strtok_r(txt, "\r\n", &save); l && n < max; l = strtok_r(NULL, "\r\n", &save)) {
            char *path, *state;
            if (!parse_line(l, &path, &state) || is_orbit(path)) continue;
            int dup = 0;
            for (int i = 0; i < n; i++) dup |= !strcmp(out[i].path, path);
            if (dup) continue;
            Plugin *p = &out[n];
            str_copy(p->path, path, sizeof(p->path));
            plugin_name(path, p->name, sizeof(p->name));
            p->global = *state == '1';
            int on;
            p->on = override_for(ov, g, path, &on) ? on : p->global;
            n++;
        }
        xfree(txt);
    }
    xfree(ov);
    return n;
}

void plugins_set(const Game *g, const char *plugin_path, int on)
{
    Plugin list[PLUGINS_MAX];
    int n = plugins_for_game(g, list, PLUGINS_MAX);
    int global = -1;
    for (int i = 0; i < n; i++)
        if (!strcmp(list[i].path, plugin_path)) global = list[i].global;
    if (global < 0) return;

    char op[300];
    orbit_file(op, sizeof(op), "plugins.txt");
    int size = 0;
    char *old = file_read_all(op, &size);
    int cap = size + 512, len = 0;
    char *buf = xmalloc(cap);
    if (!buf) { xfree(old); return; }
    size_t gl = strlen(g->path), pl = strlen(plugin_path);
    for (const char *l = old ? old : ""; *l;) {   /* every line but this pair */
        const char *e = strchr(l, '\n');
        if (!e) e = l + strlen(l);
        int same = (size_t)(e - l) > gl + pl + 2 && !strncmp(l, g->path, gl) && l[gl] == '\t' &&
                   !strncmp(l + gl + 1, plugin_path, pl) && l[gl + 1 + pl] == '\t';
        if (!same && e > l && len + (e - l) + 1 < cap) {
            memcpy(buf + len, l, e - l);
            len += e - l;
            buf[len++] = '\n';
        }
        l = *e ? e + 1 : e;
    }
    if (on != global && len + (int)(gl + pl) + 4 < cap)
        len += snprintf(buf + len, cap - len, "%s\t%s\t%d\n", g->path, plugin_path, on ? 1 : 0);
    if (len) file_write_all(op, buf, len);
    else sceIoRemove(op);
    xfree(buf);
    xfree(old);
}

void plugins_prepare_launch(const Game *g)
{
    char op[300];
    orbit_file(op, sizeof(op), "plugins.txt");
    char *ov = file_read_all(op, NULL);
    if (!ov) return;   /* no game has its own states */

    char rp[300];
    orbit_file(rp, sizeof(rp), "plugins_restore.txt");
    char restore[400] = "";
    int rn = 0;
    for (int d = 0; d < N_DIRS; d++) {
        char fp[64];
        snprintf(fp, sizeof(fp), "%s/%s", k_dirs[d], list_name(g));
        int size = 0;
        char *orig = file_read_all(fp, &size);
        if (!orig) continue;
        char *mod = xmalloc(size + 1);
        if (!mod) { xfree(orig); continue; }
        memcpy(mod, orig, size + 1);
        int changed = 0;
        /* walk the lines of the copy, flipping states in place */
        for (char *l = mod; *l;) {
            char *e = l + strcspn(l, "\r\n");
            char keep = *e;
            *e = 0;
            char tmp[256];
            str_copy(tmp, l, sizeof(tmp));
            char *path, *state;
            int on;
            if (e - l < (int)sizeof(tmp) && parse_line(tmp, &path, &state) && !is_orbit(path) && override_for(ov, g, path, &on) &&
                (*state == '1') != on) {
                l[state - tmp] = on ? '1' : '0';   /* same offset in the original line */
                changed = 1;
            }
            *e = keep;
            l = e;
            while (*l == '\r' || *l == '\n') l++;
        }
        if (changed) {
            char bp[300];
            snprintf(bp, sizeof(bp), "%s/plugbak%d.txt", config_dir(), d);
            if (file_write_all(bp, orig, size) == 0 && file_write_all(fp, mod, size) == 0)
                rn += snprintf(restore + rn, sizeof(restore) - rn, "%s\t%s\n", fp, bp);
        }
        xfree(mod);
        xfree(orig);
    }
    if (rn) file_write_all(rp, restore, rn);
    xfree(ov);
}

void plugins_restore(void)
{
    char rp[300];
    orbit_file(rp, sizeof(rp), "plugins_restore.txt");
    char *txt = file_read_all(rp, NULL);
    if (!txt) return;
    char *save = NULL;
    for (char *l = strtok_r(txt, "\r\n", &save); l; l = strtok_r(NULL, "\r\n", &save)) {
        char *t = strchr(l, '\t');
        if (!t) continue;
        *t = 0;
        int size = 0;
        char *bak = file_read_all(t + 1, &size);
        if (bak && file_write_all(l, bak, size) == 0) sceIoRemove(t + 1);
        xfree(bak);
    }
    xfree(txt);
    sceIoRemove(rp);
}
