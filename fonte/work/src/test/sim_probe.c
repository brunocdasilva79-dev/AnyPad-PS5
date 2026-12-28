/* how often the DualSense can be turned off and on again: any inject.c (-DINJECT) in the model of sim_ds.h */
#ifndef INJECT
#define INJECT "../inject.c"
#endif
#include INJECT
#include "sim_ds.h"

static long w_msg_us = 200;
static int g_pad = 1;                   /* AnyPad's pad: 1 a DS4, 2 another kind, 0 none */

int main(int argc, char **argv)
{
    int n = 400, i, ok, cut, stuck, lost;
    long gap;
    if (argc > 1) sscanf(argv[1], "%d", &n);
    if (argc > 2) sscanf(argv[2], "%ld", &w_msg_us);
    if (argc > 3) sscanf(argv[3], "%ld", &w_close[1]);
    if (argc > 4) sscanf(argv[4], "%ld", &w_answer[1]);
    if (argc > 5) sscanf(argv[5], "%d", &g_pad);
    if (w_close[0] > w_close[1]) w_close[0] = w_close[1];
    if (w_answer[0] > w_answer[1]) w_answer[0] = w_answer[1];

    g_msgbuf_err = 0;
    g_msgbuf_us = w_msg_us;
    for (int mode = 0; mode < 4; mode++) {              /* menu; no menu line; no line at all; log not readable */
        ok = cut = stuck = lost = 0; gap = 0;
        for (i = 0; i < n; i++) {
            g_msgbuf_err = mode == 3 ? 1 : 0;
            w_mute = mode == 2;
            sim_start((uint32_t)i + 1, g_pad, 1);
            w_taken_ds = 0; w_gap_max = 0; w_gap_t = g_us;
            ps_turn_off(mode == 0);
            anypad(4000);
            if (w_taken_ds) lost++;
            if (ps_st == PS_IDLE && ds_st == DS_OFF) { if (w_cut) cut++; else ok++; } else stuck++;
            anypad(30000);
            gap += w_gap_max;
        }
        printf("turned off (%s): %d%% normal, %d%% closed by AnyPad, %d%% half-way for ever; answer lost %d%%; the DS4 stopped %ld ms\n",
               mode == 0 ? "PS5 menu" : mode == 1 ? "no menu line" : mode == 2 ? "PS5 says nothing" : "log not readable",
               ok * 100 / n, cut * 100 / n, stuck * 100 / n, lost * 100 / n, gap / n / 1000);
    }
    g_msgbuf_err = w_mute = 0;
    for (int mode = 0; mode < 2; mode++) {              /* USB counters readable; not */
        int in[4] = { 0 }, press = 0, conn = 0; long tt = 0; gap = 0;
        w_nostats = mode;
        for (i = 0; i < n; i++) {
            long t0;
            int p = 0;
            sim_start((uint32_t)i + 1, g_pad, 1);
            ps_turn_off(1);                              /* off first, so the PS5 is ready for it */
            anypad(6000);
            if (ps_st != PS_IDLE || ds_st != DS_OFF) {   /* only the other half is measured here: made clean by hand */
                if (g_ds_handle) { w_link[g_ds_handle] = 0; g_ds_handle = 0; }
                ds_st = DS_OFF; ps_st = PS_IDLE;
            }
            anypad(60000);
            w_gap_max = 0; w_gap_t = g_us; w_added = 0;
            t0 = g_us;
            while (!w_added && g_us - t0 < 120000000L) {
                if (ds_st == DS_OFF) { anypad(p ? 3000 : 1); ds_press(); p++; }
                anypad(250);
            }
            if (w_added) { conn++; tt += g_us - t0; press += p; if (p <= 3) in[p]++; }
            anypad(45000);
            gap += w_gap_max;
        }
        printf("turned on (USB counter %s): %d%% connect (first press %d%%, second %d%%, third %d%%), %ld ms and %d.%02d presses on average; the DS4 stopped %ld ms\n",
               mode ? "missing" : "there", conn * 100 / n, in[1] * 100 / n, in[2] * 100 / n, in[3] * 100 / n,
               conn ? tt / conn / 1000 : 0, conn ? press / conn : 0, conn ? press * 100 / conn % 100 : 0, gap / n / 1000);
    }
    w_nostats = 0;
    return 0;
}
