#include "ui.h"
#include "config.h"
#include "games.h"
#include "gfx.h"
#include "launch.h"
#include "loader.h"
#include "clockface.h"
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

enum { CAT_ALL, CAT_PSP, CAT_PS1, CAT_HOMEBREW, CAT_FAVORITES, CAT_COUNT };
static const char *k_cat_names[CAT_COUNT] = { "Todos", "PSP", "PS1", "Homebrew", "Favoritos" };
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

    float tab_x, tab_w;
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
    int   low_clock;       /* CPU slowed down while closed */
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
    if (g_cfg.sort_mode == 1 && ga->last_played != gb->last_played)
        return ga->last_played > gb->last_played ? -1 : 1;
    int r = strcasecmp(ga->title, gb->title);
    return r ? r : strcmp(ga->path, gb->path);
}

static int in_category(const Game *g, int cat)
{
    switch (cat) {
    case CAT_PSP:       return g->type == GAME_ISO || g->type == GAME_PSN;
    case CAT_PS1:       return g->type == GAME_PS1;
    case CAT_HOMEBREW:  return g->type == GAME_HOMEBREW;
    case CAT_FAVORITES: return g->favorite;
    default:            return 1;
    }
}

/* Rebuild the filtered/sorted list, keeping keep_game focused if present. */
static void view_build(int keep_game)
{
    if (!S.order) S.order = xmalloc((g_games.count + 1) * sizeof(int));
    if (!S.order) return;
    S.count = 0;
    for (int i = 0; i < g_games.count; i++)
        if (in_category(&g_games.items[i], g_cfg.category)) S.order[S.count++] = i;
    qsort(S.order, S.count, sizeof(int), cmp_games);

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

enum { BTN_CROSS, BTN_TRIANGLE, BTN_SQUARE };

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

/* Placeholder card for games without ICON0 (or still loading). */
static void draw_card(const Game *g, float x, float y, float w, float h, float a, int loading)
{
    u32 seed = 2166136261u;
    for (const char *p = g->title; *p; p++) seed = (seed ^ (u8)*p) * 16777619u;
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
                                                          : "No hay juegos en esta categoría";
        text_draw_shadow(FONT_BOLD, SCR_W / 2, CAR_Y, 0.8f, RGBA(255, 255, 255, (int)(230 * a)), SHADOW, TEXT_CENTER,
                         g_games.count ? "Nada por aquí" : "No se encontraron juegos");
        text_draw_shadow(FONT_REGULAR, SCR_W / 2, CAR_Y + 20, 0.6f, RGBA(255, 255, 255, (int)(170 * a)), SHADOW,
                         TEXT_CENTER, g_games.count ? msg : "Copia ISO/CSO en /ISO o juegos en /PSP/GAME");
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
    if (g->disc_id[0]) snprintf(info, sizeof(info), "%s  \xC2\xB7  %s", game_store_label(g), g->disc_id);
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

static void draw_top_bar(void)
{
    float a = ease_out_cubic(S.intro);
    float x = 18;
    x += draw_key_pill("L", x, 16, a) + 8;
    float tab_target_x = 0, tab_target_w = 0;
    for (int i = 0; i < CAT_COUNT; i++) {
        int on = i == g_cfg.category;
        float w = text_width(on ? FONT_BOLD : FONT_REGULAR, 0.6f, k_cat_names[i]);
        text_draw_shadow(on ? FONT_BOLD : FONT_REGULAR, x, 20, 0.6f,
                         RGBA(255, 255, 255, (int)((on ? 255 : 150) * a)), SHADOW, TEXT_LEFT, k_cat_names[i]);
        if (on) { tab_target_x = x; tab_target_w = w; }
        x += w + 13;
    }
    draw_key_pill("R", x - 4, 16, a);
    if (S.tab_w <= 0) { S.tab_x = tab_target_x; S.tab_w = tab_target_w; }
    S.tab_x = approach(S.tab_x, tab_target_x, 14.f, 1.f / 60.f);
    S.tab_w = approach(S.tab_w, tab_target_w, 14.f, 1.f / 60.f);
    draw_round_rect(S.tab_x, 25, S.tab_w, 3, 1.5f, accent(a));

    /* clock + battery */
    ScePspDateTime now;
    char clock[8] = "--:--";
    if (sceRtcGetCurrentClockLocalTime(&now) >= 0) snprintf(clock, sizeof(clock), "%02d:%02d", now.hour, now.minute);
    text_draw_shadow(FONT_BOLD, SCR_W - 18, 20, 0.6f, RGBA(255, 255, 255, (int)(240 * a)), SHADOW, TEXT_RIGHT, clock);
    float cw = text_width(FONT_BOLD, 0.6f, clock);
    int pct = scePowerGetBatteryLifePercent();
    if (pct >= 0) draw_battery_icon(SCR_W - 18 - cw - 30, 11, a, pct);
}

static void draw_bottom_bar(void)
{
    float a = ease_out_cubic(S.intro) * 0.9f;
    float x = 26, cy = 258;
    char buf[48];
    u32 tc = RGBA(255, 255, 255, (int)(200 * a));

    draw_button(BTN_CROSS, x, cy, a);
    x = text_draw_shadow(FONT_REGULAR, x + 11, cy + 4, 0.52f, tc, SHADOW, TEXT_LEFT, "Jugar") + 16;
    draw_button(BTN_TRIANGLE, x, cy, a);
    x = text_draw_shadow(FONT_REGULAR, x + 11, cy + 4, 0.52f, tc, SHADOW, TEXT_LEFT, "Favorito") + 16;
    draw_button(BTN_SQUARE, x, cy, a);
    snprintf(buf, sizeof(buf), "Orden: %s", k_sort_names[g_cfg.sort_mode]);
    x = text_draw_shadow(FONT_REGULAR, x + 11, cy + 4, 0.52f, tc, SHADOW, TEXT_LEFT, buf) + 14;
    x += draw_key_pill("SELECT", x - 6, cy, a) + 2;
    snprintf(buf, sizeof(buf), "Fondo: %s", k_bg_names[g_cfg.bg_mode]);
    text_draw_shadow(FONT_REGULAR, x, cy + 4, 0.52f, tc, SHADOW, TEXT_LEFT, buf);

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

static void draw_sleep_screen(void)
{
    ScePspDateTime now;
    memset(&now, 0, sizeof(now));
    int ok = sceRtcGetCurrentClockLocalTime(&now) >= 0;
    float sec = now.second + now.microsecond / 1e6f;

    /* backdrop: the focused game's colours, very dark */
    if (S.cur.amb && g_cfg.bg_mode != 2) bg_layer_draw(&S.cur, 1.f, 0);
    else draw_rect_vgrad(0, 0, SCR_W, SCR_H, col_scale(accent(1), 0.25f) | 0xFF000000, RGBA(6, 6, 10, 255));
    draw_rect(0, 0, SCR_W, SCR_H, RGBA(0, 0, 0, 170));
    draw_rect_vgrad(0, 0, SCR_W, 80, RGBA(0, 0, 0, 120), RGBA(0, 0, 0, 0));
    draw_rect_vgrad(0, 180, SCR_W, 92, RGBA(0, 0, 0, 0), RGBA(0, 0, 0, 170));
    gfx_blend_additive(1);
    draw_soft_dot(SCR_W / 2, 104, 240, accent(0.14f));
    gfx_blend_additive(0);
    draw_particles(0.6f);

    const float cx = SCR_W / 2, cy = 104, h = 96;
    float rx = clockface_width(h) / 2 + 40, ry = 30;
    float moon = -1.5707963f + 6.2831853f * sec / 60.f;   /* one lap per minute */
    float colon = 0.5f + 0.5f * cosf(6.2831853f * sec);

    draw_orbit(cx, cy + 6, rx, ry, moon, 0);
    if (ok) clockface_draw(cx, cy, h, RGBA(255, 255, 255, 255), accent(0.10f), colon);
    draw_orbit(cx, cy + 6, rx, ry, moon, 1);

    char buf[64];
    if (ok) {
        int wd = sceRtcGetDayOfWeek(now.year, now.month, now.day);
        snprintf(buf, sizeof(buf), "%s, %d de %s", k_days[(wd % 7 + 7) % 7], now.day,
                 k_months[(now.month + 11) % 12]);
        text_draw_shadow(FONT_REGULAR, cx, 190, 0.74f, RGBA(255, 255, 255, 215), SHADOW, TEXT_CENTER, buf);
    }

    int pct = scePowerGetBatteryLifePercent();
    if (pct >= 0) {
        if (scePowerIsBatteryCharging()) snprintf(buf, sizeof(buf), "%d %%  ·  Cargando", pct);
        else snprintf(buf, sizeof(buf), "%d %%", pct);
        float tw = text_width(FONT_REGULAR, 0.55f, buf);
        float x0 = cx - (tw + 29) / 2;
        draw_battery_icon(x0, 226, 0.8f, pct);
        text_draw_shadow(FONT_REGULAR, x0 + 29, 235.5f, 0.55f, RGBA(255, 255, 255, 170), SHADOW, TEXT_LEFT, buf);
    }
}

static void update_sleep(float dt)
{
    float before = S.sleep;
    S.sleep = clampf(S.sleep + (S.closed ? dt : -dt) / 0.5f, 0, 1);
    if (before < 0.5f && S.sleep >= 0.5f) clockface_reset();

    if (S.sleep >= 0.5f) {
        ScePspDateTime now;
        if (sceRtcGetCurrentClockLocalTime(&now) >= 0) {
            char d[4] = { '0' + now.hour / 10, '0' + now.hour % 10, '0' + now.minute / 10, '0' + now.minute % 10 };
            clockface_update(dt, d);
        }
    }

    /* save battery while nobody can see the launcher */
    if (S.sleep >= 1.f && !S.low_clock) {
        scePowerSetClockFrequency(222, 222, 111);
        S.low_clock = 1;
    } else if (!S.closed && S.low_clock) {
        scePowerSetClockFrequency(333, 333, 166);
        S.low_clock = 0;
    }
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
}

static void jump_letter(int dir)
{
    if (!S.count) return;
    if (g_cfg.sort_mode == 1) { move_to(S.sel + dir * 5); return; }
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
    if (S.launching || S.closed || S.sleep > 0) return;

    int ax = (int)pad.Lx - 128;
    int left = (b & PSP_CTRL_LEFT) || ax < -70;
    int right = (b & PSP_CTRL_RIGHT) || ax > 70;

    if (repeat(&S.rep_l, left, dt)) move_to(S.sel - 1);
    if (repeat(&S.rep_r, right, dt)) move_to(S.sel + 1);
    if (repeat(&S.rep_u, b & PSP_CTRL_UP, dt)) jump_letter(-1);
    if (repeat(&S.rep_d, b & PSP_CTRL_DOWN, dt)) jump_letter(+1);

    Game *g = focused();
    int keep = g ? S.order[S.sel] : -1;

    if (pressed & (PSP_CTRL_LTRIGGER | PSP_CTRL_RTRIGGER)) {
        int d = (pressed & PSP_CTRL_RTRIGGER) ? 1 : -1;
        g_cfg.category = (g_cfg.category + d + CAT_COUNT) % CAT_COUNT;
        view_build(keep);
        S.title_t = 0;
        config_save();
    }
    if (pressed & PSP_CTRL_SQUARE) {
        g_cfg.sort_mode ^= 1;
        view_build(keep);
        toast(g_cfg.sort_mode ? "Ordenado por jugados recientemente" : "Ordenado alfabéticamente");
        config_save();
    }
    if (pressed & PSP_CTRL_SELECT) {
        g_cfg.bg_mode = (g_cfg.bg_mode + 1) % 3;
        config_save();
    }
    if ((pressed & PSP_CTRL_TRIANGLE) && g) {
        g->favorite ^= 1;
        toast(g->favorite ? "Añadido a favoritos" : "Quitado de favoritos");
        meta_save();
        if (g_cfg.category == CAT_FAVORITES) view_build(keep);
    }
    if ((pressed & (PSP_CTRL_CROSS | PSP_CTRL_START)) && g) {
        S.launching = 1;
        S.launch_t = 0;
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

static void do_launch(void)
{
    Game *g = focused();
    if (!g) return;
    g->last_played = (u32)time(NULL);
    str_copy(g_cfg.last_path, g->path, sizeof(g_cfg.last_path));
    meta_save();
    config_save();

    int r = launch_game(g);
    /* only reached on failure */
    char msg[96];
    if (r == -1 || !launch_cfw_available())
        snprintf(msg, sizeof(msg), "No se detecta CFW (ARK-4 / PRO): no se puede iniciar");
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

    if (g_cfg.category < 0 || g_cfg.category >= CAT_COUNT) g_cfg.category = CAT_ALL;
    meta_apply();
    int keep = -1;
    for (int i = 0; i < g_games.count && g_cfg.last_path[0]; i++)
        if (strcmp(g_games.items[i].path, g_cfg.last_path) == 0) { keep = i; break; }
    view_build(keep);
    if (!S.count && g_cfg.category != CAT_ALL) {
        g_cfg.category = CAT_ALL;
        view_build(keep);
    }
    /* swallow buttons held while the splash was up */
    SceCtrlData pad;
    sceCtrlPeekBufferPositive(&pad, 1);
    S.prev_buttons = pad.Buttons;

    last = now_us();
    while (!*exit_requested) {
        u64 t = now_us();
        float dt = clampf((t - last) / 1e6f, 0.f, 0.1f);
        last = t;

        S.closed = slide_closed();
#ifdef ORBIT_DEMO_SLIDE
        S.closed |= S.demo_closed;
#endif
        handle_input(dt);
        update(dt);

        gfx_begin(RGBA(8, 8, 14, 255));
        if (S.sleep < 0.5f) {
            draw_background();
            draw_carousel();
            draw_info();
            draw_top_bar();
            draw_bottom_bar();
            draw_overlays();
            if (S.sleep > 0) draw_rect(0, 0, SCR_W, SCR_H, RGBA(0, 0, 0, (int)(255 * S.sleep * 2)));
        } else {
            draw_sleep_screen();
            if (S.sleep < 1) draw_rect(0, 0, SCR_W, SCR_H, RGBA(0, 0, 0, (int)(255 * (1 - S.sleep) * 2)));
        }
        gfx_end();
        if (S.sleep >= 1.f) sceDisplayWaitVblankStart();   /* 30 fps is plenty for a clock */
    }
    if (S.low_clock) scePowerSetClockFrequency(333, 333, 166);

    Game *g = focused();
    if (g) str_copy(g_cfg.last_path, g->path, sizeof(g_cfg.last_path));
    config_save();
}
