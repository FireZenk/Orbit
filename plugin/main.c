/*
 * orbitboot.prx - opens Orbit instead of the XMB.
 *
 * Install: copy to ef0:/seplugins/orbitboot.prx and add this line to
 * ef0:/seplugins/vsh.txt, game.txt and pops.txt:
 *     ef0:/seplugins/orbitboot.prx 1
 *
 * In games (game.txt / pops.txt) it hooks the kernel's exit-to-XMB call so
 * quitting a game boots Orbit directly, skipping one full XMB start-up.
 * Holding L while choosing "exit" goes to the XMB instead. It also applies the
 * per-game CPU speed chosen in Orbit's START menu (cpu.txt).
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

static int go_orbit(int which)
{
    (void)which;
    SceCtrlData pad;
    k_zero(&pad, sizeof(pad));
    sceCtrlPeekBufferPositive(&pad, 1);
    if (pad.Buttons & PSP_CTRL_LTRIGGER) return 0;   /* L held: XMB */

    for (unsigned i = 0; i < sizeof(k_dirs) / sizeof(k_dirs[0]); i++) {
        static char eboot[64], flag[64];
        k_join(eboot, k_dirs[i], "/EBOOT.PBP");
        if (!exists(eboot)) continue;
        /* Orbit itself quitting with HOME asked for the XMB */
        k_join(flag, k_dirs[i], "/xmb.flag");
        if (exists(flag)) return 0;

        static char tpath[64];
        k_join(tpath, k_dirs[i], "/boot_vsh.txt");
        g_tlen = 0;
        tmark("game_exit");
        tlog_write(tpath);

        static struct SceKernelLoadExecVSHParam lp;
        k_zero(&lp, sizeof(lp));
        lp.size = sizeof(lp);
        lp.args = k_strlen(eboot) + 1;
        lp.argp = eboot;
        lp.key = "game";
        sctrlKernelLoadExecVSHWithApitype(i == 0 ? APITYPE_EF2 : APITYPE_MS2, eboot, &lp);
        return 0;   /* only reached if that failed: fall back to the XMB */
    }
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

static void install_exit_hooks(void)
{
    for (unsigned i = 0; i < N_EXITS; i++) {
        u32 fn = sctrlHENFindFunction("sceLoadExec", k_exits[i].lib, k_exits[i].nid);
        if (!fn) continue;
        /* the first two instructions are copied, so they must not be branches */
        int ok = 1;
        for (int j = 0; j < 2; j++) {
            u32 op = _lw(fn + j * 4) >> 26;
            if (op == 0x02 || op == 0x03 || (op >= 0x04 && op <= 0x07) || op == 0x01) ok = 0;
        }
        if (ok) hijack(i, fn);
    }
    sceKernelDcacheWritebackAll();
    sceKernelIcacheInvalidateAll();
}

/* ------------------------------------------------- game mode: CPU clock */

/* Orbit writes cpu.txt ("333") next to its EBOOT just before launching a
 * game the user gave its own CPU speed. Set the clock once the storage is
 * up, then turn the game's own clock calls into no-ops so it stays, the way
 * the CFWs apply their global CPU setting. */
static const u32 k_power_nids[] = {
    0x737486F2,   /* scePowerSetClockFrequency */
    0x545A7F3C,
    0xB8D7B3FB,   /* scePowerSetBusClockFrequency */
    0x843FBF43,   /* scePowerSetCpuClockFrequency */
    0xEBD177D6,
    0xA4E93389,
    0x469989AD,
};

/* cpu.log: what was asked for and the clock read back right after and 10 s
 * into the game (it must not have moved: the game's own calls are no-ops). */
static char g_clog[320];
static unsigned g_clen;

static void cput(const char *s)
{
    while (*s && g_clen < sizeof(g_clog) - 1) g_clog[g_clen++] = *s++;
}

static void cnum(int v)
{
    char b[12];
    int n = 0;
    if (v < 0) { cput("-"); v = -v; }
    do { b[n++] = '0' + v % 10; v /= 10; } while (v && n < 11);
    while (n) { char c[2] = { b[--n], 0 }; cput(c); }
}

static void clock_now(const char *label)
{
    int (*get_cpu)(void) = (void *)sctrlHENFindFunction("scePower_Service", "scePower", 0xFDB5BFE9);
    int (*get_bus)(void) = (void *)sctrlHENFindFunction("scePower_Service", "scePower", 0xBD681969);
    cput(label);
    cput(": CPU ");
    cnum(get_cpu ? get_cpu() : -1);
    cput(" MHz, bus ");
    cnum(get_bus ? get_bus() : -1);
    cput(" MHz\n");
}

