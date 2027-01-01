/*
 * Teste no PC: as protecoes da parte que desenha, sobre a interface de mentira.
 * Cada caso aqui e um defeito medido na v2 do overlay, que podia pesar na interface do PS5 ou
 * derrubar ela com o jogo aberto. uso: test_protecoes
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "arte.h"
#include "controle_visto.h"
#include "desenho.hpp"
#include "falso_pui.hpp"
#include "pui.hpp"

#include <chrono>
#include <math.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

static uint32_t g_now = 1000;
static uint64_t g_gasto;                 /* microssegundos que a interface levou a mais */
namespace anypad {
void log_line(const char* fmt, ...) {
    if (!getenv("VERBOSE")) return;
    va_list ap;
    va_start(ap, fmt); vprintf(fmt, ap); va_end(ap);
    putchar('\n');
}
void record_stage(const char*) {}
uint32_t now_ms() { return g_now; }
uint64_t now_us() { return g_now * 1000ull + g_gasto; }
}
using namespace anypad;
using falso::g_pad;

static int g_ok, g_bad;
#define CHECK(c) ((c) ? (void)++g_ok : (void)(++g_bad, printf("FALHOU linha %d: %s\n", __LINE__, #c)))

static CfgMsg g_cfg{OV_CFG_MAGIC, 1, OV_BR, 1, 100, 1};
static bool g_repete = true;
static PadMsg g_controle;

static PadMsg pad(int slot) {
    PadMsg m{};
    m.magic = OV_PAD_MAGIC; m.slot = (uint8_t)slot; m.on = 1;
    m.lx = m.ly = m.rx = m.ry = 128;
    return m;
}
static void manda(const PadMsg& m) { g_controle = m; desenho::heard(&m, sizeof m); }

/* como no console: as configuracoes chegam duas vezes por segundo e o controle se repete a cada um */
static void roda(int quadros, void (*antes)(int) = nullptr) {
    static uint32_t cfg, rep;
    for (int i = 0; i < quadros; ++i) {
        g_now += 16;
        if (g_now - cfg >= 500) { cfg = g_now; desenho::heard(&g_cfg, sizeof g_cfg); }
        if (g_repete && g_controle.on && g_now - rep >= 1000) { rep = g_now; desenho::heard(&g_controle, sizeof g_controle); }
        if (antes) antes(i);
        desenho::frame();
    }
}
static int estado() { StatMsg s{}; desenho::status(s); return s.state; }
static int fonte() { StatMsg s{}; desenho::status(s); return s.source; }
static falso::Look fig(int i) { char id[24]; snprintf(id, sizeof id, "anypad_%d", i); return falso::look(id); }
static void salva() { ++g_cfg.stamp; desenho::heard(&g_cfg, sizeof g_cfg); }

/* 1. parado nao pede nada: nem texto novo, nem figura nova, nem mexida */
static void parado() {
    const int textos = falso::g_strings, figuras = falso::g_pictures_made, mexidas = falso::g_calls;
    roda(3750);
    CHECK(falso::g_strings == textos);
    CHECK(falso::g_pictures_made == figuras);
    CHECK(falso::g_calls == mexidas);
}

