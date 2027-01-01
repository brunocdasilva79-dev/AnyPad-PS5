/*
 * AnyPad overlay: the controller drawn over the game.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include "encontro.h"
#include "formato.h"

namespace anypad::desenho {

int draw_socket() noexcept;           /* bound UDP socket on OV_DRAW_PORT, or -1 in PC tests */
bool write_pictures();                /* the PNG files, where the interface can read them */
void heard(const void* data, long n); /* a message from AnyPad or from the overlay program */
void frame();                         /* one drawing; called on every update of the interface */
void status(StatMsg& out);
void health(HealthMsg& out);          /* a caixa-preta; zera o que é "desde a última" */

extern Meeting g_meet;                /* entre a thread que recebe e a da interface */

} // namespace anypad::desenho
