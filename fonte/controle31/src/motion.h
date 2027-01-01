/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef AP31_MOTION_H
#define AP31_MOTION_H
#include "pad.h"

#define DEG_TO_RAD 0.01745329251994329577f
#define IMU_STALE_US 90000L
enum { CAL_IDLE, CAL_WAIT, CAL_DONE, CAL_MOVED, CAL_NO_DATA, CAL_IO };
enum { MAX_SAMPLES = 3 };

/* Velocidade em graus/s, aceleração em g, eixos como no DS4. */
typedef struct {
    float dps[3], g[3];
    uint8_t gravity;
} Reading;

typedef struct {
    Reading data[MAX_SAMPLES];
    uint8_t count, source, clock_bits;
    uint32_t stamp;
    float tick_us;
} Packet;

/* A calibração de fábrica pertence ao exemplar físico, nunca ao modelo. */
typedef struct {
    float zero[6], scale[6];
    uint8_t source, user;
} Factory;

typedef struct {
    uint16_t cx, cy, min_x, max_x, min_y, max_y;
    uint8_t valid, user;
} StickCal;

typedef struct {
    StickCal left, right;
} SwitchSticks;

typedef struct {
    float q[4], g[3], rad[3];
} Pose;
_Static_assert(sizeof(Pose)==40, "formato de movimento");

typedef struct {
    int64_t start, first;
    int n;
    float sum[3], lo[3], hi[3], last_g[3];
    uint8_t state;
} Calibration;

typedef struct {
    int64_t begin;
    unsigned count;
    float mean[3], m2[3], start_g[3], end_g[3];
    int32_t bias[3];
    uint8_t ready;
} Still;

typedef struct {
    Pose pose;
    Still still;
    Calibration cal;
    int64_t last;
    uint32_t stamp, samples;
    uint8_t source, clock_bits, tracking, clock_n, clock_broken;
    float raw[3], up[3], sensor_sum, host_sum;
} Motion;

int sensor_sony(Packet *p, int kind, int usb, const uint8_t *data, int n);
int sony_factory(Factory *f, int kind, int usb, const uint8_t *d, int n);
int switch_factory(Factory *f, int right, const uint8_t *d, int n);
int switch_sticks(SwitchSticks *s, const uint8_t *d, int n);
void switch_apply_sticks(Pad *st, const SwitchSticks *s, const uint8_t *d, int n);
void sony_adjust(Packet *p, const Factory *f);
int sensor_switch(Packet *p, int right, const uint8_t *data, int n);
int sensor_steam(Packet *p, const uint8_t *data, int n);
int sensor_ds3(Packet *p, const uint8_t *data, int n);
void motion_reset(Motion *m);
void motion_center(Motion *m);
void calibration_begin(Motion *m, int64_t t);
void calibration_expire(Motion *m, int64_t t);
int motion_process(Motion *m, const Config *c, const Packet *packet, int64_t t,
                   int32_t result[3]);
int motion_fresh(const Motion *m, int64_t t);
#endif