/* 2. o tremor normal do analogico nao faz a interface pintar a tela; o movimento de verdade faz */
static void tremor() {
    PadMsg m = pad(0);
    m.buttons = OB_CROSS; manda(m); roda(2);
    m.buttons = 0; manda(m); roda(20);
    CHECK(fonte() == 0);
    const float x0 = fig(ARTE_L3).x, y0 = fig(ARTE_L3).y;
    const int mexidas = falso::g_calls;
    roda(3750, [](int) {
        PadMsg q = pad(0);
        q.lx = (uint8_t)(126 + rand() % 5); q.ly = (uint8_t)(126 + rand() % 5);
        q.rx = (uint8_t)(126 + rand() % 5); q.ry = (uint8_t)(126 + rand() % 5);
        q.l2 = (uint8_t)(rand() % 3); q.r2 = (uint8_t)(rand() % 3);
        manda(q);
    });
    CHECK(falso::g_calls == mexidas);
    CHECK(fonte() == 0);
    /* um mais gasto treme ate quatro passos em volta do meio */
    roda(600, [](int) { PadMsg q = pad(0); q.lx = (uint8_t)(124 + rand() % 9); q.ry = (uint8_t)(124 + rand() % 9); manda(q); });
    CHECK(falso::g_calls == mexidas);

    /* um dedo parado no touchpad tambem treme */
    m = pad(0); m.touch = 1; m.x[0] = 900; m.y[0] = 500; manda(m); roda(3);
    const float dedo = fig(ARTE_DEDO).x;
    CHECK(fig(ARTE_DEDO).vis);
    const int mexidas4 = falso::g_calls;
    roda(600, [](int) { PadMsg q = pad(0); q.touch = 1; q.x[0] = (uint16_t)(898 + rand() % 5); q.y[0] = (uint16_t)(498 + rand() % 5); manda(q); });
    CHECK(falso::g_calls == mexidas4);
    m.x[0] = 1000; manda(m); roda(2);
    CHECK(fig(ARTE_DEDO).x > dedo + 3);
    manda(pad(0)); roda(20);

    /* gasto: descansa fora do meio e treme ali */
    m = pad(0); m.lx = 141; manda(m); roda(3);
    const float torto = fig(ARTE_L3).x;
    CHECK(torto > x0 + .8f);
    const int mexidas2 = falso::g_calls;
    roda(600, [](int) { PadMsg q = pad(0); q.lx = (uint8_t)(140 + rand() % 3); manda(q); });
    CHECK(falso::g_calls - mexidas2 <= 2);

    /* devagar, de um em um, ele acompanha; e volta ao meio certinho */
    float erro = 0;
    for (int v = 128; v <= 228; ++v) {
        m = pad(0); m.lx = (uint8_t)v; manda(m); roda(1);
        const float certo = x0 + (float)(v - 128) / 127 * ARTE_STICK_TRAVEL * 364 / ARTE_W;
        if (v > 133) erro = fmaxf(erro, fabsf(fig(ARTE_L3).x - certo));
    }
    CHECK(erro < .2f);                               /* nunca atrasa mais que um quinto de pixel */
    for (int v = 228; v >= 128; --v) { m = pad(0); m.lx = (uint8_t)v; manda(m); roda(1); }
    CHECK(fabsf(fig(ARTE_L3).x - x0) < .06f && fabsf(fig(ARTE_L3).y - y0) < .06f);
    /* no fim do curso tambem */
    m = pad(0); m.lx = 255; m.ly = 0; m.l2 = 255; manda(m); roda(2);
    const float canto = fig(ARTE_L3).x;
    const int mexidas3 = falso::g_calls;
    roda(600, [](int) { PadMsg q = pad(0); q.lx = (uint8_t)(254 + rand() % 2); q.ly = (uint8_t)(rand() % 2); q.l2 = (uint8_t)(254 + rand() % 2); manda(q); });
    CHECK(falso::g_calls == mexidas3 && fig(ARTE_L3).x == canto);
    manda(pad(0)); roda(20);
}

/* 3. o controle que e da propria interface nunca e fechado por nos; o nosso e */
static void controle_da_interface() {
    const int dela = falso::g_closed_theirs, fechados = g_pad.closed;
    g_repete = false;
    g_pad.open = false; g_pad.shared = true;
    g_pad.fails = true; roda(60);                    /* o que estava aberto (nosso) cai */
    CHECK(g_pad.closed == fechados + 1);
    for (int vez = 0; vez < 4; ++vez) {
        g_pad.fails = false; roda(60);
        g_pad.buttons = OB_TRIANGLE; roda(2);
        CHECK(fonte() == Chooser::kSystem && fig(ARTE_KEY + 5).vis);
        g_pad.buttons = 0; roda(10);
        if (vez & 1) { g_pad.user = 0x10000001 + vez; roda(200); }    /* outra pessoa assume */
        else { g_pad.fails = true; roda(60); }                         /* a leitura falha */
    }
    CHECK(falso::g_closed_theirs == dela);
    CHECK(g_pad.closed == fechados + 1);
    g_pad = {}; roda(60);
    g_repete = true;
}

/* 4. um jogo que troca de tela sem parar nao faz a interface criar figura sem fim */
static void tela_trocando() {
    const int figuras = falso::g_pictures_made;
    roda(3750, [](int) { falso::replace_game_root(1920, 1080); });
    CHECK(falso::g_pictures_made - figuras <= 80);
    CHECK(falso::handles_open() <= ARTE_N + 2);
    const int meio = falso::g_pictures_made;
    roda(37500, [](int i) { if (i % 60 == 0) falso::replace_game_root(1920, 1080); });    /* uma por segundo, 10 min */
    CHECK(falso::g_pictures_made - meio <= 80);
    roda(400);                                       /* parou de trocar: aparece */
    CHECK(estado() == OV_ST_SHOWN && fig(ARTE_CORPO).vis);
    /* e trocas espacadas, como abrir e fechar jogo a noite toda, continuam valendo */
    for (int vez = 0; vez < 25; ++vez) {
        falso::close_game_softly(); roda(60);
        CHECK(estado() == OV_ST_NOGAME && falso::handles_open() <= 1);
        falso::open_game(1920, 1080); roda(400);
        CHECK(estado() == OV_ST_SHOWN && falso::pictures() == ARTE_N + 1);
    }
}

/* 5. a interface recusa as figuras: algumas tentativas, depois so quando a pessoa mexe */
static void recusadas() {
    falso::close_game_softly(); roda(2);
    falso::g_fail_append = true;
    falso::open_game(1920, 1080);
    const int figuras = falso::g_pictures_made;
    roda(37500);
    CHECK(falso::g_pictures_made - figuras <= 40);
    CHECK(estado() != OV_ST_SHOWN);
    falso::g_fail_append = false;
    roda(1000);
    CHECK(estado() != OV_ST_SHOWN);                  /* desistiu nesta tela */
    salva(); roda(400);
    CHECK(estado() == OV_ST_SHOWN);
    /* desistiu numa tela, mas um jogo novo e outra tela: tenta de novo sem ninguem mexer */
    falso::close_game_softly(); roda(2);
    falso::g_fail_append = true;
    falso::open_game(1920, 1080); roda(3000);
    CHECK(estado() == OV_ST_REFUSED);
    falso::close_game_softly(); roda(2);
    falso::g_fail_append = false;
    falso::open_game(1920, 1080); roda(400);
    CHECK(estado() == OV_ST_SHOWN);
}

