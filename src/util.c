#include "util.h"
#include <pspiofilemgr.h>
#include <stdio.h>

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

/* ------------------------------------------------------------ boot timing */

static char g_boot_log[512];
static int  g_boot_len;
static u64  g_boot_t0;

void boot_mark(const char *label)
{
    u64 t = now_us();
    if (!g_boot_t0) g_boot_t0 = t;
    if (g_boot_len < (int)sizeof(g_boot_log) - 48)
        g_boot_len += snprintf(g_boot_log + g_boot_len, sizeof(g_boot_log) - g_boot_len, "%-14s %6d ms\n", label,
                               (int)((t - g_boot_t0) / 1000));
}

void boot_log_write(const char *path)
{
    file_write_all(path, g_boot_log, g_boot_len);
}

static u64 parse_u64(const char *s)
{
    u64 v = 0;
    for (;; s++) {   /* hex, as written by orbitboot.prx */
        int d = *s >= '0' && *s <= '9' ? *s - '0' : *s >= 'a' && *s <= 'f' ? *s - 'a' + 10 : -1;
        if (d < 0) break;
        v = v * 16 + (u64)d;
    }
    return v;
}

void boot_import_vsh(const char *dir)
{
    char path[300], buf[128];
    snprintf(path, sizeof(path), "%s/boot_vsh.txt", dir);
    SceUID fd = sceIoOpen(path, PSP_O_RDONLY, 0);
    if (fd < 0) return;
    int n = sceIoRead(fd, buf, sizeof(buf) - 1);
    sceIoClose(fd);
    sceIoRemove(path);
    if (n <= 0) return;
    buf[n] = 0;

    u64 now = 0;
    sceRtcGetCurrentTick(&now);
    /* each line: "name ticks"; log how long before Orbit's main() it happened */
    for (char *line = buf; *line;) {
        char *end = strchr(line, '\n');
        if (end) *end = 0;
        char *sp = strchr(line, ' ');
        if (sp && g_boot_len < (int)sizeof(g_boot_log) - 48) {
            *sp = 0;
            u64 t = parse_u64(sp + 1);
            int ms = t && t <= now ? (int)((now - t) / 1000) : -1;
            g_boot_len += snprintf(g_boot_log + g_boot_len, sizeof(g_boot_log) - g_boot_len, "%-14s %6d ms\n", line, -ms);
        }
        if (!end) break;
        line = end + 1;
    }
}

int g_lang_en;
