#ifndef ORBIT_SLIDE_H
#define ORBIT_SLIDE_H

/* Extract and load orbitctl.prx (kernel helper) from dir. Safe to call
 * without CFW or on other models: slide_closed() then always returns 0. */
void slide_init(const char *dir);

/* 1 while a PSP Go has its slider closed. */
int slide_closed(void);

/* Backlight off (0) / back on (1). Returns 0 when not available. */
int slide_backlight(int on);

#endif
