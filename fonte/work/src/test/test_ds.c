/* 1.0.2: "the DualSense goes off and never comes back", played through the model in
 * sim_ds.h with the real code: AnyPad's main loop, a PS4 pad (or another one) that sends
 * 250 reports a second, the PS5's own Bluetooth reading the same endpoints, and a user
 * who turns the DualSense off and on. 1.0.1's inject.c in the same model left it half-way
 * off nine times out of ten (see sim_probe.c, which prints the figures for any inject.c).
 * inject.c is included; built with test/shim.c only. */
#include "../inject.c"
#include "sim_ds.h"

extern int g_nnotify, g_msgbuf_reads, g_kerrno;
extern char g_notify[512];

static int g_fail, g_checks;
#define CHECK(c) do { g_checks++; if (!(c)) { printf("  FAIL %s:%d  %s\n", __FILE__, __LINE__, #c); g_fail++; } } while (0)
#define ROUNDS 16

static int logged(const char *s) { return got_strstr(g_all_log, s) != NULL; }
static void log_clear(void) { g_all_len = 0; g_all_log[0] = 0; }
static long g_stopped;                  /* the longest time the pad of AnyPad's was without input, ms */

/* ---- off --------------------------------------------------------------------------- */

/* returns how many of ROUNDS end with the DualSense off and the PS5 through with it;
 * *lost: its answer went to AnyPad, which had to close the link */
static int turn_off_rounds(int pad, int menu, int mute, int *lost)
{
    int i, ok = 0;

    *lost = 0;
    g_stopped = 0;
    for (i = 0; i < ROUNDS; i++) {
        w_mute = mute;
        sim_start((uint32_t)(i + 1 + 100 * pad), pad, 1);
        w_gap_max = 0; w_gap_t = g_us;
        ps_turn_off(menu);
        anypad(6000);
        ok += ps_st == PS_IDLE && ds_st == DS_OFF && w_removed == 1;
        *lost += w_cut > 0;
        CHECK(w_cut <= 1 && w_rejects == 0);
        if (w_gap_max / 1000 > g_stopped) g_stopped = w_gap_max / 1000;
    }
    w_mute = 0;
    return ok;
}

static void turning_off(void)
{
    int lost;

    g_msgbuf_err = 0; g_msgbuf_us = 200;
    CHECK(turn_off_rounds(1, 1, 0, &lost) == ROUNDS && lost == 0);      /* from the PS5's menu */
    CHECK(g_stopped < 1700);                                            /* the PS4 pad stops 1.5 s */
    CHECK(turn_off_rounds(1, 0, 0, &lost) == ROUNDS && lost <= 1);      /* no menu line, only the order */
    CHECK(turn_off_rounds(2, 1, 0, &lost) == ROUNDS && lost == 0);      /* another kind of pad of AnyPad's */
    CHECK(turn_off_rounds(0, 1, 0, &lost) == ROUNDS && lost == 0);      /* no pad of AnyPad's */
    g_msgbuf_us = 3000;                                                 /* the log takes 3 ms to read: often too late */
    CHECK(turn_off_rounds(1, 0, 0, &lost) == ROUNDS && lost > 0);
    CHECK(g_stopped < 4000);
    g_msgbuf_us = 200;
    w_close[0] = w_close[1] = 300; w_answer[0] = w_answer[1] = 1500;    /* the answer 1.8 ms after the order */
    CHECK(turn_off_rounds(1, 0, 0, &lost) == ROUNDS && lost > 0);
    w_close[0] = 1000; w_close[1] = 8000; w_answer[0] = 3000; w_answer[1] = 15000;
    CHECK(turn_off_rounds(1, 1, 1, &lost) == ROUNDS && lost > ROUNDS / 2);     /* a PS5 that says nothing */
    g_msgbuf_err = 1;                                                   /* a log that cannot be read */
    CHECK(turn_off_rounds(1, 1, 0, &lost) == ROUNDS && lost > ROUNDS / 2);
    CHECK(turn_off_rounds(2, 1, 0, &lost) == ROUNDS && lost > ROUNDS / 2);
    g_msgbuf_err = 0;
}

/* ---- on ------------------------------------------------------------------------------ */

static int g_most;                      /* the most presses of PS one connection took */

/* the user presses PS until it is on: the presses it took (99: never; a DualSense that goes
 * dark is pressed again after 3 s, one that blinks is given a minute) */
static int press_until_on(void)
{
    long end = g_us + 60000000L;
    int p = 0;

    w_added = 0;
    while (!w_added && g_us < end) {
        if (ds_st == DS_OFF) {
            if (p == 5) return 99;
            if (p) anypad(3000);
            ds_press();
            p++;
            end = g_us + 60000000L;
        }
        anypad(500);
    }
    if (!w_added) p = 99;
    if (p > g_most) g_most = p;
    return p;
}

