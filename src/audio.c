#include <pspkernel.h>
#include <pspaudio.h>
#include <pspatrac3.h>
#include <psputility.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "audio.h"
#include "config.h"
#include "util.h"

#define RATE        44100
#define SFX_LEN     512             /* samples per output block */
#define SFX_VOICES  4
#define VOL_SFX     0x6000
#define VOL_MUSIC   0x4800
#define MUSIC_FADE  0x0500          /* volume step per decoded frame (~0.5 s fade) */

static volatile int g_quit;
static volatile int g_sfx_on = 1, g_music_on = 1;

/* ------------------------------------------------------------------ sfx */

typedef struct { short *pcm; int len; } Sound;
static Sound g_snd[SFX_COUNT];

typedef struct { volatile int id, pos; } Voice;
static Voice g_voice[SFX_VOICES];
static volatile int g_voice_next;
static int g_sfx_ch = -1;
static SceUID g_sfx_th = -1;
static volatile int g_sfx_ready;

static float env_ad(float t, float attack, float decay)
{
    if (t < attack) return t / attack;
    return expf(-(t - attack) / decay);
}

static Sound synth(float secs, int kind)
{
    Sound s;
    s.len = (int)(secs * RATE);
    s.pcm = xmalloc(s.len * sizeof(short));
    if (!s.pcm) { s.len = 0; return s; }
    unsigned noise = 0x1234567;
    float lp = 0, ph = 0, ph2 = 0;
    for (int i = 0; i < s.len; i++) {
        float t = (float)i / RATE, v = 0;
        switch (kind) {
        case SFX_MOVE:      /* soft wooden tick */
            ph += 2 * M_PI * (1500.f - t * 9000.f) / RATE;
            v = sinf(ph) * env_ad(t, 0.0015f, 0.010f) * 0.32f;
            break;
        case SFX_TAB: {     /* airy whoosh: low-passed noise with a moving cutoff */
            noise = noise * 1664525u + 1013904223u;
            float n = ((int)(noise >> 9) - 0x400000) / (float)0x400000;
            float k = 0.04f + 0.25f * sinf(M_PI * t / secs);
            lp += (n - lp) * k;
            v = lp * sinf(M_PI * t / secs) * 0.55f;
            break;
        }
        case SFX_LAUNCH: {  /* two-note chime, E6 then B6 */
            float f1 = 1318.5f, f2 = 1975.5f;
            ph += 2 * M_PI * f1 / RATE;
            ph2 += 2 * M_PI * f2 / RATE;
            float a = sinf(ph) + 0.25f * sinf(2 * ph);
            float b = t > 0.09f ? (sinf(ph2) + 0.25f * sinf(2 * ph2)) * env_ad(t - 0.09f, 0.004f, 0.22f) : 0;
            v = (a * env_ad(t, 0.004f, 0.16f) + b) * 0.22f;
            break;
        }
        case SFX_FAV:       /* rising blip */
            ph += 2 * M_PI * (880.f + t * 5200.f) / RATE;
            v = sinf(ph) * env_ad(t, 0.003f, 0.05f) * 0.28f;
            break;
        case SFX_OPEN:      /* soft pop up */
            ph += 2 * M_PI * (420.f + t * 2600.f) / RATE;
            v = sinf(ph) * env_ad(t, 0.002f, 0.035f) * 0.38f;
            break;
        case SFX_CLOSE:     /* soft pop down */
            ph += 2 * M_PI * (900.f - t * 2600.f) / RATE;
            v = sinf(ph) * env_ad(t, 0.002f, 0.035f) * 0.34f;
            break;
        }
        if (v > 1) v = 1;
        if (v < -1) v = -1;
        s.pcm[i] = (short)(v * 32000);
    }
    return s;
}

/* Synthesis takes ~3 s on a PSP Go, so the result is kept in ORBIT/sfx.bin:
 * "OSF1", u32 version, u32 count, count x u32 length, then the PCM of each
 * sound one after another. Bump SFX_CACHE_VER whenever synth() changes. */
