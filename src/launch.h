#ifndef ORBIT_LAUNCH_H
#define ORBIT_LAUNCH_H

#include "games.h"

#define LAUNCH_ERR_NO_CFW  (-1)
#define LAUNCH_ERR_NO_CORE (-2)   /* ROM without a RetroArch core for it */

/* Hand the game to the custom firmware. Only returns on failure (<0). */
int launch_game(const Game *g);
/* Name of the emulator core a ROM wants ("gpSP"), for messages. */
const char *launch_core_name(const Game *g);
/* Non-zero when a SystemControl (ARK-4 / PRO) is present. */
int launch_cfw_available(void);

#endif
