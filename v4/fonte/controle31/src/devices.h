/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef AP31_DEVICES_H
#define AP31_DEVICES_H
#include "buttons.h"
#include "motion.h"

typedef struct {
    uint16_t vid, pid;
    uint32_t reserved;
    const char *name;
    uint8_t address[6], padding[2];
} Device;
_Static_assert(sizeof(Device)==24 && offsetof(Device,address)==16, "identificação do controle");

enum { USB_GIP=1, USB_XINPUT, USB_X360W, USB_DS4, USB_SWITCH, USB_HID, USB_DS3,
       USB_ORIGINAL, USB_GC, USB_HORI, USB_STADIA, USB_STEAM };

int known_arcade(unsigned vid, unsigned pid);
int known_ds4(unsigned vid, unsigned pid);
int known_ds5_usb(unsigned vid, unsigned pid);
int known_switch_usb(unsigned vid, unsigned pid);
int known_hori_switch(unsigned vid, unsigned pid);
int known_xbox_bt(unsigned vid, unsigned pid);
int device_home(unsigned vid, unsigned pid, const char *name);
int report_format(unsigned vid, unsigned pid);
int sony_usb(Pad *pad, int source, const uint8_t *p, int n);
int hori_usb(Pad *pad, const uint8_t *p, int n);
int arcade_short(Pad *pad, unsigned vid, unsigned pid, const uint8_t *p, int n);
#endif