#define SFX_CACHE_MAGIC 0x3146534F   /* "OSF1" */
#define SFX_CACHE_VER   1

static const float k_sfx_secs[SFX_COUNT] = {
    [SFX_MOVE] = 0.045f, [SFX_TAB] = 0.20f, [SFX_LAUNCH] = 0.55f,
    [SFX_FAV] = 0.12f,   [SFX_OPEN] = 0.08f, [SFX_CLOSE] = 0.08f,
};

static void sfx_cache_path(char *out, int cap)
{
    snprintf(out, cap, "%s/sfx.bin", config_dir());
}

static int sfx_cache_load(void)
{
    char p[300];
    sfx_cache_path(p, sizeof(p));
    int size = 0;
    u8 *d = file_read_all(p, &size);
    if (!d) return 0;
    const u32 *h = (const u32 *)d;
    int hdr = (3 + SFX_COUNT) * 4, total = hdr;
    int ok = size >= hdr && h[0] == SFX_CACHE_MAGIC && h[1] == SFX_CACHE_VER && h[2] == SFX_COUNT;
    for (int i = 0; ok && i < SFX_COUNT; i++) {
        ok = (int)h[3 + i] == (int)(k_sfx_secs[i] * RATE);   /* a changed length means a stale file */
        total += h[3 + i] * sizeof(short);
    }
    if (!ok || size != total) { xfree(d); return 0; }
    /* the sounds point into the file buffer, which stays for the whole run */
    short *pcm = (short *)(d + hdr);
    for (int i = 0; i < SFX_COUNT; i++) {
        g_snd[i].pcm = pcm;
        g_snd[i].len = h[3 + i];
        pcm += g_snd[i].len;
    }
    return 1;
}

static void sfx_cache_save(void)
{
    int hdr = (3 + SFX_COUNT) * 4, total = hdr;
    for (int i = 0; i < SFX_COUNT; i++) {
        if (!g_snd[i].len) return;   /* a failed allocation: don't keep it */
        total += g_snd[i].len * sizeof(short);
    }
    u8 *d = xmalloc(total);
    if (!d) return;
    u32 *h = (u32 *)d;
    h[0] = SFX_CACHE_MAGIC;
    h[1] = SFX_CACHE_VER;
    h[2] = SFX_COUNT;
    u8 *o = d + hdr;
    for (int i = 0; i < SFX_COUNT; i++) {
        h[3 + i] = g_snd[i].len;
        memcpy(o, g_snd[i].pcm, g_snd[i].len * sizeof(short));
        o += g_snd[i].len * sizeof(short);
    }
    char p[300];
    sfx_cache_path(p, sizeof(p));
    file_write_all(p, d, total);
    xfree(d);
}

static int sfx_thread(SceSize args, void *argp)
{
    (void)args; (void)argp;
    /* The hardware keeps reading a buffer after the blocking call returns,
     * so alternate between two of them. */
    static short bufs[2][SFX_LEN * 2] __attribute__((aligned(64)));
    int cur = 0;

    /* Synthesis takes a noticeable moment on the PSP: do it here, below the
     * UI's priority, so it never delays start-up; then rise for low latency. */
    sceKernelChangeThreadPriority(0, 0x2A);   /* below the UI (0x20) and the loader (0x28) */
    if (sfx_cache_load()) {
        g_sfx_ready = 1;
        boot_mark("sfx cached");
    } else {
        for (int i = 0; i < SFX_COUNT; i++) g_snd[i] = synth(k_sfx_secs[i], i);
        g_sfx_ready = 1;
        boot_mark("sfx synth");
        sfx_cache_save();
    }
    sceKernelChangeThreadPriority(0, 0x12);

    while (!g_quit) {
        short *out = bufs[cur];
        int busy = 0;
        for (int v = 0; v < SFX_VOICES; v++) busy |= g_voice[v].id >= 0;
        if (!busy) { sceKernelDelayThread(5000); continue; }

        memset(out, 0, sizeof(bufs[0]));
        for (int v = 0; v < SFX_VOICES; v++) {
            Voice *vo = &g_voice[v];
            int id = vo->id;
            if (id < 0) continue;
            const Sound *s = &g_snd[id];
            int pos = vo->pos;
            for (int i = 0; i < SFX_LEN && pos < s->len; i++, pos++) {
                int m = out[i * 2] + s->pcm[pos];
                if (m > 32767) m = 32767;
                if (m < -32768) m = -32768;
                out[i * 2] = out[i * 2 + 1] = (short)m;
            }
            vo->pos = pos;
            if (pos >= s->len) vo->id = -1;
        }
        sceAudioOutputPannedBlocking(g_sfx_ch, VOL_SFX, VOL_SFX, out);
        cur ^= 1;
    }
    return 0;
}

