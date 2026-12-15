#include "launch.h"

#include <pspkernel.h>
#include <pspumd.h>
#include <psploadexec_kernel.h>
#include <stdio.h>
#include <string.h>

#include "config.h"
#include "util.h"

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

/* ------------------------------------------------------------------ ROMs */

/* ROMs run in RetroArch: each core is a full EBOOT, <RetroArch>/CORES/
 * <core>_libretro.PBP, that takes the content path as argv[1]. Quitting it
 * goes back to the VSH, where orbitboot.prx brings Orbit up again. */

/* Gambatte last: on a PSP Go (RetroArch 1.22.2) it reboots the console as
 * soon as a game starts, while Gearboy runs the same ROMs fine. */
static const char *const k_gb_cores[] = { "gearboy", "tgbdual", "sameboy", "gambatte", NULL };
static const char *const k_gba_cores[] = { "gpsp", "mgba", "vba_next", "vbam", NULL };

const char *launch_core_name(const Game *g)
{
    return g->type == GAME_GBA ? "gpSP" : "Gearboy";
}

#define MAX_CORE_DIRS 8

/* <dev>:/PSP/GAME/<any>/CORES folders, internal storage first. */
static int core_dirs(char dirs[][160])
{
    static const char *const roots[] = { "ef0:/PSP/GAME", "ms0:/PSP/GAME" };
    int n = 0;
    SceIoDirent *ent = xcalloc(1, sizeof(SceIoDirent));
    if (!ent) return 0;
    for (int r = 0; r < 2 && n < MAX_CORE_DIRS; r++) {
        SceUID d = sceIoDopen(roots[r]);
        if (d < 0) continue;
        while (n < MAX_CORE_DIRS && (memset(ent, 0, sizeof(*ent)), sceIoDread(d, ent) > 0)) {
            if (ent->d_name[0] == '.' || !FIO_S_ISDIR(ent->d_stat.st_mode)) continue;
            snprintf(dirs[n], 160, "%s/%s/CORES", roots[r], ent->d_name);
            if (dir_exists(dirs[n])) n++;
        }
        sceIoDclose(d);
    }
    xfree(ent);
    return n;
}

static int find_core(const Game *g, char *out, int cap)
{
    const char *override = g->type == GAME_GBA ? g_cfg.core_gba : g_cfg.core_gb;
    if (override[0] && file_exists(override)) { str_copy(out, override, cap); return 0; }

    char dirs[MAX_CORE_DIRS][160];
    int nd = core_dirs(dirs);
    const char *const *names = g->type == GAME_GBA ? k_gba_cores : k_gb_cores;
    for (int i = 0; names[i]; i++)
        for (int d = 0; d < nd; d++) {
            snprintf(out, cap, "%s/%s_libretro.PBP", dirs[d], names[i]);
            if (file_exists(out)) return 0;
        }
    return -1;
}

static int launch_rom(const Game *g)
{
    char core[256];
    if (find_core(g, core, sizeof(core)) < 0) return LAUNCH_ERR_NO_CORE;

    /* argv: core EBOOT, then the ROM */
    char argp[520];
    int n = strlen(core) + 1, m = strlen(g->path) + 1;
    if (n + m > (int)sizeof(argp)) return LAUNCH_ERR_NO_CORE;
    memcpy(argp, core, n);
    memcpy(argp + n, g->path, m);

    struct SceKernelLoadExecVSHParam param;
    memset(&param, 0, sizeof(param));
    param.size = sizeof(param);
    param.args = n + m;
    param.argp = argp;
    param.key = "game";
    return sctrlKernelLoadExecVSHWithApitype(is_ef0(core) ? APITYPE_EF2 : APITYPE_MS2, core, &param);
}

int launch_game(const Game *g)
{
    if (!launch_cfw_available()) return LAUNCH_ERR_NO_CFW;
    if (game_is_rom(g->type)) return launch_rom(g);
    switch (g->type) {
    case GAME_ISO: return launch_iso(g);
    case GAME_PSN: return launch_psn(g);
    case GAME_PS1: return launch_pops(g);
    default:       return launch_homebrew(g);
    }
}
