#ifndef ORBIT_UTIL_H
#define ORBIT_UTIL_H

#include <psptypes.h>
#include <stddef.h>

/* Allocation guarded by a semaphore: the asset loader thread and the main
 * thread both allocate, and libpng/zlib are routed through these too. */
void  mem_init(void);
void *xmalloc(size_t n);
void *xcalloc(size_t n, size_t sz);
void *xmemalign(size_t align, size_t n);
void  xfree(void *p);

u64   now_us(void);

/* Start-up timing: boot_mark() notes ms since main(); boot_log_write() dumps them. */
void  boot_mark(const char *label);
void  boot_log_write(const char *path);
/* Reads (and deletes) the plugin's boot_vsh.txt and logs its marks relative to now. */
void  boot_import_vsh(const char *dir);
int   file_exists(const char *path);
int   dir_exists(const char *path);
void *file_read_all(const char *path, int *size_out);
int   file_write_all(const char *path, const void *data, int size);

void  str_copy(char *dst, const char *src, size_t cap);
int   str_ends_with_ci(const char *s, const char *suffix);

static inline float clampf(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }
static inline float lerpf(float a, float b, float t) { return a + (b - a) * t; }
static inline float absf(float v) { return v < 0 ? -v : v; }
/* Frame-rate independent exponential approach. */
float approach(float cur, float target, float speed, float dt);
float ease_out_cubic(float t);

/* Interface language: TR("Jugar", "Play") picks the text for the current one. */
extern int g_lang_en;
#define TR(es, en) (g_lang_en ? (en) : (es))

#endif
