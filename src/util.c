#include "util.h"

#include <pspkernel.h>
#include <psprtc.h>
#include <malloc.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

static SceUID g_mem_sema = -1;

void mem_init(void)
{
    g_mem_sema = sceKernelCreateSema("orbit_mem", 0, 1, 1, NULL);
}

static inline void mem_lock(void)   { if (g_mem_sema >= 0) sceKernelWaitSema(g_mem_sema, 1, NULL); }
static inline void mem_unlock(void) { if (g_mem_sema >= 0) sceKernelSignalSema(g_mem_sema, 1); }

void *xmalloc(size_t n)
{
    mem_lock();
    void *p = malloc(n);
    mem_unlock();
    return p;
}

void *xcalloc(size_t n, size_t sz)
{
    mem_lock();
    void *p = calloc(n, sz);
    mem_unlock();
    return p;
}

void *xmemalign(size_t align, size_t n)
{
    mem_lock();
    void *p = memalign(align, n);
    mem_unlock();
    return p;
}

void xfree(void *p)
{
    if (!p) return;
    mem_lock();
    free(p);
    mem_unlock();
}

u64 now_us(void)
{
    u64 tick;
    sceRtcGetCurrentTick(&tick);
    return tick;
}

int file_exists(const char *path)
{
    SceIoStat st;
    return sceIoGetstat(path, &st) >= 0 && !FIO_S_ISDIR(st.st_mode);
}

int dir_exists(const char *path)
{
    SceUID d = sceIoDopen(path);
    if (d < 0) return 0;
    sceIoDclose(d);
    return 1;
}

void *file_read_all(const char *path, int *size_out)
{
    SceUID fd = sceIoOpen(path, PSP_O_RDONLY, 0);
    if (fd < 0) return NULL;
    int size = (int)sceIoLseek(fd, 0, PSP_SEEK_END);
    sceIoLseek(fd, 0, PSP_SEEK_SET);
    if (size < 0) { sceIoClose(fd); return NULL; }
    char *buf = xmalloc(size + 1);
    if (!buf) { sceIoClose(fd); return NULL; }
    int got = sceIoRead(fd, buf, size);
    sceIoClose(fd);
    if (got != size) { xfree(buf); return NULL; }
    buf[size] = 0;
    if (size_out) *size_out = size;
    return buf;
}

int file_write_all(const char *path, const void *data, int size)
{
    SceUID fd = sceIoOpen(path, PSP_O_WRONLY | PSP_O_CREAT | PSP_O_TRUNC, 0777);
    if (fd < 0) return fd;
    int w = sceIoWrite(fd, data, size);
    sceIoClose(fd);
    return w == size ? 0 : -1;
}

void str_copy(char *dst, const char *src, size_t cap)
{
    if (!cap) return;
    size_t i = 0;
    for (; src && src[i] && i + 1 < cap; i++) dst[i] = src[i];
    dst[i] = 0;
}

int str_ends_with_ci(const char *s, const char *suffix)
{
    size_t ls = strlen(s), lx = strlen(suffix);
    if (lx > ls) return 0;
    return strcasecmp(s + ls - lx, suffix) == 0;
}

float approach(float cur, float target, float speed, float dt)
{
    float k = 1.0f - expf(-speed * dt);
    return cur + (target - cur) * k;
}

float ease_out_cubic(float t)
{
    t = clampf(t, 0.0f, 1.0f);
    float u = 1.0f - t;
    return 1.0f - u * u * u;
}
