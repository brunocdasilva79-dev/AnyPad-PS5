/* v2 host tests: AnyPad's side of the controller on the screen. What each pad says to the
 * drawing and when, the program handed to the payload loader, the settings of the page, the
 * goodbye. inject.c is included so its static parts can be reached; built with test/shim.c only.
 * The overlay itself has its own tests (overlay/test). */
#include "../inject.c"
#undef OV_PAD_MAGIC
#undef OV_BYE_MAGIC
#undef OV_STAY_MAGIC
#undef OV_DRAW_PORT
#undef OV_CTL_PORT
#include "../../../overlay/src/formato.h"

__attribute__((visibility("default"))) int printf(const char *, ...);
__attribute__((visibility("default"))) extern FILE *stdout;
__attribute__((visibility("default"))) int setvbuf(FILE *, char *, int, size_t);
extern long g_us, g_now;
extern char g_last_log[512], g_resp_body[16384];
extern int g_resp_status;
extern long g_resp_len;
extern struct { int port, len; unsigned char b[64]; } g_dg[4096];
extern int g_ndg, g_nsend, g_send_flags, g_tcp_port, g_nwebpoll, g_nsys, g_inprogress, g_kopen[];
extern char *g_tcp;
extern size_t g_tcp_len, g_tcp_room;
extern int (*g_send_hook)(int, size_t);
extern long (*g_sys_hook)(long, long, long, long, long, long);
void k_reset(void), k_listen(int), k_hold(int, int);

static int g_fail, g_checks;
#define CHECK(c) do { g_checks++; if (!(c)) { printf("  FAIL %s:%d  %s\n", __FILE__, __LINE__, #c); g_fail++; } } while (0)
static int same(const void *a, const void *b, size_t n) { const char *p = a, *q = b; while (n && *p == *q) p++, q++, n--; return !n; }
static int is(const char *s) { return got_strcmp(g_resp_body, s) == 0; }
static int logged(const char *s) { return got_strstr(g_last_log, s) != 0; }

static pad_state g_ps;
static void at(long us) { g_us = us; g_now = us / 1000; }
static void rep(int slot, long us) { at(us); fx_on_state(0, slot, &g_ps); }
/* the loop between two reports: a look every 250 us */
static void idle(long us) { long end = g_us + us; while (g_us < end) { at(g_us + 250); out_flush(g_us); fx_web_poll(0); } }
static const PadMsg *dg(int i) { return (const PadMsg *)g_dg[i].b; }

static int g_shut;
static long sys(long n, long a, long b, long c, long d, long e)
{
    (void)a; (void)c; (void)d; (void)e;
    if (n == 134) { CHECK(b == 1); g_shut++; return 0; }
    return 78;
}

static void web(const char *method, const char *path)
{
    static char frame[0x200];
    int i;

    for (i = 0; i < 0x200; i++) frame[i] = 0;
    snprintf(frame + 0x200 - 0x1d0, 0x180, "%s", path);
    snprintf(frame + 0x200 - 0x48, 8, "%s", method);
    fx_route(0, 404, "application/json", "{}", 2, frame + 0x200);
}

static void file(const char *name, const char *text)
{
    FILE *f = fopen(name, "w");
    got_fwrite(text, 1, strlen(text), f);
    fclose(f);
}
static char g_text[256];
static const char *text(const char *name)
{
    FILE *f = fopen(name, "r");
    g_text[0] = 0;
    if (f) { if (!fgets(g_text, sizeof g_text, f)) g_text[0] = 0; fclose(f); }
    return g_text;
}

/* as if AnyPad had just started */
static void fresh(long us, const char *cfg)
{
    int i;

    k_reset();
    k_hold(39141, 0);
    at(us);
    memset(g_ov, 0, sizeof g_ov); memset(g_ov_t, 0, sizeof g_ov_t); memset(g_ov_due, 0, sizeof g_ov_due);
    for (i = 0; i < OVC_N; i++) g_ovc[i] = 0;
    g_ov_fd = g_ov_known = g_ovl = g_ovl_fd = g_ovl_try = 0;
    g_ovl_t = g_ovl_look = g_ovl_off = 0;
    g_ndg = g_nsend = g_shut = g_inprogress = 0;
    g_tcp_len = 0; g_tcp_room = 1u << 30; g_send_hook = 0;
    got_remove(OV_CFG_FILE); got_remove(OV_ST_FILE);
    if (cfg) file(OV_CFG_FILE, cfg);
    fx6_g_slot[0x54] = fx6_g_slot[0x68 + 0x54] = 0;
    memset(&g_ps, 0, sizeof g_ps);
    g_ps.lx = g_ps.ly = g_ps.rx = g_ps.ry = 128;
    g_rep_t = 0;
}

