/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef AP31_BUTTONS_H
#define AP31_BUTTONS_H
#include "pad.h"

typedef struct {
    uint32_t held, available;
    uint32_t binds[PHYSICAL];  /* tradução original de cada uso da página Button */
    uint32_t hold;             /* teclas que, seguradas juntas, fazem o papel do Home */
    uint8_t arcade, home;
} RawKeys;

typedef struct {
    uint64_t previous, blocked, pending, replay;
    int64_t expires, first_down, replay_end, pulse_end, hold_at;
    uint32_t activations;
    uint8_t position, active, axis, axis_right, seen_right, chord_late, wait_up, hold;
} Buttons;

typedef struct {
    Pad pad;
    uint64_t keys;
    uint8_t axis;
    uint8_t stick, home_down, replace_xy;
} Mapped;

void buttons_clear(Buttons *b, int wait_release);
int buttons_due(const Buttons *b, int64_t t);
void buttons_map(Buttons *b, const Config *cfg, const Pad *input, const RawKeys *hid,
                 int64_t t, Mapped *out);
#endif
