#ifndef ORBIT_OSK_H
#define ORBIT_OSK_H

/* The system on-screen keyboard over a frame drawn by draw_frame (called
 * between gfx_begin and the end of each frame). Text is UTF-8.
 * Returns 1 if the user accepted, 0 if cancelled or on error. */
int osk_input(const char *title, const char *initial, char *out, int cap, void (*draw_frame)(void));

#endif
