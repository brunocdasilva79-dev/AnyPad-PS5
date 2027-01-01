/* PC test: what the tests may ask of the pretend PS5 interface. SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once

#include <stdint.h>
#include <stdio.h>
#include <string>

namespace falso {

struct Pad {
    int user = 0x10000001, connected = 1, reads = 0, closed = 0;
    bool open = true, shared = false, fails = false;
    uint32_t buttons = 0;
    uint8_t lx = 128, ly = 128, rx = 128, ry = 128, l2 = 0, r2 = 0, fingers = 0;
    uint16_t x = 0, y = 0;
};

struct Look { bool there = false, vis = false; float x = 0, y = 0, w = 0, h = 0, op = 0; std::string uri; };

extern int g_wrong, g_calls, g_loads;
/* textos e figuras que pedimos para a interface criar; controles dela que fechamos; excecoes que ela soltou */
extern int g_strings, g_pictures_made, g_closed_theirs, g_thrown;
extern void (*g_on_load)();             /* chamado no meio de cada LoadAsync */
extern void (*g_on_invoke)();           /* e a cada chamada: serve para simular uma interface lenta */
extern bool g_has_domain, g_has_dlls, g_fail_append;
extern bool g_base_properties;
extern void* g_update;                  /* o que mono_compile_method diz ser o Application.Update */
extern void* g_guard;                   /* e o vigia que confere se quem desenha e a thread principal */
extern Pad g_pad;

void open_game(float w, float h);
void replace_game_root(float w, float h);
void resize_game_root(float w, float h);
void interface_drops_pictures();
void close_game();
void close_game_softly();
int handles_open();
int texts_held();
int pictures();
Look look(const char* name);
void leftover(const char* name);
void dump(FILE* f, const char* label);

} // namespace falso
