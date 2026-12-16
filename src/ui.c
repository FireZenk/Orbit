#include "ui.h"
#include "config.h"
#include "games.h"
#include "gfx.h"
#include "launch.h"
#include "loader.h"
#include "clockface.h"
#include "audio.h"
#include "osk.h"
#include "plugins.h"
#include "slide.h"
#include "usb.h"
#include "util.h"

#include <pspctrl.h>
#include <pspdisplay.h>
#include <pspkernel.h>
#include <psppower.h>
#include <psprtc.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

/* ------------------------------------------------------------------ layout */

#define ICON_W 144.f
#define ICON_H 80.f
#define CAR_Y 118.f          /* carousel centre line */
#define CAR_STEP 92.f        /* distance between neighbours */
#define CAR_GAP 50.f         /* extra breathing room around the focus */
#define SCALE_FOCUS 1.22f
#define SCALE_SIDE 0.70f

#define WHITE RGBA(255, 255, 255, 255)
#define SHADOW RGBA(0, 0, 0, 150)

/* Tab numbers are saved in orbit.cfg, so they never move: new tabs go at the
 * end and cat_order() says where they show. The search tab only shows while
 * there is a search; console tabs (GB, GBA, then CAT_SYS_MORE + the rest of
 * systems.h's TAB_*) only while they have games. */
enum { CAT_RECENT, CAT_ALL, CAT_PSP, CAT_PS1, CAT_GB, CAT_GBA, CAT_HOMEBREW, CAT_FAVORITES, CAT_SEARCH, CAT_SYS_MORE,
       CAT_COUNT = CAT_SYS_MORE + SYS_TAB_COUNT - 2 };
static const char *k_cat_es[CAT_COUNT] = { "Continuar", "Todos", "PSP", "PS1", "GB", "GBA", "Homebrew", "Favoritos", "" };
static const char *k_cat_en[CAT_COUNT] = { "Continue", "All", "PSP", "PS1", "GB", "GBA", "Homebrew", "Favorites", "" };
static const char *cat_name(int i);
#define CAT_NAME(i) cat_name(i)
#define NEW_FOR (3 * 86400)       /* a game counts as new this long after it shows up */
static const char *k_clock_es[4] = { "Trazos", "Analógico", "Flip", "Minimal" };
static const char *k_clock_en[4] = { "Strokes", "Analog", "Flip", "Minimal" };
#define CLOCK_NAME(i) TR(k_clock_es[i], k_clock_en[i])
#define RECENT_MAX 8
#ifdef ORBIT_DEMO_SLIDE
#define SCREEN_OFF_AFTER 12.f     /* seconds closed before the backlight goes off */
#else
#define SCREEN_OFF_AFTER 120.f
#endif
static const char *k_bg_es[3] = { "Dinámico", "Ambiente", "Minimal" };
static const char *k_bg_en[3] = { "Dynamic", "Ambient", "Minimal" };
#define BG_NAME(i) TR(k_bg_es[i], k_bg_en[i])
#define SORT_NAME(i) ((i) == 1 ? TR("Recientes", "Recent") : (i) == 2 ? TR("Añadidos", "Added") : "A-Z")

/* ------------------------------------------------------------------- state */

typedef struct {
    int      game;
    Texture *art, *amb;
    u32      accent;
    float    alpha;
} BgLayer;

typedef struct { float x, y, r, speed, phase, tw; } Particle;

typedef struct { float held, next; } Repeat;

static struct {
    int  *order;
    int   count;
    int   sel;
    float scroll;
    float par, par_last;   /* parallax pan of the background (px) */
    float settle;          /* seconds since the focus last moved */
    int   art_requested;

    BgLayer cur, prev;
    float acc_r, acc_g, acc_b;

    float time;
    float intro;           /* 0..1 fade-in after scan */
    float title_t;         /* 0..1 title transition */
    int   title_game;
    char  title_fit[256];
    float title_full_w;    /* untruncated width, for the scrolling long titles */

    float tab_x, tab_w, tab_scroll;
    int   cat_n[CAT_COUNT]; /* games per console tab; empty ones are hidden */
    float letter_t;        /* letter-jump overlay timer */
    char  letter[4];

    char  toast[96];
    float toast_t;

    char  query[64];       /* search (SELECT); its tab shows while not empty */
    char  query_fold[64];
    u32   now;             /* unix time, for the "new" badges */
    int   usb_rescan;      /* the next list change comes from a USB session */

    int   launching;
    float launch_t;

    Particle parts[28];
    Repeat rep_l, rep_r, rep_u, rep_d;
    u32 prev_buttons;
    float evict_t;

    int   closed;          /* PSP Go slider closed */
    float sleep;           /* 0 = launcher, 1 = closed-slider clock */
    int   cpu_mhz;
    float idle;            /* seconds closed without touching L/R */
    float off_fade;        /* 0..1 fade to black before the backlight goes off */
    int   screen_off;
    float style_t;         /* clock style name pill */
    int   was_online;
    float plug_t;          /* "charger connected" ripple */
    float night_t;         /* 0..1 night mode of the closed-slider clock */
    float burn_x, burn_y;  /* clock screen drift against burn-in */

    int   menu_open;       /* START menu */
    float menu_t;
    int   menu_sel;
    int   menu_dirty;      /* the list must be rebuilt when it closes */
    int   menu_page;       /* 0 options, 1 the game's plugins */
    float menu_scroll;
    int   plug_sel;
    int   confirm;         /* "delete this game?" */
    float confirm_t;

    int   usb;             /* USB mode: 1 waiting for the loader to let go, 2 connected */
    float usb_t, usb_wait, usb_tick;

    int   detail_open;
    float detail_t;
    int   detail_game;
    int   detail_ready;
    DetailResult det;
#ifdef ORBIT_DEMO_SLIDE
    int   demo_closed;
#endif
} S;

static const char *k_days_es[7] = { "Domingo", "Lunes", "Martes", "Miércoles", "Jueves", "Viernes", "Sábado" };
static const char *k_days_en[7] = { "Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday" };
static const char *k_months_es[12] = { "enero", "febrero", "marzo", "abril", "mayo", "junio", "julio",
                                       "agosto", "septiembre", "octubre", "noviembre", "diciembre" };
static const char *k_months_en[12] = { "January", "February", "March", "April", "May", "June", "July",
                                       "August", "September", "October", "November", "December" };

static const int *ord(void) { return S.order; }
static Game *focused(void) { return S.count ? &g_games.items[S.order[S.sel]] : NULL; }

static float frand(void) { return (float)rand() / (float)RAND_MAX; }

static void toast(const char *msg)
{
    str_copy(S.toast, msg, sizeof(S.toast));
    S.toast_t = 2.6f;
}

/* "hace 3 días" style age for a number of seconds. */
static void rel_time(s64 secs, char *out, int cap)
{
    if (secs < 0) secs = 0;
    s64 m = secs / 60, h = m / 60, d = (h + 6) / 24;
    if (m < 1) snprintf(out, cap, "%s", TR("hace un momento", "just now"));
    else if (h < 1) snprintf(out, cap, TR("hace %d min", "%d min ago"), (int)m);
    else if (h < 18) snprintf(out, cap, TR("hace %d h", "%d h ago"), (int)h);
    else if (d < 2) snprintf(out, cap, "%s", TR("ayer", "yesterday"));
    else if (d < 14) snprintf(out, cap, TR("hace %d días", "%d days ago"), (int)d);
    else if (d < 60) snprintf(out, cap, TR("hace %d semanas", "%d weeks ago"), (int)(d / 7));
    else snprintf(out, cap, TR("hace %d meses", "%d months ago"), (int)(d / 30));
}

static void played_ago(const Game *g, char *out, int cap)
{
    if (!g->last_played) { snprintf(out, cap, "%s", TR("Nunca desde Orbit", "Never from Orbit")); return; }
    rel_time((s64)time(NULL) - (s64)g->last_played, out, cap);
}

/* "12 h 30 min" style total for the seconds a game has been played. */
static void play_time(const Game *g, char *out, int cap)
{
    u32 m = g->playtime / 60, h = m / 60;
    if (!g->playtime) snprintf(out, cap, "%s", TR("Sin registrar", "Not tracked yet"));
    else if (!m) snprintf(out, cap, "%s", TR("Menos de 1 min", "Under 1 min"));
    else if (!h) snprintf(out, cap, "%lu min", (unsigned long)m);
    else if (m % 60) snprintf(out, cap, "%lu h %lu min", (unsigned long)h, (unsigned long)(m % 60));
    else snprintf(out, cap, "%lu h", (unsigned long)h);
}

static u64 local_tick_now(void)
{
    ScePspDateTime now;
    u64 t = 0;
    if (sceRtcGetCurrentClockLocalTime(&now) >= 0) sceRtcGetTick(&now, &t);
    return t;
}

/* ------------------------------------------------------------- view model */

static char title_letter(const Game *g)
{
    for (const char *p = g->title; *p; p++) {
        unsigned char c = (unsigned char)*p;
        if (c >= 'a' && c <= 'z') return (char)(c - 32);
        if (c >= 'A' && c <= 'Z') return (char)c;
        if (c >= '0' && c <= '9') return '#';
        if (c >= 0x80) return '#';
    }
    return '#';
}

/* Lower-case letters and digits only, accents dropped ("Pokémon: Edición"
 * -> "pokemonedicion"), so a search ignores case, accents, spaces and
 * punctuation. */
static void fold(const char *s, char *out, int cap)
{
    static const char k_latin[] = "aaaaaaaceeeeiiiidnooooo ouuuuyts";   /* U+00C0..U+00DF, and +0x20 */
    int n = 0;
    for (const unsigned char *p = (const unsigned char *)s; *p && n < cap - 1; p++) {
        unsigned c = *p;
        if (c >= 'A' && c <= 'Z') c += 32;
        if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) { out[n++] = (char)c; continue; }
        if ((c == 0xC3) && p[1] >= 0x80 && p[1] <= 0xBF) {   /* U+00C0..U+00FF */
            char m = k_latin[(p[1] - 0x80) & 31];
            if (m != ' ') out[n++] = m;
            p++;
        }
    }
    out[n] = 0;
}

static int matches_query(const Game *g)
{
    if (!S.query_fold[0]) return 0;
    char t[128];
    fold(g->title, t, sizeof(t));
    if (strstr(t, S.query_fold)) return 1;
    if (g->orig_title[0]) {   /* renamed: the original name still finds it */
        fold(g->orig_title, t, sizeof(t));
        if (strstr(t, S.query_fold)) return 1;
    }
    fold(g->disc_id, t, sizeof(t));
    return strstr(t, S.query_fold) != NULL;
}

/* Copied to Orbit in the last few days and never started from it. */
static int is_new(const Game *g)
{
    return g->added > 1 && !g->last_played && S.now >= g->added && S.now - g->added < NEW_FOR;
}

/* Console tab (TAB_*) of a category, or -1. */
static int cat_tab(int c)
{
    if (c == CAT_GB) return TAB_GB;
    if (c == CAT_GBA) return TAB_GBA;
    return c >= CAT_SYS_MORE && c < CAT_COUNT ? c - CAT_SYS_MORE + 2 : -1;
}

static int tab_cat(int t)
{
    return t == TAB_GB ? CAT_GB : t == TAB_GBA ? CAT_GBA : CAT_SYS_MORE + t - 2;
}

/* The k-th tab from the left: Continuar, Todos, PSP, PS1, consoles, Homebrew,
 * Favoritos, search. */
static int cat_order(int k)
{
    static const int head[] = { CAT_RECENT, CAT_ALL, CAT_PSP, CAT_PS1 };
    static const int tail[] = { CAT_HOMEBREW, CAT_FAVORITES, CAT_SEARCH };
    if (k < 4) return head[k];
    if (k < 4 + SYS_TAB_COUNT) return tab_cat(k - 4);
    return tail[k - 4 - SYS_TAB_COUNT];
}

static const char *cat_name(int i)
{
    static char buf[80];
    if (cat_tab(i) >= 0) return g_sys_tab_names[cat_tab(i)];
    if (i != CAT_SEARCH) return TR(k_cat_es[i], k_cat_en[i]);
    char q[40];
    text_fit(FONT_BOLD, 0.56f, 110.f, S.query, q, sizeof(q));
    snprintf(buf, sizeof(buf), "\xC2\xAB%s\xC2\xBB", q);
    return buf;
}

static int cmp_games(const void *a, const void *b)
{
    const Game *ga = &g_games.items[*(const int *)a];
    const Game *gb = &g_games.items[*(const int *)b];
    if ((g_cfg.sort_mode == 1 || g_cfg.category == CAT_RECENT) && ga->last_played != gb->last_played)
        return ga->last_played > gb->last_played ? -1 : 1;
    if (g_cfg.sort_mode == 2 && g_cfg.category != CAT_RECENT && ga->added != gb->added)
        return ga->added > gb->added ? -1 : 1;
    int r = strcasecmp(ga->title, gb->title);
    return r ? r : strcmp(ga->path, gb->path);
}

static int in_category(const Game *g, int cat)
{
    if (g->deleted || (g->hidden && !g_cfg.show_hidden)) return 0;
    switch (cat) {
    case CAT_PSP:       return g->type == GAME_ISO || g->type == GAME_PSN;
    case CAT_PS1:       return g->type == GAME_PS1;
    case CAT_HOMEBREW:  return g->type == GAME_HOMEBREW;
    case CAT_FAVORITES: return g->favorite;
    case CAT_RECENT:    return g->last_played != 0;
    case CAT_SEARCH:    return matches_query(g);
    case CAT_ALL:       return 1;
    default:            return game_is_rom(g->type) && g_systems[game_system(g->type)].tab == cat_tab(cat);
    }
}

/* Continuar, Todos and Favoritos always show; console tabs only with games;
 * the search tab while there is a search. */
static int cat_visible(int cat)
{
    if (cat == CAT_RECENT || cat == CAT_ALL || cat == CAT_FAVORITES) return 1;
    if (cat == CAT_SEARCH) return S.query[0] != 0;
    return S.cat_n[cat] > 0;
}

static void count_categories(void)
{
    memset(S.cat_n, 0, sizeof(S.cat_n));
    for (int i = 0; i < g_games.count; i++)
        for (int c = CAT_PSP; c < CAT_COUNT; c++)
            if (c != CAT_FAVORITES && c != CAT_SEARCH && in_category(&g_games.items[i], c)) S.cat_n[c]++;
}