void audio_sfx(int id)
{
    if (!g_sfx_on || !g_sfx_ready || g_sfx_ch < 0 || id < 0 || id >= SFX_COUNT || !g_snd[id].len) return;
    /* a new move tick replaces the previous one instead of stacking */
    if (id == SFX_MOVE)
        for (int v = 0; v < SFX_VOICES; v++)
            if (g_voice[v].id == SFX_MOVE) { g_voice[v].pos = 0; return; }
    int v = g_voice_next;
    g_voice_next = (v + 1) % SFX_VOICES;
    g_voice[v].id = -1;
    g_voice[v].pos = 0;
    g_voice[v].id = id;
}

/* ---------------------------------------------------------------- music */

static int g_mus_ch = -1;
static SceUID g_mus_th = -1;
static volatile int g_atrac_ok;
static volatile int g_want = -1;

/* single-slot handover from the loader */
static volatile int g_new_game = -1;
static void *volatile g_new_data;
static volatile int g_new_size;
static SceUID g_mutex = -1;

void audio_music_want(int game)
{
    g_want = game;
}

int audio_music_wanted(void) { return g_music_on && g_atrac_ok ? g_want : -1; }

void audio_music_submit(int game, void *data, int size)
{
    if (game != g_want || !g_music_on || !g_atrac_ok) { xfree(data); return; }
    sceKernelWaitSema(g_mutex, 1, NULL);
    xfree(g_new_data);
    g_new_data = data;
    g_new_size = size;
    g_new_game = game;
    sceKernelSignalSema(g_mutex, 1);
}

