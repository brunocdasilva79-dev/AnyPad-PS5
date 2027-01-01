/*
 * Teste no PC da caixa-preta (caixa.h): le o registro de processo do sistema, diz quando o jogo
 * parou, quanto a memoria da interface cresceu e se a hora e boa para entrar.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "caixa.h"

#include <initializer_list>
#include <stdlib.h>
#include <string>

static int g_ok, g_bad;
#define CHECK(c) ((c) ? (void)++g_ok : (void)(++g_bad, printf("FALHOU linha %d: %s\n", __LINE__, #c)))

/* o console de mentira: a interface, um jogo, e o tempo andando de meio em meio segundo */
struct Console {
    Box box;
    Proc ui, jogo;
    uint32_t agora;
    bool dentro = true;
    std::string ditas;                /* as linhas que foram para o registro */
    uint32_t quadros = 0, pior = 900;  /* o pior quadro de cada segundo, em microssegundos */

    explicit Console(uint32_t t) : agora(t) {
        ui.pid = 50; ui.pages = 600 * 64; ui.state = 3; strcpy(ui.wait, "kqread");
    }
    void abre(int pid) { jogo = Proc{}; jogo.pid = pid; jogo.pages = 9000 * 64; jogo.state = 3; strcpy(jogo.wait, "ucond"); }
    /* nucleos: quanto do processador o jogo usa; mb: quanto a interface cresce por segundo */
    void passa(double segundos, double nucleos, double mb = 0) {
        for (int i = 0; i < segundos * 2; ++i) {
            agora += 500;
            jogo.cpu_us += (uint64_t)(nucleos * 500000);
            ui.pages += (uint64_t)(mb * 32);
            if (i & 1) {
                HealthMsg h{};
                h.pid = 50; h.frames = quadros += 60; h.spent_us = 60 * 150; h.worst_us = pior; h.worst_step = OV_STEP_MOVE; h.builds = 1;
                box.beat(h);
            }
            box.look(ui, jogo, dentro, agora);
            char t[400];
            while (const char* l = box.next(t, sizeof t)) ditas += std::string(l) + "\n";
        }
    }
    int vezes(const char* t) const { int n = 0; for (size_t p = 0; (p = ditas.find(t, p)) != ditas.npos; ++p) ++n; return n; }
};

static void jogo_para(uint32_t t0) {
    Console c(t0);
    c.passa(30, 0);
    CHECK(!c.box.stopped() && c.ditas.empty());      /* sem jogo nao ha o que dizer */
    c.abre(80);
    c.passa(8, 0);                                   /* o jogo mal comecou: ainda nao se sabe se o contador anda */
    CHECK(!c.box.stopped());
    c.passa(120, 3.5);
    CHECK(!c.box.stopped() && c.vezes("stopped") == 0);
    c.passa(3, 0);
    CHECK(!c.box.stopped());                         /* tres segundos parado acontece ao carregar */
    c.passa(5, 0);
    CHECK(c.box.stopped() && c.vezes("the game stopped") == 1 && c.vezes("'ucond'") == 1 && c.vezes("'kqread'") == 1);
    c.passa(60, 0);
    CHECK(c.box.stopped() && c.vezes("the game stopped") == 1);
    c.passa(3, 2);
    CHECK(!c.box.stopped() && c.vezes("moving again") == 1);
    c.passa(20, 0.02);                               /* quase nada, mas anda: nao se afirma que parou */
    CHECK(!c.box.stopped());
    c.passa(30, 3);
    c.passa(10, 0);
    CHECK(c.box.stopped());
    c.abre(81);                                      /* fecharam e abriram outro */
    c.passa(1, 0);
    CHECK(!c.box.stopped());
    c.passa(20, 0);
    CHECK(!c.box.stopped());                         /* e o novo comeca do zero */

    /* modo repouso: tudo ficou parado junto com o programa, e isso nao e o jogo travado */
    c.passa(30, 3);
    c.agora += 7200000;
    c.passa(5, 0);                                   /* as duas horas nao contam nem como um segundo parado */
    CHECK(!c.box.stopped());
    c.passa(20, 3);
    CHECK(!c.box.stopped() && c.vezes("the game stopped") == 2);

    /* um console que nao conta o tempo de processador: nunca diz que parou */
    Console d(t0);
    d.abre(90);
    d.passa(600, 0);
    CHECK(!d.box.stopped() && d.vezes("the game stopped") == 0);
}