static void layout(void)
{
    ov_msg m;

    CHECK(sizeof(ov_msg) == sizeof(PadMsg));
#define AT(a, b) CHECK(offsetof(ov_msg, a) == offsetof(PadMsg, b) && sizeof m.a == sizeof ((PadMsg *)0)->b)
    AT(magic, magic); AT(slot, slot); AT(on, on); AT(touch, touch); AT(home, home); AT(buttons, buttons);
    AT(lx, lx); AT(ly, ly); AT(rx, rx); AT(ry, ry); AT(l2, l2); AT(r2, r2); AT(x, x); AT(y, y);
    CHECK(OB_CREATE == PAD_CREATE && OB_L3 == PAD_L3 && OB_R3 == PAD_R3 && OB_OPTIONS == PAD_OPTIONS && OB_UP == PAD_UP &&
          OB_RIGHT == PAD_RIGHT && OB_DOWN == PAD_DOWN && OB_LEFT == PAD_LEFT && OB_L2 == PAD_L2 && OB_R2 == PAD_R2 &&
          OB_L1 == PAD_L1 && OB_R1 == PAD_R1 && OB_TRIANGLE == PAD_TRIANGLE && OB_CIRCLE == PAD_CIRCLE &&
          OB_CROSS == PAD_CROSS && OB_SQUARE == PAD_SQUARE && OB_PS == PAD_PS && OB_TOUCH == PAD_TOUCHPAD);
    CHECK(OV_DRAW_PORT == 39140 && OV_CTL_PORT == 39141);
    CHECK(got_strcmp(OV_VERSION, "v2") == 0);
}

