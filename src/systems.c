#include "systems.h"
#include "gfx.h"
#include "util.h"

#include <ctype.h>
#include <string.h>

/* Folder names are compared without case, spaces, '-' or '_', so "Game Boy
 * Color", "GAMEBOY_COLOR" and "gameboycolor" are the same folder.
 *
 * Cores are the ones in the RetroArch PSP package, fastest-that-works first.
 * Some need a BIOS in PSP/RETROARCH/SYSTEM (see the README).
 *
 * .zip is accepted only inside a system's folder: RetroArch unpacks it
 * before handing the ROM to the core. */
const System g_systems[SYS_COUNT] = {
    [SYS_GB] = { "GB", "GB", "Game Boy",
                 "|GB|GAMEBOY|DMG|", "|gb|sgb|dmg|zip|", "|gb|sgb|dmg|",
                 /* Gambatte last: on a PSP Go (RetroArch 1.22.2) it reboots the
                  * console as soon as a game starts; Gearboy runs them fine. */
                 "gearboy|tgbdual|sameboy|gambatte", "Gearboy", RGBA(139, 172, 15, 255), TAB_GB },
    [SYS_GBC] = { "GBC", "GBC", "Game Boy Color",
                  "|GBC|GAMEBOYCOLOR|", "|gbc|gb|zip|", "|gbc|cgb|",
                  "gearboy|tgbdual|sameboy|gambatte", "Gearboy", RGBA(230, 70, 150, 255), TAB_GB },
    [SYS_GBA] = { "GBA", "GBA", "Game Boy Advance",
                  "|GBA|GAMEBOYADVANCE|AGB|", "|gba|agb|zip|", "|gba|agb|",
                  "gpsp|mgba|vba_next|vbam", "gpSP", RGBA(104, 84, 220, 255), TAB_GBA },
    [SYS_NES] = { "NES", "NES", "Nintendo Entertainment System",
                  "|NES|FC|FAMICOM|NINTENDO|FDS|", "|nes|fds|unf|unif|zip|", "|nes|fds|unf|unif|",
                  "fceumm|quicknes|nestopia", "FCEUmm", RGBA(206, 44, 44, 255), TAB_NES },
    [SYS_SNES] = { "SNES", "SNES", "Super Nintendo",
                   "|SNES|SFC|SUPERNINTENDO|SUPERFAMICOM|", "|smc|sfc|swc|fig|bs|zip|", "|smc|sfc|swc|fig|",
                   "snes9x2005|snes9x2005_plus", "Snes9x 2005", RGBA(160, 135, 225, 255), TAB_SNES },
    [SYS_MD] = { "MD", "MD", "Mega Drive / Genesis",
                 "|MD|MEGADRIVE|GENESIS|GEN|", "|md|gen|smd|bin|zip|", "|md|gen|smd|",
                 "picodrive", "PicoDrive", RGBA(30, 80, 190, 255), TAB_MD },
    [SYS_SMS] = { "SMS", "SMS", "Master System",
                  "|SMS|MASTERSYSTEM|MARKIII|SG1000|", "|sms|sg|bin|zip|", "|sms|sg|",
                  "picodrive|gearsystem|smsplus", "PicoDrive", RGBA(220, 50, 60, 255), TAB_SMS },
    [SYS_GG] = { "GG", "GG", "Game Gear",
                 "|GG|GAMEGEAR|", "|gg|zip|", "|gg|",
                 "picodrive|gearsystem|smsplus", "PicoDrive", RGBA(20, 150, 175, 255), TAB_GG },
    [SYS_PCE] = { "PCE", "PCE", "PC Engine / TurboGrafx-16",
                  "|PCE|PCENGINE|TG16|TURBOGRAFX|TURBOGRAFX16|SUPERGRAFX|", "|pce|sgx|cue|zip|", "|pce|sgx|",
                  "mednafen_pce_fast|mednafen_pce", "Beetle PCE Fast", RGBA(240, 140, 30, 255), TAB_PCE },
    [SYS_NGP] = { "NGP", "NGP", "Neo Geo Pocket",
                  "|NGP|NEOGEOPOCKET|", "|ngp|ngc|zip|", "|ngp|",
                  "race|mednafen_ngp", "RACE", RGBA(90, 95, 110, 255), TAB_NGP },
    [SYS_NGPC] = { "NGPC", "NGPC", "Neo Geo Pocket Color",
                   "|NGPC|NEOGEOPOCKETCOLOR|", "|ngc|ngpc|ngp|zip|", "|ngc|ngpc|",
                   "race|mednafen_ngp", "RACE", RGBA(40, 160, 110, 255), TAB_NGP },
    [SYS_WS] = { "WS", "WS", "WonderSwan",
                 "|WS|WONDERSWAN|", "|ws|wsc|zip|", "|ws|",
                 "mednafen_wswan", "Beetle WonderSwan", RGBA(120, 120, 90, 255), TAB_WS },
    [SYS_WSC] = { "WSC", "WSC", "WonderSwan Color",
                  "|WSC|WONDERSWANCOLOR|", "|wsc|ws|zip|", "|wsc|",
                  "mednafen_wswan", "Beetle WonderSwan", RGBA(70, 130, 210, 255), TAB_WS },
    [SYS_LYNX] = { "LYNX", "Lynx", "Atari Lynx",
                   "|LYNX|ATARILYNX|", "|lnx|lyx|o|zip|", "|lnx|lyx|",
                   "handy|mednafen_lynx", "Handy", RGBA(230, 120, 40, 255), TAB_LYNX },
    [SYS_A7800] = { "A7800", "7800", "Atari 7800",
                    "|7800|A7800|ATARI7800|", "|a78|bin|zip|", "|a78|",
                    "prosystem", "ProSystem", RGBA(180, 60, 50, 255), TAB_A7800 },
    [SYS_COLECO] = { "COLECO", "Coleco", "ColecoVision",
                     "|COLECO|COLECOVISION|CV|", "|col|cv|rom|bin|zip|", "|col|cv|",
                     "gearcoleco", "Gearcoleco", RGBA(60, 60, 70, 255), TAB_COLECO },
    [SYS_MSX] = { "MSX", "MSX", "MSX / MSX2",
                  "|MSX|MSX1|MSX2|", "|rom|mx1|mx2|dsk|cas|zip|", "|mx1|mx2|",
                  "fmsx|bluemsx", "fMSX", RGBA(40, 110, 200, 255), TAB_MSX },
    [SYS_ZX] = { "ZX", "ZX", "ZX Spectrum",
                 "|ZX|SPECTRUM|ZXSPECTRUM|", "|tzx|tap|z80|sna|szx|dsk|trd|scl|zip|", "|tzx|z80|szx|trd|scl|",
                 "fuse", "Fuse", RGBA(210, 40, 40, 255), TAB_ZX },
    [SYS_CPC] = { "CPC", "CPC", "Amstrad CPC",
                  "|CPC|AMSTRAD|AMSTRADCPC|", "|dsk|sna|cdt|kcr|zip|", "|cdt|kcr|",
                  "crocods", "CrocoDS", RGBA(40, 150, 60, 255), TAB_CPC },
    [SYS_C64] = { "C64", "C64", "Commodore 64",
                  "|C64|COMMODORE64|COMMODORE|", "|d64|t64|prg|crt|tap|zip|", "|d64|t64|prg|crt|",
                  "frodo", "Frodo", RGBA(110, 100, 200, 255), TAB_C64 },
    [SYS_ARCADE] = { "ARCADE", "Arcade", "Arcade (MAME 2003)",
                     "|ARCADE|MAME|MAME2003|MAME2003PLUS|", "|zip|", "||",
                     "mame2003_plus|mame2003", "MAME 2003-Plus", RGBA(250, 190, 30, 255), TAB_ARCADE },
    [SYS_PICO8] = { "PICO8", "PICO-8", "PICO-8",
                    "|PICO8|", "|p8|p8.png|", "|p8|",
                    "retro8", "Retro8", RGBA(255, 0, 77, 255), TAB_PICO8 },
    [SYS_WASM4] = { "WASM4", "WASM-4", "WASM-4",
                    "|WASM4|", "|wasm|", "|wasm|",
                    "wasm4", "WASM-4", RGBA(130, 200, 160, 255), TAB_WASM4 },
};

