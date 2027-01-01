/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef AP31_HID_H
#define AP31_HID_H
#include "devices.h"

/* O programa reserva 2048 bytes para cada perfil. Os primeiros 0x664
 * pertencem ao leitor HID original e incluem os mapas personalizados. */
typedef struct {
    uint8_t present, report;
    uint16_t offset, size;
    int32_t min, max;
} HidField;
typedef struct {
    uint8_t present, report;
    uint16_t offset, size, count, page;
    int32_t first;
    uint32_t low, high;
} HidArray;
typedef struct {
    int ids;
    HidField axes[11], button[32], home, back, menu, directions[4];
    int arrays;
    HidArray array[6];
    uint16_t bytes[256];
    int buttons;
    uint8_t role[6], invert[6];
    uint32_t binds[32];
    uint8_t tail[28];
} HidBase;
typedef struct {
    uint16_t offset;
    uint8_t size, report;
    int32_t low, high;
    float scale, zero;
} SensorAxis;

typedef struct {
    uint16_t vid, pid;
    uint32_t available, held;
    uint8_t arcade, native, has_axes, has_hat;
    uint8_t supported, enabled, received, accel_ready;
    uint8_t joystick, console;  /* uso Joystick, assinatura de PS3, PS4, PS5 ou Switch */
    uint32_t gyro_at, accel_at;
    SensorAxis axis[6];
    float last[6];
} HidMore;
typedef struct {
    HidBase base;
    HidMore more;
} Hid;

_Static_assert(offsetof(Hid,base.button)==0xb4 && offsetof(Hid,base.array)==0x328 &&
               offsetof(Hid,base.bytes)==0x3b8 && offsetof(Hid,base.binds)==0x5c8 &&
               offsetof(Hid,more)==0x664 && sizeof(Hid)<=2048, "perfil HID da versão 3.0.1");

void hid_attach(Hid *ctx, unsigned vid, unsigned pid, const uint8_t *desc, int size);
int hid_read(Hid *ctx, const uint8_t *packet, int n, RawKeys *keys, Packet *imu, uint32_t us);
void hid_reset(Hid *ctx);
int hid_usable(const Hid *ctx);
int hid_seats(const uint8_t *desc, int size, uint8_t seats[PLAYERS][32]);
void hid_consumer_ids(const uint8_t *desc, int size, uint8_t out[32]);
int hid_only(uint8_t *copy, const uint8_t *desc, int size, const uint8_t reports[32], int except);
int hid_normalize(uint8_t *dst, int cap, const uint8_t *src, int size);
#endif
