/* 1.0.3 host tests: how fast a report goes out, the wait for the chip, the PS5 that no longer
 * reads its data, and the end of the program. inject.c is included so its static parts can be
 * reached; built with test/shim.c only. The whole program: run_all.c. */
#include "../inject.c"

__attribute__((visibility("default"))) int printf(const char *, ...);
extern long g_us, g_now;
extern int g_nvp, g_nrm, g_nusleep, g_nflush, g_nwebpoll, g_nreap, g_nopclose, g_nhclose, g_nnotify, g_nioctl, g_nopcmd, g_nsys;
extern int g_ioctl_ix[256];
extern unsigned long g_ioctl_req[256];
extern unsigned g_opcmd[64], g_usleep_last;
extern unsigned char g_vp_st[0x30], g_host_mem[0x8000];
extern char g_last_log[512], g_notify[512];
extern uint8_t g_acl[64];
extern int g_acl_len;
extern long (*g_sys_hook)(long, long, long, long, long, long);
extern int (*g_reap_hook)(void *);
extern void (*g_hclose_hook)(void *);
extern void (*g_sig[32])(int);
extern int g_msgbuf_err;

static int g_fail, g_checks;
#define CHECK(c) do { g_checks++; if (!(c)) { printf("  FAIL %s:%d  %s\n", __FILE__, __LINE__, #c); g_fail++; } } while (0)
static int logged(const char *s) { return got_strstr(g_last_log, s) != 0; }

static pad_state g_ps;
static void at(long us) { g_us = us; g_now = us / 1000; }
/* a report at `us`; 1: it went at once */
static int rep(long us, int x) { int n = g_nvp; at(us); g_ps.lx = (uint8_t)x; fx_on_state(0, 0, &g_ps); return g_nvp > n; }

/* n reports, `period` us apart, each up to `jitter` late, the pump looking every 50 us:
 * how many went at once, how many never, the longest wait */
static void run(int n, long period, int jitter, int *once, int *never, long *longest)
{
    static unsigned rnd = 1;
    long t0 = g_us + 1000, t, came = 0, d;
    int i, before;

    *once = *never = 0; *longest = 0;
    for (i = 0; i < n; i++) {
        rnd = rnd * 1103515245u + 12345u;
        t = t0 + i * period + (jitter ? (int)(rnd >> 8) % jitter : 0);
        while (g_us + 50 < t) {
            before = g_nvp;
            at(g_us + 50);
            out_flush(g_us);
            if (g_nvp > before) { d = g_us - came; if (d > *longest) *longest = d; came = 0; }
        }
        if (came) ++*never;
        came = t;
        if (rep(t, i & 127)) { ++*once; came = 0; }
    }
}

static void sending_rules(void)
{
    int once, never;
    long most;

    got_remove(SEND_FILE); g_send_known = 0;            /* 4 ms, the default */
    at(100000000);
    run(400, 5200, 2500, &once, &never, &most);         /* the user's pad: 192 a second, late by up to 2.5 ms */
    run(4000, 5200, 2500, &once, &never, &most);
    CHECK(once == 4000 && never == 0);                  /* nothing ever waits (1.0.2: half of them) */
    run(400, 4000, 1000, &once, &never, &most);
    run(4000, 4000, 1000, &once, &never, &most);        /* 250 a second, exactly the limit */
    CHECK(once >= 3990 && never <= 10);
    run(4000, 3980, 1000, &once, &never, &most);        /* a little faster: 1 in 200 is left out, none waits */
    CHECK(once >= 3960 && never >= 10 && never <= 40);
    run(400, 1000, 0, &once, &never, &most);
    g_nvp = 0;
    run(4000, 1000, 0, &once, &never, &most);           /* 1000 a second: one every 4 ms, never more */
    CHECK(g_nvp >= 990 && g_nvp <= 1010 && most <= 1000);
    /* after a rest at most two go together, then the distance holds again */
    run(800, 5200, 0, &once, &never, &most);
    at(g_us + 500000); g_nvp = 0;
    for (once = 0; once < 8; once++) rep(g_us + 100, once);
    CHECK(g_nvp == 2);
    /* the last state of all is never lost, also one that was to be left out */
    run(1200, 3980, 0, &once, &never, &most);
    for (once = 0; once < 400 && rep(g_us + 3980, 1); once++) ;
    CHECK(once < 400 && g_out[0].has);
    rep(g_us + 100, 77);
    for (once = 0; once < 60; once++) { at(g_us + 100); out_flush(g_us); }
    CHECK(!g_out[0].has && g_vp_st[4] == 77);
    /* a button is never held */
    g_ps.buttons = PAD_CROSS; CHECK(rep(g_us + 1, 77)); g_ps.buttons = 0; CHECK(rep(g_us + 1, 77));
}

