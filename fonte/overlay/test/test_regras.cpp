/*
 * PC test of regras.h: when the overlay enters the interface, when it gives up, what it tells.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "regras.h"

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

    /* it waits: for the interface to settle, for a game, for the game to settle */
    CHECK(!r.running(-1, -1, t0));
    CHECK(!strcmp(told(r, t0), "{\"pid\":9,\"st\":1,\"why\":0,\"src\":255}"));
    CHECK(!r.should_enter(t0 + 20000));
    r.running(50, -1, t0 + 1000);
    CHECK(!r.should_enter(t0 + 20000));
    r.running(50, 80, t0 + 20000);
    CHECK(strstr(told(r, t0 + 20001), "\"st\":2"));
    CHECK(!r.should_enter(t0 + 23900));
    CHECK(r.should_enter(t0 + 24100));
    r.running(50, 81, t0 + 24200);                    /* another game: from the start */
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
    r.running(51, 90, t0 + 62000);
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
    r.running(52, 91, t0 + 801000);
    CHECK(r.should_enter(t0 + 807000));

    /* two short lives of a few minutes: off at the second */
    r.entered(Rules::kIn, t0 + 807000);
    CHECK(!r.running(53, -1, t0 + 1000000));
    r.running(53, 92, t0 + 1001000);
    CHECK(r.should_enter(t0 + 1010000));
    r.entered(Rules::kIn, t0 + 1010000);
    CHECK(r.running(54, -1, t0 + 1200000));
    CHECK(!r.cfg.on);
    r.settings("on=1 t=12");
    /* one short life, then a long one: the count starts over */
    r.running(54, 93, t0 + 1201000);
    r.entered(Rules::kIn, t0 + 1210000);
    CHECK(!r.running(55, 94, t0 + 1400000));
    r.entered(Rules::kIn, t0 + 1410000);
    CHECK(!r.running(56, 95, t0 + 2100000));
    r.entered(Rules::kIn, t0 + 2110000);
    CHECK(!r.running(57, 96, t0 + 2300000));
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
    r.running(58, 97, t0 + 2340000);
    r.entered(Rules::kTooLong, t0 + 2350000);
    CHECK(strstr(told(r, t0 + 2350000), "\"why\":2") && r.settled(t0 + 2350000));
    r.settings("on=1 t=14");
    CHECK(!r.should_enter(t0 + 2360000));             /* there is something of ours in that interface */
    r.running(59, 98, t0 + 2370000);
    CHECK(r.should_enter(t0 + 2380000));
    r.entered(Rules::kRestarted, t0 + 2390000);
    CHECK(strstr(told(r, t0 + 2390000), "\"why\":1"));
    r.settings("on=1 t=15");
    r.crashed_last_time();
    CHECK(strstr(told(r, t0 + 2390000), "\"st\":5,\"why\":4") && !r.cfg.on);
}

int main() {
    all(1000);
    all(0u - 25000u);
    all(0u - 1100000u);
    all(0x7fffffffu - 30000u);
    printf("regras: %d ok, %d failed\n", g_ok, g_bad);
    return g_bad != 0;
}
