/*
 * PC test of regras.h: when the overlay enters the interface, when it gives up, what it tells.
 * A regra de entrada mudou na v4, de proposito: ate a v2 ele so entrava com um jogo aberto, e se a
 * entrada desse errado o jogo ia junto. Agora so entra sem jogo aberto. Por isso os casos abaixo que
 * chamam should_enter trocaram de lado; os prazos e os outros casos sao os mesmos.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "regras.h"

#include <initializer_list>

static int g_ok, g_bad;
#define CHECK(c) ((c) ? (void)++g_ok : (void)(++g_bad, printf("FAILED line %d: %s\n", __LINE__, #c)))

static StatMsg from(int pid, int state = OV_ST_SHOWN, int source = 0) {
    StatMsg s{};
    s.magic = OV_STAT_MAGIC; s.pid = pid; s.state = (uint8_t)state; s.source = (uint8_t)source;
    return s;
}
static const char* told(const Rules& r, uint32_t now) { static char t[96]; return r.status(t, sizeof t, 9, now); }

/* everything starts at t0: also just before the clock of 32 bits starts over */
static void all(uint32_t t0) {
    Rules r;
    char t[96];
    r.start(t0);
    CHECK(r.cfg.on && r.cfg.pos == OV_BR && r.cfg.size == 1 && r.cfg.opacity == 100);
    CHECK(!r.settings(nullptr));

    /* settings: what is wrong becomes the default, what is missing stays */
    CHECK(r.settings("on=1 pos=2 size=0 op=55 t=7\n"));
    CHECK(r.cfg.on && r.cfg.pos == 2 && r.cfg.size == 0 && r.cfg.opacity == 55 && r.cfg.stamp == 7);
    CHECK(!strcmp(r.text(t, sizeof t), "on=1 pos=2 size=0 op=55 t=7\n"));
    CHECK(!r.settings("on=1 pos=2 size=0 op=55 t=7\n"));
    CHECK(r.settings("op=80"));
    CHECK(r.cfg.pos == 2 && r.cfg.opacity == 80);
    CHECK(!r.settings(""));
    CHECK(r.settings("on=1 pos=99 size=-4 op=5 t=8"));
    CHECK(r.cfg.pos == OV_BR && r.cfg.size == 1 && r.cfg.opacity == 100);
    CHECK(!r.settings("xon=0 xpos=1"));
    CHECK(r.cfg.on);

    /* ele espera a interface assentar; com um jogo aberto nao encosta nela, dure o que durar */
    CHECK(!r.running(-1, -1, t0));
    CHECK(!strcmp(told(r, t0), "{\"pid\":9,\"st\":2,\"why\":0,\"src\":255}"));
    CHECK(!r.should_enter(t0 + 20000));
    r.running(50, -1, t0 + 1000);
    CHECK(!r.should_enter(t0 + 5900));
    CHECK(r.should_enter(t0 + 6100));
    r.running(50, 80, t0 + 20000);
    CHECK(strstr(told(r, t0 + 20001), "\"st\":6"));
    CHECK(!r.should_enter(t0 + 24100));
    CHECK(!r.should_enter(t0 + 24190));
    r.running(50, 81, t0 + 24195);
    CHECK(!r.should_enter(t0 + 24199));
    r.running(50, -1, t0 + 24200);                    /* o jogo fechou: quatro segundos para assentar */
    CHECK(strstr(told(r, t0 + 24201), "\"st\":2"));
    CHECK(!r.should_enter(t0 + 27000));
    CHECK(r.should_enter(t0 + 28300));
    r.settings("on=0 t=9");
    CHECK(!r.should_enter(t0 + 28300));
    CHECK(strstr(told(r, t0 + 28300), "\"st\":0"));
    r.settings("on=1 t=10");
    CHECK(r.should_enter(t0 + 28300));

    /* in: never twice into the same interface; the file that marks the entry goes 15 s later */
    r.entered(Rules::kIn, t0 + 30000);
    CHECK(!r.should_enter(t0 + 60000));
    CHECK(!r.settled(t0 + 44000));
    CHECK(r.settled(t0 + 45100));
    r.heard(from(50), t0 + 45100);
    CHECK(r.alive(t0 + 46000));
    CHECK(!strcmp(told(r, t0 + 46000), "{\"pid\":9,\"st\":3,\"why\":0,\"src\":0}"));
    r.heard(from(50, OV_ST_HIDDEN, 4), t0 + 46000);
    CHECK(!strcmp(told(r, t0 + 46000), "{\"pid\":9,\"st\":4,\"why\":0,\"src\":4}"));
    r.heard(from(50, OV_ST_NOGAME, 255), t0 + 46000);
    CHECK(strstr(told(r, t0 + 46000), "\"st\":1"));
    r.heard(from(49), t0 + 46000);                    /* a drawing of an interface that is gone */
    CHECK(!r.alive(t0 + 46000));
    r.heard(from(50), t0 + 47000);
    CHECK(!r.alive(t0 + 52000));

    /* the interface goes down within a minute of the entry: off, and it says why */
    CHECK(!r.switched_off_by_failure());
    CHECK(!r.running(-1, -1, t0 + 60000));
    CHECK(r.running(51, -1, t0 + 61000));
    CHECK(!r.cfg.on && r.switched_off_by_failure() && !r.switched_off_by_failure());
    CHECK(strstr(told(r, t0 + 61000), "\"st\":5,\"why\":1"));
    r.running(51, -1, t0 + 62000);
    CHECK(!r.should_enter(t0 + 99000));
    CHECK(!r.settings("on=0 pos=7 size=1 op=100 t=10\n"));      /* its own file, read back */
    CHECK(strstr(told(r, t0 + 99000), "\"st\":5"));
    /* turned on again by the person: one more try */
    CHECK(r.settings("on=1 pos=7 size=1 op=100 t=11\n"));
    CHECK(strstr(told(r, t0 + 99000), "\"why\":0"));
    CHECK(r.should_enter(t0 + 99000));

    /* it lived long: the next interface is a new one, with no fault of ours */
    r.entered(Rules::kIn, t0 + 100000);
    CHECK(!r.running(52, -1, t0 + 100000 + 700000));
    CHECK(r.cfg.on);
    r.running(52, -1, t0 + 801000);
    CHECK(r.should_enter(t0 + 807000));

    /* two short lives of a few minutes: off at the second */
    r.entered(Rules::kIn, t0 + 807000);
    CHECK(!r.running(53, -1, t0 + 1000000));
    r.running(53, -1, t0 + 1001000);
    CHECK(r.should_enter(t0 + 1010000));
    r.entered(Rules::kIn, t0 + 1010000);
    CHECK(r.running(54, -1, t0 + 1200000));
    CHECK(!r.cfg.on);
    r.settings("on=1 t=12");
    /* one short life, then a long one: the count starts over */
    r.running(54, -1, t0 + 1201000);
    r.entered(Rules::kIn, t0 + 1210000);
    CHECK(!r.running(55, -1, t0 + 1400000));
    r.entered(Rules::kIn, t0 + 1410000);
    CHECK(!r.running(56, -1, t0 + 2100000));
    r.entered(Rules::kIn, t0 + 2110000);
    CHECK(!r.running(57, -1, t0 + 2300000));
    CHECK(r.cfg.on);

    /* nothing could be put there: three tries, ten seconds apart */
    CHECK(r.should_enter(t0 + 2310000));
    r.entered(Rules::kLater, t0 + 2310000);
    CHECK(r.settled(t0 + 2310000));
    CHECK(!r.should_enter(t0 + 2319000) && r.should_enter(t0 + 2320100));
    r.entered(Rules::kLater, t0 + 2320100);
    CHECK(r.cfg.on);
    r.entered(Rules::kLater, t0 + 2330200);
    CHECK(!r.cfg.on && strstr(told(r, t0 + 2330200), "\"st\":5,\"why\":3"));

    /* the other ways to fail */
    r.settings("on=1 t=13");
    r.running(58, -1, t0 + 2340000);
    r.entered(Rules::kTooLong, t0 + 2350000);
    CHECK(strstr(told(r, t0 + 2350000), "\"why\":2") && r.settled(t0 + 2350000));
    r.settings("on=1 t=14");
    CHECK(!r.should_enter(t0 + 2360000));             /* there is something of ours in that interface */
    r.running(59, -1, t0 + 2370000);
    CHECK(r.should_enter(t0 + 2380000));
    r.entered(Rules::kRestarted, t0 + 2390000);
    CHECK(strstr(told(r, t0 + 2390000), "\"why\":1"));
    r.settings("on=1 t=15");
    r.crashed_last_time();
    CHECK(strstr(told(r, t0 + 2390000), "\"st\":5,\"why\":4") && !r.cfg.on);
}

