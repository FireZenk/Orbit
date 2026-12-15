#include "image.h"
#include "util.h"

#include <png.h>
#include <math.h>
#include <string.h>

/* ------------------------------------------------------------- PNG decoding */

typedef struct { const u8 *p; int size; int pos; } MemReader;

static void png_mem_read(png_structp png, png_bytep out, png_size_t n)
{
    MemReader *r = png_get_io_ptr(png);
    if (r->pos + (int)n > r->size) png_error(png, "eof");
    memcpy(out, r->p + r->pos, n);
    r->pos += (int)n;
}

static png_voidp png_xmalloc(png_structp png, png_alloc_size_t n) { (void)png; return xmalloc(n); }
static void png_xfree(png_structp png, png_voidp p) { (void)png; xfree(p); }
static void png_quiet(png_structp png, png_const_charp msg) { (void)png; (void)msg; }

u8 *png_decode_rgba(const void *data, int size, int *out_w, int *out_h)
{
    if (!data || size < 8 || png_sig_cmp((png_const_bytep)data, 0, 8)) return NULL;

    png_structp png = png_create_read_struct_2(PNG_LIBPNG_VER_STRING, NULL, NULL, png_quiet,
                                               NULL, png_xmalloc, png_xfree);
    if (!png) return NULL;
    png_infop info = png_create_info_struct(png);
    if (!info) { png_destroy_read_struct(&png, NULL, NULL); return NULL; }

    u8 *volatile pixels = NULL;
    png_bytep *volatile rows = NULL;

    if (setjmp(png_jmpbuf(png))) {
        xfree(rows);
        xfree(pixels);
        png_destroy_read_struct(&png, &info, NULL);
        return NULL;
    }

    MemReader rd = { data, size, 0 };
    png_set_read_fn(png, &rd, png_mem_read);
    png_read_info(png, info);

    png_uint_32 w = png_get_image_width(png, info);
    png_uint_32 h = png_get_image_height(png, info);
    int color = png_get_color_type(png, info);
    int depth = png_get_bit_depth(png, info);

    if (w == 0 || h == 0 || w > 2048 || h > 2048 || w * h > 1024 * 1024) png_error(png, "size");

    if (depth == 16) png_set_strip_16(png);
    if (color == PNG_COLOR_TYPE_PALETTE) png_set_palette_to_rgb(png);
    if (color == PNG_COLOR_TYPE_GRAY && depth < 8) png_set_expand_gray_1_2_4_to_8(png);
    if (png_get_valid(png, info, PNG_INFO_tRNS)) png_set_tRNS_to_alpha(png);
    if (color == PNG_COLOR_TYPE_GRAY || color == PNG_COLOR_TYPE_GRAY_ALPHA) png_set_gray_to_rgb(png);
    if (!(color & PNG_COLOR_MASK_ALPHA)) png_set_filler(png, 0xFF, PNG_FILLER_AFTER);
    png_set_interlace_handling(png);
    png_read_update_info(png, info);

    pixels = xmalloc(w * h * 4);
    rows = xmalloc(h * sizeof(png_bytep));
    if (!pixels || !rows) png_error(png, "oom");
    for (png_uint_32 y = 0; y < h; y++) rows[y] = pixels + y * w * 4;
    png_read_image(png, rows);
    png_read_end(png, NULL);

    xfree(rows);
    png_destroy_read_struct(&png, &info, NULL);
    int ow = (int)w, oh = (int)h;
    u8 *out = image_fit(pixels, &ow, &oh, 512, 512);
    *out_w = ow;
    *out_h = oh;
    return out;
}