/* Rebuild the filtered/sorted list, keeping keep_game focused if present. */
static void view_build(int keep_game)
{
    if (!S.order) S.order = xmalloc((g_games.count + 1) * sizeof(int));
    if (!S.order) return;
    count_categories();
    if (g_cfg.category < 0 || g_cfg.category >= CAT_COUNT || !cat_visible(g_cfg.category)) g_cfg.category = CAT_ALL;
    S.count = 0;
    for (int i = 0; i < g_games.count; i++)
        if (in_category(&g_games.items[i], g_cfg.category)) S.order[S.count++] = i;
    qsort(S.order, S.count, sizeof(int), cmp_games);
    if (g_cfg.category == CAT_RECENT && S.count > RECENT_MAX) S.count = RECENT_MAX;

    int pos = -1;
    for (int i = 0; i < S.count && keep_game >= 0; i++)
        if (S.order[i] == keep_game) { pos = i; break; }
    if (pos < 0) pos = S.sel < S.count ? S.sel : S.count - 1;
    if (pos < 0) pos = 0;
    S.sel = pos;
    S.scroll = (float)pos;
    S.par_last = S.scroll;
    S.settle = 0;
    S.title_game = -1;
}

/* --------------------------------------------------------------- drawing */

static u32 accent(float a)
{
    return RGBA((int)S.acc_r, (int)S.acc_g, (int)S.acc_b, (int)(clampf(a, 0, 1) * 255));
}

static void draw_star(float cx, float cy, float r, u32 c)
{
    float px[10], py[10];
    for (int i = 0; i < 10; i++) {
        float ang = -1.5707963f + i * 0.6283185f;
        float rr = (i & 1) ? r * 0.45f : r;
        px[i] = cx + cosf(ang) * rr;
        py[i] = cy + sinf(ang) * rr;
    }
    for (int i = 0; i < 10; i++) {
        int j = (i + 1) % 10;
        draw_triangle(cx, cy, px[i], py[i], px[j], py[j], c);
    }
}

enum { BTN_CROSS, BTN_TRIANGLE, BTN_SQUARE, BTN_CIRCLE };

static void draw_button(int kind, float cx, float cy, float a)
{
    draw_circle(cx, cy, 7.5f, RGBA(255, 255, 255, (int)(46 * a)));
    switch (kind) {
    case BTN_CROSS: {
        u32 c = col_alpha(RGBA(140, 180, 255, 255), a);
        draw_line(cx - 3, cy - 3, cx + 3, cy + 3, 1.6f, c);
        draw_line(cx - 3, cy + 3, cx + 3, cy - 3, 1.6f, c);
        break;
    }
    case BTN_TRIANGLE: {
        u32 c = col_alpha(RGBA(110, 220, 170, 255), a);
        draw_line(cx, cy - 3.8f, cx + 3.6f, cy + 2.6f, 1.4f, c);
        draw_line(cx + 3.6f, cy + 2.6f, cx - 3.6f, cy + 2.6f, 1.4f, c);
        draw_line(cx - 3.6f, cy + 2.6f, cx, cy - 3.8f, 1.4f, c);
        break;
    }
    case BTN_CIRCLE: {
        u32 c = col_alpha(RGBA(255, 120, 120, 255), a);
        const int N = 14;
        for (int i = 0; i < N; i++) {
            float a0 = i * 6.2831853f / N, a1 = (i + 1) * 6.2831853f / N;
            draw_line(cx + cosf(a0) * 3.6f, cy + sinf(a0) * 3.6f, cx + cosf(a1) * 3.6f, cy + sinf(a1) * 3.6f, 1.4f, c);
        }
        break;
    }
    case BTN_SQUARE: {
        u32 c = col_alpha(RGBA(240, 150, 210, 255), a);
        draw_line(cx - 3, cy - 3, cx + 3, cy - 3, 1.4f, c);
        draw_line(cx + 3, cy - 3.6f, cx + 3, cy + 3.6f, 1.4f, c);
        draw_line(cx + 3, cy + 3, cx - 3, cy + 3, 1.4f, c);
        draw_line(cx - 3, cy + 3.6f, cx - 3, cy - 3.6f, 1.4f, c);
        break;
    }
    }
}

static float draw_key_pill(const char *label, float x, float cy, float a)
{
    float w = text_width(FONT_BOLD, 0.42f, label) + 10;
    draw_round_rect(x, cy - 6.5f, w, 13, 6.5f, RGBA(255, 255, 255, (int)(46 * a)));
    text_draw(FONT_BOLD, x + w / 2, cy + 3.5f, 0.42f, RGBA(255, 255, 255, (int)(220 * a)), TEXT_CENTER, label);
    return w;
}

static void bg_layer_draw(const BgLayer *L, float a, int with_art)
{
    if (a <= 0.f) return;
    float t = S.time;
    if (L->amb) {
        Texture *tx = L->amb;
        float u1 = tx->w - 0.5f, v1 = tx->h - 0.5f;
        /* primary drifting layer */
        float k = 1.30f, w = SCR_W * k, h = SCR_H * k;
        float x = (SCR_W - w) * 0.5f + sinf(t * 0.13f) * 26.f + S.par * 0.7f;
        float y = (SCR_H - h) * 0.5f + cosf(t * 0.11f) * 16.f;
        u32 c = RGBA(255, 255, 255, (int)(255 * a));
        draw_tex_ex(tx, x, y, w, h, 0.5f, 0.5f, u1, v1, c, c, c, c);
        /* mirrored counter-moving layer: gives the "breathing" aurora feel */
        k = 1.65f; w = SCR_W * k; h = SCR_H * k;
        x = (SCR_W - w) * 0.5f + sinf(t * 0.09f + 2.1f) * -34.f + S.par * 0.45f;
        y = (SCR_H - h) * 0.5f + sinf(t * 0.07f + 0.7f) * 22.f;
        c = RGBA(255, 255, 255, (int)(95 * a));
        draw_tex_ex(tx, x, y, w, h, u1, v1, 0.5f, 0.5f, c, c, c, c);
    }
    if (with_art && L->art) {
        /* slow Ken Burns pan/zoom over the real artwork */
        float k = 1.11f + 0.04f * (0.5f + 0.5f * sinf(t * 0.09f));
        float w = SCR_W * k, h = SCR_H * k;
        float x = (SCR_W - w) * 0.5f + sinf(t * 0.06f) * 9.f + S.par;
        float y = (SCR_H - h) * 0.5f + cosf(t * 0.05f) * 5.f;
        u32 c = RGBA(255, 255, 255, (int)(120 * a));
        draw_tex_ex(L->art, x, y, w, h, 0, 0, (float)L->art->w, (float)L->art->h, c, c, c, c);
    }
}

static void draw_particles(float k)
{
    gfx_blend_additive(1);
    for (int i = 0; i < (int)(sizeof(S.parts) / sizeof(S.parts[0])); i++) {
        Particle *p = &S.parts[i];
        float tw = 0.5f + 0.5f * sinf(S.time * p->tw + p->phase);
        float span = SCR_W + 2 * p->r;
        float x = fmodf(p->x + p->r + S.par * (1.6f + p->r * 0.05f), span);
        if (x < 0) x += span;
        draw_soft_dot(x - p->r, p->y, p->r, accent((0.10f + 0.20f * tw) * k));
    }
    gfx_blend_additive(0);
}

static void draw_background(void)
{
    int mode = g_cfg.bg_mode;
    if (mode == 2) {
        draw_rect_vgrad(0, 0, SCR_W, SCR_H, col_scale(accent(1), 0.22f) | 0xFF000000, RGBA(8, 8, 14, 255));
        draw_soft_dot(SCR_W * 0.5f, -40, 300, accent(0.18f));
    } else {
        bg_layer_draw(&S.prev, 1.f, mode == 0);
        bg_layer_draw(&S.cur, S.cur.alpha, mode == 0);
        if (!S.cur.amb && !S.prev.amb)
            draw_rect_vgrad(0, 0, SCR_W, SCR_H, col_scale(accent(1), 0.25f) | 0xFF000000, RGBA(8, 8, 14, 255));
    }

    /* legibility: global dim, top/bottom gradients and side vignette */
    draw_rect(0, 0, SCR_W, SCR_H, RGBA(0, 0, 0, 60));
    draw_rect_vgrad(0, 0, SCR_W, 70, RGBA(0, 0, 0, 150), RGBA(0, 0, 0, 0));
    draw_rect_vgrad(0, 160, SCR_W, 112, RGBA(0, 0, 0, 0), RGBA(0, 0, 0, 215));
    draw_rect_hgrad(0, 0, 70, SCR_H, RGBA(0, 0, 0, 110), RGBA(0, 0, 0, 0));
    draw_rect_hgrad(SCR_W - 70, 0, 70, SCR_H, RGBA(0, 0, 0, 0), RGBA(0, 0, 0, 110));

    /* floating light particles tinted with the game's colour */
    if (mode != 2) draw_particles(1.f);
}

static void update_particles(float dt)
{
    for (int i = 0; i < (int)(sizeof(S.parts) / sizeof(S.parts[0])); i++) {
        Particle *p = &S.parts[i];
        p->y -= p->speed * dt;
        p->x += sinf(S.time * 0.6f + p->phase) * 7.f * dt;
        if (p->y < -p->r) {
            p->y = SCR_H + p->r;
            p->x = frand() * SCR_W;
        }
    }
}

static void init_particles(void)
{
    for (int i = 0; i < (int)(sizeof(S.parts) / sizeof(S.parts[0])); i++) {
        Particle *p = &S.parts[i];
        p->x = frand() * SCR_W;
        p->y = frand() * SCR_H;
        p->r = 4.f + frand() * 10.f;
        p->speed = 4.f + frand() * 12.f;
        p->phase = frand() * 6.28f;
        p->tw = 0.6f + frand() * 1.6f;
    }
}

/* ROM without box art: a card in the console's colour with its name on it. */
static void draw_rom_card(const Game *g, u32 seed, float x, float y, float w, float h, float a)
{
    u32 base = game_system_color(g);
    u32 vary = RGBA(seed & 255, (seed >> 8) & 255, (seed >> 16) & 255, 255);
    base = col_lerp(base, vary, 0.18f);
    float r = h * 0.12f;
    draw_round_rect(x, y, w, h, r, col_alpha(col_scale(base, 0.42f) | 0xFF000000, 0.95f * a));
    draw_round_rect(x + 1, y + 1, w - 2, h * 0.55f, r, col_alpha(base, 0.45f * a));

    char init[2] = { title_letter(g), 0 };
    text_draw(FONT_BOLD, x + w * 0.78f, y + h * 0.70f, h / 34.f, RGBA(255, 255, 255, (int)(40 * a)), TEXT_CENTER, init);

    const char *label = game_type_label(g);
    float ls = h / 190.f;
    float lw = text_width(FONT_BOLD, ls, label) + h * 0.12f;
    draw_round_rect(x + h * 0.09f, y + h * 0.09f, lw, h * 0.17f, h * 0.085f, RGBA(255, 255, 255, (int)(210 * a)));
    text_draw(FONT_BOLD, x + h * 0.09f + lw / 2, y + h * 0.215f, ls, col_alpha(col_scale(base, 0.5f) | 0xFF000000, a),
              TEXT_CENTER, label);

    char fit[128];
    float ts = h / 150.f;
    text_fit(FONT_BOLD, ts, w - h * 0.18f, g->title, fit, sizeof(fit));
    text_draw(FONT_BOLD, x + h * 0.09f, y + h * 0.86f, ts, RGBA(255, 255, 255, (int)(235 * a)), TEXT_LEFT, fit);
}

/* Placeholder card for games without ICON0 (or still loading). */
static void draw_card(const Game *g, float x, float y, float w, float h, float a, int loading)
{
    u32 seed = 2166136261u;
    for (const char *p = g->title; *p; p++) seed = (seed ^ (u8)*p) * 16777619u;
    if (!loading && game_is_rom(g->type)) { draw_rom_card(g, seed, x, y, w, h, a); return; }
    u32 c1 = RGBA(40 + (seed & 63), 40 + ((seed >> 6) & 63), 70 + ((seed >> 12) & 90), (int)(235 * a));
    u32 c2 = col_scale(c1, 0.45f);
    float r = h * 0.12f;
    if (loading) {
        float pulse = 0.55f + 0.25f * sinf(S.time * 4.f);
        draw_round_rect(x, y, w, h, r, RGBA(255, 255, 255, (int)(40 * pulse * a)));
        return;
    }
    draw_round_rect(x, y, w, h, r, c2);
    draw_round_rect(x + 1, y + 1, w - 2, h * 0.55f, r, col_alpha(c1, 0.55f * a));
    char init[2] = { title_letter(g), 0 };
    text_draw(FONT_BOLD, x + w / 2, y + h * 0.62f, h / 48.f, RGBA(255, 255, 255, (int)(220 * a)), TEXT_CENTER, init);
}

typedef struct { int pos; float d; } Vis;

static void draw_item(int pos, float d, float fade)
{
    Game *g = &g_games.items[S.order[pos]];
    float ad = absf(d);
    float focus = clampf(1.f - ad, 0.f, 1.f);
    float sc = lerpf(SCALE_SIDE, SCALE_FOCUS, focus);

    if (S.launching && pos == S.sel) sc += ease_out_cubic(S.launch_t / 0.45f) * 0.30f;

    float cx = SCR_W * 0.5f + d * CAR_STEP + clampf(d, -1.f, 1.f) * CAR_GAP;
    cx += (1.f - ease_out_cubic(S.intro)) * 70.f;
    float w = ICON_W * sc, h = ICON_H * sc;
    float x = cx - w * 0.5f, y = CAR_Y - h * 0.5f;

    float a = (1.f - clampf((ad - 1.5f) / 3.0f, 0.f, 0.9f)) * fade;
    if (S.launching && pos != S.sel) a *= 1.f - clampf(S.launch_t / 0.3f, 0, 1);
    if (a <= 0.01f) return;
    float bright = lerpf(0.62f, 1.f, focus);
    u32 tint = RGBA((int)(255 * bright), (int)(255 * bright), (int)(255 * bright), (int)(255 * a));

    /* drop shadow */
    draw_glow(x + 2, y + 7, w - 4, h - 4, 10.f + 6.f * focus, RGBA(0, 0, 0, (int)(150 * a)));

    /* focus glow + ring */
    if (focus > 0.01f) {
        float pulse = 0.5f + 0.5f * sinf(S.time * 2.6f);
        gfx_blend_additive(1);
        draw_glow(x, y, w, h, 18.f, accent((0.30f + 0.18f * pulse) * focus * a));
        gfx_blend_additive(0);
    }

    int ready = g->icon_state == ICON_READY && g->icon;
    if (ready) {
        Texture *t = g->icon;
        float iw = (float)t->w, ih = (float)t->h;
        float aspect = iw / ih;
        if (aspect > 1.5f) {
            draw_tex(t, x, y, w, h, tint);
            /* reflection */
            u32 rt = RGBA(255, 255, 255, (int)(52 * a * bright)), rb = RGBA(255, 255, 255, 0);
            draw_tex_ex(t, x, y + h + 3, w, h * 0.42f, 0, ih, iw, ih * 0.58f, rt, rt, rb, rb);
        } else {
            /* square PS1 icons: framed on a card that takes the game's colour */
            draw_round_rect(x, y, w, h, h * 0.12f, col_alpha(col_scale(g->icon_accent, 0.35f), 0.92f * a));
            float s = h * 0.86f / ih;
            float dw = iw * s, dh = ih * s;
            draw_tex(t, cx - dw / 2, CAR_Y - dh / 2, dw, dh, tint);
        }
    } else {
        draw_card(g, x, y, w, h, a * bright, g->icon_state != ICON_MISSING);
    }

    if (focus > 0.01f) {
        float rr = h * 0.12f + 4;
        draw_ring(x - 4, y - 4, w + 8, h + 8, rr, 0, RGBA(255, 255, 255, (int)(235 * focus * a)));
    }
    if (g->favorite)
        draw_star(x + w - 9, y + 9, 5.5f * sc, RGBA(255, 214, 90, (int)(255 * a)));
    if (is_new(g)) {   /* just copied over: easy to spot in a long list */
        const char *nl = TR("NUEVO", "NEW");
        float ts = 0.36f * sc, pw = text_width(FONT_BOLD, ts, nl) + 8 * sc, ph = 11 * sc;
        draw_round_rect(x + 5 * sc, y + 5 * sc, pw, ph, ph / 2, accent(0.95f * a));
        text_draw(FONT_BOLD, x + 5 * sc + pw / 2, y + 5 * sc + ph * 0.78f, ts, RGBA(10, 10, 18, (int)(255 * a)),
                  TEXT_CENTER, nl);
    }
}