static int turn_on_rounds(int pad)      /* returns the presses that brought it back, all rounds */
{
    int i, all = 0;

    g_stopped = 0;
    g_most = 0;
    for (i = 0; i < ROUNDS; i++) {
        sim_start((uint32_t)(i + 1 + 100 * pad), pad, 1);
        ps_turn_off(1);
        anypad(6000);
        CHECK(ps_st == PS_IDLE && ds_st == DS_OFF);
        anypad(20000);
        w_gap_max = 0; w_gap_t = g_us;
        all += press_until_on();
        CHECK(w_added == 1 && ds_st == DS_ON);
        anypad(6000);
        CHECK(ds_st == DS_ON && g_guard != GUARD_FULL);
        if (w_gap_max / 1000 > g_stopped) g_stopped = w_gap_max / 1000;
    }
    return all;
}

static void turning_on(void)
{
    int n;

    g_nnotify = 0;
    n = turn_on_rounds(1);                                              /* the first press (1 in 140 takes two) */
    CHECK(n <= ROUNDS + 1 && g_most <= 2 && g_nnotify == n - ROUNDS);
    CHECK(g_stopped < (n == ROUNDS ? 6500 : 10000));
    w_nostats = 1;                                                      /* a kernel without the counter */
    n = turn_on_rounds(1);
    CHECK(n > ROUNDS && n <= 2 * ROUNDS && g_most == 2);                /* the second at the latest */
    CHECK(g_nnotify >= n - ROUNDS && got_strstr(g_notify, "DualSense"));  /* and the screen asks for it */
    w_nostats = 0;
    n = turn_on_rounds(2);                                              /* another kind of pad of AnyPad's */
    CHECK(n > ROUNDS && n <= 2 * ROUNDS && g_most == 2);
    CHECK(turn_on_rounds(0) <= 2 * ROUNDS && g_most <= 2);              /* no pad of AnyPad's */
}

/* off and on, again and again, in one session */
static int an_evening(int pad, uint32_t seed)       /* the presses, all twelve times */
{
    int i, all = 0;

    sim_start(seed, pad, 1);
    g_most = 0;
    for (i = 0; i < 12; i++) {
        ps_turn_off(i & 1);
        anypad(rnd(4000, 40000));
        CHECK(ps_st == PS_IDLE && ds_st == DS_OFF);
        all += press_until_on();
        anypad(rnd(5000, 60000));
        CHECK(ds_st == DS_ON && ps_st == PS_UP);
    }
    CHECK(g_most <= 2);
    return all;
}

/* the PS5's command queue is stuck (AnyPad had taken an answer): AnyPad's own command frees it */
static void stuck_queue(void)
{
    static const uint8_t two = 2;

    sim_start(7, 1, 1);
    ps_credit = 0;                                      /* its last answer never came */
    ps_cmd(0x0c1a, &two, 1);
    ps_turn_off(1);
    anypad(300);
    CHECK(ps_nq > 0 && ps_st == PS_CLOSE_LINK);         /* the channels are closed; the link's command waits */
    CHECK(window_open(WINDOW_PAGE));                    /* the page's button */
    anypad(100);
    CHECK(ps_nq == 0 && ps_st == PS_IDLE && ds_st == DS_OFF);
    /* a DS4 guard that starts does the same */
    sim_start(8, 1, 1);
    yield_end(fx6_g_ctx, "test");
    ps_credit = 0;
    ps_cmd(0x0c1a, &two, 1);
    anypad(1000);
    CHECK(g_guard == GUARD_DS4 && ps_nq == 0);
}

/* ---- nothing opens for nothing -------------------------------------------------------- */

static void quiet_play(void)
{
    unsigned n;
    int i, reads;

    /* ten minutes of play with the DualSense on, and ten without: no window, no stop */
    sim_start(3, 1, 1);
    n = g_ds_n; w_gap_max = 0; w_gap_t = g_us; reads = g_msgbuf_reads;
    anypad(600000);
    CHECK(g_ds_n == n && w_gap_max < 60000 && w_cut == 0 && w_kicks <= 1);
    reads = g_msgbuf_reads - reads;
    CHECK(reads > 600 * 100 && reads < 600 * 260);      /* the log: every 4 ms or so (200 us a look: 5 %) */
    ps_turn_off(1); anypad(10000);
    n = g_ds_n; w_gap_max = 0; w_gap_t = g_us; reads = g_msgbuf_reads;
    anypad(600000);
    CHECK(g_ds_n == n && w_gap_max < 60000 && w_cut == 0);
    CHECK(g_msgbuf_reads - reads < 600 * 5);            /* nobody to turn off: four times a second */

    /* something else on the chip's bus, a keyboard: at most three windows, then never again */
    n = g_ds_n;
    for (i = 0; i < 40; i++) { w_stats[3] += 6; anypad(100); w_stats[3] += 6; anypad(20000); }
    CHECK(g_ds_n - n == 3 && g_ec_state == -1);
    /* ...and one that never stops opens none */
    reset_transport();
    CHECK(g_ec_state == -1);                            /* off is off until AnyPad starts again */
    sim_start(4, 1, 1);
    ps_turn_off(1); anypad(1000);
    for (i = 0; i < 100; i++) { w_stats[3] += 4; anypad(100); }
    n = g_ds_n;
    for (i = 0; i < 1000; i++) { w_stats[3] += 4; anypad(100); }
    CHECK(g_ds_n == n);
}