u8 *image_fit(u8 *rgba, int *pw, int *ph, int max_w, int max_h)
{
    int w = *pw, h = *ph;
    if (!rgba || (w <= max_w && h <= max_h)) return rgba;
    float k = fminf((float)max_w / w, (float)max_h / h);
    int dw = (int)(w * k + 0.5f), dh = (int)(h * k + 0.5f);
    if (dw < 1) dw = 1;
    if (dh < 1) dh = 1;
    u8 *out = xmalloc(dw * dh * 4);
    if (!out) return rgba;
    for (int y = 0; y < dh; y++) {
        int y0 = y * h / dh, y1 = (y + 1) * h / dh;
        if (y1 <= y0) y1 = y0 + 1;
        for (int x = 0; x < dw; x++) {
            int x0 = x * w / dw, x1 = (x + 1) * w / dw;
            if (x1 <= x0) x1 = x0 + 1;
            u32 s[4] = { 0, 0, 0, 0 }, n = 0;
            for (int yy = y0; yy < y1; yy++) {
                const u8 *p = rgba + (yy * w + x0) * 4;
                for (int xx = x0; xx < x1; xx++, p += 4) {
                    s[0] += p[0]; s[1] += p[1]; s[2] += p[2]; s[3] += p[3];
                    n++;
                }
            }
            u8 *o = out + (y * dw + x) * 4;
            o[0] = s[0] / n; o[1] = s[1] / n; o[2] = s[2] / n; o[3] = s[3] / n;
        }
    }
    xfree(rgba);
    *pw = dw;
    *ph = dh;
    return out;
}

/* ---------------------------------------------------------------- processing */

Texture *image_make_icon(const u8 *rgba, int w, int h, float rad)
{
    Texture *t = tex_create(w, h);
    if (!t) return NULL;
    for (int y = 0; y < h; y++) {
        const u8 *src = rgba + y * w * 4;
        u32 *dst = t->data + y * t->tw;
        for (int x = 0; x < w; x++) {
            u32 a = src[x * 4 + 3];
            /* rounded corner mask */
            float cx = x < rad ? rad : (x >= w - rad ? w - rad : -1.f);
            float cy = y < rad ? rad : (y >= h - rad ? h - rad : -1.f);
            if (cx >= 0 && cy >= 0) {
                float dx = x + 0.5f - cx, dy = y + 0.5f - cy;
                float d = sqrtf(dx * dx + dy * dy);
                float m = clampf(rad - d + 0.5f, 0.f, 1.f);
                a = (u32)(a * m);
            }
            dst[x] = RGBA(src[x * 4], src[x * 4 + 1], src[x * 4 + 2], a);
        }
    }
    tex_commit(t);
    return t;
}

Texture *image_make_art(const u8 *rgba, int w, int h)
{
    Texture *t = tex_create(w, h);
    if (!t) return NULL;
    for (int y = 0; y < h; y++) {
        const u8 *src = rgba + y * w * 4;
        u32 *dst = t->data + y * t->tw;
        for (int x = 0; x < w; x++)
            dst[x] = RGBA(src[x * 4], src[x * 4 + 1], src[x * 4 + 2], 255);
    }
    tex_commit(t);
    return t;
}

/* separable box blur on float RGB, clamped edges */
static void box_blur(float *buf, int w, int h, int r, float *tmp)
{
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            float s[3] = { 0, 0, 0 };
            for (int k = -r; k <= r; k++) {
                int xx = x + k;
                if (xx < 0) xx = 0;
                if (xx >= w) xx = w - 1;
                const float *p = buf + (y * w + xx) * 3;
                s[0] += p[0]; s[1] += p[1]; s[2] += p[2];
            }
            float *o = tmp + (y * w + x) * 3;
            o[0] = s[0] / (2 * r + 1); o[1] = s[1] / (2 * r + 1); o[2] = s[2] / (2 * r + 1);
        }
    }
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            float s[3] = { 0, 0, 0 };
            for (int k = -r; k <= r; k++) {
                int yy = y + k;
                if (yy < 0) yy = 0;
                if (yy >= h) yy = h - 1;
                const float *p = tmp + (yy * w + x) * 3;
                s[0] += p[0]; s[1] += p[1]; s[2] += p[2];
            }
            float *o = buf + (y * w + x) * 3;
            o[0] = s[0] / (2 * r + 1); o[1] = s[1] / (2 * r + 1); o[2] = s[2] / (2 * r + 1);
        }
    }
}

#define AMB_W 96

