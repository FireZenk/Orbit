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

#endif