static void feed(void)
{
    const PadMsg *m;
    long t = 100000000;
    int i, n;

    /* off (the default): not a word, not a socket */
    fresh(t, 0);
    for (i = 0; i < 50; i++) { g_ps.lx = (uint8_t)i; rep(0, g_us + 4000); idle(1000); }
    CHECK(g_ndg == 0 && g_nsend == 0 && !g_ov_fd);

    fresh(t, "on=1 pos=7 size=1 op=100 t=5\n");
    k_hold(39141, 1);                                   /* the overlay runs already */
    idle(6000000);
    CHECK(g_ndg == 1 && g_dg[0].port == 39141 && g_dg[0].len == 4 && *(uint32_t *)g_dg[0].b == OV_STAY_MAGIC);
    CHECK(g_ovl == OVL_IDLE);
    g_ndg = 0;

    /* the first report, then a press at once, then the release at once */
    rep(0, g_us + 4000);
    CHECK(g_ndg == 1 && g_dg[0].port == 39140 && g_dg[0].len == (int)sizeof(PadMsg));
    CHECK(g_send_flags == 0x20000);
    m = dg(0);
    CHECK(m->magic == OV_PAD_MAGIC && m->slot == 0 && m->on == 1 && m->buttons == 0 && m->lx == 128 && m->ry == 128 && !m->touch && m->home == 1);
    g_ps.buttons = PAD_CROSS;
    rep(0, g_us + 1000);
    CHECK(g_ndg == 2 && dg(1)->buttons == OB_CROSS);
    g_ps.buttons = 0;
    rep(0, g_us + 1000);
    CHECK(g_ndg == 3 && dg(2)->buttons == 0);

    /* nothing changes: one message a second */
    n = g_ndg;
    for (i = 0; i < 1000; i++) { rep(0, g_us + 3000); idle(1000); }
    CHECK(g_ndg - n >= 3 && g_ndg - n <= 5);

    /* a stick that moves on every report: every 8 ms at most, and the last place is always said */
    n = g_ndg;
    for (i = 0; i < 250; i++) { g_ps.lx = (uint8_t)i; g_ps.r2 = (uint8_t)(i / 2); rep(0, g_us + 3000); idle(1000); }
    CHECK(g_ndg - n > 100 && g_ndg - n <= 127);
    idle(9000);
    CHECK(dg(g_ndg - 1)->lx == 249 && dg(g_ndg - 1)->r2 == 124);
    g_ps.lx = 10; rep(0, g_us + 100);
    g_ps.lx = 20; rep(0, g_us + 100);                   /* and then silence, as a pad that sends only changes */
    idle(19000);
    CHECK(dg(g_ndg - 1)->lx == 20);
    n = g_ndg;
    idle(500000);
    CHECK(g_ndg == n);

    /* fingers: a DualShock 4's surface is 1920 x 942, and its L3 + R3 is the game's */
    fx6_g_slot[0x68 + 0x54] = 1;
    g_ps.has_touch = 1;
    g_ps.touch[0].down = 1; g_ps.touch[0].x = 1919; g_ps.touch[0].y = 941;
    rep(1, g_us + 4000);
    m = dg(g_ndg - 1);
    CHECK(m->slot == 1 && m->home == 0 && m->touch == 1 && m->x[0] == 1919 && m->y[0] == 1078 && m->x[1] == 0);
    g_ps.touch[1].down = 1; g_ps.touch[1].x = 5; g_ps.touch[1].y = 471;
    rep(1, g_us + 9000);
    m = dg(g_ndg - 1);
    CHECK(m->touch == 3 && m->x[1] == 5 && m->y[1] == 540);
    rep(0, g_us + 9000);
    m = dg(g_ndg - 1);
    CHECK(m->slot == 0 && m->home == 1 && m->y[0] == 941);
    g_ps.touch[0].down = g_ps.touch[1].down = 0;
    rep(1, g_us + 9000);
    m = dg(g_ndg - 1);
    CHECK(!m->touch && !m->x[0] && !m->y[1]);

    /* what the PS5 gets is what is drawn: the sticks after their settings */
    g_st[0] = 20; g_st_known = 1;
    g_ps.lx = 140;
    rep(1, g_us + 9000);
    CHECK(dg(g_ndg - 1)->lx == 128);
    g_st[0] = 0;

    /* the pad leaves: said once */
    n = g_ndg;
    fx_vpad_remove(1);
    fx_vpad_remove(1);
    fx_vpad_remove(3);
    CHECK(g_ndg == n + 1 && dg(n)->slot == 1 && dg(n)->on == 0);
    idle(1500000);
    for (i = n + 1; i < g_ndg; i++) CHECK(dg(i)->slot == 0);
    CHECK(g_ndg == n + 2 || g_ndg == n + 3);

    /* AnyPad closes: one word to the program, and silence; the setting stays for the next time */
    g_ndg = 0;
    fx_close(0);
    CHECK(g_ndg == 2 && g_dg[0].port == 39141 && g_dg[0].len == 4 && *(uint32_t *)g_dg[0].b == OV_BYE_MAGIC);
    CHECK(dg(1)->slot == 0 && dg(1)->on == 0);          /* the pad that was still there */
    rep(0, g_us + 4000);
    idle(1100000);
    CHECK(g_ndg == 2);
    CHECK(got_strcmp(text(OV_CFG_FILE), "on=1 pos=7 size=1 op=100 t=5\n") == 0);
}

static int g_refuse;                    /* a port that refuses on the first send */
static int hook(int port, size_t n) { CHECK(n > 0 && n <= OV_PIECE); return port == g_refuse ? 61 : 0; }
static int g_slow;
static int hook57(int port, size_t n) { (void)port; (void)n; return g_slow-- > 0 ? 57 : 0; }
static long whole(void) { return k_ov_elf_end - k_ov_elf; }
static int arrived_whole(void) { return (long)g_tcp_len == whole() && same(g_tcp, k_ov_elf, g_tcp_len); }