/* o que a v4 acrescenta: a caixa-preta desliga o que esta atrapalhando, e diz por que */
static HealthMsg beat(int pid, uint32_t frames, int step) {
    HealthMsg h{};
    h.magic = OV_HEALTH_MAGIC; h.pid = pid; h.frames = frames; h.step = (uint8_t)step;
    return h;
}
static void guarda(uint32_t t0) {
    Rules r;
    r.start(t0);
    r.settings("on=1 t=1", t0);
    r.running(50, -1, t0 + 100);
    CHECK(r.should_enter(t0 + 6000));

    /* a interface estava ocupada: tenta depois, sem gastar as tres tentativas */
    for (int i = 0; i < 20; ++i) {
        const uint32_t t = t0 + 6000 + (uint32_t)i * 11000;
        CHECK(r.should_enter(t));
        r.entered(Rules::kBusy, t);
        CHECK(!r.should_enter(t + 9000) && r.settled(t) && r.cfg.on);
        /* a pessoa fica sabendo o que se espera, sem isso virar uma falha */
        CHECK(strstr(told(r, t), i < 2 ? "\"st\":2,\"why\":0" : "\"st\":2,\"why\":9") && !r.switched_off_by_failure());
    }
    const uint32_t t1 = t0 + 300000;
    r.entered(Rules::kIn, t1);
    r.heard(from(50, OV_ST_NOGAME, 255), t1);
    CHECK(strstr(told(r, t1), "\"st\":1,\"why\":0"));  /* pronto: e so abrir um jogo */
    r.running(50, 80, t1 + 1000);
    r.heard(from(50), t1 + 1000);
    CHECK(strstr(told(r, t1 + 1000), "\"st\":3"));

    /* os desenhos andam: nada a dizer. Param fora do nosso codigo: so conta. Param dentro: desliga */
    CHECK(r.halted(t1 + 1000) == Rules::kMoving);
    for (uint32_t i = 0; i < 10; ++i) r.beat(beat(50, 60 * i, OV_STEP_OUT), t1 + 1000 * i);
    CHECK(r.halted(t1 + 9500) == Rules::kMoving);
    for (uint32_t i = 10; i < 14; ++i) r.beat(beat(50, 540, OV_STEP_OUT), t1 + 1000 * i);
    CHECK(r.halted(t1 + 13000) == Rules::kOutside && r.cfg.on);
    r.beat(beat(50, 600, OV_STEP_OUT), t1 + 14000);
    CHECK(r.halted(t1 + 14000) == Rules::kMoving);
    r.beat(beat(49, 700, OV_STEP_MOVE), t1 + 15000);  /* de uma interface que ja se foi */
    CHECK(r.halted(t1 + 15000) == Rules::kMoving);
    for (uint32_t i = 15; i < 17; ++i) r.beat(beat(50, 601, OV_STEP_PICTURES), t1 + 1000 * i);
    CHECK(r.halted(t1 + 16000) == Rules::kMoving);     /* um segundo nao e travamento */
    for (uint32_t i = 17; i < 20; ++i) r.beat(beat(50, 601, OV_STEP_PICTURES), t1 + 1000 * i);
    CHECK(r.halted(t1 + 19000) == Rules::kInside);
    r.froze();
    CHECK(!r.cfg.on && strstr(told(r, t1 + 19000), "\"st\":5,\"why\":5") && r.switched_off_by_failure());
    CHECK(r.halted(t1 + 60000) == Rules::kMoving);     /* a mensagem deixou de vir: nao se sabe */

    /* o desenho saiu da tela sozinho: a pagina fica sabendo; ligar de novo vale mesmo se a ultima
       noticia velha ainda estiver no caminho */
    for (int why : {6, 7}) {
        char w[32];
        snprintf(w, sizeof w, "\"st\":5,\"why\":%d", why);
        const int st = why == 6 ? OV_ST_HEAVY : OV_ST_REFUSED;
        const uint32_t t2 = t1 + 100000u * (uint32_t)why;
        CHECK(r.settings(why == 6 ? "on=1 t=20" : "on=1 t=21", t2));
        r.heard(from(50, st), t2 + 500);
        CHECK(r.cfg.on);
        r.heard(from(50), t2 + 1500);
        CHECK(strstr(told(r, t2 + 1500), "\"st\":3"));
        r.heard(from(50, st), t2 + 9000);
        CHECK(!r.cfg.on && strstr(told(r, t2 + 9000), w));
    }

    /* trocaram o AnyPad sem reiniciar o PS5: quem desenha ainda e a versao antiga, sem caixa-preta */
    Rules velho;
    velho.start(t1);
    velho.running(50, -1, t1);
    for (uint32_t i = 1; i < 6; ++i) { velho.heard(from(50), t1 + 1000 * i); CHECK(!velho.old_drawing(t1 + 1000 * i)); }
    velho.heard(from(50), t1 + 7000);
    CHECK(velho.old_drawing(t1 + 7000) && !velho.cfg.on && strstr(told(velho, t1 + 7000), "\"st\":5,\"why\":8"));
    CHECK(!velho.old_drawing(t1 + 8000));
    Rules novo;                                       /* o desta versao manda: nada a fazer */
    novo.start(t1);
    novo.running(50, -1, t1);
    for (uint32_t i = 1; i < 30; ++i) {
        novo.heard(from(50), t1 + 1000 * i);
        novo.beat(beat(50, i, 0), t1 + 1000 * i);
        CHECK(!novo.old_drawing(t1 + 1000 * i));
    }

    /* mensagens de uma interface que ja se foi nao escondem que esta parou */
    Rules outra;
    outra.start(t1);
    outra.running(50, -1, t1);
    for (uint32_t i = 1; i < 8; ++i) {
        outra.beat(beat(50, 900, OV_STEP_OUT), t1 + 1000 * i);
        outra.beat(beat(49, 900 + i, OV_STEP_MOVE), t1 + 1000 * i + 1);
    }
    CHECK(outra.halted(t1 + 7500) == Rules::kOutside && outra.last_beat().pid == 50);

    /* o jogo parou de andar: o controle some da tela ate ele voltar, e a escolha da pessoa fica */
    r.settings("on=1 t=22", t1 + 900000);
    CHECK(r.to_draw().on && r.to_draw().magic == OV_CFG_MAGIC);
    r.hold(true);
    CHECK(!r.to_draw().on && r.cfg.on && r.to_draw().stamp == 22);
    r.hold(false);
    CHECK(r.to_draw().on);

    /* a memoria vai para a pagina quando se sabe; tudo cabe nas 95 letras que o AnyPad le */
    r.memory(612, 3);
    r.heard(from(50), t1 + 900100);
    CHECK(!strcmp(told(r, t1 + 900100), "{\"pid\":9,\"st\":3,\"why\":0,\"src\":0,\"mb\":612,\"up\":3}"));
    r.memory(2147483647, -2147483647);
    char longest[128];
    r.status(longest, sizeof longest, 2147483647, t1 + 900100);
    CHECK(strlen(longest) < 95 && longest[strlen(longest) - 1] == '}');
}

int main() {
    for (uint32_t t : {1000u, 0u - 25000u, 0u - 310007u, 0x7fffffffu - 30000u}) guarda(t);    /* a hora nunca e zero: now_ms() */
    all(1000);
    all(0u - 25000u);
    all(0u - 1100000u);
    all(0x7fffffffu - 30000u);
    printf("regras: %d ok, %d failed\n", g_ok, g_bad);
    return g_bad != 0;
}
