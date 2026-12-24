/* 1.0.2: a model of what surrounds AnyPad when a DualSense and a DS4 share the PS5's
 * Bluetooth chip, driven by the real inject.c through fx_pump: the chip (1286:2059), the
 * PS5's own Bluetooth, the DualSense, the DS4 and the user. Times are in us.
 *
 * What is taken from the user's logs:
 *  - reads of AnyPad's and of the PS5's on one endpoint are served first come, first
 *    served, and a packet AnyPad reads is gone for the PS5 (the DS4's reports: AnyPad gets
 *    188-200 of 250 a second, as 20 reads of AnyPad's against 6 of the PS5's give here);
 *  - the lines the PS5 prints before it turns a DualSense off (ff209a0d-anypad.log.1);
 *  - the packets 07 04 04 00 42 00 42 00 (the answer that closes the interrupt channel)
 *    and 02 01 04 00 01 00 40 00 (the first packet of a DualSense that connects), and
 *    that an attempt whose first packet is lost was dead 30 s later (fix25);
 *  - the chip lets the PS5 have one command under way: a reply AnyPad read leaves the
 *    PS5's next command waiting (fix23, 2501482..2531492).
 *  - a DualSense whose configuration request was taken went on by itself (fix25 2093323),
 *    one whose first packet was taken did not.
 * What is assumed: the times between steps (random, see rnd()), and that a DualSense goes
 * off when its link is closed from the PS5's side. A model, not a PS5. */
#include <stddef.h>

__attribute__((visibility("default"))) int printf(const char *, ...);
extern long g_us, g_now;
extern void (*g_pump_hook)(void *, int);
extern int (*g_opcmd_hook)(unsigned, const uint8_t *, int);
extern int (*g_xfer_hook)(int);
extern int (*g_cmd_hook)(unsigned, const void *, int);
extern int (*g_ioctl_hook)(unsigned long, void *);
extern uint8_t g_ev[300], g_acl[64];
extern int g_ev_len, g_acl_len, g_log_quiet, g_msgbuf_err, g_nvp;
extern char *g_msgbuf;
extern size_t g_msgbuf_len, g_all_len;
extern long g_msgbuf_us;
extern unsigned char g_host_mem[0x8000];
extern unsigned char g_vp_st[0x30];
extern char g_all_log[];

/* ---- chance and time ---- */
static uint32_t g_seed = 1;
static long rnd(long lo, long hi)
{
    g_seed = g_seed * 1664525u + 1013904223u;   /* the usual linear generator */
    return lo + (long)((g_seed >> 8) % (uint32_t)(hi - lo + 1));
}

enum { A_NONE, A_DS4, A_PSREAD_EV, A_PSREAD_ACL, A_REPLY, A_DISC, A_CONNREQ, A_CONNDONE, A_DS_PKT, A_PS_CLOSE,
       A_LINE, A_NOISE, A_ADDED, A_PRESS, A_DEAD, A_EVENT };
typedef struct { long t; int kind, a, b; } act;
static act g_act[256];
static int g_acts;                      /* one past the last one used */
static long w_next;                     /* no action is due before this */
static long w_now;                      /* the world's time (AnyPad's is g_us) */

static void at(long dt, int kind, int a, int b)
{
    for (int i = 0; i < 256; i++)
        if (!g_act[i].kind) {
            g_act[i] = (act){ w_now + dt, kind, a, b };
            if (i >= g_acts) g_acts = i + 1;
            if (w_now + dt < w_next) w_next = w_now + dt;
            return;
        }
    printf("  FAIL: too many actions\n");
}
static void drop(int kind) { for (int i = 0; i < 256; i++) if (g_act[i].kind == kind) g_act[i].kind = 0; }