static void launch(void)
{
    long t0;
    int i;

    CHECK(whole() > 300000 && k_ov_elf[0] == 0x7f && k_ov_elf[1] == 'E');
    g_sys_hook = sys;

    /* left on: 5 s after the start, a piece at a time, whole, to 9021 */
    fresh(100000000, "on=1 pos=7 size=1 op=100 t=5\n");
    k_listen(9021); k_listen(9020);
    g_send_hook = hook; g_refuse = 0;
    idle(4900000);
    CHECK(g_nsend == 0);
    idle(300000);
    CHECK(arrived_whole() && g_tcp_port == 9021 && g_shut == 1);
    CHECK(g_nsend == (whole() + OV_PIECE - 1) / OV_PIECE);
    CHECK(logged("overlay: handed to the payload loader (9021)"));
    CHECK(g_ovl == OVL_WAIT);
    k_hold(39141, 1);
    idle(500000);
    CHECK(g_ovl == OVL_IDLE && !g_ovl_fd);
    for (i = 101; i < 140; i++) CHECK(!g_kopen[i]);     /* nothing is left open */

    /* only right after a report: with a pad that plays, no piece goes while the next report is near */
    fresh(100000000, "on=1 pos=7 size=1 op=100 t=5\n");
    k_listen(9021);
    idle(4900000);
    for (i = 0; i < 400; i++) {
        long left = 4000;
        rep(0, g_us + 250);
        while ((left -= 250) > 0) {
            int n = g_nsend;
            at(g_us + 250); out_flush(g_us); fx_web_poll(0);
            if (g_nsend > n) CHECK(g_us - g_rep_t < 1500);
        }
    }
    CHECK(arrived_whole());

    /* a loader that reads slowly: every byte still arrives, once */
    fresh(100000000, "on=1 pos=7 size=1 op=100 t=5\n");
    k_listen(9021);
    g_tcp_room = 0;
    idle(4900000);
    for (i = 0; i < 3000; i++) { idle(1000); g_tcp_room += 1000; }
    CHECK(arrived_whole() && g_shut == 1);

    /* the connection takes its time (EINPROGRESS, then "not connected" for a while) */
    fresh(100000000, 0);
    k_listen(9021);
    g_inprogress = 1; g_slow = 300; g_send_hook = hook57;
    web("POST", "/api/overlay?on=1&pos=0&size=2&op=60");
    CHECK(is("{\"on\":1,\"pos\":0,\"size\":2,\"op\":60,\"run\":1,\"ov\":null}"));
    idle(2000000);
    CHECK(arrived_whole());

    /* it stops halfway for good: given up after 5 s, then the other loader from the first byte */
    fresh(100000000, 0);
    k_listen(9021); k_listen(9020);
    g_tcp_room = 100000;
    web("POST", "/api/overlay?on=1&pos=0&size=2&op=60");
    idle(4000000);
    CHECK(g_tcp_len == 100000 && g_ovl == OVL_SEND);
    g_tcp_len = 0;
    idle(1200000);
    CHECK(g_ovl == OVL_SEND && g_ovl_try == 2);
    g_tcp_room = 1u << 30;
    idle(500000);
    CHECK(arrived_whole() && g_tcp_port == 9020);

    /* 9021 refuses at once, or on the first send: 9020 */
    fresh(100000000, 0);
    k_listen(9020);
    web("POST", "/api/overlay?on=1&pos=0&size=2&op=60");
    idle(500000);
    CHECK(arrived_whole() && g_tcp_port == 9020);
    fresh(100000000, 0);
    k_listen(9021); k_listen(9020);
    g_send_hook = hook; g_refuse = 9021;
    web("POST", "/api/overlay?on=1&pos=0&size=2&op=60");
    idle(500000);
    CHECK(arrived_whole() && g_tcp_port == 9020);
    g_refuse = 0;

    /* no loader anywhere: the page is told, and turning it on again tries again */
    fresh(100000000, 0);
    web("POST", "/api/overlay?on=1&pos=0&size=2&op=60");
    idle(500000);
    CHECK(g_ovl == OVL_NONE && logged("overlay: no payload loader took it (9021: 61, 9020: 61)"));
    web("GET", "/api/overlay");
    CHECK(is("{\"on\":1,\"pos\":0,\"size\":2,\"op\":60,\"run\":4,\"ov\":null}"));
    idle(60000000);
    CHECK(g_nsend == 0);
    k_listen(9021);
    web("POST", "/api/overlay?on=1&pos=0&size=2&op=60");
    idle(500000);
    CHECK(arrived_whole());

    /* taken, but it never comes alive: the other loader, then the page is told */
    fresh(100000000, 0);
    k_listen(9021); k_listen(9020);
    web("POST", "/api/overlay?on=1&pos=0&size=2&op=60");
    idle(500000);
    CHECK(arrived_whole() && g_tcp_port == 9021);
    g_tcp_len = 0;
    t0 = g_us;
    idle(11000000);
    CHECK(arrived_whole() && g_tcp_port == 9020 && g_us > t0);
    idle(11000000);
    CHECK(g_ovl == OVL_DEAD && logged("overlay: the loader took it, but it did not start"));
    web("GET", "/api/overlay");
    CHECK(is("{\"on\":1,\"pos\":0,\"size\":2,\"op\":60,\"run\":5,\"ov\":null}"));

    /* turned off while it is on its way: it still goes whole (half a program would be worse) */
    fresh(100000000, 0);
    k_listen(9021);
    g_tcp_room = 200000;
    web("POST", "/api/overlay?on=1&pos=0&size=2&op=60");
    idle(300000);
    web("POST", "/api/overlay?on=0&pos=0&size=2&op=60");
    g_tcp_room = 1u << 30;
    idle(500000);
    CHECK(arrived_whole());
    CHECK(got_strncmp(text(OV_CFG_FILE), "on=0 pos=0 size=2 op=60 t=", 26) == 0);
    g_sys_hook = 0;
}

