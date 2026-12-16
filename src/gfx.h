#ifndef ORBIT_GFX_H
#define ORBIT_GFX_H

#include <psptypes.h>

#define SCR_W 480
#define SCR_H 272

/* PSP GU colours are 0xAABBGGRR. */
#define RGBA(r, g, b, a) ((u32)(((a) & 0xFF) << 24 | ((b) & 0xFF) << 16 | ((g) & 0xFF) << 8 | ((r) & 0xFF)))
#define COL_R(c) ((c) & 0xFF)
#define COL_G(c) (((c) >> 8) & 0xFF)
#define COL_B(c) (((c) >> 16) & 0xFF)
#define COL_A(c) (((c) >> 24) & 0xFF)

u32 col_alpha(u32 c, float a);          /* multiply alpha */
u32 col_lerp(u32 a, u32 b, float t);
u32 col_scale(u32 c, float k);          /* scale rgb */

typedef struct Texture {
    int w, h;      /* image size */
    int tw, th;    /* power-of-two storage size */
    u32 *data;     /* RGBA8888, 16-byte aligned, row stride = tw */
} Texture;

Texture *tex_create(int w, int h);
void     tex_free(Texture *t);
void     tex_commit(Texture *t);   /* write back dcache after CPU writes */

void gfx_init(void);
void gfx_begin(u32 clear_color);
void gfx_end(void);
/* gfx_end, calling between() once the frame is drawn and before it is shown
 * (for sceUtility dialogs such as the on-screen keyboard). */
void gfx_end_with(void (*between)(void));

void draw_rect(float x, float y, float w, float h, u32 c);
void draw_rect_vgrad(float x, float y, float w, float h, u32 top, u32 bottom);
void draw_rect_hgrad(float x, float y, float w, float h, u32 left, u32 right);
void draw_round_rect(float x, float y, float w, float h, float r, u32 c);
void draw_ring(float x, float y, float w, float h, float r, float thick, u32 c);
/* Soft blurred rounded box (shadows and glows). spread = blur size in px. */
void draw_glow(float x, float y, float w, float h, float spread, u32 c);
void draw_circle(float cx, float cy, float radius, u32 c);
void draw_soft_dot(float cx, float cy, float radius, u32 c);
void draw_line(float x0, float y0, float x1, float y1, float thick, u32 c);
void draw_triangle(float x0, float y0, float x1, float y1, float x2, float y2, u32 c);

void draw_tex(Texture *t, float x, float y, float w, float h, u32 c);
/* uv in pixels of the source image; per-corner colours tl,tr,bl,br. */
void draw_tex_ex(Texture *t, float x, float y, float w, float h,
                 float u0, float v0, float u1, float v1,
                 u32 ctl, u32 ctr, u32 cbl, u32 cbr);

void gfx_blend_additive(int on);
/* Multiply what is on screen by the colour drawn (for tints). */
void gfx_blend_multiply(int on);
/* Restrict drawing to a rectangle; gfx_clip_reset() restores the full screen. */
void gfx_clip(float x, float y, float w, float h);
void gfx_clip_reset(void);

/* ---- text (intraFont, firmware PGF fonts) ---- */
enum { FONT_REGULAR = 0, FONT_BOLD = 1 };
#define TEXT_LEFT   0
#define TEXT_CENTER 1
#define TEXT_RIGHT  2

int   text_init(void);
void  text_load_alt_async(void);   /* Japanese fallback font, in the background */
float text_draw(int font, float x, float y, float size, u32 color, int align, const char *s);
float text_draw_shadow(int font, float x, float y, float size, u32 color, u32 shadow, int align, const char *s);
float text_width(int font, float size, const char *s);
/* Copy s into out, shortened with an ellipsis so it fits max_w. */
void  text_fit(int font, float size, float max_w, const char *s, char *out, int cap);
/* Draw clipped to max_w; long strings get an ellipsis. */
void  text_draw_fit(int font, float x, float y, float size, u32 color, u32 shadow, int align, float max_w, const char *s);

#endif