/* ---- the wait ---- */
static int g_mode, g_fd = 7;            /* what select() does: 1 a transfer ended, 0 time over, 2 both, <0 an errno */
static long g_sel_us;
static long sys(long n, long a, long b, long c, long d, long e)
{
    uint64_t *rd = (uint64_t *)b, *wr = (uint64_t *)c, bit = 1ull << (g_fd & 63);
    int i = g_fd >> 6;

    if (n != 93) return 0;
    CHECK(a == g_fd + 1 && d == 0 && rd[i] == bit && wr[i] == bit && !rd[!i] && !wr[!i] && ((long *)e)[0] == 0);
    g_sel_us = ((long *)e)[1];
    if (g_mode < 0) return -g_mode;
    rd[i] = wr[i] = 0;
    at(g_us + (g_mode ? 100 : g_sel_us));
    if (g_mode) wr[i] = bit;
    if (g_mode == 2) rd[i] = bit;
    return g_mode;
}
static void sel_reset(int mode)
{
    g_sel = g_sel_idle = g_sel_miss = g_sel_last = 0;
    g_mode = mode; g_sys_hook = sys; g_fd = 7; *(int *)fx6_g_ctx = 7; g_nusleep = 0; g_last_log[0] = 0;
    rep(g_us + 10000, 1);
}

static void waiting(void)
{
    int i;

    /* it works: short waits at first, long ones once it showed */
    sel_reset(1);
    for (i = 0; i < 19; i++) { fx_pump_sleep(); CHECK(g_sel_us == PUMP_FAST_US); arrived(); }
    CHECK(g_sel == 19 && !logged("ends the wait"));
    fx_pump_sleep(); arrived();
    CHECK(g_sel == SEL_PROVEN && logged("usb: 1.0.3 the chip's signal ends the wait"));
    fx_pump_sleep(); CHECK(g_sel_us == PUMP_SLOW_US); arrived();
    g_mode = 0; for (i = 0; i < 5000; i++) fx_pump_sleep();         /* nothing comes for 5 s */
    CHECK(g_sel == SEL_PROVEN && g_nusleep == 0);
    rep(g_us + 100, 1);
    /* a held state is sent in time */
    g_prec[0].hz = 1000; rep(g_us + 10, 2); rep(g_us + 10, 3); CHECK(g_out[0].has);
    fx_pump_sleep(); CHECK(g_sel_us > 0 && g_sel_us <= PUMP_SLOW_US);
    for (i = 0; i < 8; i++) fx_pump_sleep();
    CHECK(!g_out[0].has);
    g_prec[0].hz = 0;
    /* descriptors up to 127, both words of the set */
    sel_reset(1); g_fd = 100; *(int *)fx6_g_ctx = 100; fx_pump_sleep(); CHECK(g_nusleep == 0);
    sel_reset(1); *(int *)fx6_g_ctx = 128; fx_pump_sleep(); CHECK(g_nusleep == 1);
    sel_reset(1); *(int *)fx6_g_ctx = -1; fx_pump_sleep(); CHECK(g_nusleep == 1);
    /* refused: EPERM looks like "one is ready", ENOENT like two */
    sel_reset(-1); fx_pump_sleep(); CHECK(g_sel == -1 && g_nusleep == 1 && g_usleep_last == PUMP_FAST_US && logged("errno, 1"));
    sel_reset(-78); fx_pump_sleep(); fx_pump_sleep(); CHECK(g_sel == -1 && g_nusleep == 2);
    sel_reset(-4); fx_pump_sleep(); CHECK(g_sel == 0 && g_nusleep == 0);          /* EINTR: AnyPad is told to stop */
    /* always on: 200 times for nothing */
    sel_reset(2); for (i = 0; i < 200; i++) fx_pump_sleep(); CHECK(g_sel == 0);
    fx_pump_sleep(); CHECK(g_sel == -1 && logged("always on")); fx_pump_sleep(); CHECK(g_nusleep >= 1);
    /* the signal never comes, though something was read after each wait */
    sel_reset(0); for (i = 0; i < SEL_BAD; i++) { fx_pump_sleep(); arrived(); } CHECK(g_sel == 0);
    fx_pump_sleep(); arrived(); CHECK(g_sel == -1 && logged("missed"));
    /* what came while the loop was away does not count against it */
    sel_reset(0);
    for (i = 0; i < 200; i++) { fx_pump_sleep(); fx_pump(0, 1); arrived(); }
    CHECK(g_sel == 0 && g_sel_miss == 0);
    sel_reset(-78); fx_pump_sleep(); g_sys_hook = 0;
}