/* ---- the PS5's log ---- */
#define KMSG 8192
static char w_msg[KMSG + 512];
static size_t w_msgn;
static void line(const char *s)
{
    size_t n = strlen(s);
    if (w_msgn + n + 1 > KMSG) {
        size_t k = w_msgn + n + 1 - KMSG;
        for (size_t i = k; i < w_msgn; i++) w_msg[i - k] = w_msg[i];
        w_msgn -= k;
    }
    memcpy_small(w_msg + w_msgn, s, n);
    w_msgn += n;
    w_msg[w_msgn++] = '\n';
    g_msgbuf = w_msg;
    g_msgbuf_len = w_msgn;
}

/* ---- the chip ---- */
typedef struct { uint8_t mine, ix; } rd;
typedef struct { int len; uint8_t b[48]; } pk;
static rd w_q[2][128];                  /* reads waiting: 0 events, 1 ACL */
static int w_qn[2];
static pk w_in[2][256];                 /* packets with no read waiting */
static int w_inn[2];
static pk w_got[2][256];                /* read by AnyPad, for its next pump */
static int w_gotix[2][256], w_gotn[2];
static uint32_t w_stats[8];             /* USB_DEVICESTATS */
static int w_nostats;                   /* the kernel does not answer it */
static int w_link[16];                  /* handle -> 1 the DS4's, 2 the DualSense's */
static int w_taken_ds, w_taken_ev;      /* the DualSense's packets and events AnyPad read */

static void ps_event(const pk *p);
static void ps_acl(const pk *p);

static void serve(int ep)
{
    while (w_inn[ep] && w_qn[ep]) {
        rd r = w_q[ep][0];
        pk p = w_in[ep][0];
        for (int i = 1; i < w_qn[ep]; i++) w_q[ep][i - 1] = w_q[ep][i];
        w_qn[ep]--;
        for (int i = 1; i < w_inn[ep]; i++) w_in[ep][i - 1] = w_in[ep][i];
        w_inn[ep]--;
        w_stats[ep ? 2 : 3]++;
        if (r.mine) {
            w_got[ep][w_gotn[ep]] = p;
            w_gotix[ep][w_gotn[ep]++] = r.ix;
            if (ep && w_link[p.b[0] & 15] == 2) w_taken_ds++;
            if (!ep) w_taken_ev++;
        } else {
            at(60, ep ? A_PSREAD_ACL : A_PSREAD_EV, 0, 0);
            if (ep) ps_acl(&p); else ps_event(&p);
        }
    }
}
static void arrive(int ep, const uint8_t *b, int n)
{
    pk *p = &w_in[ep][w_inn[ep]++];
    p->len = n;
    for (int i = 0; i < 48; i++) p->b[i] = i < n ? b[i] : 0;
    serve(ep);
}
static void event3(int code, int n, ...)
{
    uint8_t b[48] = { (uint8_t)code, (uint8_t)n };
    __builtin_va_list ap;
    __builtin_va_start(ap, n);
    for (int i = 0; i < n; i++) b[2 + i] = (uint8_t)__builtin_va_arg(ap, int);
    __builtin_va_end(ap);
    arrive(0, b, n + 2);
}

/* AnyPad's side of the USB driver */
static int sim_xfer(int ix)
{
    int ep = ix >= N_EVENT_RD;
    w_q[ep][w_qn[ep]++] = (rd){ 1, (uint8_t)ix };
    serve(ep);
    return 1;
}
static uint8_t w_cancel[64];
static int w_ncancel;
static int sim_ioctl(unsigned long rq, void *arg)
{
    if (rq == FS_STOP) {
        int ix = *(uint8_t *)arg, ep = ix >= N_EVENT_RD;
        for (int i = 0; i < w_qn[ep]; i++)
            if (w_q[ep][i].mine && w_q[ep][i].ix == ix) {
                for (; i + 1 < w_qn[ep]; i++) w_q[ep][i] = w_q[ep][i + 1];
                w_qn[ep]--;
                w_cancel[w_ncancel++ & 63] = (uint8_t)ix;
                break;
            }
        return 0;
    }
    if (rq == 0x40205505UL) {
        if (w_nostats) return -1;
        for (int i = 0; i < 8; i++) ((uint32_t *)arg)[i] = w_stats[i];
        return 0;
    }
    return 0;
}