static void draw_carousel(void)
{
    if (!S.count) {
        float a = ease_out_cubic(S.intro);
        const char *msg = g_cfg.category == CAT_FAVORITES ? TR("Pulsa triángulo en un juego para marcarlo favorito",
                                                               "Press triangle on a game to make it a favorite")
                        : g_cfg.category == CAT_RECENT    ? TR("Los juegos que lances desde Orbit aparecerán aquí",
                                                               "Games you start from Orbit show up here")
                        : g_cfg.category == CAT_SEARCH    ? TR("SELECT para buscar otra cosa  \xC2\xB7  L / R para salir",
                                                               "SELECT to search again  \xC2\xB7  L / R to leave")
                                                          : TR("No hay juegos en esta categoría", "No games in this category");
        const char *head = !g_games.count ? TR("No se encontraron juegos", "No games found")
                         : g_cfg.category == CAT_SEARCH ? TR("Ningún juego coincide", "No game matches")
                                                        : TR("Nada por aquí", "Nothing here");
        text_draw_shadow(FONT_BOLD, SCR_W / 2, CAR_Y, 0.8f, RGBA(255, 255, 255, (int)(230 * a)), SHADOW, TEXT_CENTER, head);
        text_draw_shadow(FONT_REGULAR, SCR_W / 2, CAR_Y + 20, 0.6f, RGBA(255, 255, 255, (int)(170 * a)), SHADOW,
                         TEXT_CENTER, g_games.count ? msg : TR("Copia ISO/CSO en /ISO, juegos en /PSP/GAME o ROMs en /ROMS",
                                                  "Copy ISO/CSO to /ISO, games to /PSP/GAME or ROMs to /ROMS"));
        return;
    }

    Vis vis[16];
    int n = 0;
    int lo = (int)floorf(S.scroll) - 5, hi = (int)ceilf(S.scroll) + 5;
    for (int p = lo; p <= hi; p++) {
        if (p < 0 || p >= S.count || n >= 16) continue;
        vis[n].pos = p;
        vis[n].d = p - S.scroll;
        n++;
    }
    /* far to near so the focused icon lands on top */
    for (int i = 1; i < n; i++) {
        Vis v = vis[i];
        int j = i - 1;
        while (j >= 0 && absf(vis[j].d) < absf(v.d)) { vis[j + 1] = vis[j]; j--; }
        vis[j + 1] = v;
    }
    float fade = ease_out_cubic(S.intro);
    for (int i = 0; i < n; i++) draw_item(vis[i].pos, vis[i].d, fade);
}

static void draw_info(void)
{
    Game *g = focused();
    if (!g) return;
    float e = ease_out_cubic(S.title_t);
    float a = e * ease_out_cubic(S.intro);
    if (S.launching) a *= 1.f - clampf(S.launch_t / 0.25f, 0, 1);
    float dy = (1.f - e) * 7.f;

    const float title_w = 440.f, title_x = (SCR_W - title_w) / 2;
    if (S.title_game != S.order[S.sel]) {
        S.title_game = S.order[S.sel];
        S.title_full_w = text_width(FONT_BOLD, 0.92f, g->title);
        text_fit(FONT_BOLD, 0.92f, title_w, g->title, S.title_fit, sizeof(S.title_fit));
    }
    u32 tc = RGBA(255, 255, 255, (int)(255 * a));
    float over = S.title_full_w - title_w;
    if (over > 1.f && S.settle > 1.4f && !S.launching) {
        /* too long to fit: once the focus rests, it scrolls to show the end and back */
        const float speed = 28.f, hold = 1.2f;
        float run = over / speed, ph = fmodf(S.settle - 1.4f, 2 * (run + hold)), off;
        if (ph < run) off = ph * speed;
        else if (ph < run + hold) off = over;
        else if (ph < 2 * run + hold) off = over - (ph - run - hold) * speed;
        else off = 0;
        gfx_clip(title_x, 186, title_w, 28);
        text_draw_shadow(FONT_BOLD, title_x - off, 206 + dy, 0.92f, tc, SHADOW, TEXT_LEFT, g->title);
        gfx_clip_reset();
    } else {
        text_draw_shadow(FONT_BOLD, SCR_W / 2, 206 + dy, 0.92f, tc, SHADOW, TEXT_CENTER, S.title_fit);
    }

    /* meta line: [type pill]  storage · disc id */
    char info[96];
    if (g_cfg.category == CAT_RECENT) {
        char ago[32];
        played_ago(g, ago, sizeof(ago));
        snprintf(info, sizeof(info), TR("%s  \xC2\xB7  Jugado %s", "%s  \xC2\xB7  Played %s"), game_store_label(g), ago);
        if (g->playtime >= 60) {
            char pt[32];
            play_time(g, pt, sizeof(pt));
            int n = strlen(info);
            snprintf(info + n, sizeof(info) - n, "  \xC2\xB7  %s", pt);
        }
    } else if (g_cfg.sort_mode == 2 && g->added > 1) {
        char ago[32];
        rel_time((s64)S.now - (s64)g->added, ago, sizeof(ago));
        snprintf(info, sizeof(info), TR("%s  \xC2\xB7  Añadido %s", "%s  \xC2\xB7  Added %s"), game_store_label(g), ago);
    } else if (g->disc_id[0]) snprintf(info, sizeof(info), "%s  \xC2\xB7  %s", game_store_label(g), g->disc_id);
    else snprintf(info, sizeof(info), "%s", game_store_label(g));
    const char *label = game_type_label(g);
    float pill_w = text_width(FONT_BOLD, 0.5f, label) + 14;
    float info_w = text_width(FONT_REGULAR, 0.58f, info);
    float star_w = g->favorite ? 16.f : 0.f;
    float total = star_w + pill_w + 8 + info_w;
    float x = SCR_W / 2 - total / 2;
    float cy = 224 + dy;
    if (g->favorite) { draw_star(x + 6, cy, 6, RGBA(255, 214, 90, (int)(255 * a))); x += star_w; }
    draw_round_rect(x, cy - 7, pill_w, 14, 7, accent(0.92f * a));
    text_draw(FONT_BOLD, x + pill_w / 2, cy + 4, 0.5f, RGBA(10, 10, 18, (int)(255 * a)), TEXT_CENTER, label);
    x += pill_w + 8;
    text_draw_shadow(FONT_REGULAR, x, cy + 4.5f, 0.58f, RGBA(230, 230, 240, (int)(210 * a)), SHADOW, TEXT_LEFT, info);
}

static void draw_battery_icon(float bx, float by, float a, int pct)
{
    draw_round_rect(bx, by, 21, 11, 3, RGBA(255, 255, 255, (int)(200 * a)));
    draw_round_rect(bx + 1.5f, by + 1.5f, 18, 8, 2, RGBA(0, 0, 0, (int)(200 * a)));
    draw_rect(bx + 21, by + 3.5f, 2, 4, RGBA(255, 255, 255, (int)(200 * a)));
    u32 fill = scePowerIsBatteryCharging() ? RGBA(120, 230, 140, 255)
             : pct <= 15 ? RGBA(255, 90, 80, 255) : RGBA(255, 255, 255, 255);
    draw_round_rect(bx + 3, by + 3, 15.f * clampf(pct / 100.f, 0.08f, 1.f), 5, 1.5f, col_alpha(fill, a));
}

/* Tabs live in a strip between the L and R pills that scrolls to keep the
 * current one in view, so any number of consoles or collections fits next
 * to the clock. Tabs near the strip's ends fade out. */
static void draw_top_bar(void)
{
    float a = ease_out_cubic(S.intro);

    /* clock + battery first: the tab strip ends where they start */
    ScePspDateTime now;
    char clock[12] = "--:--";
    if (sceRtcGetCurrentClockLocalTime(&now) >= 0) snprintf(clock, sizeof(clock), "%02d:%02d", now.hour, now.minute);
    text_draw_shadow(FONT_BOLD, SCR_W - 18, 20, 0.6f, RGBA(255, 255, 255, (int)(240 * a)), SHADOW, TEXT_RIGHT, clock);
    float status_x = SCR_W - 18 - text_width(FONT_BOLD, 0.6f, clock);
    int pct = scePowerGetBatteryLifePercent();
    if (pct >= 0) {   /* the XMB only shows the icon: the number too */
        status_x -= 30;
        draw_battery_icon(status_x, 11, a, pct);
        char p[12];
        snprintf(p, sizeof(p), "%d%%", pct);
        u32 pc = pct <= 15 && !scePowerIsPowerOnline() ? RGBA(255, 120, 110, (int)(240 * a)) : RGBA(255, 255, 255, (int)(200 * a));
        status_x -= 4 + text_width(FONT_REGULAR, 0.5f, p);
        text_draw_shadow(FONT_REGULAR, status_x, 20, 0.5f, pc, SHADOW, TEXT_LEFT, p);
    }

    const float size = 0.56f, gap = 12.f, fade = 18.f;
    float lw = draw_key_pill("L", 18, 16, a);
    float rw = text_width(FONT_BOLD, 0.42f, "R") + 10;
    float x0 = 18 + lw + 6, x1 = status_x - 12 - rw - 6;   /* the strip */

    float total = 0, on_x = 0, on_w = 0;
    for (int k = 0; k < CAT_COUNT; k++) {
        int i = cat_order(k);
        if (!cat_visible(i)) continue;
        float w = text_width(i == g_cfg.category ? FONT_BOLD : FONT_REGULAR, size, CAT_NAME(i));
        if (i == g_cfg.category) { on_x = total; on_w = w; }
        total += w + gap;
    }
    total -= gap;
    float span = x1 - x0, target = 0;
    if (total > span) {   /* keep the current tab clear of the faded ends */
        target = clampf(on_x + on_w / 2 - span / 2, 0, total - span);
        if (on_x - target < fade) target = fmaxf(0, on_x - fade);
        if (on_x + on_w - target > span - fade) target = fminf(total - span, on_x + on_w - span + fade);
    }
    if (S.tab_w <= 0) S.tab_scroll = target;
    S.tab_scroll = approach(S.tab_scroll, target, 12.f, 1.f / 60.f);

    gfx_clip(x0, 0, span, 34);
    float x = x0 - S.tab_scroll;
    for (int k = 0; k < CAT_COUNT; k++) {
        int i = cat_order(k);
        if (!cat_visible(i)) continue;
        int on = i == g_cfg.category;
        float w = text_width(on ? FONT_BOLD : FONT_REGULAR, size, CAT_NAME(i));
        /* fade only towards an end with more tabs past it */
        float dist = 1e9f;
        if (S.tab_scroll > 0.5f) dist = x - x0;
        if (S.tab_scroll < total - span - 0.5f) dist = fminf(dist, x1 - (x + w));
        float k = total > span ? clampf((dist + fade * 0.5f) / fade, 0, 1) : 1.f;
        if (k > 0)
            text_draw_shadow(on ? FONT_BOLD : FONT_REGULAR, x, 20, size,
                             RGBA(255, 255, 255, (int)((on ? 255 : 150) * a * k)), SHADOW, TEXT_LEFT, CAT_NAME(i));
        x += w + gap;
    }
    float ux = x0 + on_x - S.tab_scroll;
    if (S.tab_w <= 0) { S.tab_x = ux; S.tab_w = on_w; }
    S.tab_x = approach(S.tab_x, ux, 14.f, 1.f / 60.f);
    S.tab_w = approach(S.tab_w, on_w, 14.f, 1.f / 60.f);
    draw_round_rect(S.tab_x, 25, S.tab_w, 3, 1.5f, accent(a));
    gfx_clip_reset();

    /* small chevrons say there is more on either side */
    u32 more = RGBA(255, 255, 255, (int)(140 * a));
    if (S.tab_scroll > 1) draw_triangle(x0 - 1, 16, x0 + 3, 12.5f, x0 + 3, 19.5f, more);
    if (S.tab_scroll < total - span - 1) draw_triangle(x1 + 1, 16, x1 - 3, 12.5f, x1 - 3, 19.5f, more);
    draw_key_pill("R", x1 + 6, 16, a);
}

static void draw_bottom_bar(void)
{
    float a = ease_out_cubic(S.intro) * 0.9f;
    float x = 26, cy = 258;
    char buf[48];
    u32 tc = RGBA(255, 255, 255, (int)(200 * a));

    draw_button(BTN_CROSS, x, cy, a);
    x = text_draw_shadow(FONT_REGULAR, x + 11, cy + 4, 0.52f, tc, SHADOW, TEXT_LEFT, TR("Jugar", "Play")) + 15;
    draw_button(BTN_TRIANGLE, x, cy, a);
    x = text_draw_shadow(FONT_REGULAR, x + 11, cy + 4, 0.52f, tc, SHADOW, TEXT_LEFT, TR("Favorito", "Favorite")) + 15;
    draw_button(BTN_CIRCLE, x, cy, a);
    x = text_draw_shadow(FONT_REGULAR, x + 11, cy + 4, 0.52f, tc, SHADOW, TEXT_LEFT,
                         S.detail_open ? TR("Cerrar", "Close") : TR("Ficha", "Info")) + 15;
    if (S.detail_open) return;
    draw_button(BTN_SQUARE, x, cy, a);
    x = text_draw_shadow(FONT_REGULAR, x + 11, cy + 4, 0.52f, tc, SHADOW, TEXT_LEFT, SORT_NAME(g_cfg.sort_mode)) + 13;
    x += draw_key_pill("START", x - 6, cy, a) + 2;
    x = text_draw_shadow(FONT_REGULAR, x, cy + 4, 0.52f, tc, SHADOW, TEXT_LEFT, TR("Opciones", "Options")) + 15;
#ifndef ORBIT_DEMO_SLIDE
    x += draw_key_pill("SELECT", x - 6, cy, a) + 2;
    text_draw_shadow(FONT_REGULAR, x, cy + 4, 0.52f, tc, SHADOW, TEXT_LEFT, TR("Buscar", "Search"));
#endif

    /* position in the list, just above the hints on the right */
    if (S.count) {
        snprintf(buf, sizeof(buf), "%d / %d", S.sel + 1, S.count);
        text_draw_shadow(FONT_REGULAR, SCR_W - 18, cy - 15, 0.46f, RGBA(255, 255, 255, (int)(130 * a)), SHADOW,
                         TEXT_RIGHT, buf);
    }
}