static void slow_work(void)
{
    int n;

    /* the page: right after a report, or 10 ms after the last time, or when no pad sends */
    rep(g_us + 100000, 1);
    n = g_nwebpoll; at(g_us + 100); fx_web_poll(0); CHECK(g_nwebpoll == n + 1);
    at(g_us + 2000); fx_web_poll(0); CHECK(g_nwebpoll == n + 1);
    at(g_us + 2000); fx_web_poll(0); CHECK(g_nwebpoll == n + 1);
    at(g_us + 6001); fx_web_poll(0); CHECK(g_nwebpoll == n + 2);
    rep(g_us + 1, 1); fx_web_poll(0); CHECK(g_nwebpoll == n + 3);
    at(g_us + 40000); fx_web_poll(0); fx_web_poll(0); CHECK(g_nwebpoll == n + 5);
    /* the log: every line at once without a pad, together while one sends */
    fx6_g_log = (FILE *)1;
    n = g_nflush; fx_log_flush(fx6_g_log); fx_log_flush(fx6_g_log); CHECK(g_nflush == n + 2 && !g_log_due);
    rep(g_us + 1, 1); at(g_us + 3000);
    for (int i = 0; i < 30; i++) fx_log_flush(fx6_g_log);
    CHECK(g_nflush == n + 2 && g_log_due);
    fx_pump(0, 1); CHECK(g_nflush == n + 2);
    fx6_g_host = 0; fx_pump(g_host_mem, 1); CHECK(g_nflush == n + 2);       /* the next report is near */
    rep(g_us + 2000, 1); fx_pump(g_host_mem, 1); CHECK(g_nflush == n + 3 && !g_log_due);
    fx_log_flush(fx6_g_log); at(g_us + 5000); fx_pump(g_host_mem, 1); CHECK(g_nflush == n + 3);
    at(g_us + 16000); fx_pump(g_host_mem, 1); CHECK(g_nflush == n + 4);       /* 20 ms at most */
    fx_log_flush(fx6_g_log); fx6_g_log = 0; at(g_us + 50000); fx_pump(g_host_mem, 1); CHECK(g_nflush == n + 4);
    fx6_g_host = g_host_mem;
}

/* ---- the PS5 that no longer reads its data ---- */
static uint8_t *g_c = fx6_g_ctx;
static void chip(void)                  /* AnyPad has the shared chip, no pad, one DS4 saved */
{
    uint8_t *h = g_host_mem;

    memset(h, 0, sizeof g_host_mem); memset(g_c, 0, 0x34330);
    fx6_g_host = h; *(uint8_t **)(h + 8) = g_c; *(int *)g_c = 7;
    *(int *)(h + 0x5d8) = 1; h[0x238 + 0x18] = 0x4c; h[0x238 + 0x19] = 0x05; h[0x238 + 0x1a] = 0xcc; h[0x238 + 0x1b] = 0x09;
    reset_transport();
    g_shared = 1; g_yld = 0; g_yld_known = 1; g_ps_dead = 0; g_dw_on = -1; g_ec_state = -1;
    g_listen_end = now_ms() + 20000; g_fn_good = 1; g_fn_pick = 1;
    *(int *)(g_c + CTX_NEV) = 40; *(int *)(g_c + CTX_NACL) = 20;
    memset(g_c + CTX_BUSY, 1, 60);
    g_last_command = now_ms() - 1000;
    g_nnotify = g_nioctl = g_nopcmd = 0; g_last_log[0] = 0;
}
static void data(const char *b, int n) { uint8_t out[64]; memcpy_small(g_acl, b, (size_t)n); g_acl_len = n; fx_op_next_acl(g_c, out, 64); }
#define ASK1 "\x02\x20\x0a\x00\x06\x00\x01\x00\x0a\x01\x02\x00\x02\x00"          /* a controller's first question */
#define ASK2 "\x03\x20\x0a\x00\x06\x00\x01\x00\x0a\x02\x02\x00\x02\x00"
#define INPUT "\x01\x20\x0a\x00\x06\x00\x4d\x00\xa1\x31\x02\x00\x02\x00"         /* a DualSense plays */
static void reads_back(void)            /* a window ends: AnyPad's data reads begin again */
{
    memset(g_c + CTX_BUSY, 0, 62);
    give_back(g_c, CTX_NACL, 20, N_EVENT_RD, ACL_RD_LEN);
}

