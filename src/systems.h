#ifndef ORBIT_SYSTEMS_H
#define ORBIT_SYSTEMS_H

#include <psptypes.h>

/* Consoles whose ROMs Orbit lists under <dev>:/ROMS and runs in RetroArch.
 * The order is part of the scan cache (a game's type is GAME_ROM_FIRST +
 * its system), so new systems go at the end. */
enum {
    SYS_GB, SYS_GBC, SYS_GBA,
    SYS_NES, SYS_SNES, SYS_MD, SYS_SMS, SYS_GG, SYS_PCE, SYS_NGP, SYS_NGPC, SYS_WS, SYS_WSC,
    SYS_LYNX, SYS_A7800, SYS_COLECO, SYS_MSX, SYS_ZX, SYS_CPC, SYS_C64, SYS_ARCADE, SYS_PICO8, SYS_WASM4,
    SYS_COUNT
};

/* Tabs: a system shows in one of these (GB and GBC share a tab). */
enum {
    TAB_GB, TAB_GBA, TAB_NES, TAB_SNES, TAB_MD, TAB_SMS, TAB_GG, TAB_PCE, TAB_NGP, TAB_WS,
    TAB_LYNX, TAB_A7800, TAB_COLECO, TAB_MSX, TAB_ZX, TAB_CPC, TAB_C64, TAB_ARCADE, TAB_PICO8, TAB_WASM4,
    SYS_TAB_COUNT
};

typedef struct {
    const char *id;        /* short id: orbit.cfg "core_<id>=", "GBA"            */
    const char *label;     /* type pill and placeholder cards                    */
    const char *name;      /* full name, for the info sheet                      */
    const char *folders;   /* "|NES|FAMICOM|": folder names that mean this system */
    const char *exts;      /* "|nes|fds|": accepted inside one of those folders  */
    const char *auto_exts; /* extensions that mean this system anywhere in ROMS  */
    const char *cores;     /* "fceumm|quicknes": RetroArch cores, best first      */
    const char *core_name; /* the first core, as RetroArch names it              */
    u32 color;
    int tab;
} System;

extern const System g_systems[SYS_COUNT];
extern const char *const g_sys_tab_names[SYS_TAB_COUNT];

/* System for a folder name, or -1. */
int system_for_folder(const char *name);
/* System for a file: the folder's system (sys >= 0) when it accepts the
 * extension, else the one that owns it everywhere. -1 = not a ROM. */
int system_for_file(const char *name, int folder_sys);
/* Copy the n-th core name of a system into out; returns 0 when there is none. */
int system_core(int sys, int n, char *out, int cap);

#endif
