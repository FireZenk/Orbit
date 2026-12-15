#ifndef ORBIT_ISO_H
#define ORBIT_ISO_H

#include <psptypes.h>

/* Minimal reader for PSP UMD images: plain .iso and CISO (.cso v1, deflate). */
typedef struct IsoImage IsoImage;

IsoImage *iso_open(const char *path);
void      iso_close(IsoImage *img);
/* Read len bytes at byte offset of the *uncompressed* image. */
int       iso_read(IsoImage *img, u32 offset, void *buf, u32 len);
/* Locate a file by path ("PSP_GAME/ICON0.PNG"); returns 0 on success. */
int       iso_find(IsoImage *img, const char *path, u32 *offset, u32 *size);
/* Load a whole file (xfree the result), NULL if missing or larger than max. */
void     *iso_load(IsoImage *img, const char *path, int max_size, int *size_out);

#endif