static void ps5_stopped(void)
{
    int i;

    /* the user's second run of 1.0.2 (4048090): a window ends, two controllers' first packets are there */
    chip(); reads_back(); at(g_us + 1000);
    data(ASK1, 14); CHECK(!g_ps_dead && g_guard == GUARD_FULL);              /* one alone opens a window, as before */
    data(ASK2, 14);
    CHECK(g_ps_dead && got_strstr(g_notify, "Reinicie o PS5") && logged("has to be restarted"));
    shared_tick(g_host_mem, g_c, now_ms(), g_us);                             /* that window ends at once */
    CHECK(!g_guard && *(int *)(g_c + CTX_NACL) == 20 && *(int *)(g_c + CTX_NEV) == 40);
    i = g_nnotify; g_acl_t = now_ms(); g_acl_n = 0; data(ASK1, 14); data(ASK2, 14); CHECK(g_nnotify == i && !g_guard);   /* said once, no window */
    CHECK(!window_open(WINDOW_REQUEST) && !window_open(WINDOW_EVENTS) && !window_open(WINDOW_MENU) && !g_guard);
    yield_start(g_host_mem, 0x17, GUARD_OFF); CHECK(!g_y_until);
    at(g_us + 60000000L); CHECK(desired_guard(g_host_mem, 0, now_ms(), g_us) == GUARD_OFF);      /* it keeps listening */
    CHECK(window_open(WINDOW_PAGE) == 1 && g_guard == GUARD_FULL);            /* the button on the page still works */
    controller_added(0xc0300, now_ms()); CHECK(!g_ps_dead);                   /* it was alive after all */
    chip(); at(g_us + 60000000L); CHECK(desired_guard(g_host_mem, 0, now_ms(), g_us) == GUARD_IDLE);

    /* 1.0.0 (307909): a window ends in the middle of a DualSense's connection: one packet */
    chip(); reads_back(); data(ASK2, 14); at(g_us + 20000); data(ASK1, 14); data(ASK2, 14); CHECK(!g_ps_dead);
    /* a DualSense plays while the reads begin */
    chip(); reads_back(); data(INPUT, 14); data(ASK1, 14); data(ASK2, 14); CHECK(!g_ps_dead);
    /* later than 5 ms: nothing was waiting */
    chip(); reads_back(); at(g_us + 6000); data(ASK1, 14); data(ASK2, 14); CHECK(!g_ps_dead);

    /* at the start: what fix6 counted before Bluetooth was ready (4012875) */
    chip(); g_fn_good = 0; *(int *)(g_c + CTX_FIRST) = 40; *(int *)(g_c + CTX_ACL_IN) = 3; memcpy_small(g_c + CTX_FIRST_B, ASK1, 14);
    sys_tick(g_host_mem, g_us); CHECK(g_ps_dead && g_nnotify == 1);
    chip(); g_fn_good = 0; *(int *)(g_c + CTX_FIRST) = 0; *(int *)(g_c + CTX_ACL_IN) = 0;       /* every healthy start */
    sys_tick(g_host_mem, g_us); CHECK(!g_ps_dead);
    chip(); g_fn_good = 0; *(int *)(g_c + CTX_FIRST) = 40; *(int *)(g_c + CTX_ACL_IN) = 3570; memcpy_small(g_c + CTX_FIRST_B, INPUT, 14);
    sys_tick(g_host_mem, g_us); CHECK(!g_ps_dead);                            /* fix23 (2471014): a DualSense was playing */
    fx_pick_fn((uint8_t [2 * HF_SIZE]){ 0 }, 2); CHECK(g_acl_t == 0);
}

