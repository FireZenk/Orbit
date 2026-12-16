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
 * per-game CPU speed chosen in Orbit's START menu (cpu.txt) and measures how
 * long the game ran, suspend left out (playtime.pending, read by Orbit).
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
#include <psppower.h>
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

static void pt_finish(void);

static int go_orbit(int which)
{
    (void)which;
    pt_finish();   /* the game is over: write its play time first, even for the XMB */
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

/* ------------------------------------------------- game mode: play time */

/* Orbit writes playing.txt (the game's path) just before launching it. While
 * the game runs this thread adds up the time it is really running, in 1 s
 * steps of the RTC: a step during which the console was suspended (a power
 * notice came in, or the clock jumped more than 10 s) counts nothing. The
 * total goes to playtime.pending as "<seconds>\t<path>" every 5 minutes (so
 * a crash or a battery running out loses little) and when the game exits.
 * Orbit adds it to the game's total the next time it starts and deletes the
 * file; lines left by earlier games Orbit has not seen yet are kept. */
static char g_pt_path[256];        /* game being timed                       */
static char g_pt_prev[1024];       /* lines pending from earlier games       */
static unsigned g_pt_prevlen;
static char g_pt_file[64];         /* <ORBIT dir>/playtime.pending           */
static volatile u32 g_pt_ms;       /* time played this session               */
static volatile u32 g_pt_power;    /* bumped by every suspend/resume notice  */
static volatile int g_pt_on, g_pt_done, g_pt_busy;

static int k_streq_nocase(const char *a, const char *b)
{
    for (;; a++, b++) {
        char x = *a, y = *b;
        if (x >= 'a' && x <= 'z') x -= 32;
        if (y >= 'a' && y <= 'z') y -= 32;
        if (x != y) return 0;
        if (!x) return 1;
    }
}

static unsigned k_read(const char *path, char *buf, unsigned cap)
{
    SceUID fd = sceIoOpen(path, PSP_O_RDONLY, 0);
    if (fd < 0) return 0;
    int n = sceIoRead(fd, buf, cap);
    sceIoClose(fd);
    return n > 0 ? (unsigned)n : 0;
}

static void pt_write(void)
{
    static char buf[sizeof(g_pt_prev) + sizeof(g_pt_path) + 16];
    u32 secs = g_pt_ms / 1000;
    if (!secs) return;
    unsigned n = 0;
    for (unsigned i = 0; i < g_pt_prevlen; i++) buf[n++] = g_pt_prev[i];
    char num[11];
    int d = 0;
    do { num[d++] = '0' + secs % 10; secs /= 10; } while (secs);
    while (d) buf[n++] = num[--d];
    buf[n++] = '\t';
    for (const char *c = g_pt_path; *c; c++) buf[n++] = *c;
    buf[n++] = '\n';
    SceUID fd = sceIoOpen(g_pt_file, PSP_O_WRONLY | PSP_O_CREAT | PSP_O_TRUNC, 0777);
    if (fd >= 0) {
        sceIoWrite(fd, buf, n);
        sceIoClose(fd);
    }
}

/* Called from the exit hook, in the game's thread: the timing thread may be
 * writing at that very moment (it raises g_pt_busy before looking at
 * g_pt_done), so wait for it. */
static void pt_finish(void)
{
    if (!g_pt_on || g_pt_done) return;
    g_pt_done = 1;
    for (int i = 0; i < 100 && g_pt_busy; i++) sceKernelDelayThread(10000);
    pt_write();
}

static int pt_power_cb(int count, int flags, void *arg)
{
    (void)count; (void)arg;
    if (flags & (PSP_POWER_CB_SUSPENDING | PSP_POWER_CB_STANDBY | PSP_POWER_CB_RESUMING | PSP_POWER_CB_RESUME_COMPLETE))
        g_pt_power++;
    return 0;
}

/* Which ORBIT folder to use (-1 = none yet) and the game's path. Returns 0
 * if this is not a game to time (Orbit itself). */
static int pt_setup(int dir)
{
    static char eboot[64], path[64];
    const char *init = sceKernelInitFileName();
    for (unsigned i = 0; i < sizeof(k_dirs) / sizeof(k_dirs[0]); i++) {
        k_join(eboot, k_dirs[i], "/EBOOT.PBP");
        if (init && k_streq_nocase(init, eboot)) return 0;   /* Orbit is running */
    }
    k_join(path, k_dirs[dir], "/playing.txt");
    unsigned n = k_read(path, g_pt_path, sizeof(g_pt_path) - 1);
    if (n) sceIoRemove(path);   /* one launch only */
    while (n && (g_pt_path[n - 1] == '\n' || g_pt_path[n - 1] == '\r')) n--;
    g_pt_path[n] = 0;
    if (!n) {
        /* started from the XMB: the path the system booted, which Orbit
         * matches when it is the same file (EBOOTs, PS1 games) */
        if (!init) return 0;
        unsigned l = k_strlen(init);
        if (!l || l >= sizeof(g_pt_path)) return 0;
        for (unsigned i = 0; i <= l; i++) g_pt_path[i] = init[i];
    }
    k_join(g_pt_file, k_dirs[dir], "/playtime.pending");
    n = k_read(g_pt_file, g_pt_prev, sizeof(g_pt_prev));
    if (n == sizeof(g_pt_prev)) n = 0;   /* not ours or broken: start over */
    while (n && g_pt_prev[n - 1] != '\n') n--;   /* whole lines only */
    g_pt_prevlen = n;
    return 1;
}

static int pt_thread(SceSize args, void *argp)
{
    (void)args; (void)argp;
    int dir = -1;
    for (int t = 0; t < 100 && dir < 0; t++) {   /* wait for the storage */
        for (unsigned i = 0; i < sizeof(k_dirs) / sizeof(k_dirs[0]) && dir < 0; i++)
            if (exists(k_dirs[i])) dir = (int)i;
        if (dir < 0) sceKernelDelayThread(100000);
    }
    if (dir < 0 || !pt_setup(dir)) goto done;

    int (*reg)(int, SceUID) = (void *)sctrlHENFindFunction("scePower_Service", "scePower", 0x04B7766E);
    SceUID cb = sceKernelCreateCallback("orbit_pt", pt_power_cb, NULL);
    if (reg && cb >= 0) reg(-1, cb);   /* scePowerRegisterCallback */

    g_pt_on = 1;
    u64 last = 0;
    sceRtcGetCurrentTick(&last);
    u32 seen = g_pt_power, saved = 0;
    while (!g_pt_done) {
        sceKernelDelayThreadCB(1000000);
        u64 now = 0;
        sceRtcGetCurrentTick(&now);
        u32 power = g_pt_power;
        if (power == seen && now > last && now - last <= 10000000ull) g_pt_ms += (u32)(now - last) / 1000;
        last = now;
        seen = power;
        g_pt_busy = 1;
        if (!g_pt_done && g_pt_ms - saved >= 5 * 60 * 1000) {
            saved = g_pt_ms;
            pt_write();
        }
        g_pt_busy = 0;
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
        th = sceKernelCreateThread("orbit_pt", pt_thread, 0x30, 0x1000, 0, NULL);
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
