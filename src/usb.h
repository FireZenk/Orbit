#ifndef ORBIT_USB_H
#define ORBIT_USB_H

/* USB mass storage from inside Orbit, as the XMB's "USB connection":
 * the internal storage (ef0:) and the Memory Stick show up on the computer.
 * Loads the firmware's USB storage drivers through the CFW's kubridge the
 * way ARK-4's menu does. While it is on, nothing in Orbit may touch the
 * storage (the computer owns the FAT). */

/* Non-zero when USB mode can be offered (CFW with kubridge present). */
int  usb_available(void);
/* Start the drivers and connect. Returns 0 or a negative error code. */
int  usb_start(void);
/* Disconnect and stop the drivers (the modules stay loaded for next time). */
void usb_stop(void);
int  usb_active(void);

enum { USB_LINK_WAITING, USB_LINK_CABLE, USB_LINK_CONNECTED };
/* What the cable is doing: no cable, cable but no host yet, host attached. */
int  usb_link(void);

/* Write usb.log in dir with what each step returned (only call once the
 * storage is ours again). */
void usb_log_write(const char *dir);

#endif