static void clog_write(const char *dir)
{
    static char path[64];
    k_join(path, dir, "/cpu.log");
    SceUID fd = sceIoOpen(path, PSP_O_WRONLY | PSP_O_CREAT | PSP_O_TRUNC, 0777);
    if (fd < 0) return;
    sceIoWrite(fd, g_clog, g_clen);
    sceIoClose(fd);
}

static void set_speed(int cpu, int bus)
{
    int (*set_clock)(int, int, int) = (void *)sctrlHENFindFunction("scePower_Service", "scePower", k_power_nids[0]);
    clock_now("antes");
    if (!set_clock) { cput("scePowerSetClockFrequency no encontrada\n"); return; }
    cput("cambio: ");
    cnum(set_clock(cpu, cpu, bus));
    cput("\n");
    /* measured on a PSP Go after boot: the CPU follows but the bus stays at
     * 111 MHz, so ask for the bus on its own too */
    int (*get_bus)(void) = (void *)sctrlHENFindFunction("scePower_Service", "scePower", 0xBD681969);
    int (*set_bus)(int) = (void *)sctrlHENFindFunction("scePower_Service", "scePower", 0xB8D7B3FB);
    if (get_bus && set_bus && get_bus() != bus) {
        cput("bus: ");
        cnum(set_bus(bus));
        cput("\n");
    }
    for (unsigned i = 0; i < sizeof(k_power_nids) / sizeof(k_power_nids[0]); i++) {
        u32 fn = sctrlHENFindFunction("scePower_Service", "scePower", k_power_nids[i]);
        if (!fn) continue;
        _sw(0x03E00008, fn);       /* jr $ra       */
        _sw(0x00001021, fn + 4);   /* move $v0, $0 */
    }
    sceKernelDcacheWritebackAll();
    sceKernelIcacheInvalidateAll();
}

/* The game's boot sets the clock back to 222 MHz through the kernel, after
 * the storage is up: wait for the system to report it has finished booting
 * (status 0x20000), as ARK-4 does before applying its own CPU setting.
 * Returns the milliseconds waited, or -1 if it never said so. */
static int wait_system_booted(void)
{
    int (*status)(void) = (void *)sctrlHENFindFunction("sceSystemMemoryManager", "SysMemForKernel", 0x452E3696);
    if (!status) return -1;
    for (int ms = 0; ms < 30000; ms += 50) {
        if (status() == 0x20000) return ms;
        sceKernelDelayThread(50000);
    }
    return -1;
}

static int cpu_thread(SceSize args, void *argp)
{
    (void)args; (void)argp;
    for (int t = 0; t < 100; t++) {   /* the storage may not be mounted yet */
        for (unsigned i = 0; i < sizeof(k_dirs) / sizeof(k_dirs[0]); i++) {
            if (!exists(k_dirs[i])) continue;
            static char path[64];
            k_join(path, k_dirs[i], "/cpu.txt");
            char b[8];
            k_zero(b, sizeof(b));
            SceUID fd = sceIoOpen(path, PSP_O_RDONLY, 0);
            if (fd < 0) goto done;   /* no request: the CFW's setting applies */
            sceIoRead(fd, b, sizeof(b) - 1);
            sceIoClose(fd);
            sceIoRemove(path);       /* one launch only */
            int mhz = 0;
            for (char *c = b; *c >= '0' && *c <= '9'; c++) mhz = mhz * 10 + (*c - '0');
            cput("pedido: ");
            cnum(mhz);
            cput(" MHz\n");
            if (mhz != 222 && mhz != 266 && mhz != 333) goto done;
            int waited = wait_system_booted();
            cput("sistema arrancado tras ");
            cnum(waited);
            cput(" ms\n");
            set_speed(mhz, mhz / 2);
            clock_now("despues");
            clog_write(k_dirs[i]);
            sceKernelDelayThread(10 * 1000 * 1000);
            clock_now("a los 10 s");
            clog_write(k_dirs[i]);
            goto done;
        }
        sceKernelDelayThread(100000);
    }
done:
    sceKernelExitDeleteThread(0);
    return 0;
}

int module_start(SceSize args, void *argp)
{
    (void)args; (void)argp;
    int mode = sceKernelInitKeyConfig();
    if (mode == PSP_INIT_KEYCONFIG_GAME || mode == PSP_INIT_KEYCONFIG_POPS) {
        install_exit_hooks();
        SceUID th = sceKernelCreateThread("orbit_cpu", cpu_thread, 0x30, 0x1000, 0, NULL);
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