/* AnyPad's own output (rumble) comes back as events: not a controller that calls */
static void own_output(void)
{
    static const uint8_t pkt[8] = { 0 };
    unsigned n;

    sim_start(5, 1, 1);
    ps_turn_off(1); anypad(10000);
    n = g_ds_n;
    for (int i = 0; i < 200; i++) { fx_op_acl_send(fx6_g_ctx, pkt, 8); w_stats[3]++; anypad(20); }
    CHECK(g_ds_n == n);
    w_stats[3] += 3; anypad(20);
    CHECK(g_ds_n == n + 1);
}

/* ---- the PS5's lines, word for word from the logs ----------------------------------------- */

static void one(const char *s)
{
    char l[KL_LINE];
    size_t n = strlen(s);

    memcpy_small(l, s, n);
    l[n] = '\n'; l[n + 1] = 0;
    dw_line(l, n, 0);
}
static void lines(void)
{
    unsigned n;

    sim_start(6, 1, 1);
    w_noise = 0;
    anypad(300);
    CHECK(g_ps_known && g_ps_n == 1 && g_ps_dev[0] == 0x50300);
    n = g_ds_n; log_clear();
    one("<118>sceMbusDisconnectDevice( 0x5030d )");                     /* AnyPad's own virtual pad */
    one("<118>* removeDevice:L1906 [MBUS] Receive device disconnect event.(deviceId=0x50300)");
    one("<118>[SceShellUI][Pss] sceMbusEvent has been received. (eventId=2 REMOVED, deviceId=0x50300)");
    one("<118>sceMbusDisconnectDevice(");
    one("<118>sceMbusDisconnectDevice( )");
    one("<118>[SceShellUI] I/PSM.UI : OnFocusActiveSceneChanged [Noname : ReactModalScene] -> [ReactPopupMenu : PopupModalScene]");
    one("<118>#LOGIN MGR# Receive Event : SCE_MBUS_EVENT_DEVICE_ADDED [DeviceId:0x4000000070000][type:0][subType:8][capabilityBattery:0]");
    one("<118>#LOGIN MGR# Receive Event : SCE_MBUS_EVENT_DEVICE_ADDED [DeviceId:0x5030d][type:1][subType:22][capabilityBattery:0]");
    one("<118>#LOGIN MGR# Receive Event : SCE_MBUS_EVENT_DEVICE_REMOVED [DeviceId:0x5030d][SubType:22][REASON:0]");
    CHECK(g_ds_n == n && g_guard == GUARD_DS4 && g_ps_n == 1 && !g_off_t);
    CHECK(logged("ps5: <118>* removeDevice:L1906") && !logged("OnFocusActiveSceneChanged"));
    one("<118>#LOGIN MGR# Receive Event : SCE_MBUS_EVENT_DEVICE_ADDED [DeviceId:0x70300][type:1][subType:22][capabilityBattery:1]");
    one("<118>#LOGIN MGR# Receive Event : SCE_MBUS_EVENT_DEVICE_ADDED [DeviceId:0x70300][type:1][subType:22][capabilityBattery:1]");
    CHECK(g_ps_n == 2);
    one("<118>#LOGIN MGR# Receive Event : SCE_MBUS_EVENT_DEVICE_REMOVED [DeviceId:0x50300][SubType:22][REASON:1]");
    CHECK(g_ps_n == 1 && g_ps_dev[0] == 0x70300 && g_ds_n == n);        /* it left by itself: no window */
    one("<118>#LOGIN MGR# : \\mbus_if.cpp(216) : DisconnectDevice : sceMbusDisconnectDevice( 0x70300 )");
    CHECK(g_ds_n == n + 1 && g_guard == GUARD_FULL && g_ds_reason == WINDOW_OFF && g_off_t);
    one("<118>sceMbusDisconnectDevice( 0x70300 )");
    CHECK(g_ds_n == n + 1);                                             /* the second line: the same window */
    one("<118>#LOGIN MGR# Receive Event : SCE_MBUS_EVENT_DEVICE_REMOVED [DeviceId:0x70300][SubType:22][REASON:1]");
    CHECK(g_ps_n == 0 && g_ps_known);
    CHECK(logged("bt: 1.0.2 the PS5 turns off controller 0x70300: AnyPad steps aside\n"));
    /* not more than 80 lines while a window is open, 20 a minute after it */
    log_clear();
    for (int i = 0; i < 200; i++) one("<118>[mbus:327] sceBtGetJackStatus failed");
    CHECK(g_dw_lines == 80);
    anypad(2000);
    g_dw_min = 0; log_clear();
    for (int i = 0; i < 200; i++) one("<118>[mbus:327] sceBtGetJackStatus failed");
    CHECK(g_dw_lines == 20 && g_guard == GUARD_DS4);
    w_noise = 1;
}