static void draw_overlays(void)
{
    if (S.letter_t > 0) {
        float a = clampf(S.letter_t / 0.25f, 0, 1);
        draw_round_rect(SCR_W / 2 - 30, 52, 60, 52, 14, RGBA(0, 0, 0, (int)(150 * a)));
        text_draw(FONT_BOLD, SCR_W / 2, 92, 1.5f, RGBA(255, 255, 255, (int)(255 * a)), TEXT_CENTER, S.letter);
    }
    if (S.toast_t > 0) {
        float a = clampf(S.toast_t / 0.3f, 0, 1);
        float w = text_width(FONT_REGULAR, 0.6f, S.toast) + 28;
        draw_round_rect(SCR_W / 2 - w / 2, 36, w, 22, 11, RGBA(20, 20, 28, (int)(225 * a)));
        draw_ring(SCR_W / 2 - w / 2, 36, w, 22, 11, 0, accent(0.6f * a));
        text_draw(FONT_REGULAR, SCR_W / 2, 51, 0.6f, RGBA(255, 255, 255, (int)(255 * a)), TEXT_CENTER, S.toast);
    }
    float black = 1.f - ease_out_cubic(S.intro);
    if (S.launching) black = fmaxf(black, clampf((S.launch_t - 0.15f) / 0.3f, 0, 1));
    if (black > 0) draw_rect(0, 0, SCR_W, SCR_H, RGBA(0, 0, 0, (int)(255 * black)));
}

static void draw_splash(void)
{
    gfx_begin(RGBA(8, 8, 14, 255));
    draw_rect_vgrad(0, 0, SCR_W, SCR_H, RGBA(18, 22, 44, 255), RGBA(6, 6, 10, 255));
    gfx_blend_additive(1);
    draw_soft_dot(SCR_W / 2, 118, 150, RGBA(90, 120, 255, 40));
    gfx_blend_additive(0);
    for (int i = 0; i < 3; i++) {
        float ang = S.time * 2.2f + i * 2.094f;
        float px = SCR_W / 2 + cosf(ang) * 34, py = 112 + sinf(ang) * 12;
        draw_circle(px, py, 3.5f - i * 0.6f, RGBA(140, 170, 255, 230 - i * 60));
    }
    text_draw_shadow(FONT_BOLD, SCR_W / 2, 122, 1.3f, WHITE, SHADOW, TEXT_CENTER, "Orbit");
    char buf[48];
    snprintf(buf, sizeof(buf), TR("Buscando juegos...  %d", "Looking for games...  %d"), loader_scan_progress());
    text_draw(FONT_REGULAR, SCR_W / 2, 168, 0.6f, RGBA(255, 255, 255, 160), TEXT_CENTER, buf);
    gfx_end();
}

/* ------------------------------------------------------------ info sheet */

static void detail_free(void)
{
    tex_free(S.det.pic0);
    tex_free(S.det.save_icon);
    memset(&S.det, 0, sizeof(S.det));
    S.detail_ready = 0;
}

static void detail_request(void)
{
    Game *g = focused();
    detail_free();
    S.detail_game = g ? S.order[S.sel] : -1;
    loader_request_detail(S.detail_game);
}

static void fit_tex(Texture *t, float x, float y, float w, float h, u32 c)
{
    float k = fminf(w / t->w, h / t->h);
    float dw = t->w * k, dh = t->h * k;
    draw_tex(t, x + (w - dw) / 2, y + (h - dh) / 2, dw, dh, c);
}

static void draw_detail(void)
{
    if (S.detail_t <= 0.f) return;
    Game *g = focused();
    if (!g) return;
    float e = ease_out_cubic(S.detail_t), a = e;
    draw_rect(0, 0, SCR_W, SCR_H, RGBA(0, 0, 0, (int)(150 * e)));

    float px = 28, py = 42 + (1.f - e) * 18.f, pw = 424, ph = 194;
    draw_glow(px, py + 6, pw, ph, 16, RGBA(0, 0, 0, (int)(160 * a)));
    draw_round_rect(px, py, pw, ph, 14, RGBA(14, 14, 22, (int)(236 * a)));
    draw_ring(px, py, pw, ph, 14, 0, accent(0.45f * a));
    u32 white = RGBA(255, 255, 255, (int)(240 * a)), dim = RGBA(255, 255, 255, (int)(130 * a));

    /* picture: PIC0, else the icon */
    float bx = px + 14, by = py + 14, bw = 176, bh = 104;
    draw_round_rect(bx, by, bw, bh, 9, RGBA(255, 255, 255, (int)(14 * a)));
    if (S.detail_ready && S.det.pic0) fit_tex(S.det.pic0, bx, by, bw, bh, RGBA(255, 255, 255, (int)(255 * a)));
    else if (g->icon_state == ICON_READY && g->icon) fit_tex(g->icon, bx + 8, by + 8, bw - 16, bh - 16, RGBA(255, 255, 255, (int)(255 * a)));
    else draw_card(g, bx + 8, by + 12, bw - 16, bh - 24, a, 0);

    /* facts */
    float tx = bx + bw + 16, tw = px + pw - 14 - tx;
    text_draw_fit(FONT_BOLD, tx, by + 14, 0.66f, white, 0, TEXT_LEFT, tw, g->title);
    const char *label = game_type_label(g);
    float pill_w = text_width(FONT_BOLD, 0.46f, label) + 12;
    draw_round_rect(tx, by + 22, pill_w, 13, 6.5f, accent(0.92f * a));
    text_draw(FONT_BOLD, tx + pill_w / 2, by + 32, 0.46f, RGBA(10, 10, 18, (int)(255 * a)), TEXT_CENTER, label);
    const char *region = game_region_label(g);
    float fx = tx + pill_w + 8;
    if (g->favorite) { draw_star(fx + 5, by + 28.5f, 5.5f, RGBA(255, 214, 90, (int)(255 * a))); fx += 15; }
    if (region[0]) text_draw(FONT_REGULAR, fx, by + 32.5f, 0.52f, dim, TEXT_LEFT, region);

    char val[64];
    const char *labels[5] = { "ID", TR("Tamaño", "Size"), TR("Lugar", "Where"), TR("Jugado", "Played"), TR("Tiempo", "Time") };
    for (int i = 0; i < 5; i++) {
        float ry = by + 52 + i * 13.f;
        switch (i) {
        case 0: snprintf(val, sizeof(val), "%s", g->disc_id[0] ? g->disc_id : "—"); break;
        case 1: {
            float mb = g->file_size / 1048576.f;
            if (mb >= 1000.f) snprintf(val, sizeof(val), "%.2f GB", mb / 1024.f);
            else if (mb < 1.f) snprintf(val, sizeof(val), "%lu KB", (unsigned long)(g->file_size + 1023) / 1024);
            else snprintf(val, sizeof(val), "%.0f MB", mb);
            break;
        }
        case 2: snprintf(val, sizeof(val), "%s", game_store_label(g)); break;
        case 3: played_ago(g, val, sizeof(val)); break;
        case 4: play_time(g, val, sizeof(val)); break;
        }
        text_draw(FONT_REGULAR, tx, ry, 0.5f, dim, TEXT_LEFT, labels[i]);
        text_draw_fit(FONT_REGULAR, tx + 56, ry, 0.52f, white, 0, TEXT_LEFT, tw - 56, val);
    }

    /* latest save */
    float sy = by + bh + 12;
    draw_rect(px + 14, sy, pw - 28, 1, RGBA(255, 255, 255, (int)(28 * a)));
    sy += 10;
    if (!S.detail_ready) {
        text_draw(FONT_REGULAR, px + 14, sy + 20, 0.52f, dim, TEXT_LEFT, TR("Buscando partidas guardadas...", "Looking for saves..."));
        return;
    }
    if (!S.det.has_save) {
        text_draw(FONT_REGULAR, px + 14, sy + 20, 0.52f, dim, TEXT_LEFT, TR("Sin partidas guardadas", "No saves"));
        return;
    }
    float ix = px + 14;
    if (S.det.save_icon) {
        fit_tex(S.det.save_icon, ix, sy, 64, 36, RGBA(255, 255, 255, (int)(255 * a)));
        ix += 74;
    }
    char head[80], ago[32];
    u64 now = local_tick_now();
    rel_time(now > S.det.save_tick ? (s64)((now - S.det.save_tick) / 1000000ull) : 0, ago, sizeof(ago));
    snprintf(head, sizeof(head), TR("Partida guardada  \xC2\xB7  %s", "Saved  \xC2\xB7  %s"), ago);
    float sw = px + pw - 14 - ix;
    text_draw(FONT_BOLD, ix, sy + 9, 0.46f, accent(a), TEXT_LEFT, head);
    text_draw_fit(FONT_REGULAR, ix, sy + 23, 0.56f, white, 0, TEXT_LEFT, sw, S.det.save_title[0] ? S.det.save_title : g->title);
    char det[320];
    int dn = 0;
    for (const char *c = S.det.save_detail; *c && dn < (int)sizeof(det) - 6; c++) {
        if (*c == '\r') continue;
        if (*c == '\n') {
            if (dn && c[1]) { memcpy(det + dn, "  \xC2\xB7  ", 6); dn += 6; }
        } else det[dn++] = *c;
    }
    det[dn] = 0;
    if (det[0]) text_draw_fit(FONT_REGULAR, ix, sy + 36, 0.48f, dim, 0, TEXT_LEFT, sw, det);
}

/* ------------------------------------------------------------ START menu */

static int repeat(Repeat *r, int down, float dt);

enum {
    MI_FAV, MI_CPU, MI_PLUGINS, MI_RENAME, MI_HIDE, MI_DELETE,
    MI_USB, MI_BG, MI_SORT, MI_SOUNDS, MI_MUSIC, MI_SHOW_HIDDEN, MI_CLOCK, MI_NIGHT, MI_LANG, MI_COUNT
};
#define MI_FIRST_GLOBAL MI_USB

static const char *menu_label(int i)
{
    switch (i) {
    case MI_FAV:         return TR("Favorito", "Favorite");
    case MI_CPU:         return TR("Velocidad CPU", "CPU speed");
    case MI_PLUGINS:     return "Plugins";
    case MI_RENAME:      return TR("Renombrar", "Rename");
    case MI_HIDE:        return TR("Ocultar juego", "Hide game");
    case MI_DELETE:      return TR("Borrar juego", "Delete game");
    case MI_USB:         return TR("Conexión USB", "USB connection");
    case MI_BG:          return TR("Fondo", "Background");
    case MI_SORT:        return TR("Orden", "Sort");
    case MI_SOUNDS:      return TR("Sonidos", "Sounds");
    case MI_MUSIC:       return TR("Música", "Music");
    case MI_SHOW_HIDDEN: return TR("Mostrar ocultos", "Show hidden");
    case MI_CLOCK:       return TR("Reloj con tapa cerrada", "Closed-slider clock");
    case MI_NIGHT:       return TR("Modo noche", "Night mode");
    case MI_LANG:        return TR("Idioma", "Language");
    default:             return "";
    }
}
static const char *k_cpu_names[CPU_COUNT] = { "Auto", "222 MHz", "266 MHz", "333 MHz" };
#define YES_NO(v) ((v) ? TR("Sí", "Yes") : "No")

/* Free space, measured in a thread: the first query of a big card can take
 * a moment. In tenths of a GB, -1 while unknown, -2 when absent. */
static volatile int g_free_ef = -1, g_free_ms = -1;

static int free_tenths_gb(const char *dev)
{
    struct { u32 max_clusters, free_clusters, max_sectors, sector_size, sectors_per_cluster; } info;
    void *arg = &info;
    memset(&info, 0, sizeof(info));
    if (sceIoDevctl(dev, 0x02425818, &arg, sizeof(arg), NULL, 0) < 0) return -2;
    u64 bytes = (u64)info.free_clusters * info.sectors_per_cluster * info.sector_size;
    return (int)(bytes / 107374182ull);   /* 0.1 GB */
}

static int free_space_thread(SceSize args, void *argp)
{
    (void)args; (void)argp;
    g_free_ef = free_tenths_gb("ef0:");
    g_free_ms = free_tenths_gb("ms0:");
    sceKernelExitDeleteThread(0);
    return 0;
}

static void free_space_refresh(void)
{
    SceUID th = sceKernelCreateThread("orbit_free", free_space_thread, 0x30, 0x1000, PSP_THREAD_ATTR_USER, NULL);
    if (th >= 0) sceKernelStartThread(th, 0, NULL);
}

/* plugins page */
static Plugin g_plugs[PLUGINS_MAX];
static int g_plug_n;

static int menu_item_enabled(int i)
{
    if (i >= MI_FIRST_GLOBAL) return 1;
    Game *g = focused();
    if (!g) return 0;
    if (i == MI_PLUGINS) return g_plug_n > 0;
    if (i == MI_DELETE) { char t[256]; games_delete_target(g, t, sizeof(t)); return t[0] != 0; }
    return 1;
}

static void menu_value(int i, char *out, int cap)
{
    Game *g = focused();
    switch (i) {
    case MI_FAV:         snprintf(out, cap, "%s", YES_NO(g && g->favorite)); break;
    case MI_CPU:         snprintf(out, cap, "%s", k_cpu_names[g ? g->cpu % CPU_COUNT : 0]); break;
    case MI_PLUGINS: {
        if (!g_plug_n) { snprintf(out, cap, "%s", TR("Ninguno", "None")); break; }
        int on = 0;
        for (int k = 0; k < g_plug_n; k++) on += g_plugs[k].on;
        snprintf(out, cap, TR("%d de %d", "%d of %d"), on, g_plug_n);
        break;
    }
    case MI_RENAME:      snprintf(out, cap, "%s", g && g->orig_title[0] ? TR("Propio", "Custom") : ""); break;
    case MI_HIDE:        snprintf(out, cap, "%s", YES_NO(g && g->hidden)); break;
    case MI_BG:          snprintf(out, cap, "%s", BG_NAME(g_cfg.bg_mode % 3)); break;
    case MI_SORT:        snprintf(out, cap, "%s", SORT_NAME(g_cfg.sort_mode % 3)); break;
    case MI_SOUNDS:      snprintf(out, cap, "%s", YES_NO(g_cfg.sounds)); break;
    case MI_MUSIC:       snprintf(out, cap, "%s", YES_NO(g_cfg.music)); break;
    case MI_SHOW_HIDDEN: snprintf(out, cap, "%s", YES_NO(g_cfg.show_hidden)); break;
    case MI_CLOCK:       snprintf(out, cap, "%s", CLOCK_NAME(g_cfg.clock_style & 3)); break;
    case MI_NIGHT: {
        const char *n[3] = { TR("Auto (22-7 h)", "Auto (10pm-7am)"), TR("Siempre", "Always"), "No" };
        snprintf(out, cap, "%s", n[g_cfg.night % 3]);
        break;
    }
    case MI_LANG: {
        const char *n[3] = { TR("Del sistema", "System"), "Español", "English" };
        snprintf(out, cap, "%s", n[g_cfg.lang % 3]);
        break;
    }
    default:             out[0] = 0; break;
    }
}