static int music_thread(SceSize args, void *argp)
{
    (void)args; (void)argp;
    static short bufs[2][2048 * 2] __attribute__((aligned(64)));   /* see sfx_thread */
    int cur = 0;
    int id = -1, playing = -1, chlen = 1024, vol = 0;

    /* Loading system modules stalls every other file read for ~2 s on a
     * PSP Go (measured: a 46 KB icon took 1.9 s). Wait until music is
     * actually wanted, by then the start-up reads are done. */
    while (!g_quit && (!g_music_on || g_want < 0)) sceKernelDelayThread(50000);
    if (g_quit) return 0;
    int a = sceUtilityLoadModule(PSP_MODULE_AV_AVCODEC);
    int b = sceUtilityLoadModule(PSP_MODULE_AV_ATRAC3PLUS);
    g_atrac_ok = (a >= 0 || a == (int)0x80020139) && (b >= 0 || b == (int)0x80020139); /* 139 = already loaded */
    boot_mark("codecs");
    if (!g_atrac_ok) return 0;
    void *data = NULL;
    int size = 0;

    while (!g_quit) {
        int want = g_music_on ? g_want : -1;

        /* switch track once the current one has faded out */
        if (g_new_data && (id < 0 || vol == 0)) {
            sceKernelWaitSema(g_mutex, 1, NULL);
            void *nd = g_new_data;
            int ns = g_new_size, ng = g_new_game;
            g_new_data = NULL;
            sceKernelSignalSema(g_mutex, 1);
            if (id >= 0) sceAtracReleaseAtracID(id);
            xfree(data);
            id = -1; data = NULL; playing = -1;
            if (ng == want) {
                id = sceAtracSetDataAndGetID(nd, ns);
                if (id >= 0) {
                    data = nd; size = ns; playing = ng; vol = 0;
                    sceAtracSetLoopNum(id, -1);
                } else {
                    xfree(nd);
                }
            } else {
                xfree(nd);
            }
        }

        if (id < 0) { sceKernelDelayThread(10000); continue; }

        int target = (playing == want) ? VOL_MUSIC : 0;
        if (vol < target) vol = vol + MUSIC_FADE > target ? target : vol + MUSIC_FADE;
        if (vol > target) vol = vol - MUSIC_FADE < target ? target : vol - MUSIC_FADE;
        if (vol == 0 && target == 0) {
            /* faded out and nobody wants it any more */
            sceAtracReleaseAtracID(id);
            xfree(data);
            id = -1; data = NULL; playing = -1;
            continue;
        }

        short *pcm = bufs[cur];
        int n = 0, end = 0, remain = 0;
        int r = sceAtracDecodeData(id, (u16 *)pcm, &n, &end, &remain);
        if (r < 0 || n <= 0 || end) {
            /* no loop info in the file: restart from the beginning */
            sceAtracReleaseAtracID(id);
            id = sceAtracSetDataAndGetID(data, size);
            if (id < 0) { xfree(data); data = NULL; playing = -1; }
            if (r < 0 || n <= 0) continue;
        }
        if (n != chlen) {
            if (n > chlen) {
                sceAudioSetChannelDataLen(g_mus_ch, n);
                chlen = n;
            } else {
                memset(pcm + n * 2, 0, (chlen - n) * 4);
            }
        }
        sceAudioOutputPannedBlocking(g_mus_ch, vol, vol, pcm);
        cur ^= 1;
    }
    if (id >= 0) sceAtracReleaseAtracID(id);
    xfree(data);
    return 0;
}

/* ----------------------------------------------------------------- setup */

void audio_set_enabled(int sfx, int music)
{
    g_sfx_on = sfx;
    g_music_on = music;
}

void audio_init(void)
{
    for (int v = 0; v < SFX_VOICES; v++) g_voice[v].id = -1;

    g_sfx_ch = sceAudioChReserve(PSP_AUDIO_NEXT_CHANNEL, SFX_LEN, PSP_AUDIO_FORMAT_STEREO);
    if (g_sfx_ch >= 0) {
        g_sfx_th = sceKernelCreateThread("orbit_sfx", sfx_thread, 0x12, 0x4000, 0, NULL);
        if (g_sfx_th >= 0) sceKernelStartThread(g_sfx_th, 0, NULL);
    }

    g_mutex = sceKernelCreateSema("orbit_music", 0, 1, 1, NULL);
    g_mus_ch = sceAudioChReserve(PSP_AUDIO_NEXT_CHANNEL, 1024, PSP_AUDIO_FORMAT_STEREO);
    if (g_mus_ch >= 0 && g_mutex >= 0) {
        g_mus_th = sceKernelCreateThread("orbit_music", music_thread, 0x14, 0x8000, 0, NULL);
        if (g_mus_th >= 0) sceKernelStartThread(g_mus_th, 0, NULL);
    }
}

void audio_shutdown(void)
{
    g_quit = 1;
    if (g_sfx_th >= 0) { sceKernelWaitThreadEnd(g_sfx_th, NULL); sceKernelDeleteThread(g_sfx_th); }
    if (g_mus_th >= 0) { sceKernelWaitThreadEnd(g_mus_th, NULL); sceKernelDeleteThread(g_mus_th); }
    if (g_sfx_ch >= 0) sceAudioChRelease(g_sfx_ch);
    if (g_mus_ch >= 0) sceAudioChRelease(g_mus_ch);
    g_sfx_th = g_mus_th = -1;
    g_sfx_ch = g_mus_ch = -1;
}
