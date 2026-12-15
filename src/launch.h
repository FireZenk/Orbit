#ifndef ORBIT_LAUNCH_H
#define ORBIT_LAUNCH_H

#include "games.h"

/* Hand the game to the custom firmware. Only returns on failure (<0). */
int launch_game(const Game *g);
/* Non-zero when a SystemControl (ARK-4 / PRO) is present. */
int launch_cfw_available(void);

#endif