const char *const g_sys_tab_names[SYS_TAB_COUNT] = {
    "GB", "GBA", "NES", "SNES", "Mega Drive", "Master System", "Game Gear", "PC Engine", "NGP", "WonderSwan",
    "Lynx", "7800", "Coleco", "MSX", "Spectrum", "CPC", "C64", "Arcade", "PICO-8", "WASM-4",
};

/* "|A|BC|" contains key? key is already in the list's form. */
static int list_has(const char *list, const char *key)
{
    int n = strlen(key);
    if (!n) return 0;
    for (const char *p = list; (p = strchr(p, '|')) && p[1]; p++)
        if (strncmp(p + 1, key, n) == 0 && p[1 + n] == '|') return 1;
    return 0;
}

int system_for_folder(const char *name)
{
    char key[48];
    int n = 0;
    for (const char *c = name; *c && n < (int)sizeof(key) - 1; c++) {
        if (*c == ' ' || *c == '-' || *c == '_') continue;
        key[n++] = (char)toupper((unsigned char)*c);
    }
    key[n] = 0;
    for (int s = 0; s < SYS_COUNT; s++)
        if (list_has(g_systems[s].folders, key)) return s;
    return -1;
}

int system_for_file(const char *name, int folder_sys)
{
    char ext[16];
    const char *dot = strrchr(name, '.');
    if (!dot || dot == name) return -1;
    if (str_ends_with_ci(name, ".p8.png")) dot = name + strlen(name) - 7;   /* PICO-8 cart image */
    int n = 0;
    for (const char *c = dot + 1; *c && n < (int)sizeof(ext) - 1; c++) ext[n++] = (char)tolower((unsigned char)*c);
    ext[n] = 0;

    if (folder_sys >= 0 && list_has(g_systems[folder_sys].exts, ext)) return folder_sys;
    for (int s = 0; s < SYS_COUNT; s++)
        if (list_has(g_systems[s].auto_exts, ext)) return s;
    return -1;
}

int system_core(int sys, int n, char *out, int cap)
{
    const char *p = g_systems[sys].cores;
    while (n-- > 0) {
        p = strchr(p, '|');
        if (!p) return 0;
        p++;
    }
    int len = 0;
    while (p[len] && p[len] != '|') len++;
    if (!len || len >= cap) return 0;
    memcpy(out, p, len);
    out[len] = 0;
    return 1;
}