static void menu_open(void)
{
    S.menu_open = 1;
    S.menu_page = 0;
    S.menu_dirty = 0;
    S.confirm = 0;
    Game *g = focused();
    g_plug_n = g ? plugins_for_game(g, g_plugs, PLUGINS_MAX) : 0;
    if (!menu_item_enabled(S.menu_sel)) S.menu_sel = MI_FIRST_GLOBAL;
    g_free_ef = g_free_ms = -1;
    free_space_refresh();
    audio_sfx(SFX_OPEN);
}

static void menu_close(void)
{
    S.menu_open = 0;
    S.confirm = 0;
    audio_sfx(SFX_CLOSE);
    if (!S.menu_dirty) return;
    Game *g = focused();
    int keep = g && !g->deleted ? S.order[S.sel] : -1;
    view_build(keep);
    if (g && g->hidden && !g->deleted && !g_cfg.show_hidden)
        toast(TR("Juego oculto: Mostrar ocultos lo devuelve", "Game hidden: Show hidden brings it back"));
}

/* the carousel behind the on-screen keyboard */
static void draw_launcher_frame(void)
{
    draw_background();
    draw_carousel();
    draw_info();
    draw_top_bar();
    draw_rect(0, 0, SCR_W, SCR_H, RGBA(0, 0, 0, 120));
}

static void menu_rename(Game *g)
{
    char out[128];
    if (!osk_input(TR("Nombre del juego (vacío = original)", "Game name (empty = original)"), g->title, out,
                   sizeof(out), draw_launcher_frame))
        return;
    char *e = out + strlen(out);   /* trim */
    while (e > out && e[-1] == ' ') *--e = 0;
    char *b = out;
    while (*b == ' ') b++;
    title_set(g, b);
    S.title_game = -1;
    S.menu_dirty = 1;
    /* the keyboard ate the buttons: don't take them as presses afterwards */
    SceCtrlData pad;
    sceCtrlPeekBufferPositive(&pad, 1);
    S.prev_buttons = pad.Buttons;
}

static void usb_open(void);

static void menu_change(int i, int d)
{
    Game *g = focused();
    if (!menu_item_enabled(i)) return;
    switch (i) {
    case MI_FAV:
        g->favorite ^= 1;
        meta_save();
        if (g_cfg.category == CAT_FAVORITES) S.menu_dirty = 1;
        audio_sfx(SFX_FAV);
        return;
    case MI_CPU:
        g->cpu = (u8)((g->cpu + d + CPU_COUNT) % CPU_COUNT);
        meta_save();
        break;
    case MI_PLUGINS:
        if (d < 0) return;
        S.menu_page = 1;
        S.plug_sel = 0;
        audio_sfx(SFX_OPEN);
        return;
    case MI_RENAME:
        if (d < 0) return;
        menu_rename(g);
        return;
    case MI_HIDE:
        g->hidden ^= 1;
        meta_save();
        S.menu_dirty = 1;
        break;
    case MI_DELETE:
        if (d < 0) return;
        S.confirm = 1;
        S.confirm_t = 0;
        audio_sfx(SFX_OPEN);
        return;
    case MI_USB:
        if (d < 0) return;
        usb_open();
        return;
    case MI_BG:          g_cfg.bg_mode = (g_cfg.bg_mode + d + 3) % 3; break;
    case MI_SORT:        g_cfg.sort_mode = (g_cfg.sort_mode + d + 3) % 3; S.menu_dirty = 1; break;
    case MI_SOUNDS:      g_cfg.sounds ^= 1; break;
    case MI_MUSIC:       g_cfg.music ^= 1; break;
    case MI_SHOW_HIDDEN: g_cfg.show_hidden ^= 1; S.menu_dirty = 1; break;
    case MI_CLOCK:       g_cfg.clock_style = (g_cfg.clock_style + d + 4) & 3; clockface_reset(); break;
    case MI_NIGHT:       g_cfg.night = (g_cfg.night + d + 3) % 3; break;
    case MI_LANG:        g_cfg.lang = (g_cfg.lang + d + 3) % 3; lang_apply(); S.tab_w = 0; break;
    }
    if (i >= MI_FIRST_GLOBAL) {
        audio_set_enabled(g_cfg.sounds, g_cfg.music);
        config_save();
    }
    audio_sfx(SFX_MOVE);
}

static void do_delete(void)
{
    Game *g = focused();
    S.confirm = 0;
    if (!g) return;
    int r = games_delete(g);
    if (r < 0) {
        char msg[96];
        snprintf(msg, sizeof(msg), TR("No se pudo borrar (0x%08X)", "Could not delete (0x%08X)"), (unsigned)r);
        toast(msg);
        return;
    }
    g->deleted = 1;
    S.menu_dirty = 1;
    toast(TR("Juego borrado", "Game deleted"));
    menu_close();
    S.usb_rescan = 0;
    loader_recheck();   /* the storage scan brings the real list */
}

static void menu_input(u32 pressed, u32 b, float dt)
{
    if (S.confirm) {
        if (S.confirm_t < 0.4f) return;   /* no accidental double press */
        if (pressed & PSP_CTRL_CROSS) do_delete();
        else if (pressed & (PSP_CTRL_CIRCLE | PSP_CTRL_START)) { S.confirm = 0; audio_sfx(SFX_CLOSE); }
        return;
    }
    int dir = 0;
    if (repeat(&S.rep_u, b & PSP_CTRL_UP, dt)) dir = -1;
    if (repeat(&S.rep_d, b & PSP_CTRL_DOWN, dt)) dir = 1;

    if (S.menu_page == 1) {   /* plugins of the focused game */
        Game *g = focused();
        if (dir && g_plug_n) {
            S.plug_sel = (S.plug_sel + dir + g_plug_n) % g_plug_n;
            audio_sfx(SFX_MOVE);
        }
        if (g && g_plug_n && (pressed & (PSP_CTRL_CROSS | PSP_CTRL_LEFT | PSP_CTRL_RIGHT))) {
            Plugin *p = &g_plugs[S.plug_sel];
            p->on ^= 1;
            plugins_set(g, p->path, p->on);
            audio_sfx(SFX_MOVE);
        }
        if (pressed & PSP_CTRL_CIRCLE) { S.menu_page = 0; audio_sfx(SFX_CLOSE); }
        if (pressed & PSP_CTRL_START) menu_close();
        return;
    }

    if (dir) {
        int i = S.menu_sel;
        do i = (i + dir + MI_COUNT) % MI_COUNT; while (!menu_item_enabled(i));
        if (i != S.menu_sel) { S.menu_sel = i; audio_sfx(SFX_MOVE); }
    }
    if (pressed & (PSP_CTRL_RIGHT | PSP_CTRL_CROSS)) menu_change(S.menu_sel, 1);
    else if (pressed & PSP_CTRL_LEFT) menu_change(S.menu_sel, -1);
    if (S.menu_open && (pressed & (PSP_CTRL_CIRCLE | PSP_CTRL_START))) menu_close();
}

static void free_label(char *out, int cap, const char *name, int tenths)
{
    if (tenths == -1) snprintf(out, cap, "%s  \xC2\xB7  ...", name);
    else snprintf(out, cap, TR("%s  \xC2\xB7  %d,%d GB libres", "%s  \xC2\xB7  %d.%d GB free"), name, tenths / 10,
                  tenths % 10);
}

/* "Batería  ·  82 %  ·  3 h 10 min": the XMB never says how long is left. */
static void battery_label(char *out, int cap)
{
    out[0] = 0;
    int pct = scePowerGetBatteryLifePercent();
    if (pct < 0) return;
    const char *name = TR("Batería", "Battery");
    if (scePowerIsPowerOnline() > 0) {
        if (scePowerIsBatteryCharging() > 0)
            snprintf(out, cap, TR("%s  \xC2\xB7  %d %%  \xC2\xB7  cargando", "%s  \xC2\xB7  %d %%  \xC2\xB7  charging"), name, pct);
        else snprintf(out, cap, TR("%s  \xC2\xB7  %d %%  \xC2\xB7  enchufada", "%s  \xC2\xB7  %d %%  \xC2\xB7  plugged in"), name, pct);
        return;
    }
    int min = scePowerGetBatteryLifeTime();
    if (min <= 0 || min > 24 * 60) snprintf(out, cap, "%s  \xC2\xB7  %d %%", name, pct);
    else if (min < 60) snprintf(out, cap, TR("%s  \xC2\xB7  %d %%  \xC2\xB7  %d min", "%s  \xC2\xB7  %d %%  \xC2\xB7  %d min left"), name, pct, min);
    else snprintf(out, cap, TR("%s  \xC2\xB7  %d %%  \xC2\xB7  %d h %02d min", "%s  \xC2\xB7  %d %%  \xC2\xB7  %d h %02d min left"),
                  name, pct, min / 60, min % 60);
}

static void draw_menu_row(float px, float pw, float y, float row, float a, int on, int en, const char *label,
                          const char *val)
{
    float lx = px + 14, rx = px + pw - 14;
    if (on) draw_round_rect(px + 6, y + 1, pw - 12, row, 7, RGBA(255, 255, 255, (int)(24 * a)));
    u32 c = !en ? RGBA(255, 255, 255, (int)(60 * a)) : on ? RGBA(255, 255, 255, (int)(240 * a))
                                                          : RGBA(255, 255, 255, (int)(185 * a));
    char shown[48];
    if (on && en && val[0]) snprintf(shown, sizeof(shown), "\xE2\x80\xB9 %s \xE2\x80\xBA", val);
    else snprintf(shown, sizeof(shown), "%s", val);
    float vw = text_width(FONT_REGULAR, 0.5f, shown);
    text_draw_fit(on ? FONT_BOLD : FONT_REGULAR, lx, y + 12, 0.5f, c, 0, TEXT_LEFT, pw - 28 - vw - 8, label);
    text_draw(FONT_REGULAR, rx, y + 12, 0.5f, on && en ? accent(a) : c, TEXT_RIGHT, shown);
}

static void draw_confirm(float a)
{
    Game *g = focused();
    if (!g) return;
    float e = ease_out_cubic(clampf(S.confirm_t / 0.18f, 0, 1));
    a *= e;
    draw_rect(0, 0, SCR_W, SCR_H, RGBA(0, 0, 0, (int)(110 * a)));
    float w = 330, h = 118, x = (SCR_W - w) / 2, y = 78 + (1.f - e) * 10.f;
    draw_glow(x, y + 6, w, h, 16, RGBA(0, 0, 0, (int)(170 * a)));
    draw_round_rect(x, y, w, h, 14, RGBA(24, 14, 18, (int)(245 * a)));
    draw_ring(x, y, w, h, 14, 0, RGBA(255, 110, 100, (int)(160 * a)));
    char line[200], target[256], title[128];
    text_fit(FONT_BOLD, 0.6f, w - 70, g->title, title, sizeof(title));
    snprintf(line, sizeof(line), TR("¿Borrar «%s»?", "Delete “%s”?"), title);
    text_draw(FONT_BOLD, SCR_W / 2, y + 26, 0.6f, RGBA(255, 255, 255, (int)(250 * a)), TEXT_CENTER, line);
    games_delete_target(g, target, sizeof(target));
    float mb = g->file_size / 1048576.f;
    char size[24];
    if (g->type == GAME_ISO || game_is_rom(g->type)) {
        if (mb >= 1000.f) snprintf(size, sizeof(size), "%.2f GB", mb / 1024.f);
        else if (mb >= 1.f) snprintf(size, sizeof(size), "%.1f MB", mb);
        else snprintf(size, sizeof(size), "%d KB", (int)(g->file_size / 1024) + 1);
    } else snprintf(size, sizeof(size), "%s", TR("carpeta entera", "whole folder"));
    snprintf(line, sizeof(line), "%s  (%s)", target, size);
    text_draw_fit(FONT_REGULAR, SCR_W / 2, y + 48, 0.48f, RGBA(255, 255, 255, (int)(170 * a)), 0, TEXT_CENTER,
                  w - 28, line);
    text_draw(FONT_REGULAR, SCR_W / 2, y + 66, 0.48f, RGBA(255, 150, 140, (int)(220 * a)), TEXT_CENTER,
              TR("No se puede deshacer. Las partidas guardadas se conservan.",
                 "This cannot be undone. Saves are kept."));
    float bx = SCR_W / 2 - 80, by = y + h - 22;
    draw_button(BTN_CROSS, bx, by, a);
    text_draw(FONT_BOLD, bx + 11, by + 4, 0.52f, RGBA(255, 255, 255, (int)(240 * a)), TEXT_LEFT, TR("Borrar", "Delete"));
    bx += 92;
    draw_button(BTN_CIRCLE, bx, by, a);
    text_draw(FONT_REGULAR, bx + 11, by + 4, 0.52f, RGBA(255, 255, 255, (int)(200 * a)), TEXT_LEFT,
              TR("Cancelar", "Cancel"));
}

