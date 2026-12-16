#include "gfx.h"
#include "util.h"

#include <pspkernel.h>
#include <pspdisplay.h>
#include <pspgu.h>
#include <intraFont.h>
#include <math.h>
#include <string.h>

#define BUF_W 512

static unsigned int __attribute__((aligned(16))) g_list[256 * 1024];

typedef struct { float u, v; u32 c; float x, y, z; } VTC;
typedef struct { u32 c; float x, y, z; } VC;
#define FMT_TC (GU_TEXTURE_32BITF | GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D)
#define FMT_C  (GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D)

static Texture *g_circle;  /* anti-aliased filled disc */
static Texture *g_ring;    /* anti-aliased ring, thickness 6/32 of radius */
static Texture *g_soft;    /* radial soft falloff (glows, shadows, dots) */

/* ------------------------------------------------------------------ colours */

u32 col_alpha(u32 c, float a)
{
    int na = (int)(COL_A(c) * clampf(a, 0.f, 1.f) + 0.5f);
    return (c & 0x00FFFFFF) | ((u32)na << 24);
}

u32 col_lerp(u32 a, u32 b, float t)
{
    t = clampf(t, 0.f, 1.f);
    return RGBA((int)lerpf(COL_R(a), COL_R(b), t), (int)lerpf(COL_G(a), COL_G(b), t),
                (int)lerpf(COL_B(a), COL_B(b), t), (int)lerpf(COL_A(a), COL_A(b), t));
}

u32 col_scale(u32 c, float k)
{
    int r = (int)clampf(COL_R(c) * k, 0, 255), g = (int)clampf(COL_G(c) * k, 0, 255),
        b = (int)clampf(COL_B(c) * k, 0, 255);
    return RGBA(r, g, b, COL_A(c));
}

/* ----------------------------------------------------------------- textures */

static int pow2(int v)
{
    int p = 8;
    while (p < v) p <<= 1;
    return p;
}

Texture *tex_create(int w, int h)
{
    if (w <= 0 || h <= 0 || w > 512 || h > 512) return NULL;
    Texture *t = xcalloc(1, sizeof(Texture));
    if (!t) return NULL;
    t->w = w; t->h = h;
    t->tw = pow2(w); t->th = pow2(h);
    t->data = xmemalign(16, t->tw * t->th * 4);
    if (!t->data) { xfree(t); return NULL; }
    memset(t->data, 0, t->tw * t->th * 4);
    return t;
}

void tex_free(Texture *t)
{
    if (!t) return;
    xfree(t->data);
    xfree(t);
}

void tex_commit(Texture *t)
{
    if (t) sceKernelDcacheWritebackRange(t->data, t->tw * t->th * 4);
}

static void tex_bind(Texture *t)
{
    sceGuEnable(GU_TEXTURE_2D);
    sceGuTexMode(GU_PSM_8888, 0, 0, 0);
    sceGuTexImage(0, t->tw, t->th, t->tw, t->data);
    sceGuTexFunc(GU_TFX_MODULATE, GU_TCC_RGBA);
    sceGuTexFilter(GU_LINEAR, GU_LINEAR);
    sceGuTexWrap(GU_CLAMP, GU_CLAMP);
    sceGuTexFlush();
}

static float smooth01(float e0, float e1, float x)
{
    float t = clampf((x - e0) / (e1 - e0), 0.f, 1.f);
    return t * t * (3.f - 2.f * t);
}

static void build_shape_textures(void)
{
    g_circle = tex_create(64, 64);
    g_ring = tex_create(64, 64);
    g_soft = tex_create(64, 64);
    for (int y = 0; y < 64; y++) {
        for (int x = 0; x < 64; x++) {
            float dx = x + 0.5f - 32.f, dy = y + 0.5f - 32.f;
            float d = sqrtf(dx * dx + dy * dy);
            float a_disc = 1.f - smooth01(31.f, 32.f, d);
            float a_ring = a_disc * smooth01(25.f, 26.f, d);
            float s = 1.f - clampf(d / 32.f, 0.f, 1.f);
            float a_soft = s * s * (3.f - 2.f * s);
            g_circle->data[y * 64 + x] = RGBA(255, 255, 255, (int)(a_disc * 255));
            g_ring->data[y * 64 + x] = RGBA(255, 255, 255, (int)(a_ring * 255));
            g_soft->data[y * 64 + x] = RGBA(255, 255, 255, (int)(a_soft * 255));
        }
    }
    tex_commit(g_circle);
    tex_commit(g_ring);
    tex_commit(g_soft);
}

/* --------------------------------------------------------------------- frame */