Texture *image_make_ambient(const u8 *rgba, int w, int h)
{
    int dw = AMB_W;
    int dh = (int)((float)h * AMB_W / w + 0.5f);
    if (dh < 8) dh = 8;
    if (dh > 128) dh = 128;

    float *buf = xmalloc(dw * dh * 3 * sizeof(float));
    float *tmp = xmalloc(dw * dh * 3 * sizeof(float));
    Texture *t = (buf && tmp) ? tex_create(dw, dh) : NULL;
    if (!t) { xfree(buf); xfree(tmp); return NULL; }

    /* area-average downscale */
    for (int y = 0; y < dh; y++) {
        int y0 = y * h / dh, y1 = (y + 1) * h / dh;
        if (y1 <= y0) y1 = y0 + 1;
        for (int x = 0; x < dw; x++) {
            int x0 = x * w / dw, x1 = (x + 1) * w / dw;
            if (x1 <= x0) x1 = x0 + 1;
            float s[3] = { 0, 0, 0 };
            int n = 0;
            for (int yy = y0; yy < y1; yy++)
                for (int xx = x0; xx < x1; xx++) {
                    const u8 *p = rgba + (yy * w + xx) * 4;
                    s[0] += p[0]; s[1] += p[1]; s[2] += p[2];
                    n++;
                }
            float *o = buf + (y * dw + x) * 3;
            o[0] = s[0] / n; o[1] = s[1] / n; o[2] = s[2] / n;
        }
    }

    box_blur(buf, dw, dh, 3, tmp);
    box_blur(buf, dw, dh, 3, tmp);

    /* saturation boost so the backdrop glows rather than looking muddy */
    for (int i = 0; i < dw * dh; i++) {
        float *p = buf + i * 3;
        float l = 0.299f * p[0] + 0.587f * p[1] + 0.114f * p[2];
        for (int c = 0; c < 3; c++) p[c] = clampf(l + (p[c] - l) * 1.35f, 0, 255);
        t->data[(i / dw) * t->tw + (i % dw)] = RGBA((int)p[0], (int)p[1], (int)p[2], 255);
    }

    xfree(buf);
    xfree(tmp);
    tex_commit(t);
    return t;
}

static void rgb_to_hsv(float r, float g, float b, float *h, float *s, float *v)
{
    float mx = fmaxf(r, fmaxf(g, b)), mn = fminf(r, fminf(g, b));
    float d = mx - mn;
    *v = mx;
    *s = mx > 0 ? d / mx : 0;
    if (d <= 0) { *h = 0; return; }
    if (mx == r)      *h = fmodf((g - b) / d, 6.f);
    else if (mx == g) *h = (b - r) / d + 2.f;
    else              *h = (r - g) / d + 4.f;
    *h *= 60.f;
    if (*h < 0) *h += 360.f;
}

static u32 hsv_to_col(float h, float s, float v)
{
    float c = v * s, x = c * (1 - fabsf(fmodf(h / 60.f, 2.f) - 1)), m = v - c;
    float r = 0, g = 0, b = 0;
    if (h < 60)       { r = c; g = x; }
    else if (h < 120) { r = x; g = c; }
    else if (h < 180) { g = c; b = x; }
    else if (h < 240) { g = x; b = c; }
    else if (h < 300) { r = x; b = c; }
    else              { r = c; b = x; }
    return RGBA((int)((r + m) * 255), (int)((g + m) * 255), (int)((b + m) * 255), 255);
}

u32 image_accent(const u8 *rgba, int w, int h)
{
    /* Hue histogram weighted by saturation*value: picks the dominant vivid hue. */
    float bins[24] = { 0 };
    float sat_sum[24] = { 0 };
    int step = (w * h > 4096) ? 4 : 1;
    for (int y = 0; y < h; y += step) {
        for (int x = 0; x < w; x += step) {
            const u8 *p = rgba + (y * w + x) * 4;
            if (p[3] < 128) continue;
            float hh, s, v;
            rgb_to_hsv(p[0] / 255.f, p[1] / 255.f, p[2] / 255.f, &hh, &s, &v);
            float wgt = s * v;
            if (wgt < 0.08f) continue;
            int b = (int)(hh / 15.f) % 24;
            bins[b] += wgt;
            sat_sum[b] += s * wgt;
        }
    }
    int best = -1;
    float bw = 0;
    for (int i = 0; i < 24; i++) {
        float v = bins[i] + 0.5f * (bins[(i + 23) % 24] + bins[(i + 1) % 24]);
        if (v > bw) { bw = v; best = i; }
    }
    if (best < 0 || bw < 1.f) return RGBA(90, 140, 255, 255); /* neutral art: calm blue */
    float sat = clampf(sat_sum[best] / bins[best], 0.55f, 0.85f);
    return hsv_to_col(best * 15.f + 7.5f, sat, 0.95f);
}
