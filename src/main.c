/*
 * Orbit - a fast, modern game launcher for PSP / PSP Go custom firmware.
 *
 * Lists ISO/CSO images and EBOOTs from the Memory Stick and the PSP Go
 * internal storage, shows them in an animated carousel with backgrounds
 * generated from each game's artwork, and boots them through the CFW
 * (ARK-4 or PRO) SystemControl API.
 */
#include <pspkernel.h>
#include <psppower.h>
#include <stdio.h>
#include <string.h>

#include "config.h"
#include "plugins.h"
#include "gfx.h"
#include "loader.h"
#include "ui.h"
#include "slide.h"
#include "audio.h"
#include "util.h"

PSP_MODULE_INFO("Orbit", PSP_MODULE_USER, 1, 0);
PSP_MAIN_THREAD_ATTR(THREAD_ATTR_USER | THREAD_ATTR_VFPU);
PSP_HEAP_SIZE_KB(-2048);

static volatile int g_exit_requested;

static int exit_callback(int a, int b, void *c)
{
    (void)a; (void)b; (void)c;
    g_exit_requested = 1;
    return 0;
}

static int callback_thread(SceSize args, void *argp)
{
    (void)args; (void)argp;
    int cb = sceKernelCreateCallback("orbit_exit", exit_callback, NULL);
    sceKernelRegisterExitCallback(cb);
    sceKernelSleepThreadCB();
    return 0;
}

static void setup_callbacks(void)
{
    int th = sceKernelCreateThread("orbit_cb", callback_thread, 0x11, 0xFA0, PSP_THREAD_ATTR_USER, NULL);
    if (th >= 0) sceKernelStartThread(th, 0, NULL);
}

int main(int argc, char *argv[])
{
    boot_mark("main");
    setup_callbacks();
    mem_init();
    /* Full speed while scanning and decoding artwork; the CFW resets the
     * clock for each game it boots. */
    scePowerSetClockFrequency(333, 333, 166);

    char self[256] = "ms0:/PSP/GAME/ORBIT/EBOOT.PBP";
    if (argc > 0 && argv[0] && strchr(argv[0], ':')) str_copy(self, argv[0], sizeof(self));
    char dir[256];
    str_copy(dir, self, sizeof(dir));
    char *slash = strrchr(dir, '/');
    if (slash) *slash = 0;
    config_set_dir(dir);
    /* xmb.flag only means something between quitting Orbit with HOME and the
     * XMB starting. One still here (the XMB never got to delete it) would make
     * orbitboot.prx send the next game's exit to the XMB instead of Orbit. */
    char flag[300];
    snprintf(flag, sizeof(flag), "%s/xmb.flag", dir);
    sceIoRemove(flag);
    plugins_restore();   /* undo the per-game plugin changes of the last launch */
    boot_import_vsh(dir);
    config_load();
    lang_apply();
    meta_preload();
    playtime_ingest();   /* time played in the game that just ended */

    /* scan first: the loader reads the storage while fonts and modules load */
    char cache[300];
    snprintf(cache, sizeof(cache), "%s/cache.txt", dir);
    loader_start(cache, self);
    boot_mark("loader");

    gfx_init();
    text_init();
    boot_mark("fonts");
    slide_init(dir);
    boot_mark("slide");
    audio_init();
    boot_mark("audio");

    ui_run(&g_exit_requested);
    audio_shutdown();

    /* Leaving with HOME means "take me to the XMB": tell orbitboot.prx (the
     * VSH plugin that otherwise reopens Orbit) to let the XMB through once. */
    file_write_all(flag, "1", 1);

    sceKernelExitGame();
    return 0;
}