static void draw_menu(float dt)
{
    if (S.menu_t <= 0.f) return;
    float e = ease_out_cubic(S.menu_t), a = e;
    draw_rect(0, 0, SCR_W, SCR_H, RGBA(0, 0, 0, (int)(120 * e)));

    const float pw = 228, row = 15.f, head = 26.f;
    float px = SCR_W - pw - 10 + (1.f - e) * 40.f, py = 32, ph = 230;
    draw_glow(px, py + 6, pw, ph, 16, RGBA(0, 0, 0, (int)(160 * a)));
    draw_round_rect(px, py, pw, ph, 14, RGBA(14, 14, 22, (int)(240 * a)));
    draw_ring(px, py, pw, ph, 14, 0, accent(0.45f * a));
    float lx = px + 14;
    Game *g = focused();
    char val[48];

    float top = py + 8, bottom = py + ph - 47;   /* the scrolling list */
    if (S.menu_page == 1) {
        text_draw(FONT_BOLD, lx, top + 14, 0.5f, accent(a), TEXT_LEFT, TR("Plugins de este juego", "Plugins for this game"));
        float y = top + 22;
        for (int k = 0; k < g_plug_n; k++, y += row) {
            snprintf(val, sizeof(val), "%s%s", YES_NO(g_plugs[k].on), g_plugs[k].on != g_plugs[k].global ? " *" : "");
            draw_menu_row(px, pw, y, row, a, k == S.plug_sel, 1, g_plugs[k].name, val);
        }
        text_draw_fit(FONT_REGULAR, lx, py + ph - 14, 0.44f, RGBA(255, 255, 255, (int)(120 * a)), 0, TEXT_LEFT, pw - 28,
                      TR("* distinto del CFW  \xC2\xB7  ○ volver", "* differs from the CFW  \xC2\xB7  ○ back"));
    } else {
        /* layout: game header, its rows, Orbit header, its rows */
        float sel_y = 0, total = 0;
        for (int i = 0; i < MI_COUNT; i++) {
            if (i == 0 || i == MI_FIRST_GLOBAL) total += head;
            if (i == S.menu_sel) sel_y = total;
            total += row;
        }
        float view = bottom - top, target = 0;
        if (total > view) target = clampf(sel_y - view * 0.45f, 0, total - view);
        S.menu_scroll = approach(S.menu_scroll, target, 14.f, dt);
        gfx_clip(px, top, pw, view);
        float y = top - S.menu_scroll;
        for (int i = 0; i < MI_COUNT; i++) {
            if (i == 0 || i == MI_FIRST_GLOBAL) {
                if (i) draw_rect(lx, y + 4, pw - 28, 1, RGBA(255, 255, 255, (int)(28 * a)));
                text_draw_fit(FONT_BOLD, lx, y + 20, 0.5f, accent(a), 0, TEXT_LEFT, pw - 28,
                              i ? "Orbit" : g ? g->title : TR("Ningún juego", "No game"));
                y += head;
            }
            menu_value(i, val, sizeof(val));
            draw_menu_row(px, pw, y, row, a, i == S.menu_sel, menu_item_enabled(i), menu_label(i), val);
            y += row;
        }
        gfx_clip_reset();
        /* battery and storage */
        char buf[64];
        float fy = py + ph - 37;
        draw_rect(lx, fy - 9, pw - 28, 1, RGBA(255, 255, 255, (int)(28 * a)));
        u32 dim = RGBA(255, 255, 255, (int)(120 * a));
        battery_label(buf, sizeof(buf));
        if (buf[0]) { text_draw(FONT_REGULAR, lx, fy + 3, 0.46f, dim, TEXT_LEFT, buf); fy += 13; }
        if (g_free_ef != -2) {
            free_label(buf, sizeof(buf), TR("Interna", "Internal"), g_free_ef);
            text_draw(FONT_REGULAR, lx, fy + 3, 0.46f, dim, TEXT_LEFT, buf);
            fy += 13;
        }
        if (g_free_ms != -2) {
            free_label(buf, sizeof(buf), "M2", g_free_ms);
            text_draw(FONT_REGULAR, lx, fy + 3, 0.46f, dim, TEXT_LEFT, buf);
        }
    }
    if (S.confirm) draw_confirm(a);
}

/* ------------------------------------------------------------- USB mode */

/* START → Conexión USB: the storage goes to the computer without leaving for
 * the XMB. The loader is parked first (it writes icons, art and music to the
 * storage) and resumes with a fresh scan when the cable is let go. */
static void usb_open(void)
{
#ifndef ORBIT_DEMO_SLIDE
    if (!usb_available()) {
        toast(TR("La conexión USB necesita el CFW (ARK-4 / PRO)", "USB connection needs the CFW (ARK-4 / PRO)"));
        return;
    }
#endif
    menu_close();
    S.usb = 1;
    S.usb_wait = 0;
    S.usb_tick = 0;
    loader_pause(1);
    audio_music_want(-1);
}

static void usb_leave(void)
{
    if (!S.usb) return;
    int was = usb_active();
    usb_stop();
    S.usb = 0;
    if (was) usb_log_write(config_dir());
    loader_pause(0);
    if (was) {
        loader_recheck();   /* the computer may have added or removed games */
        S.usb_rescan = 1;   /* and new ones get the focus */
    }
    audio_sfx(SFX_CLOSE);
}

static void usb_update(float dt)
{
    S.usb_t = clampf(S.usb_t + (S.usb ? dt : -dt) / 0.22f, 0, 1);
    if (!S.usb) return;
    S.usb_tick += dt;
    if (S.usb_tick > 4.f) {   /* long copies: no auto-sleep, no screen dimming */
        S.usb_tick = 0;
        scePowerTick(PSP_POWER_TICK_ALL);
    }
    if (S.usb != 1) return;
    S.usb_wait += dt;
    if (!loader_idle()) return;
#ifdef ORBIT_DEMO_SLIDE
    S.usb = 2;   /* emulator: show the screen without the drivers */
#else
    int r = usb_start();
    if (r < 0) {
        S.usb = 0;
        usb_log_write(config_dir());
        loader_pause(0);
        char msg[96];
        snprintf(msg, sizeof(msg), TR("No se pudo activar el USB (0x%08X)", "Could not start USB (0x%08X)"), (unsigned)r);
        toast(msg);
        return;
    }
    S.usb = 2;
#endif
    audio_sfx(SFX_OPEN);
}

/* the USB trident, centred on cx, cy */
static void draw_usb_icon(float cx, float cy, float s, u32 c)
{
    float t = 2.2f * s;
    draw_line(cx, cy + 16 * s, cx, cy - 12 * s, t, c);
    draw_triangle(cx, cy - 19 * s, cx - 5 * s, cy - 11 * s, cx + 5 * s, cy - 11 * s, c);
    draw_line(cx, cy + 7 * s, cx - 10 * s, cy - 1 * s, t, c);
    draw_line(cx - 10 * s, cy - 1 * s, cx - 10 * s, cy - 5 * s, t, c);
    draw_circle(cx - 10 * s, cy - 7 * s, 3.2f * s, c);
    draw_line(cx, cy + 3 * s, cx + 10 * s, cy - 4 * s, t, c);
    draw_line(cx + 10 * s, cy - 4 * s, cx + 10 * s, cy - 7 * s, t, c);
    draw_rect(cx + 7 * s, cy - 13 * s, 6 * s, 6 * s, c);
    draw_circle(cx, cy + 17 * s, 4 * s, c);
}

static void draw_usb(void)
{
    if (S.usb_t <= 0.f) return;
    float e = ease_out_cubic(S.usb_t), a = e;
    draw_rect(0, 0, SCR_W, SCR_H, RGBA(0, 0, 0, (int)(170 * a)));
    float w = 320, h = 168, x = (SCR_W - w) / 2, y = (SCR_H - h) / 2 - 6 + (1.f - e) * 12.f;
    draw_glow(x, y + 6, w, h, 18, RGBA(0, 0, 0, (int)(180 * a)));
    draw_round_rect(x, y, w, h, 16, RGBA(14, 14, 22, (int)(245 * a)));
    draw_ring(x, y, w, h, 16, 0, accent(0.5f * a));

    int link = S.usb == 2 ? usb_link() : -1;
#ifdef ORBIT_DEMO_SLIDE
    if (S.usb == 2) link = USB_LINK_CONNECTED;
#endif
    float pulse = 0.5f + 0.5f * sinf(S.time * 3.2f);
    u32 dot;
    const char *status;
    if (link < 0) {
        dot = RGBA(150, 150, 160, (int)(255 * a));
        status = TR("Preparando...", "Getting ready...");
    } else if (link == USB_LINK_CONNECTED) {
        dot = RGBA(90, 220, 130, (int)(255 * a));
        status = TR("Conectada al ordenador", "Connected to the computer");
    } else if (link == USB_LINK_CABLE) {
        dot = RGBA(255, 190, 80, (int)((150 + 105 * pulse) * a));
        status = TR("Esperando al ordenador...", "Waiting for the computer...");
    } else {
        dot = RGBA(255, 190, 80, (int)((150 + 105 * pulse) * a));
        status = TR("Conecta el cable USB", "Plug in the USB cable");
    }

    float cx = SCR_W / 2;
    if (link == USB_LINK_CONNECTED) draw_soft_dot(cx, y + 40, 30, col_alpha(dot, 0.25f));
    draw_usb_icon(cx, y + 40, 1.f, RGBA(255, 255, 255, (int)(235 * a)));
    text_draw(FONT_BOLD, cx, y + 86, 0.75f, RGBA(255, 255, 255, (int)(250 * a)), TEXT_CENTER,
              TR("Conexión USB", "USB connection"));
    float sw = text_width(FONT_REGULAR, 0.55f, status);
    draw_circle(cx - sw / 2 - 9, y + 102, 3.5f, dot);
    text_draw(FONT_REGULAR, cx + 5, y + 106, 0.55f, RGBA(255, 255, 255, (int)(220 * a)), TEXT_CENTER, status);
    text_draw_fit(FONT_REGULAR, cx, y + 126, 0.46f, RGBA(255, 255, 255, (int)(130 * a)), 0, TEXT_CENTER, w - 30,
                  TR("Expulsa la PSP en el ordenador antes de salir",
                     "Eject the PSP on the computer before leaving"));
    float bx = cx - 22, by = y + h - 18;
    draw_button(BTN_CIRCLE, bx, by, a);
    text_draw(FONT_REGULAR, bx + 11, by + 4, 0.52f, RGBA(255, 255, 255, (int)(210 * a)), TEXT_LEFT,
              TR("Salir", "Leave"));
}

/* ------------------------------------------------- closed-slider clock */

#define ORB_TILT -0.10f

/* Point on the tilted orbit ring; returns depth (-1 back .. 1 front). */
static float orbit_point(float th, float cx, float cy, float rx, float ry, float *x, float *y)
{
    float ex = cosf(th) * rx, ey = sinf(th) * ry;
    float c = cosf(ORB_TILT), s = sinf(ORB_TILT);
    *x = cx + ex * c - ey * s;
    *y = cy + ex * s + ey * c;
    return sinf(th);
}

/* One half of the ring (back or front) plus the "moon" when it is there. */
static void draw_orbit(float cx, float cy, float rx, float ry, float moon_th, int front)
{
    const int N = 48;
    float a0 = front ? 0.f : 3.1415927f;
    float px = 0, py = 0;
    for (int i = 0; i <= N; i++) {
        float x, y;
        orbit_point(a0 + 3.1415927f * i / N, cx, cy, rx, ry, &x, &y);
        if (i) draw_line(px, py, x, y, 1.1f, accent(front ? 0.42f : 0.18f));
        px = x; py = y;
    }

    float z = sinf(moon_th);
    if ((z >= 0) != front) return;
    gfx_blend_additive(1);
    for (int k = 14; k >= 1; k--) {   /* comet tail */
        float x, y;
        float tz = orbit_point(moon_th - k * 0.032f, cx, cy, rx, ry, &x, &y);
        float f = 1.f - k / 15.f;
        draw_soft_dot(x, y, (3.f + 1.2f * tz) * (0.8f + f), accent(0.30f * f));
    }
    float x, y;
    orbit_point(moon_th, cx, cy, rx, ry, &x, &y);
    draw_soft_dot(x, y, 14.f + 4.f * z, accent(0.55f));
    gfx_blend_additive(0);
    draw_circle(x, y, 3.2f + 1.2f * z, RGBA(255, 255, 255, (int)(255 * (0.7f + 0.3f * z))));
}

static void set_cpu(int mhz)
{
    if (S.cpu_mhz == mhz) return;
    S.cpu_mhz = mhz;
    if (mhz >= 333) scePowerSetClockFrequency(333, 333, 166);
    else if (mhz >= 222) scePowerSetClockFrequency(222, 222, 111);
    else scePowerSetClockFrequency(133, 133, 66);
}

#define LOW_BATTERY 15

/* Battery low and not charging: the clock turns red. */
static int battery_low(void)
{
    int pct = scePowerGetBatteryLifePercent();
    return pct >= 0 && pct <= LOW_BATTERY && !scePowerIsPowerOnline();
}

/* The last game played, small, at the top of the clock screen. */
static void draw_last_game(float cx, float y, float a)
{
    const Game *last = NULL;
    for (int i = 0; i < g_games.count; i++) {
        const Game *g = &g_games.items[i];
        if (g->last_played && (!last || g->last_played > last->last_played)) last = g;
    }
    if (!last || a <= 0) return;
    char ago[32], line[200];
    rel_time((s64)time(NULL) - (s64)last->last_played, ago, sizeof(ago));
    char title[128];
    text_fit(FONT_REGULAR, 0.52f, 250, last->title, title, sizeof(title));
    snprintf(line, sizeof(line), "%s  \xC2\xB7  %s", title, ago);
    int icon = last->icon_state == ICON_READY && last->icon;
    float iw = icon ? 30 : 0, tw = text_width(FONT_REGULAR, 0.52f, line);
    float x = cx - (tw + (icon ? iw + 8 : 0)) / 2;
    if (icon) {
        draw_tex(last->icon, x, y - 8.5f, iw, iw * last->icon->h / (float)last->icon->w, RGBA(255, 255, 255, (int)(220 * a)));
        x += iw + 8;
    }
    text_draw_shadow(FONT_REGULAR, x, y + 4, 0.52f, RGBA(255, 255, 255, (int)(170 * a)), SHADOW, TEXT_LEFT, line);
}

static void draw_power_row(float cx, float y)
{
    int pct = scePowerGetBatteryLifePercent();
    if (pct < 0) return;
    int online = scePowerIsPowerOnline(), charging = scePowerIsBatteryCharging();
    char buf[48];
    if (charging) snprintf(buf, sizeof(buf), TR("Cargando  \xC2\xB7  %d %%", "Charging  \xC2\xB7  %d %%"), pct);
    else if (online && pct >= 99) snprintf(buf, sizeof(buf), "%s", TR("Carga completa", "Fully charged"));
    else if (pct <= LOW_BATTERY) snprintf(buf, sizeof(buf), TR("Batería baja  \xC2\xB7  %d %%", "Battery low  \xC2\xB7  %d %%"), pct);
    else snprintf(buf, sizeof(buf), "%d %%", pct);
    float tw = text_width(FONT_REGULAR, 0.55f, buf);
    float x0 = cx - (tw + 29) / 2;
    draw_battery_icon(x0, y, 0.8f, pct);
    u32 tc = online ? RGBA(170, 240, 190, 220) : pct <= LOW_BATTERY ? RGBA(255, 130, 115, 230) : RGBA(255, 255, 255, 170);
    text_draw_shadow(FONT_REGULAR, x0 + 29, y + 9.5f, 0.55f, tc, SHADOW, TEXT_LEFT, buf);

    if (S.plug_t > 0) {   /* ripple when the charger is plugged in */
        float k = 1.f - S.plug_t, r = 10 + 46 * ease_out_cubic(k);
        for (int i = 0; i < 40; i++) {
            float a0 = i * 6.2831853f / 40, a1 = (i + 1) * 6.2831853f / 40;
            draw_line(x0 + 10 + cosf(a0) * r, y + 5.5f + sinf(a0) * r, x0 + 10 + cosf(a1) * r, y + 5.5f + sinf(a1) * r,
                      1.5f, RGBA(140, 240, 170, (int)(200 * S.plug_t)));
        }
    }
    if (!online) return;
    /* energy bar with a light running along the filled part */
    float bw = 132, bx = cx - bw / 2, by = y + 20;
    float fw = bw * clampf(pct / 100.f, 0.04f, 1.f);
    draw_round_rect(bx, by, bw, 4, 2, RGBA(255, 255, 255, 30));
    draw_round_rect(bx, by, fw, 4, 2, RGBA(110, 230, 150, 230));
    if (charging) {
        float ph = fmodf(S.time * 0.55f, 1.f);
        gfx_blend_additive(1);
        draw_soft_dot(bx + fw * ph, by + 2, 12, RGBA(160, 255, 190, (int)(150 * sinf(ph * 3.1415927f))));
        gfx_blend_additive(0);
    }
}

