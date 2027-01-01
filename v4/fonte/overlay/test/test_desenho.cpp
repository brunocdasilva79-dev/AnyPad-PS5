/*
 * PC test of the drawing part (desenho.cpp and pui.cpp, the very files that go to the PS5) over the
 * pretend interface. usage: test_desenho <file for telas.py>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "arte.h"
#include "controle_visto.h"
#include "desenho.hpp"
#include "falso_pui.hpp"
#include "pui.hpp"

#include <math.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

static uint32_t g_now = 1000;
static int g_log_lines;
namespace anypad {
void log_line(const char* fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    if (getenv("VERBOSE")) { vprintf(fmt, ap); putchar('\n'); }
    va_end(ap);
    ++g_log_lines;
}
void record_stage(const char*) {}
uint32_t now_ms() { return g_now; }
uint64_t now_us() { return g_now * 1000ull; }
}
using namespace anypad;

static int g_ok, g_bad;
#define CHECK(c) ((c) ? (void)++g_ok : (void)(++g_bad, printf("FAILED line %d: %s\n", __LINE__, #c)))
#define NEAR(a, b, e) CHECK(fabs((double)(a) - (double)(b)) <= (e))

static CfgMsg cfg(int on, int pos, int size, int op, unsigned stamp) {
    CfgMsg c{};
    c.magic = OV_CFG_MAGIC; c.on = (uint8_t)on; c.pos = (uint8_t)pos; c.size = (uint8_t)size;
    c.opacity = (uint8_t)op; c.stamp = stamp;
    return c;
}
static CfgMsg g_cfg_now = cfg(0, OV_BR, 1, 100, 1);
static bool g_send_cfg = true;

static PadMsg pad(int slot) {
    PadMsg m{};
    m.magic = OV_PAD_MAGIC; m.slot = (uint8_t)slot; m.on = 1;
    m.lx = m.ly = m.rx = m.ry = 128;
    return m;
}
static void send(const PadMsg& m) { desenho::heard(&m, sizeof m); }

static void run(int frames, int ms = 16) {
    static uint32_t last;
    for (int i = 0; i < frames; ++i) {
        g_now += (uint32_t)ms;
        if (g_send_cfg && g_now - last >= 500) { last = g_now; desenho::heard(&g_cfg_now, sizeof g_cfg_now); }
        desenho::frame();
    }
}
static StatMsg stat() { StatMsg s{}; desenho::status(s); return s; }
static falso::Look pic(int i) { char id[24]; snprintf(id, sizeof id, "anypad_%d", i); return falso::look(id); }
static void settings(const CfgMsg& c) { g_cfg_now = c; desenho::heard(&g_cfg_now, sizeof g_cfg_now); }

/* where a picture belongs, with the drawing's corner at x0, y0 and k pixels for each unit */
static void in_place(const falso::Look& q, int i, float x0, float y0, float k, int line) {
    const bool ok = fabsf(q.x - (x0 + k_arte[i].x * k)) < .1f && fabsf(q.y - (y0 + k_arte[i].y * k)) < .1f &&
        fabsf(q.w - k_arte[i].w * k) < .03f && fabsf(q.h - k_arte[i].h * k) < .03f;
    if (ok) ++g_ok;
    else { ++g_bad; printf("FAILED line %d: %s at %g %g %g %g\n", line, k_arte[i].name, (double)q.x, (double)q.y, (double)q.w, (double)q.h); }
}

