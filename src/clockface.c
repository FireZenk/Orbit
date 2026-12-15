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

/* Draw glyph points [0, upto) as discs (core) or soft dots (glow). */
static void glyph_stamp(int d, float x, float y, float s, float upto, float r, u32 c, int glow)
{
    if (d < 0 || d > 9) return;
    const Glyph *g = &g_gl[d];
    int n = (int)(g->n * clampf(upto, 0, 1));
    if (glow) {
        for (int i = 0; i < n; i += 4)
            draw_soft_dot(x + g->x[i] * s, y + g->y[i] * s, r, c);
    } else {
        for (int i = 0; i < n; i++)
            draw_circle(x + g->x[i] * s, y + g->y[i] * s, r, c);
        /* round pen tip while writing */
        if (n > 0 && n < g->n)
            draw_circle(x + g->x[n - 1] * s, y + g->y[n - 1] * s, r * 1.15f, c);
    }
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

void clockface_draw(float cx, float cy, float h, u32 core, u32 glow, float colon_a)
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
    float r = s * 0.065f;

    /* glow under the strokes */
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

    /* pen strokes */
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