/* ---- commands: the chip works on one at a time and answers 1 ms later ---- */
static int w_cmds_any, w_cut, w_rejects, w_kicks;
static uint8_t w_cmdp[64][8];
static int w_cmdi;
static int g_ds_handle;                 /* the DualSense's link (0: none) */
static void ds_link_down(int reason);

static int chip_cmd(int who, unsigned op, const uint8_t *p, int len)
{
    int k = w_cmdi++ & 63;
    for (int i = 0; i < 8; i++) w_cmdp[k][i] = i < len ? p[i] : 0;
    if (who) {
        w_cmds_any++;
        if (op == 0x0406) w_cut++;
        if (op == 0x040A) w_rejects++;
        if (op == 0x1405 || op == 0x1009) w_kicks++;
    }
    at(1000, A_REPLY, (int)op, k);
    return 1;
}
static int sim_opcmd(unsigned op, const uint8_t *p, int len) { return chip_cmd(1, op, p, len); }
static int sim_cmd(unsigned op, const void *p, int len) { return fx_op_cmd(fx6_g_ctx, op, p, len); }     /* fix6's send_cmd */

/* ---- the PS5's Bluetooth ---- */
enum { PS_IDLE, PS_LINKING, PS_UP, PS_CLOSE_INT, PS_CLOSE_CTL, PS_CLOSE_LINK };
static int ps_st, ps_credit = 1, ps_nq;
static struct { unsigned op; uint8_t p[8]; int len; } ps_q[32];
static int w_added, w_removed;          /* DEVICE_ADDED lines so far; links the PS5 saw end */
static uint64_t w_dev = 0x50300;
static uint8_t w_ident = 1;
static int w_step;                      /* the DualSense's set-up: packets done */

static void ps_cmd(unsigned op, const uint8_t *p, int len)
{
    if (!ps_credit) {
        if (ps_nq < 32) {
            ps_q[ps_nq].op = op; ps_q[ps_nq].len = len;
            for (int i = 0; i < 8; i++) ps_q[ps_nq].p[i] = i < len ? p[i] : 0;
            ps_nq++;
        }
        return;
    }
    ps_credit = 0;
    chip_cmd(0, op, p, len);
}
static void ps_event(const pk *p)
{
    if (p->b[0] == 0x0E || p->b[0] == 0x0F) {
        ps_credit = 1;
        if (ps_nq) {
            unsigned op = ps_q[0].op; int len = ps_q[0].len; uint8_t a[8];
            for (int i = 0; i < 8; i++) a[i] = ps_q[0].p[i];
            for (int i = 1; i < ps_nq; i++) ps_q[i - 1] = ps_q[i];
            ps_nq--;
            ps_cmd(op, a, len);
        }
    } else if (p->b[0] == 0x05 && w_link[p->b[3] & 15] != 1) {      /* Disconnection Complete */
        ps_st = PS_IDLE;
        w_removed++;
    } else if (p->b[0] == 0x04 && ps_st == PS_IDLE) {               /* Connection Request */
        ps_st = PS_LINKING;
        ps_cmd(0x0409, p->b + 2, 7);
    }
}
static void ps_acl(const pk *p)
{
    if (w_link[p->b[0] & 15] != 2 || p->b[6] != 1) return;
    if (p->b[8] == 0x07) {
        if (ps_st == PS_CLOSE_INT) { ps_st = PS_CLOSE_CTL; at(rnd(300, 1500), A_PS_CLOSE, 0x41, 0); }
        else if (ps_st == PS_CLOSE_CTL) {
            uint8_t a[3] = { p->b[0], 0, 0x13 };
            ps_st = PS_CLOSE_LINK;
            ps_cmd(0x0406, a, 3);
        }
    } else if (ps_st == PS_LINKING) {                               /* a step of the set-up: answered */
        if (p->b[9] <= w_step) return;                              /* sent again though it had come */
        w_step = p->b[9];
        drop(A_DS_PKT);
        if (w_step == 10) at(rnd(100000, 300000), A_ADDED, 0, 0);
        else at(rnd(3500, 12000), A_DS_PKT, w_step, g_ds_handle);
    }
}
static long w_close[2] = { 1000, 8000 };        /* us from the PS5's line to its first close */
static long w_answer[2] = { 3000, 15000 };      /* us from a close to the DualSense's answer */
/* the user turns the DualSense off in the PS5's menu (popup: the menu's own line comes first) */
static void ps_turn_off(int popup)
{
    long d = popup ? rnd(3000, 40000) : 0;

    if (popup) at(0, A_LINE, 0, 0);
    at(d, A_LINE, 1, 0);
    ps_st = PS_CLOSE_INT;
    at(d + rnd(w_close[0], w_close[1]), A_PS_CLOSE, 0x42, 0);
}

