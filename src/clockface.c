/*
 * Big "stroke" clock digits for the closed-slider screen.
 *
 * Each digit is one continuous pen path (lines + elliptical arcs) in a
 * 1 x 1.6 unit box, resampled into evenly spaced points. Drawing stamps
 * anti-aliased discs along the path, so a digit can be drawn partially:
 * that gives the "pen writes the new minute" animation.
 */
#include <math.h>
#include <string.h>

#include "clockface.h"
#include "gfx.h"
#include "util.h"

#define DEG       0.017453293f
#define STEP      0.018f     /* resample spacing in units */
#define MAXP      420
#define DIGIT_H   1.6f

typedef struct {
    int   n;
    float x[MAXP], y[MAXP];
} Glyph;

static Glyph g_gl[10];

/* ---- path building: dense polyline, then uniform resampling ---- */

static float g_px[1024], g_py[1024];
static int   g_pn;

static void pt(float x, float y)
{
    if (g_pn < (int)(sizeof(g_px) / sizeof(g_px[0]))) { g_px[g_pn] = x; g_py[g_pn] = y; g_pn++; }
}

static void line_to(float x, float y) { pt(x, y); }

static void arc(float cx, float cy, float rx, float ry, float a0, float a1)
{
    int n = (int)(fabsf(a1 - a0) / 4.f) + 2;
    for (int i = 0; i <= n; i++) {
        float a = (a0 + (a1 - a0) * i / n) * DEG;
        pt(cx + rx * cosf(a), cy + ry * sinf(a));
    }
}

static void finish(Glyph *g)
{
    g->n = 0;
    if (g_pn == 0) return;
    float carry = 0;
    g->x[g->n] = g_px[0]; g->y[g->n] = g_py[0]; g->n++;
    for (int i = 1; i < g_pn && g->n < MAXP; i++) {
        float x0 = g_px[i - 1], y0 = g_py[i - 1];
        float dx = g_px[i] - x0, dy = g_py[i] - y0;
        float len = sqrtf(dx * dx + dy * dy);
        if (len <= 0) continue;
        float d = STEP - carry;
        while (d <= len && g->n < MAXP) {
            g->x[g->n] = x0 + dx * d / len;
            g->y[g->n] = y0 + dy * d / len;
            g->n++;
            d += STEP;
        }
        carry = len - (d - STEP);
    }
    g_pn = 0;
}

static void build_glyphs(void)
{
    /* angles in degrees, y grows downwards (clockwise on screen) */
    /* 0: stadium */
    arc(0.5f, 0.5f, 0.5f, 0.5f, 180, 360);
    line_to(1.0f, 1.1f);
    arc(0.5f, 1.1f, 0.5f, 0.5f, 0, 180);
    line_to(0.0f, 0.5f);
    finish(&g_gl[0]);
    /* 1 */
    pt(0.16f, 0.34f); line_to(0.6f, 0.0f); line_to(0.6f, 1.6f);
    finish(&g_gl[1]);
    /* 2 */
    arc(0.5f, 0.5f, 0.48f, 0.48f, 195, 385);
    line_to(0.03f, 1.6f); line_to(1.0f, 1.6f);
    finish(&g_gl[2]);
    /* 3 */
    arc(0.5f, 0.4f, 0.44f, 0.4f, 200, 450);
    arc(0.5f, 1.2f, 0.5f, 0.4f, 270, 510);
    finish(&g_gl[3]);
    /* 4 */
    pt(0.72f, 1.6f); line_to(0.72f, 0.0f); line_to(0.0f, 1.12f); line_to(1.0f, 1.12f);
    finish(&g_gl[4]);
    /* 5 */
    pt(0.92f, 0.0f); line_to(0.16f, 0.0f); line_to(0.1f, 0.74f);
    arc(0.5f, 1.13f, 0.5f, 0.47f, 228, 510);
    finish(&g_gl[5]);
    /* 6 */
    pt(0.8f, 0.0f); line_to(0.06f, 0.95f);
    arc(0.5f, 1.12f, 0.48f, 0.48f, 200, 560);
    finish(&g_gl[6]);
    /* 7 */
    pt(0.0f, 0.0f); line_to(1.0f, 0.0f); line_to(0.32f, 1.6f);
    finish(&g_gl[7]);
    /* 8 */
    arc(0.5f, 0.4f, 0.4f, 0.4f, 90, 450);
    arc(0.5f, 1.2f, 0.48f, 0.4f, 270, 630);
    finish(&g_gl[8]);
    /* 9 */
    arc(0.5f, 0.48f, 0.48f, 0.48f, 20, -340);
    line_to(0.3f, 1.6f);
    finish(&g_gl[9]);
}

