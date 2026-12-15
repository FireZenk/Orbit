#include <pspkernel.h>
#include <kubridge.h>
#include <stdio.h>
#include <string.h>

#include "slide.h"
#include "launch.h"
#include "util.h"

#define CTRL_SLIDE_OPEN 0x20000000u
#define MODEL_PSP_GO    4

/* orbitctl.prx, embedded by bin2o */
extern unsigned char orbitctl_prx[];
extern int size_orbitctl_prx;

/* syscall export of orbitctl.prx (see kmod/) */
unsigned int orbitCtlButtons(void);
int orbitCtlBacklight(int on);

static int g_ok;

void slide_init(const char *dir)
{
    if (!launch_cfw_available()) return;          /* emulator / no kubridge */
    if (kuKernelGetModel() != MODEL_PSP_GO) return;

    char path[300];
    snprintf(path, sizeof(path), "%s/orbitctl.prx", dir);

    int have = 0;
    void *cur = file_read_all(path, &have);
    if (!cur || have != size_orbitctl_prx || memcmp(cur, orbitctl_prx, have) != 0)
        file_write_all(path, orbitctl_prx, size_orbitctl_prx);
    xfree(cur);

    SceUID mod = kuKernelLoadModule(path, 0, NULL);
    if (mod < 0) return;
    int status = 0;
    if (sceKernelStartModule(mod, 0, NULL, &status, NULL) < 0) return;
    g_ok = 1;
}

int slide_closed(void)
{
    if (!g_ok) return 0;
    return (orbitCtlButtons() & CTRL_SLIDE_OPEN) == 0;
}

int slide_backlight(int on)
{
    if (!g_ok) return 0;
    orbitCtlBacklight(on);
    return 1;
}