/* ---- the DualSense ---- */
enum { DS_OFF, DS_CONNECTING, DS_ON };
static int ds_st, ds_presses;
static void ds_send(int code, int ident, int a, int b)
{
    uint8_t p[18] = { (uint8_t)g_ds_handle, 0x20, 12, 0, 8, 0, 1, 0, (uint8_t)code, (uint8_t)ident, 4, 0, (uint8_t)a, 0, (uint8_t)b, 0 };
    if (code == 5) { p[2] = 14; p[4] = 10; p[10] = 6; p[14] = 0; }     /* a configuration response: channel, flags, result */
    if (g_ds_handle) arrive(1, p, code == 5 ? 18 : 16);
}
static void ds_link_down(int reason)    /* the chip tells whoever reads the event */
{
    int hd = g_ds_handle;
    if (!hd) return;
    g_ds_handle = 0;
    ds_st = DS_OFF;
    drop(A_DS_PKT); drop(A_DEAD); drop(A_ADDED);
    at(rnd(2000, 9000), A_DISC, hd, reason);
}
static void ds_press(void)              /* the user presses PS on it */
{
    if (ds_st != DS_OFF) return;
    ds_presses++;
    ds_st = DS_CONNECTING;
    at(rnd(200000, 600000), A_CONNREQ, 0, 0);
}