int main(int argc, char** argv) {
    FILE* out = fopen(argc > 1 ? argv[1] : "/dev/null", "w");
    const int all = ARTE_N + 1;
    using falso::g_pad;

    CHECK(desenho::write_pictures());
    falso::g_has_domain = false;
    CHECK(!pui::attach());
    falso::g_has_domain = true;
    falso::g_has_dlls = false;
    CHECK(!pui::attach());
    falso::g_has_dlls = true;
    CHECK(pui::attach());
    falso::g_base_properties = getenv("OV_TEST_WIDGET_BASE") != nullptr;
    if (!pui::setters()) {
        fprintf(stderr, "FAILED: missing image properties, base only = %d\n", falso::g_base_properties);
        return 1;
    }

    /* no game: nothing anywhere */
    run(30);
    CHECK(stat().state == OV_ST_NOGAME);
    CHECK(falso::pictures() == 0);

    /* a game, but the overlay is off: still nothing on the screen */
    falso::open_game(1920, 1080);
    falso::leftover("anypad_4");
    falso::leftover("someone_else");
    run(60);
    CHECK(falso::pictures() == 2);
    CHECK(stat().state == OV_ST_HIDDEN);

    /* on: four pictures per drawing, then a moment for the files, then it fades in */
    settings(cfg(1, OV_BR, 1, 100, 2));
    run(1);
    CHECK(falso::pictures() == 1 + 4);
    CHECK(stat().state == OV_ST_LOADING);
    run((all + 3) / 4 - 1);
    CHECK(falso::pictures() == all + 1);
    CHECK(falso::g_loads == all);
    CHECK(!pic(ARTE_CORPO).vis);
    CHECK(pic(ARTE_CORPO).uri.rfind("file://", 0) == 0);
    run(20);
    CHECK(!pic(ARTE_CORPO).vis);
    run(4);
    CHECK(pic(ARTE_CORPO).vis && pic(ARTE_CORPO).op > 0 && pic(ARTE_CORPO).op < 1);
    CHECK(stat().state == OV_ST_SHOWN);
    run(20);
    NEAR(pic(ARTE_CORPO).op, 1, .003);
    CHECK(falso::handles_open() == all + 1);         /* and their parent */

    /* bottom right, 364 wide, with the margins */
    const float k = 364 / ARTE_W;
    for (int i : {+ARTE_SOMBRA, +ARTE_L2, +ARTE_R2, +ARTE_L1, +ARTE_R1, +ARTE_CORPO, +ARTE_LUZ, +ARTE_L3, +ARTE_R3}) {
        CHECK(pic(i).vis);
        in_place(pic(i), i, 1920 - 364 - 44, 1080 - 780 * k - 32, k, __LINE__);
    }

    /* at rest: nothing is lit, player 1's light is on, no finger on the touchpad */
    for (int i = 0; i < ARTE_KEYS; ++i) CHECK(!pic(ARTE_KEY + i).vis);
    CHECK(pic(ARTE_LUZ).vis && pic(ARTE_LUZ + 1).vis);
    for (int i = 2; i < 8; ++i) CHECK(!pic(ARTE_LUZ + i).vis);
    for (int i : {ARTE_L2_ON, ARTE_R2_ON, ARTE_L1_ON, ARTE_R1_ON, ARTE_L3_ON, ARTE_R3_ON, ARTE_DEDO, ARTE_N})
        CHECK(!pic(i).vis);
    falso::dump(out, "parado");

    /* nothing moves: not one call to the interface's widgets */
    int calls = falso::g_calls;
    run(600);
    CHECK(falso::g_calls == calls);

    /* every button of the PS5's own controller lights its own picture and only that */
    for (int i = 0; i < ARTE_KEYS; ++i) {
        g_pad.buttons = k_arte_key[i];
        run(1);
        NEAR(pic(ARTE_KEY + i).op, 1, .001);
        CHECK(pic(ARTE_KEY + i).vis);
        for (int j = 0; j < ARTE_KEYS; ++j) if (j != i) CHECK(!pic(ARTE_KEY + j).vis);
        g_pad.buttons = 0;
        run(3);
        CHECK(pic(ARTE_KEY + i).vis && pic(ARTE_KEY + i).op < .7f);
        run(6);
        CHECK(!pic(ARTE_KEY + i).vis);
    }
    CHECK(stat().source == Chooser::kSystem);

    /* a menu of the system is using the controller: nothing lights */
    g_pad.buttons = 0x80000000u | OB_CROSS;
    g_pad.lx = 0;
    run(2);
    CHECK(!pic(ARTE_KEY + 7).vis);
    NEAR(pic(ARTE_L3).x, 1920 - 364 - 44 + k_arte[ARTE_L3].x * k, .1);
    g_pad = {};
    run(40);

    /* AnyPad's controller takes over at its first press, even between two drawings */
    PadMsg m = pad(1);
    send(m);
    run(3);
    m.buttons = OB_PS; send(m);
    m.buttons = 0; send(m);
    run(1);
    CHECK(stat().source == 1);
    CHECK(k_arte_key[11] == OB_PS && pic(ARTE_KEY + 11).vis);
    CHECK(!pic(ARTE_LUZ).vis && pic(ARTE_LUZ + 2).vis && pic(ARTE_LUZ + 3).vis);    /* player 2 */
    run(20);

    /* triggers go down and light up with the pressure; plain buttons count as all the way */
    m.l2 = 255; m.buttons = OB_L2 | OB_R2; send(m);
    run(1);
    const float top = 1080 - 780 * k - 32;
    NEAR(pic(ARTE_L2).y, top + (k_arte[ARTE_L2].y + 13) * k, .06);
    NEAR(pic(ARTE_L2_ON).y, top + (k_arte[ARTE_L2_ON].y + 13) * k, .06);
    NEAR(pic(ARTE_L2_ON).op, 1, .005);
    NEAR(pic(ARTE_R2_ON).op, 1, .005);
    m.l2 = 128; m.buttons = 0; send(m);
    run(1);
    NEAR(pic(ARTE_L2_ON).op, .25 + .75 * 128 / 255, .01);
    CHECK(!pic(ARTE_R2_ON).vis);
    m.l2 = 0; m.buttons = OB_L1 | OB_R1; send(m);
    run(1);
    NEAR(pic(ARTE_L1).y, top + (k_arte[ARTE_L1].y + 5) * k, .06);
    CHECK(pic(ARTE_R1_ON).vis && !pic(ARTE_L2_ON).vis);

    /* sticks: the sides reach the whole travel and the corners stay inside the round well */
    const float left = 1920 - 364 - 44;
    m.buttons = OB_L3;
    for (int a = 0; a < 360; a += 15) {
        float dx = cosf((float)a * .0174533f) * 1.5f, dy = sinf((float)a * .0174533f) * 1.5f;
        dx = dx > 1 ? 1 : dx < -1 ? -1 : dx; dy = dy > 1 ? 1 : dy < -1 ? -1 : dy;
        m.lx = (uint8_t)lroundf(128 + dx * 127); m.ly = (uint8_t)lroundf(128 + dy * 127);
        send(m); run(1);
        const float ux = (pic(ARTE_L3).x - left) / k - k_arte[ARTE_L3].x, uy = (pic(ARTE_L3).y - top) / k - k_arte[ARTE_L3].y;
        const float r = sqrtf(ux * ux + uy * uy);
        CHECK(r > 26.4f && r < 28.8f);
        NEAR(ux / r, dx / sqrtf(dx * dx + dy * dy), .03);
        NEAR(uy / r, dy / sqrtf(dx * dx + dy * dy), .03);
        NEAR(pic(ARTE_L3_ON).x - pic(ARTE_L3).x, (k_arte[ARTE_L3_ON].x - k_arte[ARTE_L3].x) * k, .15);
    }
    m = pad(1); send(m); run(1);

    /* two fingers on the touchpad, inside it at every corner */
    for (int c = 0; c < 4; ++c) {
        m.touch = 3;
        m.x[0] = (uint16_t)(c & 1 ? 1919 : 0); m.y[0] = (uint16_t)(c & 2 ? 1079 : 0);
        m.x[1] = 960; m.y[1] = 540;
        send(m); run(1);
        const falso::Look f = pic(ARTE_DEDO), t = pic(ARTE_KEY);
        CHECK(f.vis && pic(ARTE_N).vis);
        const float cx = (f.x + f.w / 2 - left) / k, cy = (f.y + f.h / 2 - top) / k;
        CHECK(cx - 27 > 319 + 20 - 3 && cx + 27 < 681 + 20 + 3);
        CHECK(cy - 27 > 49 + 75 - 3 && cy + 27 < 270 + 75 + 3);
        (void)t;
        NEAR((pic(ARTE_N).x + f.w / 2 - left) / k, 520, .6);
    }
    m = pad(1); m.touch = 1; m.x[0] = 1300; m.y[0] = 420; m.buttons = OB_CROSS | OB_RIGHT | OB_L3;
    m.r2 = 220; m.lx = 50; m.ly = 170; m.rx = 150; m.ry = 40;
    send(m); run(2);
    falso::dump(out, "jogando");

    /* the same controller, seen by the PS5 too (it is AnyPad's virtual one): AnyPad's reading stays */
    g_pad.buttons = OB_CROSS;
    for (int i = 0; i < 6; ++i) { send(m); run(62); CHECK(stat().source == 1); }   /* AnyPad repeats itself each second */
    /* but another person's DualSense shows once AnyPad's has been quiet */
    m = pad(1); send(m); g_pad.buttons = 0;
    for (int i = 0; i < 200; ++i) { send(m); run(1); }
    g_pad.buttons = OB_SQUARE;
    run(2);
    CHECK(stat().source == Chooser::kSystem);
    g_pad.buttons = 0;
    run(100);

    /* a controller of AnyPad that goes away, or says nothing for long, leaves the drawing */
    m = pad(2); m.buttons = OB_UP; send(m); run(1);
    CHECK(stat().source == 2 && pic(ARTE_LUZ + 4).vis);
    m.on = 0; send(m); run(1);
    CHECK(stat().source != 2);
    m = pad(3); m.buttons = OB_UP; send(m); run(1);
    CHECK(stat().source == 3 && pic(ARTE_LUZ + 6).vis);
    run(300);
    CHECK(stat().source == Chooser::kSystem);

    /* L3 + R3 held hides it; again shows it; a change on the page also shows it */
    g_pad.buttons = OB_L3 | OB_R3;
    run(60);
    CHECK(stat().state == OV_ST_SHOWN);
    run(40);
    CHECK(stat().state == OV_ST_HIDDEN);
    CHECK(!pic(ARTE_CORPO).vis && !pic(ARTE_SOMBRA).vis);
    run(200);
    CHECK(stat().state == OV_ST_HIDDEN);             /* held on: once only */
    g_pad.buttons = 0; run(5);
    g_pad.buttons = OB_L3 | OB_R3; run(100);
    CHECK(stat().state == OV_ST_SHOWN);
    g_pad.buttons = 0; run(5);
    g_pad.buttons = OB_L3 | OB_R3; run(100);
    CHECK(stat().state == OV_ST_HIDDEN);
    g_pad.buttons = 0;
    settings(cfg(1, OV_BR, 1, 100, 3)); run(20);
    CHECK(stat().state == OV_ST_SHOWN);

    /* on a controller whose L3 + R3 goes to the start screen it hides nothing */
    m = pad(0); m.home = 1; m.buttons = OB_L3 | OB_R3;
    for (int i = 0; i < 4; ++i) { send(m); run(50); }
    CHECK(stat().source == 0 && stat().state == OV_ST_SHOWN);
    m.home = 0;
    for (int i = 0; i < 2; ++i) { send(m); run(50); }
    CHECK(stat().state == OV_ST_HIDDEN);
    m.on = 0; send(m); run(5);
    settings(cfg(1, OV_BR, 1, 100, 4)); run(20);
    CHECK(stat().state == OV_ST_SHOWN);

    /* every place and size: inside the screen, without creating anything again */
    const int loads = falso::g_loads;
    static const char* names[] = {"cima-esq", "cima", "cima-dir", "esquerda", "direita", "baixo-esq", "baixo", "baixo-dir"};
    unsigned stamp = 5;
    g_pad.buttons = OB_CIRCLE; g_pad.l2 = 150; g_pad.lx = 210;
    for (int s = 0; s < 3; ++s)
        for (int p = 0; p < OV_POSITIONS; ++p) {
            settings(cfg(1, p, s, 100, stamp++));
            run(40);
            const float w = s == 0 ? 270 : s == 1 ? 364 : 468, h = w * ARTE_H / ARTE_W;
            const int col = p == OV_TL || p == OV_L || p == OV_BL ? 0 : p == OV_T || p == OV_B ? 1 : 2;
            const int row = p <= OV_TR ? 0 : p <= OV_R ? 1 : 2;
            const float x0 = col == 0 ? 44 : col == 1 ? 960 - w / 2 : 1920 - 44 - w;
            const float y0 = row == 0 ? 32 : row == 1 ? 540 - h / 2 : 1080 - 32 - h;
            NEAR(pic(ARTE_CORPO).op, 1, .003);
            CHECK(pic(ARTE_SOMBRA).vis);
            for (int i = 0; i < ARTE_N; ++i) {       /* every part keeps its place on the drawing */
                const falso::Look q = pic(i);
                NEAR(q.w, k_arte[i].w * w / ARTE_W, .02);
                if (!q.vis || i == ARTE_L2 || i == ARTE_L2_ON || i == ARTE_L3) continue;
                in_place(q, i, x0, y0, w / ARTE_W, __LINE__);
                if (i != ARTE_SOMBRA)
                    CHECK(q.x >= 40 && q.x + q.w <= 1880 && q.y >= 30 && q.y + q.h <= 1050);
            }
            char label[40];
            snprintf(label, sizeof label, "%s-%c", names[p], "PMG"[s]);
            falso::dump(out, label);
        }
    CHECK(falso::g_loads == loads);
    g_pad = {};

    /* see-through */
    settings(cfg(1, OV_BL, 2, 50, stamp++)); run(40);
    NEAR(pic(ARTE_CORPO).op, .5, .005);
    falso::dump(out, "metade");
    settings(cfg(1, OV_BL, 2, 3, stamp++)); run(10);
    NEAR(pic(ARTE_CORPO).op, .2, .005);

    /* off, and on again */
    settings(cfg(0, OV_BR, 1, 100, stamp++)); run(30);
    CHECK(stat().state == OV_ST_HIDDEN);
    for (int i = 0; i < all; ++i) CHECK(!pic(i).vis);
    settings(cfg(1, OV_BR, 1, 100, stamp++)); run(30);
    CHECK(stat().state == OV_ST_SHOWN);

    /* the overlay program died: it goes away by itself, and comes back with it */
    g_send_cfg = false;
    run(300);
    CHECK(stat().state == OV_ST_SHOWN);
    run(120);
    CHECK(stat().state == OV_ST_HIDDEN);
    g_send_cfg = true;
    run(60);
    CHECK(stat().state == OV_ST_SHOWN);

    /* wrong messages change nothing */
    unsigned char junk[64];
    for (int i = 0; i < 20000; ++i) {
        for (unsigned char& c : junk) c = (unsigned char)rand();
        if (i & 1) memcpy(junk, &(const uint32_t&)(i & 2 ? OV_PAD_MAGIC : OV_CFG_MAGIC), 4);
        int n = rand() % 65;
        if (i & 1 && (n == (int)sizeof(PadMsg) || n == (int)sizeof(CfgMsg))) n = 5;
        desenho::heard(junk, n);
    }
    run(5);
    CHECK(stat().state == OV_ST_SHOWN);

    /* the game closes: everything is let go; another one opens: everything comes back */
    falso::close_game_softly();
    run(1);
    CHECK(stat().state == OV_ST_NOGAME);
    CHECK(falso::handles_open() == 0);
    run(100);
    falso::open_game(1920, 1080);
    run(60);
    CHECK(stat().state == OV_ST_SHOWN);
    CHECK(falso::pictures() == all);

    /* A new root in the same scene, including a change halfway through building. */
    falso::replace_game_root(3840, 2160);
    run(3);
    CHECK(stat().state == OV_ST_LOADING && falso::pictures() == 12);
    falso::replace_game_root(1920, 1080);
    run(60);
    CHECK(stat().state == OV_ST_SHOWN && pic(ARTE_CORPO).vis);
    CHECK(falso::pictures() == all && falso::handles_open() == all + 1);
    CHECK(falso::g_wrong == 0);

    /* from one game straight into another, with another screen size */
    falso::close_game_softly();
    falso::open_game(3840, 2160);
    run(60);
    CHECK(stat().state == OV_ST_SHOWN);
    CHECK(falso::pictures() == all);
    CHECK(falso::handles_open() == all + 1);
    CHECK(stat().width == 3840);
    in_place(pic(ARTE_CORPO), ARTE_CORPO, 3840 - 728 - 88, 2160 - 546 - 64, .7f, __LINE__);  /* the same part of the screen */
    /* Some UI versions report zero size during layout. Don't inherit 4K bounds
       and keep the same widgets when the real dimensions arrive. */
    falso::replace_game_root(0, 0);
    run(60);
    CHECK(stat().width == 1920 && stat().height == 1080 && pic(ARTE_CORPO).vis);
    const int loads_before_resize = falso::g_loads;
    falso::resize_game_root(1280, 720);
    run(60);
    CHECK(stat().width == 1280 && stat().height == 720 && pic(ARTE_CORPO).vis);
    CHECK(falso::g_loads == loads_before_resize);
    in_place(pic(ARTE_CORPO), ARTE_CORPO, (1920 - 364 - 44) * 2.f/3, (1080 - 273 - 32) * 2.f/3,
             .35f * 2.f/3, __LINE__);
    falso::close_game_softly();
    falso::open_game(1920, 1080);
    run(60);

    /* the interface refuses the pictures: a try now and then, not on every drawing */
    falso::close_game_softly();
    run(2);
    falso::g_fail_append = true;
    falso::open_game(1920, 1080);
    const int before = falso::g_loads;
    run(900);
    CHECK(falso::g_loads - before < 60);
    CHECK(falso::handles_open() == 1);
    falso::g_fail_append = false;
    run(400);
    CHECK(stat().state == OV_ST_SHOWN);

    /* A rejected picture on the loading screen must not delay a fresh root. */
    falso::g_fail_append = true;
    falso::replace_game_root(1920, 1080);
    run(4);
    CHECK(stat().state == OV_ST_LOADING && falso::pictures() == 0);
    falso::g_fail_append = false;
    falso::replace_game_root(1920, 1080);
    run(60);
    CHECK(stat().state == OV_ST_SHOWN && pic(ARTE_CORPO).vis && falso::pictures() == all);

    /* the PS5's controller: lost, shared, another user */
    g_pad.fails = true;
    run(40);
    CHECK(g_pad.closed == 1);
    g_pad.fails = false; g_pad.open = false; g_pad.shared = true;
    run(40);
    g_pad.buttons = OB_TRIANGLE;
    run(2);
    CHECK(stat().source == Chooser::kSystem && pic(ARTE_KEY + 5).vis);
    g_pad.buttons = 0;
    g_pad.user = 0x10000002;
    run(200);
    /* Ate a v2 isto era "== 2": o teste exigia que o overlay fechasse o controle 9, que e o que a
       propria interface abriu (scePadGetHandle). Era o defeito. Agora ele so fecha o que abriu. */
    CHECK(g_pad.closed == 1 && falso::g_closed_theirs == 0);
    g_pad.connected = 0; g_pad.lx = 0;
    run(10);
    NEAR(pic(ARTE_L3).x, 1920 - 364 - 44 + k_arte[ARTE_L3].x * k, .1);
    g_pad = {};

    /* a long stretch of everything at random */
    for (int i = 0; i < 200000; ++i) {
        const int r = rand();
        if (r % 7 == 0) {
            PadMsg q = pad(rand() % 5);
            q.on = rand() % 9 != 0; q.buttons = (uint32_t)rand() & 0x11ffff; q.touch = (uint8_t)(rand() & 3);
            q.lx = (uint8_t)rand(); q.ly = (uint8_t)rand(); q.rx = (uint8_t)rand(); q.ry = (uint8_t)rand();
            q.l2 = (uint8_t)rand(); q.r2 = (uint8_t)rand(); q.x[0] = (uint16_t)(rand() % 1920); q.y[1] = (uint16_t)(rand() % 1080);
            send(q);
        }
        if (r % 211 == 0) settings(cfg(rand() % 4 != 0, rand() % 10, rand() % 4, rand() % 256, (unsigned)rand()));
        if (r % 3001 == 0) falso::close_game_softly();
        if (r % 1009 == 0 && stat().state == OV_ST_NOGAME) falso::open_game(1920, 1080);
        if (r % 5 == 0) { g_pad.buttons = (uint32_t)rand() * 2u; g_pad.lx = (uint8_t)rand(); g_pad.fails = rand() % 50 == 0; }
        run(1, 1 + rand() % 40);
    }
    CHECK(falso::handles_open() <= all + 1);
    CHECK(falso::g_wrong == 0);
    fclose(out);
    printf("desenho: %d ok, %d failed (%d calls to the interface, %d wrong)\n", g_ok, g_bad, falso::g_calls, falso::g_wrong);
    return g_bad != 0;
}
