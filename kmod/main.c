/*
 * orbitctl.prx - tiny kernel helper for Orbit.
 *
 * The PSP Go slide state (bit 0x20000000 = slide open) is only reported to
 * kernel-mode callers of sceCtrl. Orbit extracts this module next to its
 * EBOOT, loads it through the CFW's kubridge and calls orbitCtlButtons()
 * through a syscall export.
 */
#include <pspkernel.h>
#include <pspctrl.h>
#include <pspsdk.h>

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
