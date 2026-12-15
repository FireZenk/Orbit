#ifndef ORBIT_IMAGE_H
#define ORBIT_IMAGE_H

#include <psptypes.h>
#include "gfx.h"

/* Decode PNG bytes to tightly packed RGBA8888 (xfree the result). Images
 * larger than 512x512 (ROM box art) come back scaled down to fit. */
u8 *png_decode_rgba(const void *data, int size, int *w, int *h);
/* Area-average downscale to fit max_w x max_h. Frees rgba and returns the
 * new buffer (or rgba itself if it already fits or memory runs out). */
u8 *image_fit(u8 *rgba, int *w, int *h, int max_w, int max_h);

/* Game icon: copied into a texture with rounded, anti-aliased corners. */
Texture *image_make_icon(const u8 *rgba, int w, int h, float corner_radius);
/* Full-resolution background art (PIC1). */
Texture *image_make_art(const u8 *rgba, int w, int h);
/* Heavily blurred, low-res ambient version for the animated backdrop. */
Texture *image_make_ambient(const u8 *rgba, int w, int h);
/* Vivid accent colour derived from the image (for glows / particles). */
u32 image_accent(const u8 *rgba, int w, int h);

#endif
