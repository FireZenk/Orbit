#include "osk.h"
#include "gfx.h"

#include <pspkernel.h>
#include <psputility.h>
#include <string.h>

#define OSK_MAX 64

/* UTF-8 <-> UTF-16, Basic Multilingual Plane only (all the keyboard types). */
static void utf8_to_16(const char *s, unsigned short *out, int cap)
{
    int n = 0;
    const unsigned char *p = (const unsigned char *)s;
    while (*p && n < cap - 1) {
        unsigned c = *p++;
        if (c >= 0xE0 && p[0] && p[1]) { c = (c & 0x0F) << 12 | (p[0] & 0x3F) << 6 | (p[1] & 0x3F); p += 2; }
        else if (c >= 0xC0 && p[0]) { c = (c & 0x1F) << 6 | (p[0] & 0x3F); p += 1; }
        else if (c >= 0x80) continue;
        out[n++] = (unsigned short)c;
    }
    out[n] = 0;
}

static void utf16_to_8(const unsigned short *s, char *out, int cap)
{
    int n = 0;
    for (; *s; s++) {
        unsigned c = *s;
        if (c < 0x80) { if (n + 1 >= cap) break; out[n++] = (char)c; }
        else if (c < 0x800) { if (n + 2 >= cap) break; out[n++] = (char)(0xC0 | c >> 6); out[n++] = (char)(0x80 | (c & 0x3F)); }
        else {
            if (n + 3 >= cap) break;
            out[n++] = (char)(0xE0 | c >> 12);
            out[n++] = (char)(0x80 | ((c >> 6) & 0x3F));
            out[n++] = (char)(0x80 | (c & 0x3F));
        }
    }
    out[n] = 0;
}

static int g_done;

static void osk_step(void)
{
    switch (sceUtilityOskGetStatus()) {
    case PSP_UTILITY_DIALOG_VISIBLE: sceUtilityOskUpdate(1); break;
    case PSP_UTILITY_DIALOG_QUIT:    sceUtilityOskShutdownStart(); break;
    case PSP_UTILITY_DIALOG_NONE:    g_done = 1; break;
    default: break;
    }
}

int osk_input(const char *title, const char *initial, char *out, int cap, void (*draw_frame)(void))
{
    static unsigned short desc[OSK_MAX + 1], in[OSK_MAX + 1], res[OSK_MAX + 1];
    utf8_to_16(title, desc, OSK_MAX + 1);
    utf8_to_16(initial, in, OSK_MAX + 1);
    memset(res, 0, sizeof(res));

    SceUtilityOskData data;
    memset(&data, 0, sizeof(data));
    data.language = PSP_UTILITY_OSK_LANGUAGE_DEFAULT;
    data.lines = 1;
    data.unk_24 = 1;
    data.inputtype = PSP_UTILITY_OSK_INPUTTYPE_ALL;
    data.desc = desc;
    data.intext = in;
    data.outtextlength = OSK_MAX;
    data.outtextlimit = OSK_MAX;
    data.outtext = res;

    SceUtilityOskParams params;
    memset(&params, 0, sizeof(params));
    params.base.size = sizeof(params);
    sceUtilityGetSystemParamInt(PSP_SYSTEMPARAM_ID_INT_LANGUAGE, &params.base.language);
    sceUtilityGetSystemParamInt(PSP_SYSTEMPARAM_ID_INT_UNKNOWN, &params.base.buttonSwap);
    params.base.graphicsThread = 17;
    params.base.accessThread = 19;
    params.base.fontThread = 18;
    params.base.soundThread = 16;
    params.datacount = 1;
    params.data = &data;

    if (sceUtilityOskInitStart(&params) < 0) return 0;
    g_done = 0;
    while (!g_done) {
        gfx_begin(RGBA(8, 8, 14, 255));
        if (draw_frame) draw_frame();
        gfx_end_with(osk_step);
    }
    if (data.result == PSP_UTILITY_OSK_RESULT_CANCELLED || params.base.result != 0) return 0;
    utf16_to_8(res, out, cap);
    return 1;
}