/* ---- time goes on ---- */
static int w_ds4 = 1, w_noise = 1, w_mute;      /* w_mute: a PS5 that does not say what it turns off */
static void act_run(act *x)
{
    int kind = x->kind, a = x->a, b = x->b;

    x->kind = 0;
    switch (kind) {
    case A_DS4: {
        uint8_t p[24] = { 2, 0x20, 15, 0, 11, 0, 0x41, 0, 0xa1, 0x01, 128, 128, 128, 128, 0x28, 0, 0, 0, 0 };
        if (w_ds4) { arrive(1, p, 19); at(rnd(3800, 4200), A_DS4, 0, 0); }
        break;
    }
    case A_PSREAD_EV: w_q[0][w_qn[0]++] = (rd){ 0, 0 }; serve(0); break;
    case A_PSREAD_ACL: w_q[1][w_qn[1]++] = (rd){ 0, 0 }; serve(1); break;
    case A_REPLY: {
        const uint8_t *p = w_cmdp[b];
        int hd = p[0], bad = 0;
        if (a == 0x0406 || a == 0x0409 || a == 0x040A || a == 0x0407) {
            if (a == 0x0406) bad = !(hd && (hd == g_ds_handle || hd == 2));
            if (a == 0x0409 || a == 0x040A) bad = ds_st != DS_CONNECTING;
            event3(0x0F, 4, bad ? 2 : 0, 1, a & 255, a >> 8);
            if (bad) break;
            if (a == 0x0406 && hd == g_ds_handle) ds_link_down(0x16);
            if (a == 0x0409) at(rnd(40000, 120000), A_CONNDONE, 0, 0);
            if (a == 0x040A) { ds_st = DS_OFF; at(rnd(1000, 4000), A_EVENT, 1, 0); }
        } else {
            event3(0x0E, 7, 1, a & 255, a >> 8, 0, hd, 0, 0);
        }
        break;
    }
    case A_DISC: event3(0x05, 4, 0, a, 0, b); break;
    case A_CONNREQ: event3(0x04, 10, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x08, 0x25, 0, 1); break;
    case A_CONNDONE:
        g_ds_handle = g_ds_handle == 1 ? 3 : 1;
        w_link[g_ds_handle] = 2;
        w_step = 0;
        event3(0x12, 8, 0, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0);
        event3(0x03, 11, 0, g_ds_handle, 0, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 1, 0);
        at(rnd(3000, 20000), A_DS_PKT, 0, g_ds_handle);
        at(35000000, A_DEAD, g_ds_handle, 0);
        break;
    case A_DS_PKT:
        if (b != g_ds_handle) break;
        ds_send(a % 3 == 0 ? 2 : a % 3 == 1 ? 4 : 5, a + 1, a ? 0x40 + a : 1, 0x40);
        if (a % 3 && w_step <= a) at(rnd(2000000, 12000000), A_DS_PKT, a, b);
        break;
    case A_DEAD: if (a == g_ds_handle && ds_st == DS_CONNECTING) ds_link_down(0x13); break;     /* it gives up */
    case A_PS_CLOSE:                    /* the PS5 closes a channel; the DualSense answers */
        if (!g_ds_handle) break;
        if (!b) at(rnd(w_answer[0], w_answer[1]), A_PS_CLOSE, a, 1);
        else ds_send(7, a == 0x42 ? 4 : 5, a, a);
        break;
    case A_LINE:
        if (w_mute) break;
        if (a == 0) {
            line("<118>[SceShellUI] I/PSM.UI : OnFocusActiveSceneChanged [ReactPopupMenu : PopupModalScene] -> [Noname : ReactModalScene]");
            line("<118>SetDeviceIndexBehavior: mode=SpecificUser, param=0x139dc8e9");
        } else {
            char l[200];
            snprintf(l, sizeof l, "<118>#LOGIN MGR# : \\mbus_if.cpp(216) : DisconnectDevice : sceMbusDisconnectDevice( %#llx )", (unsigned long long)w_dev);
            line(l);
            snprintf(l, sizeof l, "<118>sceMbusDisconnectDevice( %#llx )", (unsigned long long)w_dev);
            line(l);
            line("<118>@ mbusDisconnectDevice:L2217");
            line("<118>@ mbusDisconnectDevice:L2372");
            snprintf(l, sizeof l, "<118>* removeDevice:L1906 [MBUS] Receive device disconnect event.(deviceId=%#llx)", (unsigned long long)w_dev);
            line(l);
            snprintf(l, sizeof l, "<118>#LOGIN MGR# Receive Event : SCE_MBUS_EVENT_DEVICE_REMOVED [DeviceId:%#llx][SubType:22][REASON:1]", (unsigned long long)w_dev);
            line(l);
        }
        break;
    case A_NOISE: {                     /* what a PS5 prints anyway */
        static int n;
        char l[120];
        for (int i = (int)rnd(1, 6); i > 0; i--) {
            snprintf(l, sizeof l, "<118>[SceShellCore] FMEM  %d.%d/ 487.3   0.0/   0.0 NPXS40039 SceVideoCore2K", n / 10 % 90, n % 10);
            n++;
            line(l);
        }
        if (w_noise) at(rnd(20000, 200000), A_NOISE, 0, 0);
        break;
    }
    case A_ADDED: {
        char l[160];
        ds_st = DS_ON;
        ps_st = PS_UP;
        w_added++;
        w_dev += 0x10000;
        snprintf(l, sizeof l, "<118>#LOGIN MGR# Receive Event : SCE_MBUS_EVENT_DEVICE_ADDED [DeviceId:%#llx][type:1][subType:22][capabilityBattery:1]", (unsigned long long)w_dev);
        line(l);
        break;
    }
    case A_PRESS: ds_press(); break;
    case A_EVENT: event3(0x03, 11, 0x0D, 0, 0, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 1, 0); break;
    }
}
static void world(long until)
{
    while (w_next <= until) {
        act *x = NULL;
        while (g_acts && !g_act[g_acts - 1].kind) g_acts--;
        for (int i = 0; i < g_acts; i++)
            if (g_act[i].kind && (!x || g_act[i].t < x->t)) x = &g_act[i];
        w_next = x ? x->t : 0x7fffffffffffffffL;
        if (!x || x->t > until) break;
        if (x->t > w_now) w_now = x->t;
        act_run(x);
    }
    w_now = until;
}
static void advance(long us) { g_us += us; g_now = g_us / 1000; world(g_us); }