/* ---- animated slots ---- */

typedef struct { char cur, prev; float t; } Slot;
static Slot g_slot[4];
static int  g_ready;

void clockface_reset(void)
{
    if (!g_ready) { build_glyphs(); g_ready = 1; }
    for (int i = 0; i < 4; i++) {
        g_slot[i].cur = 0;
        g_slot[i].prev = 0;
        g_slot[i].t = 0;
    }
}

void clockface_update(float dt, const char digits[4])
{
    if (!g_ready) clockface_reset();
    for (int i = 0; i < 4; i++) {
        Slot *s = &g_slot[i];
        if (s->cur == 0) {
            /* first appearance: write the digits one after another */
            s->cur = digits[i];
            s->prev = 0;
            s->t = -0.16f * i;
        } else if (s->cur != digits[i]) {
            s->prev = s->cur;
            s->cur = digits[i];
            s->t = -0.12f * (3 - i);   /* rightmost digit changes first */
        }
        s->t = fminf(s->t + dt / 0.8f, 1.f);
    }
}

/* Draw glyph points [0, upto). Points are placed at x + gx*s and
 * pivot + (y + gy*s - pivot) * k, so k squashes the digit towards pivot
 * (flip clock); k = 1 draws it as is. */
static void glyph_stamp_k(int d, float x, float y, float s, float pivot, float k,
                          float upto, float r, u32 c, int glow)
{
    if (d < 0 || d > 9) return;
    const Glyph *g = &g_gl[d];
    int n = (int)(g->n * clampf(upto, 0, 1));
    #define PX(i) (x + g->x[i] * s)
    #define PY(i) (pivot + (y + g->y[i] * s - pivot) * k)
    if (glow) {
        for (int i = 0; i < n; i += 4) draw_soft_dot(PX(i), PY(i), r, c);
    } else {
        for (int i = 0; i < n; i++) draw_circle(PX(i), PY(i), r, c);
        if (n > 0 && n < g->n) draw_circle(PX(n - 1), PY(n - 1), r * 1.15f, c);   /* pen tip */
    }
    #undef PX
    #undef PY
}

static void glyph_stamp(int d, float x, float y, float s, float upto, float r, u32 c, int glow)
{
    glyph_stamp_k(d, x, y, s, 0, 1, upto, r, c, glow);
}

/* Visible amount of the old and new digit for a slot. */
static void slot_amounts(const Slot *s, float *old_a, float *new_a)
{
    float t = s->t;
    *old_a = s->prev ? 1.f - clampf(t / 0.4f, 0, 1) : 0.f;
    float k = s->prev ? clampf((t - 0.3f) / 0.7f, 0, 1) : clampf(t, 0, 1);
    *new_a = ease_out_cubic(k);
}

float clockface_width(float h)
{
    float s = h / DIGIT_H;
    return 4 * s + 2 * 0.24f * s + 2 * 0.24f * s + 0.3f * s;
}