/* 6. a interface joga fora as nossas figuras com o jogo aberto: nada de derrubar ela */
static void figuras_mortas() {
    const int erradas = falso::g_wrong;
    falso::interface_drops_pictures();
    roda(30, [](int i) { PadMsg q = pad(0); q.lx = (uint8_t)(i * 8); q.buttons = i & 1 ? OB_CROSS : 0; manda(q); });
    CHECK(falso::g_wrong == erradas);
    manda(pad(0)); roda(600);
    CHECK(estado() == OV_ST_SHOWN && fig(ARTE_CORPO).vis && falso::pictures() == ARTE_N + 1);
}

/* 7. a nossa outra thread parada no meio de uma mensagem nao para a tela do PS5 */
static void tela_nao_espera() {
    PadMsg m = pad(0); m.lx = 200; manda(m); roda(5);
    const falso::Look antes = fig(ARTE_L3);
    desenho::g_meet.enter();                         /* a outra entrou e nao saiu */
    const auto t = std::chrono::steady_clock::now();
    for (int i = 0; i < 100; ++i) { g_now += 16; desenho::frame(); }
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t).count();
    CHECK(ms < 500);
    CHECK(estado() == OV_ST_SHOWN && fig(ARTE_L3).x == antes.x && fig(ARTE_CORPO).vis);   /* desenha com o que sabia */
    desenho::g_meet.leave();
    manda(pad(0)); roda(5);
    CHECK(fig(ARTE_L3).x < antes.x - 3);             /* e volta a acompanhar */
}

/* 8. a caixa-preta: onde o desenho esta, quanto custa e quantas vezes as figuras foram postas */
static uint8_t g_visto;
static HealthMsg saude() { HealthMsg h{}; desenho::health(h); return h; }
static void caixa_preta() {
    const HealthMsg a = saude();
    CHECK(a.step == OV_STEP_OUT);
    roda(60);
    HealthMsg b = saude();
    CHECK(b.frames == a.frames + 60 && b.spent_us == 0 && b.worst_us == 0);
    falso::close_game_softly(); roda(2);
    g_visto = 0;
    falso::g_on_load = [] { HealthMsg h{}; desenho::health(h); g_visto = h.step; g_gasto += 70000; };
    falso::open_game(1920, 1080); roda(400);
    falso::g_on_load = nullptr;
    CHECK(g_visto == OV_STEP_PICTURES);              /* travou aqui? e isso que o registro conta */
    b = saude();
    CHECK(b.builds == a.builds + 1 && b.step == OV_STEP_OUT);
    CHECK(b.worst_us >= 70000 && b.worst_step == OV_STEP_PICTURES && b.spent_us >= b.worst_us);
    CHECK(saude().worst_us == 0 && saude().spent_us == 0);       /* e sempre desde a ultima vez */
}

/* 9. pesando demais por alguns segundos ele sai da tela; um tropeco so, nao */
static void pesado() {
    CHECK(estado() == OV_ST_SHOWN);
    falso::g_on_invoke = [] { g_gasto += 4000; };    /* uns 8 ms por desenho, parado */
    roda(130);
    falso::g_on_invoke = nullptr;
    roda(400);
    CHECK(estado() == OV_ST_SHOWN && fig(ARTE_CORPO).vis);       /* dois segundos ruins: continua */
    falso::g_on_invoke = [] { g_gasto += 4000; };
    roda(500);
    CHECK(estado() == OV_ST_HEAVY && falso::pictures() == 0 && falso::handles_open() == 1);
    falso::g_on_invoke = nullptr;
    const int figuras = falso::g_pictures_made;
    roda(5000);
    CHECK(estado() == OV_ST_HEAVY && falso::g_pictures_made == figuras);     /* nao volta sozinho */
    salva(); roda(400);
    CHECK(estado() == OV_ST_SHOWN && falso::pictures() == ARTE_N + 1);       /* a pessoa ligou de novo */
    CHECK(falso::texts_held() == 1);
}

int main() {
    CHECK(desenho::write_pictures());
    CHECK(pui::attach());
    falso::open_game(1920, 1080);
    desenho::heard(&g_cfg, sizeof g_cfg);
    manda(pad(0));
    roda(120);
    CHECK(estado() == OV_ST_SHOWN);
    parado();
    tremor();
    controle_da_interface();
    tela_trocando();
    recusadas();
    figuras_mortas();
    tela_nao_espera();
    caixa_preta();
    pesado();
    parado();
    CHECK(falso::g_wrong == 0);
    printf("protecoes: %d ok, %d falhas\n", g_ok, g_bad);
    return g_bad != 0;
}
