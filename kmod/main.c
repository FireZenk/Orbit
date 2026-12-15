/*
 * orbitctl.prx - tiny kernel helper for Orbit.
 *
 * The PSP Go slide state (bit 0x20000000 = slide open) is only reported to
 * kernel-mode callers of sceCtrl. Orbit extracts this module next to its
 * EBOOT, loads it through the CFW's kubridge and calls orbitCtlButtons()
 * through a syscall export. It also switches the backlight off/on for the
 * closed-slider screen.
 */
#include <pspkernel.h>
#include <pspctrl.h>
#include <pspsdk.h>
#include <pspdisplay_kernel.h>

PSP_MODULE_INFO("OrbitCtl", PSP_MODULE_KERNEL, 1, 0);
PSP_NO_CREATE_MAIN_THREAD();

unsigned int orbitCtlButtons(void)
{
    int k1 = pspSdkSetK1(0);
    SceCtrlData pad;
    sceCtrlPeekBufferPositive(&pad, 1);
    pspSdkSetK1(k1);
    return pad.Buttons;
}

static int g_saved_level = -1;

/* on = 0: remember the brightness and switch the backlight off; on = 1: restore. */
int orbitCtlBacklight(int on)
{
    int k1 = pspSdkSetK1(0);
    if (!on) {
        if (g_saved_level < 0) {
            int level = 0, unk = 0;
            sceDisplayGetBrightness(&level, &unk);
            g_saved_level = level > 0 ? level : 72;
        }
        sceDisplaySetBrightness(0, 0);
    } else if (g_saved_level >= 0) {
        sceDisplaySetBrightness(g_saved_level, 0);
        g_saved_level = -1;
    }
    pspSdkSetK1(k1);
    return 0;
}

int module_start(SceSize args, void *argp)
{
    (void)args; (void)argp;
    return 0;
}

int module_stop(SceSize args, void *argp)
{
    (void)args; (void)argp;
    return 0;
}
