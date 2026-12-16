#include "ui.h"
#include "config.h"
#include "games.h"
#include "gfx.h"
#include "launch.h"
#include "loader.h"
#include "clockface.h"
#include "audio.h"
#include "slide.h"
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

enum { CAT_RECENT, CAT_ALL, CAT_PSP, CAT_PS1, CAT_GB, CAT_GBA, CAT_HOMEBREW, CAT_FAVORITES, CAT_COUNT };
static const char *k_cat_names[CAT_COUNT] = { "Continuar", "Todos", "PSP", "PS1", "GB", "GBA", "Homebrew", "Favoritos" };
static const char *k_clock_names[4] = { "Trazos", "Analógico", "Flip", "Minimal" };
#define RECENT_MAX 8
#ifdef ORBIT_DEMO_SLIDE
#define SCREEN_OFF_AFTER 12.f     /* seconds closed before the backlight goes off */
#else
#define SCREEN_OFF_AFTER 120.f
#endif
static const char *k_bg_names[3] = { "Dinámico", "Ambiente", "Minimal" };
static const char *k_sort_names[2] = { "A-Z", "Recientes" };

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
    float settle;          /* seconds since the focus last moved */
    int   art_requested;

    BgLayer cur, prev;
    float acc_r, acc_g, acc_b;

    float time;
    float intro;           /* 0..1 fade-in after scan */
    float title_t;         /* 0..1 title transition */
    int   title_game;
    char  title_fit[256];

    float tab_x, tab_w, tab_scroll;
    int   cat_n[CAT_COUNT]; /* games per console tab; empty ones are hidden */
    float letter_t;        /* letter-jump overlay timer */
    char  letter[4];

    char  toast[96];
    float toast_t;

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
    float burn_x, burn_y;  /* clock screen drift against burn-in */

    int   menu_open;       /* START menu */
    float menu_t;
    int   menu_sel;
    int   menu_dirty;      /* the list must be rebuilt when it closes */

    int   detail_open;
    float detail_t;
    int   detail_game;
    int   detail_ready;
    DetailResult det;
#ifdef ORBIT_DEMO_SLIDE
    int   demo_closed;
#endif
} S;

static const char *k_days[7] = { "Domingo", "Lunes", "Martes", "Miércoles", "Jueves", "Viernes", "Sábado" };
static const char *k_months[12] = { "enero", "febrero", "marzo", "abril", "mayo", "junio", "julio",
                                    "agosto", "septiembre", "octubre", "noviembre", "diciembre" };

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
    if (m < 1) snprintf(out, cap, "hace un momento");
    else if (h < 1) snprintf(out, cap, "hace %d min", (int)m);
    else if (h < 18) snprintf(out, cap, "hace %d h", (int)h);
    else if (d < 2) snprintf(out, cap, "ayer");
    else if (d < 14) snprintf(out, cap, "hace %d días", (int)d);
    else if (d < 60) snprintf(out, cap, "hace %d semanas", (int)(d / 7));
    else snprintf(out, cap, "hace %d meses", (int)(d / 30));
}