/* the same controller turned off twice, the PS5's words the same to the letter */
static void same_words(void)
{
    unsigned n;

    sim_start(9, 1, 1);
    w_noise = 0; anypad(300);
    n = g_ds_n;
    for (int i = 0; i < 3; i++) {
        line("<118>#LOGIN MGR# Receive Event : SCE_MBUS_EVENT_DEVICE_ADDED [DeviceId:0x50300][type:1][subType:22][capabilityBattery:1]");
        w_dev = 0x50300;
        act_run(&(act){ 0, A_LINE, 1, 0 });
        anypad(300);
        CHECK(g_ds_n == n + 1 + (unsigned)i);           /* added and off again between two looks: seen */
        anypad(3000);
    }
    /* the PS5 prints more than its buffer holds between two looks: who is on is read again */
    line("<118>#LOGIN MGR# Receive Event : SCE_MBUS_EVENT_DEVICE_ADDED [DeviceId:0x90300][type:1][subType:22][capabilityBattery:1]");
    for (int i = 0; i < 400; i++) line("<118>[SceShellCore] FMEM  100.0/ 487.3   0.0/   0.0 NPXS40039 SceVideoCore2K");
    line("<118>#LOGIN MGR# Receive Event : SCE_MBUS_EVENT_DEVICE_REMOVED [DeviceId:0x50300][SubType:22][REASON:1]");
    line("<118>#LOGIN MGR# Receive Event : SCE_MBUS_EVENT_DEVICE_ADDED [DeviceId:0x30300][type:1][subType:22][capabilityBattery:1]");
    n = g_kl_mb_lost;
    anypad(600);
    CHECK(g_ps_n >= 1 && g_ps_known && g_kl_mb_lost <= n + 1);
    w_noise = 1;
}

/* btyield = 1 (the page's "never"): AnyPad keeps its reads and looks at nothing, as before */
static void protection_off(void)
{
    unsigned n;

    sim_start(10, 1, 1);
    g_yld = 1;
    yield_end(fx6_g_ctx, "turned off");
    n = g_ds_n;
    ps_turn_off(1); anypad(3000);
    CHECK(g_ds_n == n && w_cut == 0 && *(int *)(fx6_g_ctx + CTX_NEV) == N_EVENT_RD);
    CHECK(!window_open(WINDOW_PAGE));
    g_yld = 0;
}

/* a pairing search of AnyPad's own needs the chip: no window; the link is closed after it */
static void own_search(void)
{
    sim_start(11, 1, 1);
    *(long *)(g_host_mem + 0x73f8) = now_ms() + 4000;
    anypad(100);
    CHECK(g_guard == GUARD_OFF);
    ps_turn_off(1);
    anypad(2000);
    CHECK(g_guard == GUARD_OFF && w_cut == 0);
    anypad(6000);
    CHECK(ps_st == PS_IDLE && ds_st == DS_OFF);
}

int main(void)
{
    got_remove(YIELD_FILE); got_remove(FUNC_FILE); got_remove(BTL_FILE); got_remove(TP_FILE); got_remove(ST_FILE);
    g_log_quiet = 1;
    turning_off();
    turning_on();
    CHECK(an_evening(1, 1) + an_evening(1, 2) <= 25);                   /* 24 times on: the first press, or nearly */
    an_evening(2, 2); an_evening(2, 4);
    g_msgbuf_err = 1;                                                   /* the same without the PS5's log */
    an_evening(1, 2); an_evening(2, 3);
    g_msgbuf_err = 0;
    stuck_queue();
    lines();
    same_words();
    protection_off();
    own_search();
    own_output();
    quiet_play();
    printf("test_ds: %d checks, %d failed\n", g_checks, g_fail);
    return g_fail ? 1 : 0;
}