static void draw_strokes(float cx, float cy, float h, u32 core, u32 glow, float colon_a, float thick, int with_glow)
{
    if (!g_ready) clockface_reset();
    float s = h / DIGIT_H;
    float gap = 0.24f * s, colon_w = 0.3f * s;
    float x = cx - clockface_width(h) / 2, y = cy - h / 2;
    float xs[4];
    xs[0] = x;
    xs[1] = xs[0] + s + gap;
    xs[2] = xs[1] + s + gap + colon_w + gap;
    xs[3] = xs[2] + s + gap;
    float colon_x = xs[1] + s + gap + colon_w / 2;
    float r = s * thick;

    if (with_glow) {
        gfx_blend_additive(1);
        for (int i = 0; i < 4; i++) {
            float oa, na;
            slot_amounts(&g_slot[i], &oa, &na);
            if (oa > 0) glyph_stamp(g_slot[i].prev - '0', xs[i], y, s, oa, r * 4.f, glow, 1);
            glyph_stamp(g_slot[i].cur - '0', xs[i], y, s, na, r * 4.f, glow, 1);
        }
        draw_soft_dot(colon_x, y + h * 0.34f, r * 4.f, col_alpha(glow, colon_a));
        draw_soft_dot(colon_x, y + h * 0.72f, r * 4.f, col_alpha(glow, colon_a));
        gfx_blend_additive(0);
    }
    for (int i = 0; i < 4; i++) {
        float oa, na;
        slot_amounts(&g_slot[i], &oa, &na);
        if (oa > 0) glyph_stamp(g_slot[i].prev - '0', xs[i], y, s, oa, r, core, 0);
        glyph_stamp(g_slot[i].cur - '0', xs[i], y, s, na, r, core, 0);
    }
    u32 cc = col_alpha(core, 0.35f + 0.65f * colon_a);
    draw_circle(colon_x, y + h * 0.34f, r * 1.25f, cc);
    draw_circle(colon_x, y + h * 0.72f, r * 1.25f, cc);
}

void clockface_draw(float cx, float cy, float h, u32 core, u32 glow, float colon_a)
{
    draw_strokes(cx, cy, h, core, glow, colon_a, 0.065f, 1);
}

void clockface_draw_minimal(float cx, float cy, float h, u32 core, float colon_a)
{
    draw_strokes(cx, cy, h, core, 0, colon_a, 0.034f, 0);
}

/* ---- flip clock ---- */

/* Half a card (top or bottom) showing digit d, squashed by k towards the
 * middle line. Card y range [y, y + h]. */
static void flip_half(float x, float y, float cw, float h, int d, int top, float k, u32 card, u32 core)
{
    float mid = y + h / 2;
    if (top) gfx_clip(x, y, cw, h / 2);
    else gfx_clip(x, mid, cw, h / 2 + 1);
    float shade = 0.55f + 0.45f * k;
    float ch = h * k;
    draw_round_rect(x, mid - ch / 2, cw, ch, 9.f * k + 0.5f, col_scale(card, shade) | (card & 0xFF000000));
    float gh = h * 0.62f, s = gh / DIGIT_H;
    float gx = x + (cw - s) / 2, gy = mid - gh / 2;
    if (k > 0.04f)
        glyph_stamp_k(d, gx, gy, s, mid, k, 1.f, s * 0.075f, col_scale(core, shade) | (core & 0xFF000000), 0);
    gfx_clip_reset();
}

float clockface_flip_width(float h)
{
    float gh = h * 0.62f, s = gh / DIGIT_H, cw = s * 1.55f;
    return 4 * cw + 2 * h * 0.07f + h * 0.28f;
}

void clockface_draw_flip(float cx, float cy, float h, u32 card, u32 core, u32 accent_c, float colon_a)
{
    if (!g_ready) clockface_reset();
    float gh = h * 0.62f, s = gh / DIGIT_H, cw = s * 1.55f;
    float g = h * 0.07f, G = h * 0.28f;
    float x0 = cx - clockface_flip_width(h) / 2, y = cy - h / 2;
    float xs[4] = { x0, x0 + cw + g, x0 + 2 * cw + g + G, x0 + 3 * cw + 2 * g + G };

    for (int i = 0; i < 4; i++) {
        const Slot *sl = &g_slot[i];
        int cur = sl->cur - '0', prev = sl->prev ? sl->prev - '0' : cur;
        float t = clampf(sl->t, 0, 1);
        if (!sl->prev) t = 1;
        float x = xs[i];
        draw_glow(x, y + 4, cw, h, 10, RGBA(0, 0, 0, 120));
        if (t >= 1) {
            flip_half(x, y, cw, h, cur, 1, 1, card, core);
            flip_half(x, y, cw, h, cur, 0, 1, card, core);
        } else if (t < 0.5f) {
            float k = cosf(t / 0.5f * 1.5707963f);
            flip_half(x, y, cw, h, cur, 1, 1, card, core);    /* revealed behind */
            flip_half(x, y, cw, h, prev, 0, 1, card, core);
            flip_half(x, y, cw, h, prev, 1, k, card, core);   /* falling flap */
        } else {
            float k = sinf((t - 0.5f) / 0.5f * 1.5707963f);
            flip_half(x, y, cw, h, cur, 1, 1, card, core);
            flip_half(x, y, cw, h, prev, 0, 1, card, core);
            flip_half(x, y, cw, h, cur, 0, k, card, core);    /* landing flap */
        }
        draw_rect(x, cy - 0.75f, cw, 1.5f, RGBA(0, 0, 0, 200));   /* hinge */
    }
    float colon_x = xs[1] + cw + g + G / 2 - g / 2;
    u32 cc = col_alpha(accent_c, 0.4f + 0.6f * colon_a);
    draw_circle(colon_x, cy - h * 0.16f, h * 0.035f, cc);
    draw_circle(colon_x, cy + h * 0.16f, h * 0.035f, cc);
}

