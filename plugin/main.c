/*
 * orbitboot.prx - opens Orbit instead of the XMB.
 *
 * Install: copy to ef0:/seplugins/orbitboot.prx and add this line to
 * ef0:/seplugins/vsh.txt, game.txt and pops.txt:
 *     ef0:/seplugins/orbitboot.prx 1
 *
 * In games (game.txt / pops.txt) it hooks the kernel's exit-to-XMB call so
 * quitting a game boots Orbit directly, skipping one full XMB start-up.
 * Holding L while choosing "exit" goes to the XMB instead.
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
#include <psprtc.h>
#include <pspinit.h>
#include <pspsdk.h>

PSP_MODULE_INFO("OrbitBoot", 0x1000, 1, 0);

int sctrlKernelLoadExecVSHWithApitype(int apitype, const char *file, struct SceKernelLoadExecVSHParam *param);
u32 sctrlHENFindFunction(const char *mod_name, const char *library, u32 nid);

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

/* "name <microseconds>\n" lines for Orbit's boot.log, which turns them into
 * the time from this plugin starting to Orbit drawing its first frame. */
static char g_tlog[96];
static unsigned g_tlen;

static void tmark(const char *name)
{
    u64 t = 0;
    sceRtcGetCurrentTick(&t);
    char num[17];   /* hex: no 64-bit division without libgcc */
    int n = 0;
    do { num[n++] = "0123456789abcdef"[t & 15]; t >>= 4; } while (t && n < 16);
    while (*name && g_tlen < sizeof(g_tlog) - 2) g_tlog[g_tlen++] = *name++;
    g_tlog[g_tlen++] = ' ';
    while (n && g_tlen < sizeof(g_tlog) - 1) g_tlog[g_tlen++] = num[--n];
    if (g_tlen < sizeof(g_tlog)) g_tlog[g_tlen++] = '\n';
}

static void tlog_write(const char *path)
{
    SceUID fd = sceIoOpen(path, PSP_O_WRONLY | PSP_O_CREAT | PSP_O_TRUNC, 0777);
    if (fd < 0) return;
    sceIoWrite(fd, g_tlog, g_tlen);
    sceIoClose(fd);
}