static int night_now(const ScePspDateTime *now, int ok)
{
    if (g_cfg.night == 1) return 1;
    if (g_cfg.night == 2 || !ok) return 0;
    return now->hour >= 22 || now->hour < 7;
}

static void draw_sleep_screen(void)
{
    ScePspDateTime now;
    memset(&now, 0, sizeof(now));
    int ok = sceRtcGetCurrentClockLocalTime(&now) >= 0;
    /* night mode fades in and out over a couple of seconds */
    S.night_t = approach(S.night_t, night_now(&now, ok) ? 1.f : 0.f, 1.5f, 1.f / 60.f);
    float sec = now.second + now.microsecond / 1e6f;
    int style = g_cfg.clock_style & 3;
    /* drift a few pixels every minute so nothing sits on the same pixels for hours */
    if (ok) {
        float m = now.hour * 60 + now.minute;
        S.burn_x = approach(S.burn_x, 9.f * sinf(m * 0.77f), 0.8f, 1.f / 60.f);
        S.burn_y = approach(S.burn_y, 5.f * sinf(m * 1.31f + 1.f), 0.8f, 1.f / 60.f);
    }
    const float cx = SCR_W / 2 + S.burn_x, oy = S.burn_y;
    float colon = 0.5f + 0.5f * cosf(6.2831853f * sec);
    int low = battery_low();

    /* backdrop: the focused game's colours, very dark (pure black for minimal) */
    if (style == 3) {
        draw_rect(0, 0, SCR_W, SCR_H, RGBA(0, 0, 0, 255));
        gfx_blend_additive(1);
        draw_soft_dot(cx, 112, 200, accent(0.05f));
        gfx_blend_additive(0);
    } else {
        if (S.cur.amb && g_cfg.bg_mode != 2) bg_layer_draw(&S.cur, 1.f, 0);
        else draw_rect_vgrad(0, 0, SCR_W, SCR_H, col_scale(accent(1), 0.25f) | 0xFF000000, RGBA(6, 6, 10, 255));
        draw_rect(0, 0, SCR_W, SCR_H, RGBA(0, 0, 0, 170));
        draw_rect_vgrad(0, 0, SCR_W, 80, RGBA(0, 0, 0, 120), RGBA(0, 0, 0, 0));
        draw_rect_vgrad(0, 180, SCR_W, 92, RGBA(0, 0, 0, 0), RGBA(0, 0, 0, 170));
        gfx_blend_additive(1);
        draw_soft_dot(cx, 104, 240, accent(0.14f));
        gfx_blend_additive(0);
        if (S.night_t < 0.99f) draw_particles(0.6f * (1.f - S.night_t));
    }

    float date_y = 190, date_size = 0.74f;
    u32 white = low ? RGBA(255, 120, 105, 255) : RGBA(255, 255, 255, 255);
    if (ok) switch (style) {
    case 0: {
        const float cy = 104 + oy, h = 96;
        float rx = clockface_width(h) / 2 + 40, ry = 30;
        float moon = -1.5707963f + 6.2831853f * sec / 60.f;   /* one lap per minute */
        draw_orbit(cx, cy + 6, rx, ry, moon, 0);
        clockface_draw(cx, cy, h, white, accent(0.10f), colon);
        draw_orbit(cx, cy + 6, rx, ry, moon, 1);
        break;
    }
    case 1:
        clockface_draw_analog(cx, 100 + oy, 78, now.hour, now.minute, sec, white, low ? white : accent(1));
        date_y = 202;
        break;
    case 2:
        clockface_draw_flip(cx, 102 + oy, 98, RGBA(30, 30, 42, 245), low ? white : RGBA(245, 245, 250, 255),
                            low ? white : accent(1), colon);
        date_y = 182;
        break;
    default:
        clockface_draw_minimal(cx, 112 + oy, 62, low ? white : RGBA(235, 235, 242, 235), colon);
        date_y = 170;
        date_size = 0.6f;
        break;
    }

    char buf[64];
    if (ok) {
        int wd = sceRtcGetDayOfWeek(now.year, now.month, now.day);
        int di = (wd % 7 + 7) % 7, mi = (now.month + 11) % 12;
        if (g_lang_en) snprintf(buf, sizeof(buf), "%s, %s %d", k_days_en[di], k_months_en[mi], now.day);
        else snprintf(buf, sizeof(buf), "%s, %d de %s", k_days_es[di], now.day, k_months_es[mi]);
        text_draw_shadow(FONT_REGULAR, cx, date_y + oy, date_size, RGBA(255, 255, 255, style == 3 ? 150 : 215), SHADOW,
                         TEXT_CENTER, buf);
    }
    draw_power_row(cx, 222 + oy);
    draw_last_game(cx, 30 + oy, clampf(1.f - S.style_t / 0.3f, 0, 1) * (style == 3 ? 0.7f : 1.f));

    if (S.style_t > 0) {   /* style name after L/R */
        float a = clampf(S.style_t / 0.3f, 0, 1);
        const char *name = CLOCK_NAME(style);
        float w = text_width(FONT_BOLD, 0.55f, name) + 26;
        draw_round_rect(cx - w / 2, 14, w, 20, 10, RGBA(20, 20, 28, (int)(220 * a)));
        draw_ring(cx - w / 2, 14, w, 20, 10, 0, accent(0.6f * a));
        text_draw(FONT_BOLD, cx, 28, 0.55f, RGBA(255, 255, 255, (int)(255 * a)), TEXT_CENTER, name);
    }
}

static void screen_wake(void)
{
    if (S.screen_off) slide_backlight(1);
    S.screen_off = 0;
    S.off_fade = 0;
    S.idle = 0;
}

static void update_sleep(float dt)
{
    float before = S.sleep;
    S.sleep = clampf(S.sleep + (S.closed ? dt : -dt) / 0.5f, 0, 1);
    if (before < 0.5f && S.sleep >= 0.5f) clockface_reset();
    if (!S.closed) screen_wake();
    S.style_t = fmaxf(0, S.style_t - dt);
    S.plug_t = fmaxf(0, S.plug_t - dt / 1.2f);

    int online = scePowerIsPowerOnline() > 0;
    if (online && !S.was_online && S.sleep > 0) S.plug_t = 1.f;
    S.was_online = online;

    if (S.sleep >= 0.5f) {
        ScePspDateTime now;
        if (sceRtcGetCurrentClockLocalTime(&now) >= 0) {
            char d[4] = { '0' + now.hour / 10, '0' + now.hour % 10, '0' + now.minute / 10, '0' + now.minute % 10 };
            clockface_update(dt, d);
        }
    }

    /* nobody is looking: fade out, then switch the backlight off */
    if (S.closed && S.sleep >= 1.f && !S.screen_off) {
        S.idle += dt;
        if (S.idle > SCREEN_OFF_AFTER) {
            S.off_fade = fminf(1.f, S.off_fade + dt / 1.2f);   /* main loop switches off after a black frame */
        }
    }

    /* save battery while nobody can see the launcher */
    if (S.screen_off) set_cpu(133);
    else if (S.closed && S.sleep >= 1.f) set_cpu(222);
    else if (!S.closed) set_cpu(333);
}

/* ------------------------------------------------------------------ input */

static int repeat(Repeat *r, int down, float dt)
{
    if (!down) { r->held = 0; return 0; }
    if (r->held == 0) { r->held = 0.0001f; r->next = 0.32f; return 1; }
    r->held += dt;
    if (r->held >= r->next) {
        r->next += r->held > 1.4f ? 0.04f : 0.085f;
        return 1;
    }
    return 0;
}

static void move_to(int pos)
{
    if (!S.count) return;
    if (pos < 0) pos = 0;
    if (pos >= S.count) pos = S.count - 1;
    if (pos == S.sel) return;
    S.sel = pos;
    S.settle = 0;
    S.title_t = 0;
    audio_sfx(SFX_MOVE);
}

static void jump_letter(int dir)
{
    if (!S.count) return;
    if (g_cfg.sort_mode != 0 || g_cfg.category == CAT_RECENT) { move_to(S.sel + dir * 5); return; }
    char cur = title_letter(&g_games.items[S.order[S.sel]]);
    int p = S.sel;
    if (dir > 0) {
        while (p < S.count && title_letter(&g_games.items[S.order[p]]) == cur) p++;
        if (p >= S.count) p = S.count - 1;
    } else {
        /* go to the start of the previous letter group */
        while (p > 0 && title_letter(&g_games.items[S.order[p - 1]]) == cur) p--;
        if (p == S.sel && p > 0) {
            p--;
            char prev = title_letter(&g_games.items[S.order[p]]);
            while (p > 0 && title_letter(&g_games.items[S.order[p - 1]]) == prev) p--;
        }
    }
    move_to(p);
    S.letter[0] = title_letter(&g_games.items[S.order[S.sel]]);
    S.letter[1] = 0;
    S.letter_t = 0.8f;
}

/* SELECT: type part of a name (any case, accents or spacing) and the
 * matches get their own tab. An empty search closes that tab. */
static void search_open(void)
{
    Game *g = focused();
    int keep = g ? S.order[S.sel] : -1;
    char out[64];
    audio_sfx(SFX_OPEN);
    int ok = osk_input(TR("Buscar juego (vacío = quitar búsqueda)", "Search games (empty = clear search)"), S.query,
                       out, sizeof(out), draw_launcher_frame);
    /* the keyboard ate the buttons: don't take them as presses afterwards */
    SceCtrlData pad;
    sceCtrlPeekBufferPositive(&pad, 1);
    S.prev_buttons = pad.Buttons;
    if (!ok) return;
    char f[64];
    fold(out, f, sizeof(f));
    if (!f[0]) {
        S.query[0] = S.query_fold[0] = 0;
        if (g_cfg.category == CAT_SEARCH) g_cfg.category = CAT_ALL;
    } else {
        char *b = out;
        while (*b == ' ') b++;
        char *e = b + strlen(b);
        while (e > b && e[-1] == ' ') *--e = 0;
        str_copy(S.query, b, sizeof(S.query));
        str_copy(S.query_fold, f, sizeof(S.query_fold));
        g_cfg.category = CAT_SEARCH;
    }
    view_build(keep);
    S.title_t = 0;
    S.tab_w = 0;   /* the tab strip jumps to the new tab */
    audio_sfx(SFX_TAB);
    if (g_cfg.category == CAT_SEARCH) {
        char msg[96];
        if (S.count == 1) snprintf(msg, sizeof(msg), "%s", TR("1 juego encontrado", "1 game found"));
        else snprintf(msg, sizeof(msg), TR("%d juegos encontrados", "%d games found"), S.count);
        toast(msg);
    }
}

static void handle_input(float dt)
{
    SceCtrlData pad;
    sceCtrlPeekBufferPositive(&pad, 1);
    u32 b = pad.Buttons;
    u32 pressed = b & ~S.prev_buttons;
    S.prev_buttons = b;
#ifdef ORBIT_DEMO_SLIDE
    /* emulator test build: SELECT simulates closing/opening the slider */
    if (pressed & PSP_CTRL_SELECT) {
        S.demo_closed ^= 1;
        return;
    }
#endif
    if (S.usb) {
        if (pressed & PSP_CTRL_CIRCLE) usb_leave();
        return;
    }
    if (S.closed || S.sleep > 0) {
        if (S.closed && (pressed & (PSP_CTRL_LTRIGGER | PSP_CTRL_RTRIGGER))) {
            if (S.screen_off || S.off_fade > 0) {
                screen_wake();
            } else if (S.sleep >= 1.f) {
                int d = (pressed & PSP_CTRL_RTRIGGER) ? 1 : -1;
                g_cfg.clock_style = (g_cfg.clock_style + d + 4) & 3;
                S.style_t = 1.6f;
                S.idle = 0;
                clockface_reset();
                config_save();
            }
        }
        return;
    }
    if (S.launching) return;

    Game *g = focused();
    int keep = g ? S.order[S.sel] : -1;

    if (S.menu_open) { menu_input(pressed, b, dt); return; }
    if (pressed & PSP_CTRL_START) {
        if (S.detail_open) { S.detail_open = 0; loader_request_detail(-1); }
        menu_open();
        return;
    }

    if (S.detail_open) {
        if (repeat(&S.rep_l, (b & PSP_CTRL_LEFT) || (int)pad.Lx - 128 < -70, dt)) { move_to(S.sel - 1); detail_request(); }
        if (repeat(&S.rep_r, (b & PSP_CTRL_RIGHT) || (int)pad.Lx - 128 > 70, dt)) { move_to(S.sel + 1); detail_request(); }
        if (pressed & PSP_CTRL_CIRCLE) {
            S.detail_open = 0;
            loader_request_detail(-1);
            audio_sfx(SFX_CLOSE);
        }
        if ((pressed & PSP_CTRL_TRIANGLE) && g) {
            g->favorite ^= 1;
            audio_sfx(SFX_FAV);
            toast(g->favorite ? TR("Añadido a favoritos", "Added to favorites") : TR("Quitado de favoritos", "Removed from favorites"));
            meta_save();
        }
        if ((pressed & PSP_CTRL_CROSS) && g) {
            S.launching = 1;
            S.launch_t = 0;
            audio_sfx(SFX_LAUNCH);
        }
        return;
    }

    int ax = (int)pad.Lx - 128;
    int left = (b & PSP_CTRL_LEFT) || ax < -70;
    int right = (b & PSP_CTRL_RIGHT) || ax > 70;

    if (repeat(&S.rep_l, left, dt)) move_to(S.sel - 1);
    if (repeat(&S.rep_r, right, dt)) move_to(S.sel + 1);
    if (repeat(&S.rep_u, b & PSP_CTRL_UP, dt)) jump_letter(-1);
    if (repeat(&S.rep_d, b & PSP_CTRL_DOWN, dt)) jump_letter(+1);

    g = focused();
    keep = g ? S.order[S.sel] : -1;
    if ((pressed & PSP_CTRL_CIRCLE) && g) {
        S.detail_open = 1;
        detail_request();
        audio_sfx(SFX_OPEN);
        return;
    }

    if (pressed & (PSP_CTRL_LTRIGGER | PSP_CTRL_RTRIGGER)) {
        int d = (pressed & PSP_CTRL_RTRIGGER) ? 1 : -1;
        int k = 0;
        while (k < CAT_COUNT && cat_order(k) != g_cfg.category) k++;
        do k = (k + d + CAT_COUNT) % CAT_COUNT; while (!cat_visible(cat_order(k)));
        g_cfg.category = cat_order(k);
        view_build(keep);
        S.title_t = 0;
        audio_sfx(SFX_TAB);
        config_save();
    }
    if (pressed & PSP_CTRL_SQUARE) {
        g_cfg.sort_mode = (g_cfg.sort_mode + 1) % 3;
        view_build(keep);
        audio_sfx(SFX_TAB);
        toast(g_cfg.sort_mode == 1   ? TR("Ordenado por jugados recientemente", "Sorted by recently played")
              : g_cfg.sort_mode == 2 ? TR("Ordenado por añadidos recientemente", "Sorted by recently added")
                                     : TR("Ordenado alfabéticamente", "Sorted alphabetically"));
        config_save();
    }
    if (pressed & PSP_CTRL_SELECT) {   /* the background style lives in START */
        search_open();
        return;
    }
    if ((pressed & PSP_CTRL_TRIANGLE) && g) {
        g->favorite ^= 1;
        audio_sfx(SFX_FAV);
        toast(g->favorite ? TR("Añadido a favoritos", "Added to favorites") : TR("Quitado de favoritos", "Removed from favorites"));
        meta_save();
        if (g_cfg.category == CAT_FAVORITES) view_build(keep);
    }
    if ((pressed & PSP_CTRL_CROSS) && g) {
        S.launching = 1;
        S.launch_t = 0;
        audio_sfx(SFX_LAUNCH);
    }
}

