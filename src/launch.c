#include "launch.h"

#include <pspkernel.h>
#include <pspumd.h>
#include <psploadexec_kernel.h>
#include <string.h>

/* SystemCtrlForUser imports (src/sctrl.S). Same NIDs on ARK-4 and PRO. */
int sctrlKernelLoadExecVSHWithApitype(int apitype, const char *file, struct SceKernelLoadExecVSHParam *param);
int sctrlSESetUmdFile(const char *file);
int sctrlSESetBootConfFileIndex(int index);
int sctrlSESetDiscType(int type);
int sctrlHENGetVersion(void);

/* Init apitypes (pspinit.h): *_EF variants are the PSP Go internal storage. */
#define APITYPE_UMDEMU_MS1  0x123
#define APITYPE_UMDEMU_EF1  0x125
#define APITYPE_MS2         0x141  /* homebrew from Memory Stick   */
#define APITYPE_EF2         0x152  /* homebrew from internal flash */
#define APITYPE_MS5         0x144  /* POPS from Memory Stick       */
#define APITYPE_EF5         0x155  /* POPS from internal flash     */

/* Boot configuration indices (identical in ARK-4 and PRO). */
#define BOOTCONF_UMD      0
#define BOOTCONF_INFERNO  3

#define UMD_EBOOT "disc0:/PSP_GAME/SYSDIR/EBOOT.BIN"

static int is_ef0(const char *p) { return strncasecmp(p, "ef0:", 4) == 0; }

int launch_cfw_available(void)
{
    /* Unresolved imports return SCE_KERNEL_ERROR_LIBRARY_NOT_YET_LINKED (0x8002013A,
     * negative); emulators without a CFW return 0. Real ARK-4 / PRO return > 0. */
    return sctrlHENGetVersion() > 0;
}

static int launch_iso(const Game *g)
{
    struct SceKernelLoadExecVSHParam param;
    memset(&param, 0, sizeof(param));
    param.size = sizeof(param);
    param.args = strlen(UMD_EBOOT) + 1;
    param.argp = (void *)UMD_EBOOT;
    param.key = "umdemu";

    sctrlSESetDiscType(PSP_UMD_TYPE_GAME);
    sctrlSESetBootConfFileIndex(BOOTCONF_INFERNO);
    sctrlSESetUmdFile(g->launch_path);
    return sctrlKernelLoadExecVSHWithApitype(is_ef0(g->launch_path) ? APITYPE_UMDEMU_EF1 : APITYPE_UMDEMU_MS1,
                                             g->launch_path, &param);
}

static int launch_psn(const Game *g)
{
    struct SceKernelLoadExecVSHParam param;
    memset(&param, 0, sizeof(param));
    param.size = sizeof(param);
    param.args = strlen(UMD_EBOOT) + 1;
    param.argp = (void *)UMD_EBOOT;
    param.key = "umdemu";

    sctrlSESetBootConfFileIndex(BOOTCONF_UMD);
    sctrlSESetUmdFile("");
    return sctrlKernelLoadExecVSHWithApitype(is_ef0(g->path) ? APITYPE_UMDEMU_EF1 : APITYPE_UMDEMU_MS1,
                                             g->path, &param);
}

static int launch_pops(const Game *g)
{
    struct SceKernelLoadExecVSHParam param;
    memset(&param, 0, sizeof(param));
    param.size = sizeof(param);
    param.args = strlen(g->path) + 1;
    param.argp = (void *)g->path;
    param.key = "pops";
    return sctrlKernelLoadExecVSHWithApitype(is_ef0(g->path) ? APITYPE_EF5 : APITYPE_MS5, g->path, &param);
}

static int launch_homebrew(const Game *g)
{
    struct SceKernelLoadExecVSHParam param;
    memset(&param, 0, sizeof(param));
    param.size = sizeof(param);
    param.args = strlen(g->path) + 1;
    param.argp = (void *)g->path;
    param.key = "game";
    return sctrlKernelLoadExecVSHWithApitype(is_ef0(g->path) ? APITYPE_EF2 : APITYPE_MS2, g->path, &param);
}

int launch_game(const Game *g)
{
    if (!launch_cfw_available()) return -1;
    switch (g->type) {
    case GAME_ISO: return launch_iso(g);
    case GAME_PSN: return launch_psn(g);
    case GAME_PS1: return launch_pops(g);
    default:       return launch_homebrew(g);
    }
}