void gfx_init(void)
{
    void *fbp0 = guGetStaticVramBuffer(BUF_W, SCR_H, GU_PSM_8888);
    void *fbp1 = guGetStaticVramBuffer(BUF_W, SCR_H, GU_PSM_8888);

    sceGuInit();
    sceGuStart(GU_DIRECT, g_list);
    sceGuDrawBuffer(GU_PSM_8888, fbp0, BUF_W);
    sceGuDispBuffer(SCR_W, SCR_H, fbp1, BUF_W);
    sceGuOffset(2048 - (SCR_W / 2), 2048 - (SCR_H / 2));
    sceGuViewport(2048, 2048, SCR_W, SCR_H);
    sceGuScissor(0, 0, SCR_W, SCR_H);
    sceGuEnable(GU_SCISSOR_TEST);
    sceGuDisable(GU_DEPTH_TEST);
    sceGuDisable(GU_CULL_FACE);
    sceGuShadeModel(GU_SMOOTH);
    sceGuEnable(GU_BLEND);
    sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
    sceGuFinish();
    sceGuSync(0, 0);
    sceDisplayWaitVblankStart();
    sceGuDisplay(GU_TRUE);

    build_shape_textures();
}

void gfx_begin(u32 clear_color)
{
    sceGuStart(GU_DIRECT, g_list);
    sceGuClearColor(clear_color);
    sceGuClear(GU_COLOR_BUFFER_BIT);
    sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
}

void gfx_end(void)
{
    sceGuFinish();
    sceGuSync(0, 0);
    sceDisplayWaitVblankStart();
    sceGuSwapBuffers();
}

void gfx_end_with(void (*between)(void))
{
    sceGuFinish();
    sceGuSync(0, 0);
    if (between) between();   /* system dialogs draw over the finished frame */
    sceDisplayWaitVblankStart();
    sceGuSwapBuffers();
}

void gfx_blend_additive(int on)
{
    if (on) sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_FIX, 0, 0xFFFFFFFF);
    else    sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
}

void gfx_blend_multiply(int on)
{
    /* dst * src colour: tints whatever is already drawn */
    if (on) sceGuBlendFunc(GU_ADD, GU_FIX, GU_OTHER_COLOR, 0, 0);
    else    sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
}

void gfx_clip(float x, float y, float w, float h)
{
    int x0 = (int)x, y0 = (int)y, x1 = (int)(x + w), y1 = (int)(y + h);
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > SCR_W) x1 = SCR_W;
    if (y1 > SCR_H) y1 = SCR_H;
    if (x1 <= x0 || y1 <= y0) { x1 = x0 + 1; y1 = y0 + 1; }
    sceGuScissor(x0, y0, x1 - x0, y1 - y0);   /* this SDK takes a size */
}

void gfx_clip_reset(void)
{
    sceGuScissor(0, 0, SCR_W, SCR_H);
}

/* ---------------------------------------------------------------- primitives */

void draw_rect_vgrad(float x, float y, float w, float h, u32 top, u32 bottom)
{
    VC *v = sceGuGetMemory(4 * sizeof(VC));
    v[0] = (VC){ top, x, y, 0 };
    v[1] = (VC){ top, x + w, y, 0 };
    v[2] = (VC){ bottom, x, y + h, 0 };
    v[3] = (VC){ bottom, x + w, y + h, 0 };
    sceGuDisable(GU_TEXTURE_2D);
    sceGuDrawArray(GU_TRIANGLE_STRIP, FMT_C, 4, 0, v);
}

void draw_rect_hgrad(float x, float y, float w, float h, u32 left, u32 right)
{
    VC *v = sceGuGetMemory(4 * sizeof(VC));
    v[0] = (VC){ left, x, y, 0 };
    v[1] = (VC){ right, x + w, y, 0 };
    v[2] = (VC){ left, x, y + h, 0 };
    v[3] = (VC){ right, x + w, y + h, 0 };
    sceGuDisable(GU_TEXTURE_2D);
    sceGuDrawArray(GU_TRIANGLE_STRIP, FMT_C, 4, 0, v);
}

void draw_rect(float x, float y, float w, float h, u32 c)
{
    draw_rect_vgrad(x, y, w, h, c, c);
}

void draw_triangle(float x0, float y0, float x1, float y1, float x2, float y2, u32 c)
{
    VC *v = sceGuGetMemory(3 * sizeof(VC));
    v[0] = (VC){ c, x0, y0, 0 };
    v[1] = (VC){ c, x1, y1, 0 };
    v[2] = (VC){ c, x2, y2, 0 };
    sceGuDisable(GU_TEXTURE_2D);
    sceGuDrawArray(GU_TRIANGLES, FMT_C, 3, 0, v);
}