/* ------------------------------------------------------------------ update */

static void bg_free(BgLayer *L)
{
    tex_free(L->art);
    tex_free(L->amb);
    memset(L, 0, sizeof(*L));
    L->game = -1;
}

static void update_background(float dt)
{
    ArtResult r;
    if (loader_take_art(&r)) {
        Game *g = focused();
        if (g && r.game == S.order[S.sel] && r.game != S.cur.game) {
            bg_free(&S.prev);
            S.prev = S.cur;
            S.prev.alpha = 1.f;
            S.cur.game = r.game;
            S.cur.art = r.art;
            S.cur.amb = r.ambient;
            S.cur.accent = r.accent;
            S.cur.alpha = 0.f;
        } else {
            tex_free(r.art);
            tex_free(r.ambient);
        }
    }
    S.cur.alpha = approach(S.cur.alpha, 1.f, 5.f, dt);
    if (S.cur.alpha > 0.995f && S.prev.game >= 0) bg_free(&S.prev);

    /* accent colour follows the background, or the icon while art loads */
    u32 target = RGBA(90, 140, 255, 255);
    Game *g = focused();
    if (g && S.cur.game == S.order[S.sel]) target = S.cur.accent;
    else if (g && g->icon_state == ICON_READY) target = g->icon_accent;
    else if (S.cur.game >= 0) target = S.cur.accent;
    S.acc_r = approach(S.acc_r, COL_R(target), 4.f, dt);
    S.acc_g = approach(S.acc_g, COL_G(target), 4.f, dt);
    S.acc_b = approach(S.acc_b, COL_B(target), 4.f, dt);
}

static int game_by_path(const char *path)
{
    for (int i = 0; path[0] && i < g_games.count; i++)
        if (strcmp(g_games.items[i].path, path) == 0) return i;
    return -1;
}

/* The storage check found changes since the cached list: switch to the real
 * list, keeping the focus and background on the same games where possible. */
static void adopt_new_list(void)
{
    char keep[256] = "", cur[256] = "", prev[256] = "";
    if (focused()) str_copy(keep, focused()->path, sizeof(keep));
    if (S.cur.game >= 0 && S.cur.game < g_games.count) str_copy(cur, g_games.items[S.cur.game].path, sizeof(cur));
    if (S.prev.game >= 0 && S.prev.game < g_games.count) str_copy(prev, g_games.items[S.prev.game].path, sizeof(prev));

    if (S.detail_open) { S.detail_open = 0; S.detail_t = 0; }
    detail_free();
    S.detail_game = -1;
    audio_music_want(-1);

    loader_adopt_list();
    meta_apply();
    int fresh = seen_apply();
    xfree(S.order);
    S.order = NULL;
    S.cur.game = game_by_path(cur);
    S.prev.game = game_by_path(prev);
    S.art_requested = -1;
    view_build(game_by_path(keep));

    /* games that just arrived: say so, and after a USB copy go to them */
    int from_usb = S.usb_rescan;
    S.usb_rescan = 0;
    if (!fresh) return;
    char msg[96];
    if (fresh == 1) snprintf(msg, sizeof(msg), "%s", TR("1 juego nuevo", "1 new game"));
    else snprintf(msg, sizeof(msg), TR("%d juegos nuevos", "%d new games"), fresh);
    toast(msg);
    if (!from_usb) return;
    int newest = -1;
    for (int i = 0; i < g_games.count; i++)
        if (is_new(&g_games.items[i]) && (newest < 0 || g_games.items[i].added > g_games.items[newest].added)) newest = i;
    if (newest < 0) return;
    if (!in_category(&g_games.items[newest], g_cfg.category)) g_cfg.category = CAT_ALL;
    view_build(newest);
}

static void do_launch(void)
{
    Game *g = focused();
    if (!g) return;
    g->last_played = (u32)time(NULL);
    str_copy(g_cfg.last_path, g->path, sizeof(g_cfg.last_path));
    meta_save();
    config_save();
    cpu_request(g->cpu);
    playing_request(g);      /* orbitboot.prx times the game under this path */
    plugins_prepare_launch(g);

    int r = launch_game(g);
    cpu_request(CPU_AUTO);   /* only reached on failure: drop the request */
    playing_request(NULL);
    plugins_restore();       /* and put the CFW plugin list back */
    /* only reached on failure */
    char msg[96];
    if (r == LAUNCH_ERR_NO_CFW || !launch_cfw_available())
        snprintf(msg, sizeof(msg), "%s", TR("No se detecta CFW (ARK-4 / PRO): no se puede iniciar",
                                           "No CFW found (ARK-4 / PRO): cannot start"));
    else if (r == LAUNCH_ERR_NO_CORE)
        snprintf(msg, sizeof(msg), TR("Falta RetroArch con el núcleo %s", "RetroArch with the %s core is missing"), launch_core_name(g));
    else
        snprintf(msg, sizeof(msg), TR("Error al iniciar el juego (0x%08X)", "Could not start the game (0x%08X)"), (unsigned)r);
    toast(msg);
    S.launching = 0;
    S.launch_t = 0;
}

static void update(float dt)
{
    S.time += dt;
    S.now = (u32)time(NULL);
    S.intro = clampf(S.intro + dt / 0.6f, 0, 1);
    S.title_t = clampf(S.title_t + dt / 0.22f, 0, 1);
    S.letter_t = fmaxf(0, S.letter_t - dt);
    S.toast_t = fmaxf(0, S.toast_t - dt);
    S.scroll = approach(S.scroll, (float)S.sel, 13.f, dt);
    if (absf(S.scroll - S.sel) < 0.001f) S.scroll = (float)S.sel;
    {   /* parallax: the far layers sit by list position and trail the scroll */
        float pos = S.count > 1 ? S.scroll / (S.count - 1) : 0.5f;
        float vel = dt > 0 ? (S.scroll - S.par_last) / dt : 0;
        S.par_last = S.scroll;
        float target = -(pos - 0.5f) * 26.f + clampf(-vel * 1.4f, -9.f, 9.f);
        S.par = approach(S.par, target, 3.5f, dt);
    }
    S.settle += dt;
    update_particles(dt);

    if (S.count) {
        loader_set_focus(S.order, S.count, S.sel);
        int game = S.order[S.sel];
        if (S.settle > 0.14f && S.art_requested != game) {
            S.art_requested = game;
            loader_request_art(game);
        }
        S.evict_t += dt;
        if (S.evict_t > 0.5f) {
            S.evict_t = 0;
            loader_evict_icons(S.order, S.count, S.sel, 22);
        }
    }
    update_background(dt);
    update_sleep(dt);

    S.detail_t = clampf(S.detail_t + (S.detail_open ? dt : -dt) / 0.22f, 0, 1);
    S.menu_t = clampf(S.menu_t + (S.menu_open ? dt : -dt) / 0.2f, 0, 1);
    S.confirm_t = S.confirm ? S.confirm_t + dt : 0;
    usb_update(dt);
    DetailResult dr;
    if (loader_take_detail(&dr)) {
        if (S.detail_open && dr.game == S.detail_game) {
            detail_free();
            S.det = dr;
            S.detail_ready = 1;
        } else {
            tex_free(dr.pic0);
            tex_free(dr.save_icon);
        }
    }

    /* the focused game's SND0 plays once the focus has rested a moment */
    int want = -1;
    if (g_cfg.music && S.count && S.settle > 0.9f && S.sleep <= 0.f && !S.launching && !S.usb)
        want = S.order[S.sel];
    audio_music_want(want);

    if (S.launching) {
        S.launch_t += dt;
        if (S.launch_t >= 0.5f) do_launch();
    }
}

/* -------------------------------------------------------------------- main */

void ui_run(volatile int *exit_requested)
{
    memset(&S, 0, sizeof(S));
    S.cur.game = S.prev.game = -1;
    S.art_requested = -1;
    S.title_game = -1;
    S.acc_r = 90; S.acc_g = 140; S.acc_b = 255;
    S.cpu_mhz = 333;
    S.detail_game = -1;
    S.was_online = scePowerIsPowerOnline() > 0;
    audio_set_enabled(g_cfg.sounds, g_cfg.music);
    srand((unsigned)now_us());
    init_particles();

    sceCtrlSetSamplingCycle(0);
    sceCtrlSetSamplingMode(PSP_CTRL_MODE_ANALOG);

    u64 last = now_us();
    while (!*exit_requested && !loader_scan_done()) {
        u64 t = now_us();
        S.time += (t - last) / 1e6f;
        last = t;
        draw_splash();
    }
    if (*exit_requested) return;
    boot_mark("scan done");

    if (g_cfg.category < 0 || g_cfg.category >= CAT_COUNT) g_cfg.category = CAT_ALL;
    meta_apply();
    S.now = (u32)time(NULL);
    seen_apply();
    boot_mark("meta");
    int keep = -1;
    for (int i = 0; i < g_games.count && g_cfg.last_path[0]; i++)
        if (strcmp(g_games.items[i].path, g_cfg.last_path) == 0) { keep = i; break; }
    view_build(keep);
    if (!S.count && g_cfg.category != CAT_ALL) {
        g_cfg.category = CAT_ALL;
        view_build(keep);
    }
    boot_mark("view");
    /* swallow buttons held while the splash was up */
    SceCtrlData pad;
    sceCtrlPeekBufferPositive(&pad, 1);
    S.prev_buttons = pad.Buttons;

    last = now_us();
    int boot_stage = 0;
    while (!*exit_requested) {
        u64 t = now_us();
        float dt = clampf((t - last) / 1e6f, 0.f, 0.1f);
        last = t;

        S.closed = slide_closed();
#ifdef ORBIT_DEMO_SLIDE
        S.closed |= S.demo_closed;
#endif
        if (S.usb) S.closed = 0;   /* the USB screen stays up with the slider shut */
        if (loader_list_changed()) adopt_new_list();
        handle_input(dt);
        if (boot_stage == 0) boot_mark("input");
        update(dt);
        if (boot_stage == 0) boot_mark("update");

        if (S.screen_off) {                 /* backlight off: just poll */
            sceKernelDelayThread(60000);
            continue;
        }
        gfx_begin(RGBA(8, 8, 14, 255));
        if (S.sleep < 0.5f) {
            draw_background();
            draw_carousel();
            draw_info();
            draw_top_bar();
            draw_detail();
            draw_bottom_bar();
            draw_menu(dt);
            draw_usb();
            draw_overlays();
            if (S.sleep > 0) draw_rect(0, 0, SCR_W, SCR_H, RGBA(0, 0, 0, (int)(255 * S.sleep * 2)));
        } else {
            draw_sleep_screen();
            if (S.night_t > 0.01f) {   /* night: warm and dim */
                float n = S.night_t;
                gfx_blend_multiply(1);
                draw_rect(0, 0, SCR_W, SCR_H, RGBA((int)(255 - 105 * n), (int)(255 - 160 * n), (int)(255 - 200 * n), 255));
                gfx_blend_multiply(0);
            }
            float black = fmaxf(S.sleep < 1 ? (1 - S.sleep) * 2 : 0, S.off_fade);
            if (black > 0) draw_rect(0, 0, SCR_W, SCR_H, RGBA(0, 0, 0, (int)(255 * black)));
        }
        gfx_end();
        if (boot_stage == 0) { boot_mark("first frame"); boot_stage = 1; }
        if (boot_stage == 1 && !S.usb && (!focused() || focused()->icon_state >= ICON_READY)) {
            char p[300];
            boot_mark("focus icon");
            snprintf(p, sizeof(p), "%s/boot.log", config_dir());
            boot_log_write(p);
            boot_stage = 2;
        }
        if (boot_stage >= 2 || S.time > 4.f) text_load_alt_async();
        if (boot_stage == 2 && !S.usb && loader_list_verified()) {
            char p[300];
            snprintf(p, sizeof(p), "%s/boot.log", config_dir());
            boot_log_write(p);
            boot_stage = 3;
        }
        /* once more a few seconds in, for the background threads' marks */
        static u64 boot_t0;
        if (!boot_t0) boot_t0 = t;
        if (boot_stage == 3 && !S.usb && t - boot_t0 > 6000000) {
            char p[300];
            snprintf(p, sizeof(p), "%s/boot.log", config_dir());
            boot_log_write(p);
            boot_stage = 4;
        }
        if (S.off_fade >= 1.f && !S.screen_off) {
            slide_backlight(0);
            S.screen_off = 1;
        }
        if (S.sleep >= 1.f) sceDisplayWaitVblankStart();   /* 30 fps is plenty for a clock */
    }
    usb_leave();   /* HOME while connected */
    screen_wake();
    set_cpu(333);

    Game *g = focused();
    if (g) str_copy(g_cfg.last_path, g->path, sizeof(g_cfg.last_path));
    config_save();
}
