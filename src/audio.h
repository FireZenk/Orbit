#ifndef ORBIT_AUDIO_H
#define ORBIT_AUDIO_H

/* Navigation sounds (synthesised at start-up) and the focused game's SND0.AT3
 * preview, each on its own hardware channel and thread. */

enum { SFX_MOVE, SFX_TAB, SFX_LAUNCH, SFX_FAV, SFX_OPEN, SFX_CLOSE, SFX_COUNT };

void audio_init(void);
void audio_shutdown(void);

void audio_set_enabled(int sfx, int music);
void audio_sfx(int id);

/* Music follows the focus: the UI says which game it wants (-1 = silence,
 * fades out), the loader hands over the SND0 data for that game. */
void audio_music_want(int game);
int  audio_music_wanted(void);
/* Takes ownership of data (freed with xfree); ignored if game is no longer wanted. */
void audio_music_submit(int game, void *data, int size);

#endif