void draw_line(float x0, float y0, float x1, float y1, float thick, u32 c)
{
    float dx = x1 - x0, dy = y1 - y0;
    float len = sqrtf(dx * dx + dy * dy);
    if (len < 0.001f) return;
    float nx = -dy / len * thick * 0.5f, ny = dx / len * thick * 0.5f;
    VC *v = sceGuGetMemory(4 * sizeof(VC));
    v[0] = (VC){ c, x0 + nx, y0 + ny, 0 };
    v[1] = (VC){ c, x1 + nx, y1 + ny, 0 };
    v[2] = (VC){ c, x0 - nx, y0 - ny, 0 };
    v[3] = (VC){ c, x1 - nx, y1 - ny, 0 };
    sceGuDisable(GU_TEXTURE_2D);
    sceGuDrawArray(GU_TRIANGLE_STRIP, FMT_C, 4, 0, v);
}

void draw_tex_ex(Texture *t, float x, float y, float w, float h,
                 float u0, float v0, float u1, float v1,
                 u32 ctl, u32 ctr, u32 cbl, u32 cbr)
{
    if (!t) return;
    tex_bind(t);
    VTC *v = sceGuGetMemory(4 * sizeof(VTC));
    v[0] = (VTC){ u0, v0, ctl, x, y, 0 };
    v[1] = (VTC){ u1, v0, ctr, x + w, y, 0 };
    v[2] = (VTC){ u0, v1, cbl, x, y + h, 0 };
    v[3] = (VTC){ u1, v1, cbr, x + w, y + h, 0 };
    sceGuDrawArray(GU_TRIANGLE_STRIP, FMT_TC, 4, 0, v);
}

void draw_tex(Texture *t, float x, float y, float w, float h, u32 c)
{
    if (!t) return;
    draw_tex_ex(t, x, y, w, h, 0, 0, (float)t->w, (float)t->h, c, c, c, c);
}

/* 9-slice of a 64x64 shape texture whose corner regions are 32x32. */
static void draw_nine(Texture *t, float x, float y, float w, float h, float r, u32 c)
{
    if (w <= 0 || h <= 0) return;
    if (r > w * 0.5f) r = w * 0.5f;
    if (r > h * 0.5f) r = h * 0.5f;
    float xs[4] = { x, x + r, x + w - r, x + w };
    float ys[4] = { y, y + r, y + h - r, y + h };
    float us[4] = { 0, 32, 32, 64 };

    tex_bind(t);
    VTC *v = sceGuGetMemory(54 * sizeof(VTC));
    int n = 0;
    for (int j = 0; j < 3; j++) {
        for (int i = 0; i < 3; i++) {
            VTC a = { us[i], us[j], c, xs[i], ys[j], 0 };
            VTC b = { us[i + 1], us[j], c, xs[i + 1], ys[j], 0 };
            VTC d = { us[i], us[j + 1], c, xs[i], ys[j + 1], 0 };
            VTC e = { us[i + 1], us[j + 1], c, xs[i + 1], ys[j + 1], 0 };
            v[n++] = a; v[n++] = b; v[n++] = d;
            v[n++] = b; v[n++] = e; v[n++] = d;
        }
    }
    sceGuDrawArray(GU_TRIANGLES, FMT_TC, n, 0, v);
}

void draw_round_rect(float x, float y, float w, float h, float r, u32 c)
{
    draw_nine(g_circle, x, y, w, h, r, c);
}

void draw_ring(float x, float y, float w, float h, float r, float thick, u32 c)
{
    (void)thick; /* ring thickness is r * 6/32 by construction */
    draw_nine(g_ring, x, y, w, h, r, c);
}

void draw_glow(float x, float y, float w, float h, float spread, u32 c)
{
    draw_nine(g_soft, x - spread, y - spread, w + spread * 2, h + spread * 2, spread * 2, c);
}

void draw_circle(float cx, float cy, float radius, u32 c)
{
    draw_tex(g_circle, cx - radius, cy - radius, radius * 2, radius * 2, c);
}

void draw_soft_dot(float cx, float cy, float radius, u32 c)
{
    draw_tex(g_soft, cx - radius, cy - radius, radius * 2, radius * 2, c);
}

/* --------------------------------------------------------------------- text */

static intraFont *g_fonts[2];
static intraFont *g_alt;
static intraFont *volatile g_alt_ready;

/* The Japanese fallback font is large (most of the start-up time on a real
 * PSP Go), so it loads in the background and joins once ready. */
static int alt_font_thread(SceSize args, void *argp)
{
    (void)args; (void)argp;
    intraFont *f = intraFontLoad("flash0:/font/jpn0.pgf", INTRAFONT_CACHE_MED | INTRAFONT_STRING_UTF8);
    if (f) intraFontSetEncoding(f, INTRAFONT_STRING_UTF8);
    g_alt_ready = f;
    boot_mark("jpn font");
    sceKernelExitDeleteThread(0);
    return 0;
}