static int boot_thread(SceSize args, void *argp)
{
    (void)args; (void)argp;

    tmark("plugin");
    if (sceKernelFindModuleByName("vsh_module")) tmark("vsh_loaded");

    /* Boot Orbit straight away instead of waiting for the XMB to finish
     * loading; only wait for the storage holding it to be mounted. */
    int found = -1;
    for (int t = 0; t < 200 && found < 0; t++) {
        for (unsigned i = 0; i < sizeof(k_dirs) / sizeof(k_dirs[0]) && found < 0; i++)
            if (exists(k_dirs[i])) found = (int)i;
        if (found < 0) sceKernelDelayThread(10000);
    }
    if (found < 0) goto done;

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

        static char tpath[64];
        k_join(tpath, k_dirs[i], "/boot_vsh.txt");
        tmark("exec");
        tlog_write(tpath);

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

/* ------------------------------------------------------- game mode: exit hook */

/* Exits to the XMB, hooked so quitting a game boots Orbit directly.
 * LoadExecForKernel 0x08F7166C is sceKernelExitVSHVSH (the one ARK-4 hooks);
 * LoadExecForUser ones are what games call themselves. */
static const struct { const char *lib; u32 nid; const char *name; } k_exits[] = {
    { "LoadExecForKernel", 0x08F7166C, "ExitVSHVSH" },
    { "LoadExecForUser",   0x05572A5F, "ExitGame" },
    { "LoadExecForUser",   0x2AC9954B, "ExitGameWithStatus" },
};
#define N_EXITS (sizeof(k_exits) / sizeof(k_exits[0]))

static u32 g_tramp[N_EXITS][5];
static int g_hooked[N_EXITS];

/* diagnostics for exit.log: what got hooked and what happened on exit */
static char g_diag[512];
static unsigned g_dlen;

static void dput(const char *s)
{
    while (*s && g_dlen < sizeof(g_diag) - 1) g_diag[g_dlen++] = *s++;
}

static void dhex(u32 v)
{
    char b[11] = "0x";
    for (int i = 0; i < 8; i++) b[2 + i] = "0123456789abcdef"[(v >> (28 - 4 * i)) & 15];
    b[10] = 0;
    dput(b);
}

static void diag_write(void)
{
    for (unsigned i = 0; i < sizeof(k_dirs) / sizeof(k_dirs[0]); i++) {
        if (!exists(k_dirs[i])) continue;
        static char path[64];
        k_join(path, k_dirs[i], "/exit.log");
        SceUID fd = sceIoOpen(path, PSP_O_WRONLY | PSP_O_CREAT | PSP_O_TRUNC, 0777);
        if (fd < 0) continue;
        sceIoWrite(fd, g_diag, g_dlen);
        sceIoClose(fd);
        return;
    }
}

static int go_orbit(int which)
{
    dput("hook ");
    dput(k_exits[which].name);
    dput("\n");

    SceCtrlData pad;
    k_zero(&pad, sizeof(pad));
    sceCtrlPeekBufferPositive(&pad, 1);
    if (pad.Buttons & PSP_CTRL_LTRIGGER) { dput("L held: XMB\n"); diag_write(); return 0; }

    for (unsigned i = 0; i < sizeof(k_dirs) / sizeof(k_dirs[0]); i++) {
        static char eboot[64], flag[64];
        k_join(eboot, k_dirs[i], "/EBOOT.PBP");
        if (!exists(eboot)) continue;
        /* Orbit itself quitting with HOME asked for the XMB */
        k_join(flag, k_dirs[i], "/xmb.flag");
        if (exists(flag)) { dput("xmb.flag: XMB\n"); diag_write(); return 0; }

        static char tpath[64];
        k_join(tpath, k_dirs[i], "/boot_vsh.txt");
        g_tlen = 0;
        tmark("game_exit");
        tlog_write(tpath);
        dput("loadexec ");
        dput(eboot);
        dput("\n");
        diag_write();

        static struct SceKernelLoadExecVSHParam lp;
        k_zero(&lp, sizeof(lp));
        lp.size = sizeof(lp);
        lp.args = k_strlen(eboot) + 1;
        lp.argp = eboot;
        lp.key = "game";
        int r = sctrlKernelLoadExecVSHWithApitype(i == 0 ? APITYPE_EF2 : APITYPE_MS2, eboot, &lp);
        /* only reached if that failed: fall back to the XMB */
        dput("loadexec failed ");
        dhex((u32)r);
        dput("\n");
        diag_write();
        return 0;
    }
    dput("no Orbit EBOOT\n");
    diag_write();
    return 0;
}

static int exit_hook0(void *p) { u32 k1 = pspSdkSetK1(0); go_orbit(0); pspSdkSetK1(k1); return ((int (*)(void *))g_tramp[0])(p); }
static int exit_hook1(void *p) { u32 k1 = pspSdkSetK1(0); go_orbit(1); pspSdkSetK1(k1); return ((int (*)(void *))g_tramp[1])(p); }
static int exit_hook2(void *p) { u32 k1 = pspSdkSetK1(0); go_orbit(2); pspSdkSetK1(k1); return ((int (*)(void *))g_tramp[2])(p); }
static void *const k_hooks[N_EXITS] = { exit_hook0, exit_hook1, exit_hook2 };

/* Davee's hijack: copy the first two instructions into a trampoline that
 * jumps back, then make the function jump to the hook. */
static void hijack(int i, u32 addr)
{
    u32 *t = g_tramp[i];
    t[0] = _lw(addr);
    t[1] = _lw(addr + 4);
    t[2] = 0;
    t[3] = 0x08000000 | (((addr + 8) & 0x0FFFFFFC) >> 2);
    t[4] = 0;
    _sw(0x08000000 | (((u32)k_hooks[i] >> 2) & 0x03FFFFFF), addr);
    _sw(0, addr + 4);
    g_hooked[i] = 1;
}

static void install_exit_hooks(int mode)
{
    dput("mode ");
    dhex((u32)mode);
    dput("\n");
    for (unsigned i = 0; i < N_EXITS; i++) {
        u32 fn = sctrlHENFindFunction("sceLoadExec", k_exits[i].lib, k_exits[i].nid);
        dput(k_exits[i].name);
        dput(" fn=");
        dhex(fn);
        if (!fn) { dput(" missing\n"); continue; }
        /* the first two instructions are copied, so they must not be branches */
        int ok = 1;
        for (int j = 0; j < 2; j++) {
            u32 ins = _lw(fn + j * 4), op = ins >> 26;
            dput(" ");
            dhex(ins);
            if (op == 0x02 || op == 0x03 || (op >= 0x04 && op <= 0x07) || op == 0x01) ok = 0;
        }
        if (ok) hijack(i, fn);
        dput(ok ? " hooked\n" : " skipped\n");
    }
    sceKernelDcacheWritebackAll();
    sceKernelIcacheInvalidateAll();
}

/* the storage may not be mounted yet while the game boots */
static int diag_thread(SceSize args, void *argp)
{
    (void)args; (void)argp;
    for (int t = 0; t < 100; t++) {
        if (exists(k_dirs[0]) || exists(k_dirs[1])) { diag_write(); break; }
        sceKernelDelayThread(100000);
    }
    sceKernelExitDeleteThread(0);
    return 0;
}

int module_start(SceSize args, void *argp)
{
    (void)args; (void)argp;
    int mode = sceKernelInitKeyConfig();
    if (mode == PSP_INIT_KEYCONFIG_GAME || mode == PSP_INIT_KEYCONFIG_POPS) {
        install_exit_hooks(mode);
        SceUID th = sceKernelCreateThread("orbit_diag", diag_thread, 0x30, 0x1000, 0, NULL);
        if (th >= 0) sceKernelStartThread(th, 0, NULL);
        return 0;
    }
    if (mode != PSP_INIT_KEYCONFIG_VSH) return 0;
    SceUID th = sceKernelCreateThread("orbit_boot", boot_thread, 0x20, 0x1000, 0, NULL);
    if (th >= 0) sceKernelStartThread(th, 0, NULL);
    return 0;
}

int module_stop(SceSize args, void *argp)
{
    (void)args; (void)argp;
    return 0;
}
