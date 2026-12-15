#ifndef ORBIT_CLOCKFACE_H
#define ORBIT_CLOCKFACE_H

#include <psptypes.h>

/* Forget the shown time: the next update writes every digit again. */
void  clockface_reset(void);
/* digits: "HHMM" (4 chars, no terminator needed). */
void  clockface_update(float dt, const char digits[4]);
float clockface_width(float h);
/* h = digit height in px; colon_a = 0..1 colon brightness (blink). */
void  clockface_draw(float cx, float cy, float h, u32 core, u32 glow, float colon_a);
/* Thin strokes, no glow. */
void  clockface_draw_minimal(float cx, float cy, float h, u32 core, float colon_a);
/* Split-flap cards; h = card height. */
float clockface_flip_width(float h);
void  clockface_draw_flip(float cx, float cy, float h, u32 card, u32 core, u32 accent, float colon_a);
/* Hands for hh:mm:ss (ss with fraction, sweeps smoothly). */
void  clockface_draw_analog(float cx, float cy, float r, int hh, int mm, float ss, u32 core, u32 accent);

#endif