/* ---- analog ---- */

static void hand(float cx, float cy, float ang, float back, float len, float thick, u32 c)
{
    float dx = cosf(ang), dy = sinf(ang);
    float x0 = cx - dx * back, y0 = cy - dy * back, x1 = cx + dx * len, y1 = cy + dy * len;
    draw_line(x0, y0, x1, y1, thick, c);
    draw_circle(x0, y0, thick / 2, c);
    draw_circle(x1, y1, thick / 2, c);
}

void clockface_draw_analog(float cx, float cy, float R, int hh, int mm, float ss, u32 core, u32 accent_c)
{
    const float PI2 = 6.2831853f, Q = 1.5707963f;
    draw_circle(cx, cy, R, RGBA(255, 255, 255, 14));
    for (int i = 0; i < 90; i++) {
        float a0 = i / 90.f * PI2, a1 = (i + 1) / 90.f * PI2;
        draw_line(cx + cosf(a0) * R, cy + sinf(a0) * R, cx + cosf(a1) * R, cy + sinf(a1) * R, 1.4f,
                  col_alpha(accent_c, 0.55f));
    }
    for (int i = 0; i < 60; i++) {
        float a = i / 60.f * PI2 - Q, c = cosf(a), s = sinf(a);
        int major = i % 5 == 0;
        float r0 = R * (major ? 0.80f : 0.88f), r1 = R * 0.93f;
        draw_line(cx + c * r0, cy + s * r0, cx + c * r1, cy + s * r1, major ? 2.6f : 1.f,
                  major ? col_alpha(core, 0.9f) : col_alpha(core, 0.3f));
    }
    float ha = ((hh % 12) + mm / 60.f) / 12.f * PI2 - Q;
    float ma = (mm + ss / 60.f) / 60.f * PI2 - Q;
    float sa = ss / 60.f * PI2 - Q;

    gfx_blend_additive(1);
    for (int k = 0; k <= 10; k++) {   /* soft light trail behind the second hand */
        float a = sa - k * 0.045f, f = 1.f - k / 11.f;
        draw_soft_dot(cx + cosf(a) * R * 0.86f, cy + sinf(a) * R * 0.86f, 9.f * f + 3, col_alpha(accent_c, 0.35f * f));
    }
    gfx_blend_additive(0);

    hand(cx + 2, cy + 3, ha, R * 0.08f, R * 0.50f, 6.f, RGBA(0, 0, 0, 90));   /* shadows */
    hand(cx + 2, cy + 3, ma, R * 0.08f, R * 0.76f, 4.f, RGBA(0, 0, 0, 90));
    hand(cx, cy, ha, R * 0.08f, R * 0.50f, 6.f, core);
    hand(cx, cy, ma, R * 0.08f, R * 0.76f, 4.f, core);
    hand(cx, cy, sa, R * 0.18f, R * 0.86f, 1.6f, accent_c);
    draw_circle(cx, cy, 5.5f, accent_c);
    draw_circle(cx, cy, 2.2f, core);
}