/* called from the drawing thread only */
static void alt_attach(void)
{
    if (g_alt || !g_alt_ready) return;
    g_alt = g_alt_ready;
    for (int i = 0; i < 2; i++)
        if (g_fonts[i] && (i == 0 || g_fonts[i] != g_fonts[0])) intraFontSetAltFont(g_fonts[i], g_alt);
}

int text_init(void)
{
    intraFontInit();
    g_fonts[FONT_REGULAR] = intraFontLoad("flash0:/font/ltn0.pgf", INTRAFONT_CACHE_MED | INTRAFONT_STRING_UTF8);
    g_fonts[FONT_BOLD] = intraFontLoad("flash0:/font/ltn4.pgf", INTRAFONT_CACHE_MED | INTRAFONT_STRING_UTF8);
    if (!g_fonts[FONT_BOLD]) g_fonts[FONT_BOLD] = g_fonts[FONT_REGULAR];
    for (int i = 0; i < 2; i++)
        if (g_fonts[i]) intraFontSetEncoding(g_fonts[i], INTRAFONT_STRING_UTF8);
    return g_fonts[FONT_REGULAR] != NULL;
}

/* Reading the big font from flash0 slows down every other read for a few
 * seconds on a PSP Go, so the UI starts it once its own start-up reads are done. */
void text_load_alt_async(void)
{
    static int started;
    if (started) return;
    started = 1;
    SceUID th = sceKernelCreateThread("orbit_font", alt_font_thread, 0x2A, 0x4000, PSP_THREAD_ATTR_USER, NULL);
    if (th >= 0) sceKernelStartThread(th, 0, NULL);
}

static unsigned int align_flag(int align)
{
    return align == TEXT_CENTER ? INTRAFONT_ALIGN_CENTER
         : align == TEXT_RIGHT  ? INTRAFONT_ALIGN_RIGHT
                                : INTRAFONT_ALIGN_LEFT;
}

float text_draw_shadow(int font, float x, float y, float size, u32 color, u32 shadow, int align, const char *s)
{
    alt_attach();
    intraFont *f = g_fonts[font];
    if (!f || !s || COL_A(color) == 0) return x;
    intraFontSetStyle(f, size, color, shadow, 0.f, align_flag(align) | INTRAFONT_STRING_UTF8);
    if (g_alt) intraFontSetStyle(g_alt, size, color, shadow, 0.f, align_flag(align) | INTRAFONT_STRING_UTF8);
    /* intraFont assumes texturing is on; untextured primitives turn it off. */
    sceGuEnable(GU_TEXTURE_2D);
    float r = intraFontPrint(f, x, y, s);
    /* intraFont re-enables the depth test after every print, which would hide
     * everything drawn afterwards (no depth buffer here). Texture state is
     * rebound by each of our draws. */
    sceGuDisable(GU_DEPTH_TEST);
    sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
    return r;
}

float text_draw(int font, float x, float y, float size, u32 color, int align, const char *s)
{
    return text_draw_shadow(font, x, y, size, color, 0, align, s);
}

float text_width(int font, float size, const char *s)
{
    alt_attach();
    intraFont *f = g_fonts[font];
    if (!f || !s) return 0;
    intraFontSetStyle(f, size, 0xFFFFFFFF, 0, 0.f, INTRAFONT_STRING_UTF8);
    if (g_alt) intraFontSetStyle(g_alt, size, 0xFFFFFFFF, 0, 0.f, INTRAFONT_STRING_UTF8);
    return intraFontMeasureText(f, s);
}

void text_fit(int font, float size, float max_w, const char *s, char *out, int cap)
{
    if (!s) { out[0] = 0; return; }
    if (text_width(font, size, s) <= max_w) {
        str_copy(out, s, cap);
        return;
    }
    int len = (int)strlen(s);
    if (len > cap - 4) len = cap - 4;
    float ell = text_width(font, size, "...");
    while (len > 0) {
        /* step back one UTF-8 code point */
        do { len--; } while (len > 0 && ((unsigned char)s[len] & 0xC0) == 0x80);
        memcpy(out, s, len);
        out[len] = 0;
        if (text_width(font, size, out) + ell <= max_w) break;
    }
    while (len > 0 && out[len - 1] == ' ') out[--len] = 0;
    strcpy(out + len, "...");
}

void text_draw_fit(int font, float x, float y, float size, u32 color, u32 shadow, int align, float max_w, const char *s)
{
    char buf[256];
    text_fit(font, size, max_w, s, buf, sizeof(buf));
    text_draw_shadow(font, x, y, size, color, shadow, align, buf);
}
