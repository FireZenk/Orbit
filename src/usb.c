#include <pspkernel.h>
#include <pspusb.h>
#include <kubridge.h>
#include <stdio.h>

#include "usb.h"
#include "launch.h"
#include "util.h"

#define USB_PID        0x1C8                  /* mass storage */
#define STOR_DRIVER    "USBStor_Driver"       /* Memory Stick (ms0:) */
#define STOR_EF_DRIVER "USBStorEFlash_Driver" /* PSP Go internal storage (ef0:) */

/* ARK-4 menu's list and order. usb.prx itself is already loaded for games;
 * usbstoreflash.prx only exists on the PSP Go and fails harmlessly elsewhere. */
static const char *const k_mods[] = {
    "flash0:/kd/semawm.prx",
    "flash0:/kd/usbstor.prx",
    "flash0:/kd/usbstormgr.prx",
    "flash0:/kd/usbstorms.prx",
    "flash0:/kd/usbstoreflash.prx",
    "flash0:/kd/usbstorboot.prx",
};
#define MODS ((int)(sizeof(k_mods) / sizeof(k_mods[0])))

static int g_loaded, g_active;
static int g_mod_ret[MODS];
static int g_bus_ret = 1, g_stor_ret = 1, g_ef_ret = 1, g_act_ret = 1;
static int g_bus_ours;
static unsigned g_state_seen;

int usb_available(void) { return launch_cfw_available(); }
int usb_active(void) { return g_active; }

static void load_drivers(void)
{
    if (g_loaded) return;
    for (int i = 0; i < MODS; i++) {
        SceUID id = kuKernelLoadModule(k_mods[i], 0, NULL);
        g_mod_ret[i] = id < 0 ? id : sceKernelStartModule(id, 0, NULL, NULL, NULL);
    }
    g_loaded = 1;
}

int usb_start(void)
{
    if (g_active) return 0;
    if (!usb_available()) return -1;
    load_drivers();

    g_bus_ret = sceUsbStart(PSP_USBBUS_DRIVERNAME, 0, 0);
    if (g_bus_ret < 0 && (unsigned)g_bus_ret != PSP_USB_ERROR_ALREADY_DONE) return g_bus_ret;
    g_bus_ours = g_bus_ret == 0;

    g_stor_ret = sceUsbStart(STOR_DRIVER, 0, 0);
    if (g_stor_ret < 0 && (unsigned)g_stor_ret != PSP_USB_ERROR_ALREADY_DONE) {
        if (g_bus_ours) sceUsbStop(PSP_USBBUS_DRIVERNAME, 0, 0);
        return g_stor_ret;
    }
    g_ef_ret = sceUsbStart(STOR_EF_DRIVER, 0, 0);   /* PSP Go only */

    g_act_ret = sceUsbActivate(USB_PID);
    if (g_act_ret < 0) {
        if (g_ef_ret >= 0) sceUsbStop(STOR_EF_DRIVER, 0, 0);
        sceUsbStop(STOR_DRIVER, 0, 0);
        if (g_bus_ours) sceUsbStop(PSP_USBBUS_DRIVERNAME, 0, 0);
        return g_act_ret;
    }
    g_state_seen = 0;
    g_active = 1;
    return 0;
}

void usb_stop(void)
{
    if (!g_active) return;
    sceUsbDeactivate(USB_PID);
    if (g_ef_ret >= 0) sceUsbStop(STOR_EF_DRIVER, 0, 0);
    sceUsbStop(STOR_DRIVER, 0, 0);
    if (g_bus_ours) sceUsbStop(PSP_USBBUS_DRIVERNAME, 0, 0);
    g_active = 0;
}

int usb_link(void)
{
    if (!g_active) return USB_LINK_WAITING;
    int st = sceUsbGetState();
    if (st < 0) return USB_LINK_WAITING;
    g_state_seen |= (unsigned)st;
    if (st & PSP_USB_CONNECTION_ESTABLISHED) return USB_LINK_CONNECTED;
    if (st & PSP_USB_CABLE_CONNECTED) return USB_LINK_CABLE;
    return USB_LINK_WAITING;
}

void usb_log_write(const char *dir)
{
    char buf[700], path[300];
    int n = snprintf(buf, sizeof(buf), "modules:\n");
    for (int i = 0; i < MODS && n < (int)sizeof(buf); i++)
        n += snprintf(buf + n, sizeof(buf) - n, "  %s %08X\n", k_mods[i], (unsigned)g_mod_ret[i]);
    if (n < (int)sizeof(buf))
        n += snprintf(buf + n, sizeof(buf) - n,
                      "bus %08X (%s)\nstorage %08X\neflash %08X\nactivate %08X\nstates seen %08X\n",
                      (unsigned)g_bus_ret, g_bus_ours ? "ours" : "already running", (unsigned)g_stor_ret,
                      (unsigned)g_ef_ret, (unsigned)g_act_ret, g_state_seen);
    if (n > (int)sizeof(buf) - 1) n = sizeof(buf) - 1;
    snprintf(path, sizeof(path), "%s/usb.log", dir);
    file_write_all(path, buf, n);
}