static void settings(void)
{
    static const char *const bad[] = { "", "on=1", "on=1&pos=8&size=1&op=100", "on=2&pos=1&size=1&op=100", "on=-1&pos=1&size=1&op=100",
        "on=1&pos=-1&size=1&op=100", "on=1&pos=1&size=3&op=100", "on=1&pos=1&size=-1&op=100", "on=1&pos=1&size=1&op=19",
        "on=1&pos=1&size=1&op=101", "on=1&pos=1&size=1&op=100x", "on=1&pos=1&size=1&op=100&t=1", "pos=1&on=1&size=1&op=100" };
    char p[96];
    unsigned i, a, b, c;

    fresh(100000000, 0);
    web("GET", "/api/overlay");
    CHECK(g_resp_status == 200 && is("{\"on\":0,\"pos\":7,\"size\":1,\"op\":100,\"run\":0,\"ov\":null}"));
    for (i = 0; i < sizeof bad / sizeof *bad; i++) {
        snprintf(p, sizeof p, "/api/overlay?%s", bad[i]);
        web("POST", p);
        CHECK(g_resp_status == 400);
    }
    CHECK(text(OV_CFG_FILE)[0] == 0 && !g_ovc[OVC_ON] && g_ovl == OVL_IDLE);
    for (a = 0; a < 8; a++) for (b = 0; b < 3; b++) for (c = 20; c <= 100; c += 40) {
        snprintf(p, sizeof p, "/api/overlay?on=0&pos=%u&size=%u&op=%u", a, b, c);
        web("POST", p);
        snprintf(p, sizeof p, "{\"on\":0,\"pos\":%u,\"size\":%u,\"op\":%u,\"run\":0,\"ov\":null}", a, b, c);
        CHECK(g_resp_status == 200 && is(p) && g_resp_len == (long)strlen(p));
        snprintf(p, sizeof p, "on=0 pos=%u size=%u op=%u t=%ld\n", a, b, c, g_now);
        CHECK(got_strcmp(text(OV_CFG_FILE), p) == 0);
    }
    /* what the program says of itself, and the program that turned itself off */
    file(OV_ST_FILE, "{\"pid\":120,\"st\":3,\"why\":0,\"src\":0}");
    k_hold(39141, 1);
    web("GET", "/api/overlay");
    CHECK(is("{\"on\":0,\"pos\":7,\"size\":2,\"op\":100,\"run\":9,\"ov\":{\"pid\":120,\"st\":3,\"why\":0,\"src\":0}}"));
    web("POST", "/api/overlay?on=1&pos=2&size=0&op=70");
    CHECK(g_ovc[OVC_ON] == 1);
    file(OV_CFG_FILE, "on=0 pos=2 size=0 op=70 t=9\n");
    file(OV_ST_FILE, "{\"pid\":120,\"st\":5,\"why\":1,\"src\":255}");
    idle(100000);
    web("GET", "/api/overlay");
    CHECK(is("{\"on\":0,\"pos\":2,\"size\":0,\"op\":70,\"run\":9,\"ov\":{\"pid\":120,\"st\":5,\"why\":1,\"src\":255}}"));
    /* files with anything in them */
    file(OV_ST_FILE, "nothing");
    file(OV_CFG_FILE, "on=1 pos=99 size=0 op=70 t=9\n");
    web("GET", "/api/overlay");
    CHECK(is("{\"on\":0,\"pos\":2,\"size\":0,\"op\":70,\"run\":9,\"ov\":null}"));
    /* near names are not this route */
    web("GET", "/api/overlays");
    CHECK(g_resp_status == 404);
    web("GET", "/api/overlay?on=1&pos=2&size=0&op=70");
    CHECK(g_resp_status == 404);
    web("PUT", "/api/overlay?on=1&pos=2&size=0&op=70");
    CHECK(g_resp_status == 404);
}