/* ---- AnyPad's main loop around the real code: fix6's op_pump and pump ---- */
static long w_ds4_reports, w_gap_t, w_gap_max;
static void sim_pump(void *hv, int wait_ms)
{
    uint8_t *h = hv, *c = fx6_g_ctx, buf[1100];
    long end = g_us + wait_ms * 1000L;
    int n;

    world(g_us);
    for (;;) {
        for (int i = 0; i < w_ncancel && i < 64; i++) c[CTX_BUSY + w_cancel[i]] = 0;
        w_ncancel = 0;
        for (int i = 0; i < *(int *)(c + CTX_NEV); i++) if (!c[CTX_BUSY + i]) fx6_xfer_start(c, i, 64);
        for (int i = 0; i < *(int *)(c + CTX_NACL); i++) if (!c[CTX_BUSY + N_EVENT_RD + i]) fx6_xfer_start(c, N_EVENT_RD + i, ACL_RD_LEN);
        if (w_gotn[0] || w_gotn[1] || g_us >= end) break;
        advance(250);
    }
    for (int ep = 0; ep < 2; ep++) {
        static pk got[256];
        int k = w_gotn[ep];
        for (int i = 0; i < k; i++) { got[i] = w_got[ep][i]; c[CTX_BUSY + w_gotix[ep][i]] = 0; }
        w_gotn[ep] = 0;
        for (int i = 0; i < k; i++) {
            *(long *)(h + H_LAST_RX) = now_ms();
            if (!ep) {
                g_ev_len = got[i].len;
                for (int j = 0; j < got[i].len; j++) g_ev[j] = got[i].b[j];
                n = fx_op_next_event(c, buf, 300);
                (void)n;
            } else {
                g_acl_len = got[i].len;
                for (int j = 0; j < got[i].len; j++) g_acl[j] = got[i].b[j];
                n = fx_op_next_acl(c, buf, sizeof buf);
                if (n > 0 && w_link[buf[0] & 15] == 1) {
                    pad_state st;
                    memset(&st, 0, sizeof st);
                    st.lx = st.ly = st.rx = st.ry = 128;
                    w_ds4_reports++;
                    if (w_gap_t && g_us - w_gap_t > w_gap_max) w_gap_max = g_us - w_gap_t;
                    w_gap_t = g_us;
                    fx_on_state(NULL, 0, &st);
                }
            }
        }
    }
}
static void anypad(long ms)
{
    for (long end = g_us + ms * 1000; g_us < end; ) { fx_pump(g_host_mem, 4); advance(40); }
}

/* everything as after a while of play: Bluetooth open, a pad of AnyPad's up (0: none, 1: a DS4,
 * 2: another kind, for which AnyPad keeps all its reads), the DualSense on (or not) */