static void played_ago(const Game *g, char *out, int cap)
{
    if (!g->last_played) { snprintf(out, cap, "Nunca desde Orbit"); return; }
    rel_time((s64)time(NULL) - (s64)g->last_played, out, cap);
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

static int cmp_games(const void *a, const void *b)
{
    const Game *ga = &g_games.items[*(const int *)a];
    const Game *gb = &g_games.items[*(const int *)b];
    if ((g_cfg.sort_mode == 1 || g_cfg.category == CAT_RECENT) && ga->last_played != gb->last_played)
        return ga->last_played > gb->last_played ? -1 : 1;
    int r = strcasecmp(ga->title, gb->title);
    return r ? r : strcmp(ga->path, gb->path);
}

static int in_category(const Game *g, int cat)
{
    if (g->hidden && !g_cfg.show_hidden) return 0;
    switch (cat) {
    case CAT_PSP:       return g->type == GAME_ISO || g->type == GAME_PSN;
    case CAT_PS1:       return g->type == GAME_PS1;
    case CAT_GB:        return g->type == GAME_GB || g->type == GAME_GBC;
    case CAT_GBA:       return g->type == GAME_GBA;
    case CAT_HOMEBREW:  return g->type == GAME_HOMEBREW;
    case CAT_FAVORITES: return g->favorite;
    case CAT_RECENT:    return g->last_played != 0;
    default:            return 1;
    }
}

/* Continuar, Todos and Favoritos always show; console tabs only with games. */
static int cat_visible(int cat)
{
    if (cat == CAT_RECENT || cat == CAT_ALL || cat == CAT_FAVORITES) return 1;
    return S.cat_n[cat] > 0;
}

static void count_categories(void)
{
    memset(S.cat_n, 0, sizeof(S.cat_n));
    for (int i = 0; i < g_games.count; i++)
        for (int c = CAT_PSP; c <= CAT_HOMEBREW; c++)
            if (in_category(&g_games.items[i], c)) S.cat_n[c]++;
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
        float x = (SCR_W - w) * 0.5f + sinf(t * 0.13f) * 26.f;
        float y = (SCR_H - h) * 0.5f + cosf(t * 0.11f) * 16.f;
        u32 c = RGBA(255, 255, 255, (int)(255 * a));
        draw_tex_ex(tx, x, y, w, h, 0.5f, 0.5f, u1, v1, c, c, c, c);
        /* mirrored counter-moving layer: gives the "breathing" aurora feel */
        k = 1.65f; w = SCR_W * k; h = SCR_H * k;
        x = (SCR_W - w) * 0.5f + sinf(t * 0.09f + 2.1f) * -34.f;
        y = (SCR_H - h) * 0.5f + sinf(t * 0.07f + 0.7f) * 22.f;
        c = RGBA(255, 255, 255, (int)(95 * a));
        draw_tex_ex(tx, x, y, w, h, u1, v1, 0.5f, 0.5f, c, c, c, c);
    }
    if (with_art && L->art) {
        /* slow Ken Burns pan/zoom over the real artwork */
        float k = 1.05f + 0.04f * (0.5f + 0.5f * sinf(t * 0.09f));
        float w = SCR_W * k, h = SCR_H * k;
        float x = (SCR_W - w) * 0.5f + sinf(t * 0.06f) * 9.f;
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
        draw_soft_dot(p->x, p->y, p->r, accent((0.10f + 0.20f * tw) * k));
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
}

static void draw_carousel(void)
{
    if (!S.count) {
        float a = ease_out_cubic(S.intro);
        const char *msg = g_cfg.category == CAT_FAVORITES ? "Pulsa triángulo en un juego para marcarlo favorito"
                        : g_cfg.category == CAT_RECENT    ? "Los juegos que lances desde Orbit aparecerán aquí"
                                                          : "No hay juegos en esta categoría";
        text_draw_shadow(FONT_BOLD, SCR_W / 2, CAR_Y, 0.8f, RGBA(255, 255, 255, (int)(230 * a)), SHADOW, TEXT_CENTER,
                         g_games.count ? "Nada por aquí" : "No se encontraron juegos");
        text_draw_shadow(FONT_REGULAR, SCR_W / 2, CAR_Y + 20, 0.6f, RGBA(255, 255, 255, (int)(170 * a)), SHADOW,
                         TEXT_CENTER, g_games.count ? msg : "Copia ISO/CSO en /ISO, juegos en /PSP/GAME o ROMs en /ROMS");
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

    if (S.title_game != S.order[S.sel]) {
        S.title_game = S.order[S.sel];
        text_fit(FONT_BOLD, 0.92f, 440.f, g->title, S.title_fit, sizeof(S.title_fit));
    }
    text_draw_shadow(FONT_BOLD, SCR_W / 2, 206 + dy, 0.92f, RGBA(255, 255, 255, (int)(255 * a)), SHADOW,
                     TEXT_CENTER, S.title_fit);

    /* meta line: [type pill]  storage · disc id */
    char info[96];
    if (g_cfg.category == CAT_RECENT) {
        char ago[32];
        played_ago(g, ago, sizeof(ago));
        snprintf(info, sizeof(info), "%s  \xC2\xB7  Jugado %s", game_store_label(g), ago);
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
    if (pct >= 0) {
        status_x -= 30;
        draw_battery_icon(status_x, 11, a, pct);
    }

    const float size = 0.56f, gap = 12.f, fade = 18.f;
    float lw = draw_key_pill("L", 18, 16, a);
    float rw = text_width(FONT_BOLD, 0.42f, "R") + 10;
    float x0 = 18 + lw + 6, x1 = status_x - 12 - rw - 6;   /* the strip */

    float total = 0, on_x = 0, on_w = 0;
    for (int i = 0; i < CAT_COUNT; i++) {
        if (!cat_visible(i)) continue;
        float w = text_width(i == g_cfg.category ? FONT_BOLD : FONT_REGULAR, size, k_cat_names[i]);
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
    for (int i = 0; i < CAT_COUNT; i++) {
        if (!cat_visible(i)) continue;
        int on = i == g_cfg.category;
        float w = text_width(on ? FONT_BOLD : FONT_REGULAR, size, k_cat_names[i]);
        /* fade only towards an end with more tabs past it */
        float dist = 1e9f;
        if (S.tab_scroll > 0.5f) dist = x - x0;
        if (S.tab_scroll < total - span - 0.5f) dist = fminf(dist, x1 - (x + w));
        float k = total > span ? clampf((dist + fade * 0.5f) / fade, 0, 1) : 1.f;
        if (k > 0)
            text_draw_shadow(on ? FONT_BOLD : FONT_REGULAR, x, 20, size,
                             RGBA(255, 255, 255, (int)((on ? 255 : 150) * a * k)), SHADOW, TEXT_LEFT, k_cat_names[i]);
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
    x = text_draw_shadow(FONT_REGULAR, x + 11, cy + 4, 0.52f, tc, SHADOW, TEXT_LEFT, "Jugar") + 15;
    draw_button(BTN_TRIANGLE, x, cy, a);
    x = text_draw_shadow(FONT_REGULAR, x + 11, cy + 4, 0.52f, tc, SHADOW, TEXT_LEFT, "Favorito") + 15;
    draw_button(BTN_CIRCLE, x, cy, a);
    x = text_draw_shadow(FONT_REGULAR, x + 11, cy + 4, 0.52f, tc, SHADOW, TEXT_LEFT,
                         S.detail_open ? "Cerrar" : "Ficha") + 15;
    if (S.detail_open) return;
    draw_button(BTN_SQUARE, x, cy, a);
    x = text_draw_shadow(FONT_REGULAR, x + 11, cy + 4, 0.52f, tc, SHADOW, TEXT_LEFT, k_sort_names[g_cfg.sort_mode]) + 13;
    x += draw_key_pill("START", x - 6, cy, a) + 2;
    text_draw_shadow(FONT_REGULAR, x, cy + 4, 0.52f, tc, SHADOW, TEXT_LEFT, "Opciones");

    if (S.count) {
        snprintf(buf, sizeof(buf), "%d / %d", S.sel + 1, S.count);
        text_draw_shadow(FONT_REGULAR, SCR_W - 18, cy + 4, 0.52f, RGBA(255, 255, 255, (int)(150 * a)), SHADOW,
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
    snprintf(buf, sizeof(buf), "Buscando juegos...  %d", loader_scan_progress());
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
    const char *labels[4] = { "ID", "Tamaño", "Lugar", "Jugado" };
    for (int i = 0; i < 4; i++) {
        float ry = by + 56 + i * 15.5f;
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
        }
        text_draw(FONT_REGULAR, tx, ry, 0.5f, dim, TEXT_LEFT, labels[i]);
        text_draw_fit(FONT_REGULAR, tx + 56, ry, 0.52f, white, 0, TEXT_LEFT, tw - 56, val);
    }

    /* latest save */
    float sy = by + bh + 12;
    draw_rect(px + 14, sy, pw - 28, 1, RGBA(255, 255, 255, (int)(28 * a)));
    sy += 10;
    if (!S.detail_ready) {
        text_draw(FONT_REGULAR, px + 14, sy + 20, 0.52f, dim, TEXT_LEFT, "Buscando partidas guardadas...");
        return;
    }
    if (!S.det.has_save) {
        text_draw(FONT_REGULAR, px + 14, sy + 20, 0.52f, dim, TEXT_LEFT, "Sin partidas guardadas");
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
    snprintf(head, sizeof(head), "Partida guardada  \xC2\xB7  %s", ago);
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

enum { MI_FAV, MI_CPU, MI_HIDE, MI_BG, MI_SORT, MI_SOUNDS, MI_MUSIC, MI_SHOW_HIDDEN, MI_CLOCK, MI_COUNT };
#define MI_FIRST_GLOBAL MI_BG
static const char *k_menu_labels[MI_COUNT] = {
    "Favorito", "Velocidad CPU", "Ocultar juego",
    "Fondo", "Orden", "Sonidos", "Música", "Mostrar ocultos", "Reloj con tapa cerrada",
};
static const char *k_cpu_names[CPU_COUNT] = { "Auto", "222 MHz", "266 MHz", "333 MHz" };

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

static int menu_item_enabled(int i)
{
    return i >= MI_FIRST_GLOBAL || focused() != NULL;
}

static void menu_value(int i, char *out, int cap)
{
    Game *g = focused();
    switch (i) {
    case MI_FAV:         snprintf(out, cap, "%s", g && g->favorite ? "Sí" : "No"); break;
    case MI_CPU:         snprintf(out, cap, "%s", k_cpu_names[g ? g->cpu % CPU_COUNT : 0]); break;
    case MI_HIDE:        snprintf(out, cap, "%s", g && g->hidden ? "Sí" : "No"); break;
    case MI_BG:          snprintf(out, cap, "%s", k_bg_names[g_cfg.bg_mode % 3]); break;
    case MI_SORT:        snprintf(out, cap, "%s", k_sort_names[g_cfg.sort_mode & 1]); break;
    case MI_SOUNDS:      snprintf(out, cap, "%s", g_cfg.sounds ? "Sí" : "No"); break;
    case MI_MUSIC:       snprintf(out, cap, "%s", g_cfg.music ? "Sí" : "No"); break;
    case MI_SHOW_HIDDEN: snprintf(out, cap, "%s", g_cfg.show_hidden ? "Sí" : "No"); break;
    case MI_CLOCK:       snprintf(out, cap, "%s", k_clock_names[g_cfg.clock_style & 3]); break;
    default:             out[0] = 0; break;
    }
}

static void menu_open(void)
{
    S.menu_open = 1;
    S.menu_dirty = 0;
    if (!menu_item_enabled(S.menu_sel)) S.menu_sel = MI_FIRST_GLOBAL;
    g_free_ef = g_free_ms = -1;
    free_space_refresh();
    audio_sfx(SFX_OPEN);
}

static void menu_close(void)
{
    S.menu_open = 0;
    audio_sfx(SFX_CLOSE);
    if (!S.menu_dirty) return;
    Game *g = focused();
    int keep = g ? S.order[S.sel] : -1;
    view_build(keep);
    if (g && g->hidden && !g_cfg.show_hidden) toast("Juego oculto: Mostrar ocultos lo devuelve");
}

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
    case MI_HIDE:
        g->hidden ^= 1;
        meta_save();
        S.menu_dirty = 1;
        break;
    case MI_BG:          g_cfg.bg_mode = (g_cfg.bg_mode + d + 3) % 3; break;
    case MI_SORT:        g_cfg.sort_mode ^= 1; S.menu_dirty = 1; break;
    case MI_SOUNDS:      g_cfg.sounds ^= 1; break;
    case MI_MUSIC:       g_cfg.music ^= 1; break;
    case MI_SHOW_HIDDEN: g_cfg.show_hidden ^= 1; S.menu_dirty = 1; break;
    case MI_CLOCK:       g_cfg.clock_style = (g_cfg.clock_style + d + 4) & 3; clockface_reset(); break;
    }
    if (i >= MI_FIRST_GLOBAL) {
        audio_set_enabled(g_cfg.sounds, g_cfg.music);
        config_save();
    }
    audio_sfx(SFX_MOVE);
}

static void menu_input(u32 pressed, u32 b, float dt)
{
    int dir = 0;
    if (repeat(&S.rep_u, b & PSP_CTRL_UP, dt)) dir = -1;
    if (repeat(&S.rep_d, b & PSP_CTRL_DOWN, dt)) dir = 1;
    if (dir) {
        int i = S.menu_sel;
        do i = (i + dir + MI_COUNT) % MI_COUNT; while (!menu_item_enabled(i));
        if (i != S.menu_sel) { S.menu_sel = i; audio_sfx(SFX_MOVE); }
    }
    if (pressed & (PSP_CTRL_RIGHT | PSP_CTRL_CROSS)) menu_change(S.menu_sel, 1);
    if (pressed & PSP_CTRL_LEFT) menu_change(S.menu_sel, -1);
    if (pressed & (PSP_CTRL_CIRCLE | PSP_CTRL_START)) menu_close();
}

static void free_label(char *out, int cap, const char *name, int tenths)
{
    if (tenths == -1) snprintf(out, cap, "%s  \xC2\xB7  ...", name);
    else snprintf(out, cap, "%s  \xC2\xB7  %d,%d GB libres", name, tenths / 10, tenths % 10);
}

static void draw_menu(void)
{
    if (S.menu_t <= 0.f) return;
    float e = ease_out_cubic(S.menu_t), a = e;
    draw_rect(0, 0, SCR_W, SCR_H, RGBA(0, 0, 0, (int)(120 * e)));

    const float pw = 228, row = 15.f;
    float px = SCR_W - pw - 10 + (1.f - e) * 40.f, py = 32, ph = 230;
    draw_glow(px, py + 6, pw, ph, 16, RGBA(0, 0, 0, (int)(160 * a)));
    draw_round_rect(px, py, pw, ph, 14, RGBA(14, 14, 22, (int)(240 * a)));
    draw_ring(px, py, pw, ph, 14, 0, accent(0.45f * a));
    u32 white = RGBA(255, 255, 255, (int)(240 * a)), dim = RGBA(255, 255, 255, (int)(120 * a));

    Game *g = focused();
    float y = py + 20, lx = px + 14, rx = px + pw - 14;
    text_draw_fit(FONT_BOLD, lx, y, 0.5f, accent(a), 0, TEXT_LEFT, pw - 28, g ? g->title : "Ningún juego");
    y += 8;
    for (int i = 0; i < MI_COUNT; i++) {
        if (i == MI_FIRST_GLOBAL) {
            y += 6;
            draw_rect(lx, y, pw - 28, 1, RGBA(255, 255, 255, (int)(28 * a)));
            y += 14;
            text_draw(FONT_BOLD, lx, y, 0.5f, accent(a), TEXT_LEFT, "Orbit");
            y += 6;
        }
        int on = i == S.menu_sel, en = menu_item_enabled(i);
        if (on) draw_round_rect(px + 6, y + 1, pw - 12, row, 7, RGBA(255, 255, 255, (int)(24 * a)));
        u32 c = !en ? RGBA(255, 255, 255, (int)(60 * a)) : on ? white : RGBA(255, 255, 255, (int)(185 * a));
        text_draw(on ? FONT_BOLD : FONT_REGULAR, lx, y + 12, 0.5f, c, TEXT_LEFT, k_menu_labels[i]);
        char val[32], shown[40];
        menu_value(i, val, sizeof(val));
        if (on && en) snprintf(shown, sizeof(shown), "\xE2\x80\xB9 %s \xE2\x80\xBA", val);
        else snprintf(shown, sizeof(shown), "%s", val);
        text_draw(FONT_REGULAR, rx, y + 12, 0.5f, on && en ? accent(a) : c, TEXT_RIGHT, shown);
        y += row;
    }

    /* storage */
    char buf[64];
    y = py + ph - 24;
    draw_rect(lx, y - 9, pw - 28, 1, RGBA(255, 255, 255, (int)(28 * a)));
    free_label(buf, sizeof(buf), "Interna", g_free_ef);
    if (g_free_ef != -2) text_draw(FONT_REGULAR, lx, y + 3, 0.46f, dim, TEXT_LEFT, buf);
    if (g_free_ms != -2) {
        free_label(buf, sizeof(buf), "M2", g_free_ms);
        text_draw(FONT_REGULAR, lx, y + 16, 0.46f, dim, TEXT_LEFT, buf);
    }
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
    if (charging) snprintf(buf, sizeof(buf), "Cargando  \xC2\xB7  %d %%", pct);
    else if (online && pct >= 99) snprintf(buf, sizeof(buf), "Carga completa");
    else if (pct <= LOW_BATTERY) snprintf(buf, sizeof(buf), "Batería baja  \xC2\xB7  %d %%", pct);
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

static void draw_sleep_screen(void)
{
    ScePspDateTime now;
    memset(&now, 0, sizeof(now));
    int ok = sceRtcGetCurrentClockLocalTime(&now) >= 0;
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
        draw_particles(0.6f);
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
        snprintf(buf, sizeof(buf), "%s, %d de %s", k_days[(wd % 7 + 7) % 7], now.day,
                 k_months[(now.month + 11) % 12]);
        text_draw_shadow(FONT_REGULAR, cx, date_y + oy, date_size, RGBA(255, 255, 255, style == 3 ? 150 : 215), SHADOW,
                         TEXT_CENTER, buf);
    }
    draw_power_row(cx, 222 + oy);
    draw_last_game(cx, 30 + oy, clampf(1.f - S.style_t / 0.3f, 0, 1) * (style == 3 ? 0.7f : 1.f));

    if (S.style_t > 0) {   /* style name after L/R */
        float a = clampf(S.style_t / 0.3f, 0, 1);
        const char *name = k_clock_names[style];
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
    if (g_cfg.sort_mode == 1 || g_cfg.category == CAT_RECENT) { move_to(S.sel + dir * 5); return; }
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
            toast(g->favorite ? "Añadido a favoritos" : "Quitado de favoritos");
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
        int c = g_cfg.category;
        do c = (c + d + CAT_COUNT) % CAT_COUNT; while (!cat_visible(c));
        g_cfg.category = c;
        view_build(keep);
        S.title_t = 0;
        audio_sfx(SFX_TAB);
        config_save();
    }
    if (pressed & PSP_CTRL_SQUARE) {
        g_cfg.sort_mode ^= 1;
        view_build(keep);
        audio_sfx(SFX_TAB);
        toast(g_cfg.sort_mode ? "Ordenado por jugados recientemente" : "Ordenado alfabéticamente");
        config_save();
    }
    if (pressed & PSP_CTRL_SELECT) {
        g_cfg.bg_mode = (g_cfg.bg_mode + 1) % 3;
        audio_sfx(SFX_OPEN);
        config_save();
    }
    if ((pressed & PSP_CTRL_TRIANGLE) && g) {
        g->favorite ^= 1;
        audio_sfx(SFX_FAV);
        toast(g->favorite ? "Añadido a favoritos" : "Quitado de favoritos");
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
    xfree(S.order);
    S.order = NULL;
    S.cur.game = game_by_path(cur);
    S.prev.game = game_by_path(prev);
    S.art_requested = -1;
    view_build(game_by_path(keep));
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

    int r = launch_game(g);
    cpu_request(CPU_AUTO);   /* only reached on failure: drop the request */
    /* only reached on failure */
    char msg[96];
    if (r == LAUNCH_ERR_NO_CFW || !launch_cfw_available())
        snprintf(msg, sizeof(msg), "No se detecta CFW (ARK-4 / PRO): no se puede iniciar");
    else if (r == LAUNCH_ERR_NO_CORE)
        snprintf(msg, sizeof(msg), "Falta RetroArch con el núcleo %s", launch_core_name(g));
    else
        snprintf(msg, sizeof(msg), "Error al iniciar el juego (0x%08X)", (unsigned)r);
    toast(msg);
    S.launching = 0;
    S.launch_t = 0;
}

static void update(float dt)
{
    S.time += dt;
    S.intro = clampf(S.intro + dt / 0.6f, 0, 1);
    S.title_t = clampf(S.title_t + dt / 0.22f, 0, 1);
    S.letter_t = fmaxf(0, S.letter_t - dt);
    S.toast_t = fmaxf(0, S.toast_t - dt);
    S.scroll = approach(S.scroll, (float)S.sel, 13.f, dt);
    if (absf(S.scroll - S.sel) < 0.001f) S.scroll = (float)S.sel;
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
    if (g_cfg.music && S.count && S.settle > 0.9f && S.sleep <= 0.f && !S.launching)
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
            draw_menu();
            draw_overlays();
            if (S.sleep > 0) draw_rect(0, 0, SCR_W, SCR_H, RGBA(0, 0, 0, (int)(255 * S.sleep * 2)));
        } else {
            draw_sleep_screen();
            float black = fmaxf(S.sleep < 1 ? (1 - S.sleep) * 2 : 0, S.off_fade);
            if (black > 0) draw_rect(0, 0, SCR_W, SCR_H, RGBA(0, 0, 0, (int)(255 * black)));
        }
        gfx_end();
        if (boot_stage == 0) { boot_mark("first frame"); boot_stage = 1; }
        if (boot_stage == 1 && (!focused() || focused()->icon_state >= ICON_READY)) {
            char p[300];
            boot_mark("focus icon");
            snprintf(p, sizeof(p), "%s/boot.log", config_dir());
            boot_log_write(p);
            boot_stage = 2;
        }
        if (boot_stage >= 2 || S.time > 4.f) text_load_alt_async();
        if (boot_stage == 2 && loader_list_verified()) {
            char p[300];
            snprintf(p, sizeof(p), "%s/boot.log", config_dir());
            boot_log_write(p);
            boot_stage = 3;
        }
        /* once more a few seconds in, for the background threads' marks */
        static u64 boot_t0;
        if (!boot_t0) boot_t0 = t;
        if (boot_stage == 3 && t - boot_t0 > 6000000) {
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
    screen_wake();
    set_cpu(333);

    Game *g = focused();
    if (g) str_copy(g_cfg.last_path, g->path, sizeof(g_cfg.last_path));
    config_save();
}
