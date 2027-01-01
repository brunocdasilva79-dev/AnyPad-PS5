/* SPDX-License-Identifier: GPL-3.0-or-later
 * Tipos compartilhados entre o módulo de controles, o adaptador 3.0.1 e os testes.
 * Todos os tempos recebidos pelo núcleo são monotônicos, em microssegundos. */
#ifndef AP31_PAD_H
#define AP31_PAD_H
#include <stdint.h>
#include <stddef.h>

enum {
    CREATE = 1u, L3 = 2u, R3 = 4u, OPTIONS = 8u,
    UP = 16u, RIGHT = 32u, DOWN = 64u, LEFT = 128u,
    L2 = 256u, R2 = 512u, L1 = 1024u, R1 = 2048u,
    TRIANGLE = 4096u, CIRCLE = 8192u, CROSS = 16384u, SQUARE = 32768u,
    PS = 65536u, TOUCH = 0x100000u,
    DIRECTIONS = UP | RIGHT | DOWN | LEFT, ALL_KEYS = 0x11ffffu
};

enum { PLAYERS = 4, STEPS = 8, LOGICAL = 17, PHYSICAL = 32,
       INPUTS = LOGICAL + PHYSICAL, UNMAPPED = LOGICAL + 1 };
enum { HOME_AUTO, HOME_ONE, HOME_CHORD, HOME_ORDER };
enum { STICK_AUTO, STICK_OFF, STICK_DPAD, STICK_LEFT, STICK_RIGHT, STICK_BOTH };
enum { LEVER_AUTO, LEVER_PAD, LEVER_LEFT, LEVER_RIGHT };
enum { IMU_AUTO, IMU_OFF, IMU_DS4, IMU_DS5, IMU_SWITCH };
enum { SOURCE_NONE, SOURCE_DS4, SOURCE_DS5, SOURCE_SWITCH, SOURCE_HID,
       SOURCE_STEAM, SOURCE_DS3, SOURCE_SWITCH_R, SOURCE_COUNT };

typedef struct {
    uint32_t buttons;
    uint8_t lx, ly, rx, ry, l2, r2;
    uint8_t has_motion;
    int16_t gyro[3], accel[3];
    uint8_t has_touch;
    struct { uint8_t down; uint16_t x, y; } touch[2];
    uint8_t has_battery, battery_pct, charging;
} Pad;
_Static_assert(sizeof(Pad) == 44 && offsetof(Pad, gyro) == 12 &&
               offsetof(Pad, touch) == 26 && offsetof(Pad, has_battery) == 38,
               "pad_state incompatível com 3.0.1");

/* IDs 0..15 seguem os bits do console. 16 é touchpad, 17..48 são B1..B32 do HID.
 * PS é sempre independente. Em map, 0 conserva, 1..17 atribuem, 18 desliga. */
typedef struct {
    uint8_t home, count, keys[STEPS], long_press;
    uint8_t stick, lever, mode, invert, auto_zero, map[INPUTS];
    uint16_t gain, dead, interval;  /* %, centésimos de grau/s, ms */
    int32_t bias[3];                /* milésimos de grau/s, antes do ganho */
} Config;

static inline uint32_t logical_bit(unsigned id)
{
    return id < 16 ? 1u << id : id == 16 ? TOUCH : 0;
}
static inline uint64_t key_bit(unsigned id)
{
    return id < INPUTS ? (UINT64_C(1) << id) : 0;
}

static inline int16_t le16(const uint8_t *p)
{
    return (int16_t)(p[0] | (uint16_t)p[1] << 8);
}
static inline float absf32(float x) { return x < 0.f ? -x : x; }
static inline float limitf(float x, float low, float high)
{
    return x < low ? low : x > high ? high : x;
}
static inline int rounded(float x) { return (int)(x < 0.f ? x - .5f : x + .5f); }
static inline int16_t i16(float x) { return (int16_t)rounded(limitf(x, -32768.f, 32767.f)); }

enum { CONFIG_SIZE = 15 + INPUTS + 6 };
void pack_config(const Config *c, uint8_t out[CONFIG_SIZE]);
int unpack_config(Config *c, const uint8_t in[CONFIG_SIZE]);
void defaults(Config *cfg);
int config_valid(const Config *cfg);
#endif
