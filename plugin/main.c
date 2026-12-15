/*
 * orbitboot.prx - VSH plugin that opens Orbit instead of the XMB.
 *
 * Install: copy to ef0:/seplugins/orbitboot.prx and add to ef0:/seplugins/vsh.txt
 *     ef0:/seplugins/orbitboot.prx 1
 *
 * Every time the XMB starts (power-on with the CFW, quitting a game, leaving
 * Orbit with HOME...) this plugin boots Orbit's EBOOT, so games return to
 * Orbit. Escape hatches:
 *   - Orbit leaves an "xmb.flag" file when the user quits it with HOME:
 *     the plugin deletes it and lets the XMB through once.
 *   - Holding L while the XMB starts skips Orbit for that boot.
 *   - Holding R while the XMB starts makes PRO skip every VSH plugin.
 */
#include <pspkernel.h>
#include <pspctrl.h>
#include <psploadcore.h>
#include <psploadexec_kernel.h>

PSP_MODULE_INFO("OrbitBoot", 0x1000, 1, 0);

int sctrlKernelLoadExecVSHWithApitype(int apitype, const char *file, struct SceKernelLoadExecVSHParam *param);

#define APITYPE_MS2 0x141 /* homebrew from Memory Stick   */
#define APITYPE_EF2 0x152 /* homebrew from internal flash */

static const char *const k_dirs[] = { "ef0:/PSP/GAME/ORBIT", "ms0:/PSP/GAME/ORBIT" };

static unsigned k_strlen(const char *s)
{
    unsigned n = 0;
    while (s[n]) n++;
    return n;
}

static void k_join(char *out, const char *a, const char *b)
{
    while (*a) *out++ = *a++;
    while (*b) *out++ = *b++;
    *out = 0;
}

static void k_zero(void *p, unsigned n)
{
    char *c = p;
    while (n--) *c++ = 0;
}

static int exists(const char *path)
{
    SceIoStat st;
    return sceIoGetstat(path, &st) >= 0;
}

static int boot_thread(SceSize args, void *argp)
{
    (void)args; (void)argp;

    /* let the XMB module load before replacing it */
    for (int i = 0; i < 200 && !sceKernelFindModuleByName("vsh_module"); i++)
        sceKernelDelayThread(20000);
    sceKernelDelayThread(150000);

    SceCtrlData pad;
    k_zero(&pad, sizeof(pad));
    sceCtrlPeekBufferPositive(&pad, 1);
    if (pad.Buttons & PSP_CTRL_LTRIGGER) goto done;

    for (unsigned i = 0; i < sizeof(k_dirs) / sizeof(k_dirs[0]); i++) {
        static char eboot[64], flag[64];
        k_join(eboot, k_dirs[i], "/EBOOT.PBP");
        if (!exists(eboot)) continue;

        k_join(flag, k_dirs[i], "/xmb.flag");
        if (exists(flag)) {
            /* user asked for the XMB: honour it once */
            sceIoRemove(flag);
            goto done;
        }

        struct SceKernelLoadExecVSHParam param;
        k_zero(&param, sizeof(param));
        param.size = sizeof(param);
        param.args = k_strlen(eboot) + 1;
        param.argp = eboot;
        param.key = "game";
        sctrlKernelLoadExecVSHWithApitype(i == 0 ? APITYPE_EF2 : APITYPE_MS2, eboot, &param);
        break;
    }

done:
    sceKernelExitDeleteThread(0);
    return 0;
}

int module_start(SceSize args, void *argp)
{
    (void)args; (void)argp;
    SceUID th = sceKernelCreateThread("orbit_boot", boot_thread, 0x20, 0x1000, 0, NULL);
    if (th >= 0) sceKernelStartThread(th, 0, NULL);
    return 0;
}

int module_stop(SceSize args, void *argp)
{
    (void)args; (void)argp;
    return 0;
}