static void sim_start(uint32_t seed, int ds4, int dualsense)
{
    uint8_t *h = g_host_mem, *c = fx6_g_ctx, *L = link_at(h, 0);

    g_seed = seed * 2654435761u + 12345u;
    g_log_quiet = 1;
    for (int i = 0; i < 256; i++) g_act[i].kind = 0;
    g_acts = 0; w_next = 0;
    w_qn[0] = w_qn[1] = w_inn[0] = w_inn[1] = w_gotn[0] = w_gotn[1] = w_ncancel = 0;
    memset(w_link, 0, sizeof w_link);
    memset(w_stats, 0, sizeof w_stats);
    ps_credit = 1; ps_nq = 0; w_msgn = 0;
    w_added = w_removed = w_cut = w_rejects = w_kicks = w_cmds_any = ds_presses = w_taken_ds = w_taken_ev = 0;
    w_dev = 0x50300;
    w_ds4_reports = w_gap_t = w_gap_max = 0;
    g_us = (g_us < 1000000000L ? 1000000000L : g_us + 600000000L) + rnd(0, 100000);    /* time never goes back */
    g_now = g_us / 1000;
    w_now = g_us;
    memset(h, 0, sizeof g_host_mem);
    memset(c, 0, CTX_EVLEN + 64);
    *(void **)(h + H_CTX) = c;
    *(int *)(h + 0x5d8) = 1;                                        /* one saved pad: a DS4 */
    h[0x238 + 0x18] = 0x4c; h[0x238 + 0x19] = 0x05; h[0x238 + 0x1a] = 0xcc; h[0x238 + 0x1b] = 0x09;
    *(uint32_t *)(c + CTX_DD_VID) = 0x20591286u;
    *(int *)(c + CTX_DD_OK) = 1;
    *(int *)(c + CTX_EVLEN) = 64;
    { uint8_t f[4 * HF_SIZE]; memset(f, 0, sizeof f); f[HF_SIZE] = 2; fx_pick_fn(f, 2); }
    g_y_until = 0;
    g_kl_anchor_len = 0;
    g_guard = 0;
    g_ec_state = g_ec_false = 0;                                    /* AnyPad was just started */
    for (int i = 0; i < 5; i++) w_q[0][w_qn[0]++] = (rd){ 0, 0 };   /* the PS5's reads were there first */
    for (int i = 0; i < 6; i++) w_q[1][w_qn[1]++] = (rd){ 0, 0 };
    *(int *)(c + CTX_NEV) = N_EVENT_RD;
    *(int *)(c + CTX_NACL) = 20;
    w_link[2] = 1;
    line("<118>[SceShellCore] boot");
    if (dualsense) {
        char l[160];
        g_ds_handle = 1; w_link[1] = 2; ds_st = DS_ON; ps_st = PS_UP;
        snprintf(l, sizeof l, "<118>#LOGIN MGR# Receive Event : SCE_MBUS_EVENT_DEVICE_ADDED [DeviceId:%#llx][type:1][subType:22][capabilityBattery:1]", (unsigned long long)w_dev);
        line(l);
    } else {
        g_ds_handle = 0; ds_st = DS_OFF; ps_st = PS_IDLE;
    }
    g_pump_hook = sim_pump; g_opcmd_hook = sim_opcmd; g_xfer_hook = sim_xfer; g_ioctl_hook = sim_ioctl; g_cmd_hook = sim_cmd;
    at(0, A_NOISE, 0, 0);
    w_ds4 = ds4;
    if (ds4) {
        *(int *)L = 1; *(int *)(L + 0xc) = 1; *(int *)(L + 0x10) = 2; *(int *)(L + L_READY) = 1;
        L[0x64] = 0x4c; L[0x65] = 0x05; L[0x66] = 0xcc; L[0x67] = 0x09;
        at(1000, A_DS4, 0, 0);
    }
    if (ds4 == 2) { h[0x238 + 0x18] = L[0x64] = 0x79; h[0x238 + 0x19] = L[0x65] = 0x00; h[0x238 + 0x1a] = L[0x66] = 0x06; h[0x238 + 0x1b] = L[0x67] = 0x00; }
    anypad(3000 + rnd(0, 200));
}