/* the routes that now share one helper answer as before */
static void routes(void)
{
    static const struct { const char *name, *arg, *key; int max; } r[] = {
        { "touchpad", "mode", "tp", 2 }, { "ds4rate", "v", "ds4", 8 }, { "send", "v", "send", FINE }, { "btlink", "v", "btlink", 2 },
        { "btyield", "v", "btyield", 1 }, { "btfunc", "v", "btfunc", 2 } };
    char p[64], q[64];
    unsigned i;
    int v;

    fresh(100000000, 0);
    for (i = 0; i < sizeof r / sizeof *r; i++) {
        for (v = r[i].max; v >= 0; v--) {
            snprintf(p, sizeof p, "/api/%s?%s=%d", r[i].name, r[i].arg, v);
            snprintf(q, sizeof q, "{\"%s\":%d}", r[i].key, v);
            web("POST", p);
            CHECK(g_resp_status == 200 && is(q));
            snprintf(p, sizeof p, "/api/%s", r[i].name);
            web("GET", p);
            CHECK(g_resp_status == 200 && is(q));
        }
        snprintf(p, sizeof p, "/api/%s?%s=%d", r[i].name, r[i].arg, r[i].max + 1);
        web("POST", p);
        CHECK(g_resp_status == 400);
        snprintf(p, sizeof p, "/api/%s?%s=", r[i].name, r[i].arg);
        web("POST", p);
        CHECK(g_resp_status == 400);
        snprintf(p, sizeof p, "/api/%s", r[i].name);
        web("POST", p);
        CHECK(g_resp_status == 404);
        snprintf(p, sizeof p, "/api/%sx", r[i].name);
        web("GET", p);
        CHECK(g_resp_status == 404);
    }
    web("POST", "/api/sticks?v=1,2,90,4,5,95");
    CHECK(g_resp_status == 200 && is("{\"st\":[1,2,90,4,5,95]}"));
    web("GET", "/api/sticks");
    CHECK(is("{\"st\":[1,2,90,4,5,95]}"));
    web("POST", "/api/sticks?v=1,2,90,4,5,95,1");
    CHECK(g_resp_status == 400);
    web("POST", "/api/sticks?v=0,0,100,0,0,100");
    web("POST", "/api/lang?v=en");
    CHECK(is("{\"lang\":\"en\"}"));
    web("GET", "/api/lang");
    CHECK(is("{\"lang\":\"en\"}"));
    web("POST", "/api/lang?v=zz");
    CHECK(g_resp_status == 400);
    web("POST", "/api/lang?v=pt");
}

extern int g_nopcmd, g_cmds[64][2], g_ncmd;
extern unsigned g_opcmd[64];
extern int g_opcmd_len[64];
extern uint8_t g_opcmd_p[64][8];
extern uint8_t g_host_mem[0x8000];
static int (*g_orig_opcmd_hook)(unsigned, const uint8_t *, int);
static uint8_t g_last_200d[25];
static int capture_200d(unsigned op, const uint8_t *p, int len)
{
    if (op == 0x200d && p && len == 25) memcpy_small(g_last_200d, p, 25);
    if (g_nopcmd < 64) {
        g_opcmd[g_nopcmd] = op;
        g_opcmd_len[g_nopcmd] = len;
        memset(g_opcmd_p[g_nopcmd], 0, 8);
        if (p && len > 0) memcpy_small(g_opcmd_p[g_nopcmd], p, (size_t)(len < 8 ? len : 8));
    }
    g_nopcmd++;
    return 1;
}