/* ---- the end ---- */
static int g_after;                     /* reaps until the chip has let go */
static int reap(void *c) { if (g_after-- == 0) memset((uint8_t *)c + CTX_BUSY, 0, 62); return 1; }
static int g_in_close;
static void closing(void *h)            /* fix6's host_close: events of the PS5's come in the meantime */
{
    (void)h;
    g_in_close = window_open(WINDOW_REQUEST) || window_open(WINDOW_PAGE);
    yield_start(g_host_mem, 0x17, GUARD_OFF);
    g_in_close |= g_y_until != 0;
}

static void the_end(void)
{
    int i;

    /* the reads: the data first, all in one go, then the wait, one command, then the device is closed */
    chip(); g_reap_hook = reap; g_after = 2; g_nreap = g_nopclose = 0;
    fx_op_close(g_c);
    CHECK(g_nioctl == 60 && g_ioctl_ix[0] == 40 && g_ioctl_ix[19] == 59 && g_ioctl_ix[20] == 0 && g_ioctl_ix[59] == 39);
    for (i = 0; i < 60; i++) if (g_ioctl_req[i] != FS_STOP) break;
    CHECK(i == 60 && g_nreap == 3 && g_nopcmd == 1 && g_opcmd[0] == 0x1009 && g_nopclose == 1 && logged(", 0 of AnyPad's reads left"));
    CHECK(*(int *)(g_c + CTX_NEV) == 0 && *(int *)(g_c + CTX_NACL) == 0);
    /* a chip that does not let go: 150 ms, no more */
    chip(); g_after = 1000; g_nreap = g_nopclose = 0; fx_op_close(g_c); CHECK(g_nreap == 30 && g_nopclose == 1 && logged(", 60 of"));
    /* a lost chip, one that was never open: only fix6's close */
    chip(); *(int *)(g_c + CTX_DEAD) = 1; g_nopclose = 0; fx_op_close(g_c); CHECK(!g_nioctl && !g_nopcmd && g_nopclose == 1);
    chip(); *(int *)g_c = -1; g_nopclose = 0; fx_op_close(g_c); CHECK(!g_nioctl && !g_nopcmd && g_nopclose == 1);
    /* Bluetooth never came up: no command to a chip that does not answer */
    chip(); g_fn_good = 0; g_after = 0; fx_op_close(g_c); CHECK(!g_nopcmd);
    g_reap_hook = 0;
    /* main's end */
    chip(); g_nhclose = g_nrm = 0; g_hclose_hook = closing;
    fx_close(g_host_mem);
    CHECK(g_nhclose == 1 && !g_in_close && fx6_g_host == 0 && g_nrm == PREC_SLOTS);
    fx_close(0); CHECK(g_nhclose == 2);
    g_hclose_hook = 0; g_yld = 0; fx6_g_host = g_host_mem;
    /* the crash handler is there for the signals of a crash, and for no other */
    CHECK(g_sig[11] == fx_crash && g_sig[10] == fx_crash && g_sig[8] == fx_crash && g_sig[4] == fx_crash && g_sig[6] == fx_crash && g_sig[12] == fx_crash);
    CHECK(!g_sig[2] && !g_sig[5] && !g_sig[9] && !g_sig[15]);
}

int main(void)
{
    static const char *const f[] = { TP_FILE, SEND_FILE, ST_FILE, DZ_FILE, YIELD_FILE, LANG_FILE, BTL_FILE, FUNC_FILE };
    for (size_t i = 0; i < sizeof f / sizeof *f; i++) got_remove(f[i]);
    g_ps.lx = g_ps.ly = g_ps.rx = g_ps.ry = 128;
    *(int *)fx6_g_ctx = -1;
    sending_rules();
    waiting();
    slow_work();
    ps5_stopped();
    the_end();
    printf("test_103: %d checks, %d failed\n", g_checks, g_fail);
    return g_fail ? 1 : 0;
}