static void memoria() {
    Console c(1000);
    c.dentro = false;
    c.passa(20, 0, 1);                               /* cresce antes de o overlay entrar: nao e dele */
    c.dentro = true;
    c.passa(5, 0);
    CHECK(c.box.grew() == 0 && c.box.interface_mb() == 620);
    c.abre(80);
    c.passa(15, 3);
    CHECK(c.vezes("memory: interface 620 MB (+0 since") == 1);        /* o primeiro logo que o jogo abre */
    CHECK(c.vezes("game 9000 MB") == 1 && c.vezes("drawing 150 us each, worst 900 us (moving)") == 1);
    CHECK(c.vezes("pictures put 1 time(s), refused 0") == 1);
    c.passa(600, 3);
    CHECK(c.vezes("memory: interface 620 MB (+0") >= 10 && c.vezes("memory: interface") <= 12);
    CHECK(c.vezes("grew") == 0);
    /* cada relatorio fala so do seu minuto: a media nao soma os de antes, e um quadro ruim aparece uma vez */
    c.pior = 9000; c.passa(1, 3); c.pior = 900;
    c.passa(180, 3);
    CHECK(c.vezes("drawing 150 us each") == c.vezes("memory: interface") && c.vezes("worst 9000 us") == 1);
    c.passa(150, 3, 1);                              /* vazamento: 1 MB por segundo */
    CHECK(c.box.grew() == 150);
    CHECK(c.vezes("grew 64 MB since the overlay came in (now 684 MB)") == 1 && c.vezes("grew 128 MB") == 1 && c.vezes("grew") == 2);
    /* a interface reiniciou: e outra, mede de novo */
    c.ui.pid = 51; c.ui.pages = 500 * 64;
    c.passa(5, 3);
    CHECK(c.box.grew() == 0 && c.box.interface_mb() == 500);
    /* encolher tambem aparece, sem linha de aviso */
    c.ui.pages = 480 * 64;
    c.passa(2, 3);
    CHECK(c.box.grew() == -20 && c.vezes("grew") == 2);
    /* e nenhuma linha passa do que o registro aceita */
    c.passa(120, 3);
    size_t maior = 0, em = 0;
    for (size_t f; (f = c.ditas.find('\n', em)) != c.ditas.npos; em = f + 1) maior = f - em > maior ? f - em : maior;
    CHECK(maior > 0 && maior < 330);
}

/* o registro que o PS5 entrega, montado byte a byte */
static void registro() {
    uint8_t r[1096]{};
    const int64_t paginas = 612 * 64 + 5, cpu = 123456789;
    memcpy(r + 264, &paginas, 8); memcpy(r + 328, &cpu, 8);
    r[388] = 3; memcpy(r + 411, "kqread", 7);
    r[120] = 0xff; r[121] = 1;
    Proc p = proc_from(r, 57);
    CHECK(p.pid == 57 && p.megabytes() == 612 && p.cpu_us == 123456789 && p.state == 3 && !strcmp(p.wait, "kqread") && p.blocked == 9);
    CHECK(calm(p));
    memcpy(r + 411, "\x01\xff" "abcdefg", 9);         /* lixo no nome nao suja o registro */
    p = proc_from(r, 57);
    CHECK(!strcmp(p.wait, "??abcdef"));
    memset(r + 264, 0xff, 8);
    CHECK(proc_from(r, 57).megabytes() == 0);

    /* a hora de entrar */
    Proc q;
    CHECK(calm(q));                                  /* o sistema nao contou nada: como na v2 */
    auto com = [](int estado, const char* espera, int sinais = 0) {
        Proc x; x.pid = 1; x.state = (uint8_t)estado; snprintf(x.wait, sizeof x.wait, "%s", espera); x.blocked = (uint8_t)sinais; return x;
    };
    for (const char* bom : {"kqread", "nanslp", "ucond", "select", "vblank", "usem"}) CHECK(calm(com(3, bom)));
    for (const char* ruim : {"umtxn", "umtxqb", "uwrlck", "urdlck", "pause", "sigsusp"}) CHECK(!calm(com(3, ruim)));
    CHECK(!calm(com(2, "")) && !calm(com(2, "kqread")) && !calm(com(4, "kqread")) && !calm(com(3, "")));
    CHECK(!calm(com(3, "usem", 120)));               /* o coletor de memoria parou a thread: quase tudo bloqueado */
}

int main() {
    for (uint32_t t : {1000u, 0u - 60001u, 0u - 200003u}) jogo_para(t);
    memoria();
    registro();
    printf("caixa: %d ok, %d falhas\n", g_ok, g_bad);
    return g_bad != 0;
}