static void generic_and_ble_fixes(void)
{
    /* 1. Hat switch 0..8 (0 = neutral, 1..8 = N..NW) */
    static const uint8_t k_hat08[] = {
        0x05, 0x01, 0x09, 0x05, 0xA1, 0x01,
        0x15, 0x00, 0x25, 0x08, 0x75, 0x04, 0x95, 0x01, 0x09, 0x39, 0x81, 0x42,
        0x05, 0x09, 0x19, 0x01, 0x29, 0x04, 0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x04, 0x81, 0x02,
        0xC0,
    };
    static const uint8_t k_hat04[] = {
        0x05, 0x01, 0x09, 0x05, 0xA1, 0x01,
        0x15, 0x00, 0x25, 0x04, 0x75, 0x04, 0x95, 0x01, 0x09, 0x39, 0x81, 0x42,
        0x05, 0x09, 0x19, 0x01, 0x29, 0x04, 0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x04, 0x81, 0x02,
        0xC0,
    };
    /* 2. Dummy/noisy/centered/inverted analog triggers + digital L2/R2 buttons */
    static const uint8_t k_trig_fix[] = {
        0x05, 0x01, 0x09, 0x05, 0xA1, 0x01,
        0x15, 0x00, 0x26, 0xFF, 0x00, 0x75, 0x08, 0x95, 0x02, 0x09, 0x30, 0x09, 0x31, 0x81, 0x02,
        0x05, 0x09, 0x19, 0x01, 0x29, 0x0C, 0x25, 0x01, 0x75, 0x01, 0x95, 0x0C, 0x81, 0x02,
        0x75, 0x04, 0x95, 0x01, 0x81, 0x03,
        0x05, 0x02, 0x26, 0xFF, 0x00, 0x75, 0x08, 0x95, 0x02, 0x09, 0xC5, 0x09, 0xC4, 0x81, 0x02,
        0xC0,
    };
    static uint8_t ctx[PROFILE_CTX_MAX];
    pad_state s;
    uint8_t r[6];

    CHECK(fx_generic_setup(ctx, k_hat08, sizeof k_hat08, 0x1111, 0x2222, NULL));
    memset(&s, 0, sizeof s); r[0] = 0; CHECK(fx_generic_parse(ctx, r, 1, &s) == PARSE_OK && !(s.buttons & (PAD_UP | PAD_RIGHT | PAD_DOWN | PAD_LEFT)));
    r[0] = 1; CHECK(fx_generic_parse(ctx, r, 1, &s) == PARSE_OK && (s.buttons & PAD_UP) && !(s.buttons & PAD_RIGHT));
    r[0] = 3; CHECK(fx_generic_parse(ctx, r, 1, &s) == PARSE_OK && (s.buttons & PAD_RIGHT) && !(s.buttons & PAD_UP));
    r[0] = 8; CHECK(fx_generic_parse(ctx, r, 1, &s) == PARSE_OK && (s.buttons & (PAD_UP | PAD_LEFT)));

    CHECK(fx_generic_setup(ctx, k_hat04, sizeof k_hat04, 0x1111, 0x2223, NULL));
    memset(&s, 0, sizeof s); r[0] = 0; CHECK(fx_generic_parse(ctx, r, 1, &s) == PARSE_OK && !(s.buttons & (PAD_UP | PAD_RIGHT | PAD_DOWN | PAD_LEFT)));
    r[0] = 2; CHECK(fx_generic_parse(ctx, r, 1, &s) == PARSE_OK && (s.buttons & PAD_RIGHT));
    r[0] = 4; CHECK(fx_generic_parse(ctx, r, 1, &s) == PARSE_OK && (s.buttons & PAD_LEFT));

    /* stuck 0x80 and 0xFF dummy trigger axes */
    CHECK(fx_generic_setup(ctx, k_trig_fix, sizeof k_trig_fix, 0x1111, 0x3334, NULL));
    memset(&s, 0, sizeof s);
    r[0] = 128; r[1] = 128; r[2] = 0; r[3] = 0; r[4] = 0x80; r[5] = 0xFF;
    CHECK(fx_generic_parse(ctx, r, 6, &s) == PARSE_OK && s.l2 == 0 && s.r2 == 0 && !(s.buttons & (PAD_L2 | PAD_R2)));
    r[4] = 0x84; r[5] = 0xFD;   /* tiny jitter stays 0 */
    CHECK(fx_generic_parse(ctx, r, 6, &s) == PARSE_OK && s.l2 == 0 && s.r2 == 0);
    r[2] = 0x40; r[3] = 0x00;   /* digital button7 (L2 in dinput) works even while axis is stuck */
    CHECK(fx_generic_parse(ctx, r, 6, &s) == PARSE_OK && s.l2 == 255 && (s.buttons & PAD_L2));
    r[2] = 0x00; r[4] = 0xFF; r[5] = 0x00;  /* real travel activates scaled analog output */
    CHECK(fx_generic_parse(ctx, r, 6, &s) == PARSE_OK && s.l2 == 255 && s.r2 == 255);
    r[4] = 0x80; r[5] = 0xFF;
    CHECK(fx_generic_parse(ctx, r, 6, &s) == PARSE_OK && s.l2 == 0 && s.r2 == 0);

    /* noisy 0..5 axis does not kill digital L2/R2 */
    CHECK(fx_generic_setup(ctx, k_trig_fix, sizeof k_trig_fix, 0x1111, 0x3335, NULL));
    memset(&s, 0, sizeof s);
    r[4] = 3; r[5] = 4; r[2] = 0xC0;
    CHECK(fx_generic_parse(ctx, r, 6, &s) == PARSE_OK && s.l2 == 255 && s.r2 == 255);

    /* 3. BLE 0x200d cancels Classic Inquiry, widens 6..6 -> 6..12, and recovers from 0x0c */
    {
        extern int (*g_opcmd_hook)(unsigned, const uint8_t *, int);
        uint8_t *h = g_host_mem;
        uint8_t req200d[25];
        uint8_t ev0c[6] = { 0x0f, 4, 0x0c, 1, 0x0d, 0x20 };

        memset(h, 0, sizeof g_host_mem);
        memset(req200d, 0, sizeof req200d);
        req200d[13] = 6; req200d[15] = 6;   /* conn_interval min=6, max=6 */
        fx6_g_host = h;
        *(int *)(h + 0x7420) = 1;           /* inquiry active */
        *(long *)(h + 0x7408) = 99999;
        *(long *)(h + 0x7410) = 0;
        g_nopcmd = 0; g_le_0c = 0;
        g_orig_opcmd_hook = g_opcmd_hook;
        g_opcmd_hook = capture_200d;
        fx_op_cmd(fx6_g_ctx, 0x200d, req200d, 25);
        CHECK(g_nopcmd == 2 && g_opcmd[0] == 0x0402 && g_opcmd[1] == 0x200d);
        CHECK(*(int *)(h + 0x7420) == 0 && *(long *)(h + 0x7410) > now_ms());
        CHECK(g_last_200d[15] == 12 && g_last_200d[19] == 0x2c && g_last_200d[20] == 1);

        /* status 0x0c triggers cancel + scan-disable on the next 0x200d */
        sys_event(ev0c, sizeof ev0c);
        CHECK(g_le_0c == 1);
        g_nopcmd = 0;
        fx_op_cmd(fx6_g_ctx, 0x200d, req200d, 25);
        CHECK(g_nopcmd == 3 && g_opcmd[0] == 0x200e && g_opcmd[1] == 0x200c && g_opcmd[2] == 0x200d && g_le_0c == 0);
        g_opcmd_hook = g_orig_opcmd_hook;

        /* fx_le_poll cancels Classic Inquiry and pushes H_NEXT_INQ while BLE link is pairing */
        *(int *)(h + 0x5e0) = 1;            /* active */
        *(int *)(h + 0x5e0 + 0x11f0) = 1;   /* LE */
        *(int *)(h + 0x5e0 + 0x17d0) = 0;   /* not ready */
        *(int *)(h + 0x7420) = 1;
        *(long *)(h + 0x7410) = 0;
        g_ncmd = 0;
        fx_le_poll(h, 50000);
        CHECK(g_ncmd == 1 && g_cmds[0][0] == 0x0402 && *(int *)(h + 0x7420) == 0 && *(long *)(h + 0x7410) >= 52500);
    }

    /* 4. SCE_MBUS_EVENT_BT_UNKNOWN_DEVICE shortens automatic 30s DualSense window */
    {
        char ln[] = "<118>SCE_MBUS_EVENT_BT_UNKNOWN_DEVICE [VID:0x0][PID:0x0]\n";
        g_guard = GUARD_FULL;
        g_ds_reason = WINDOW_REQUEST;
        g_dw_dev = 0;
        g_win_t = 10000;
        g_y_until = 40000;
        at(10500000);
        dw_line(ln, strlen(ln) - 1, 0);
        CHECK(g_y_until == 10900);
        g_guard = GUARD_OFF;
        g_y_until = 0;
    }
}

int main(void)
{
    setvbuf(stdout, 0, 1 /* _IOLBF */, 4096);
    layout();
    feed();
    launch();
    settings();
    routes();
    generic_and_ble_fixes();
    printf("%d checks, %d failed\n", g_checks, g_fail);
    return g_fail != 0;
}
