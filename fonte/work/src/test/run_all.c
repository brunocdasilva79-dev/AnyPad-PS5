/* 1.0.3: the whole program on this PC. The ELF's own main() runs from start to end, with a
 * model of what it talks to on the PS5: the Bluetooth chip behind /dev/ugen0.2 (USB_FS_*
 * reads served first come, first served, with the PS5's own reads in the same line), a PS4
 * controller (connection, L2CAP, HID, basic report) and the PS5's virtual pads. Time is
 * simulated: usleep, the log's writes and the system calls move it on, so a run of minutes
 * takes a moment and gives the same result every time.
 *
 * What it is for:
 *  - the end of the program ("Encerrar"): which calls it makes, in which order, and what it
 *    leaves behind in the chip;
 *  - the delay from a report's arrival in the kernel to scePadVirtualDeviceInsertData.
 * The costs in us below (C_*) come from the user's logs where they show there, else they are
 * assumed; the delays are good for comparing versions, not as the PS5's own numbers.
 * usage: run_all AnyPad.elf dir [key=value ...]   (x86-64 Linux; ends with one line per check
 * and, as its exit code, the number of checks that failed) */
#define _GNU_SOURCE
#include <arpa/inet.h>
#include <dlfcn.h>
#include <elf.h>
#include <errno.h>
#include <fcntl.h>
#include <setjmp.h>
#include <signal.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define BASE ((uint8_t *)0x200000000ULL)
#define SPAN 0x400000

/* ---- options (key=value) ---- */
static long o_pad = 1;                  /* 0: no PS4 controller calls */
static long o_period = 5000;            /* us between two reports */
static long o_stop = 20000;             /* ms: "Encerrar" */
static long o_psread = 1;               /* reads of the PS5's own on each endpoint */
static long o_seconds;                  /* ms after "stopped" (unused: main ends) */
static long o_switch;                   /* the pad changes to its full report on: 1 output 0x11, 2 feature request */
static long o_send = -1;                /* /data/anypad/send */
static long o_verbose;
static long o_ds_off;                   /* ms: the PS5 turns a DualSense off (a window), 0 never */
static long o_noevent;                  /* the disconnection event goes to the PS5 */
static long o_backlog;                  /* ACL packets waiting in the chip at start (the PS5's read is dead) */
static long o_page;                     /* us: a request of the page takes this long, 20 a second (0: none) */
static long o_jitter;                   /* us: a report comes up to this much later than its time */
static long o_msg = 700;                /* us: one look at the PS5's log */
static long o_sel = 1;                  /* select() on the chip: 1 works, 0 refused, 2 never signals, 3 always does */
static long o_heap = 1;                 /* 0: freed memory stays readable (to compare old versions) */
static long o_crash;                    /* ms: something else makes the program crash */
static long o_prio = 700;               /* the thread's priority (FIFO) */
static long o_hold;                     /* ms: an Xbox pad instead. RT and the left stick are held from 5 s before; from
                                         * then on nothing changes and it sends nothing more, but nobody lets go */
static long o_ov;                       /* the overlay was left on: 1 a payload loader takes it, 2 nobody does */

/* ---- simulated time ---- */
static long g_us = 1000000000L;         /* since "boot" */
#define C_CLOCK   0                     /* a clock read (every call also moves 1 us every 8 calls) */
#define C_IOCTL   3
#define C_WAKE    55                    /* what usleep takes longer than asked */
#define C_LOG     600                   /* one line of the log (the user's: 0.5-1 ms) */
#define C_INSERT  12
#define C_PIECE   60                    /* 16 KiB into a connection of the console with itself */
#define C_DGRAM   8                     /* a small message to another program */
#define C_SELWAKE 30                    /* from the end of a transfer to select's return */

enum { A_NONE, A_EVENT, A_ACL, A_PSREAD, A_REPORT, A_CALL, A_STOP, A_MSG, A_DSOFF, A_OPENED, A_ASK, A_OVERLAY };
typedef struct { long t; int kind, n, a; uint8_t b[80]; } act;
static act g_act[512];
static int g_running;

static void world(void);
static act *at(long dt, int kind, int a, const uint8_t *b, int n)
{
    int i;
    for (i = 0; i < 512; i++) if (!g_act[i].kind) break;
    if (i == 512) { fprintf(stderr, "too many actions\n"); exit(2); }
    g_act[i].t = g_us + dt; g_act[i].kind = kind; g_act[i].a = a; g_act[i].n = n;
    if (n > 0 && b) memcpy(g_act[i].b, b, (size_t)n);
    return &g_act[i];
}
static void pass(long us)               /* time goes on, the world with it */
{
    long end = g_us + us;
    while (g_running) {
        long next = end + 1;
        int i;
        for (i = 0; i < 512; i++) if (g_act[i].kind && g_act[i].t < next) next = g_act[i].t;
        if (next > end) break;
        if (next > g_us) g_us = next;
        world();
    }
    g_us = end;
}

/* ---- the program's log is its own (anypad.log in dir); this is what the test adds ---- */
static char g_all[1 << 22], g_file[1 << 22];
static size_t g_alln;
static const char *g_dir;
static int bsd_errno;

static void line(const char *f, ...) __attribute__((format(printf, 1, 2)));
static void line(const char *f, ...)
{
    char b[1200];
    va_list ap;
    int n;
    va_start(ap, f); n = vsnprintf(b, sizeof b, f, ap); va_end(ap);
    if (n >= (int)sizeof b) n = sizeof b - 1;
    if (g_alln + (size_t)n + 2 < sizeof g_all) { memcpy(g_all + g_alln, b, (size_t)n); g_alln += (size_t)n; g_all[g_alln++] = '\n'; g_all[g_alln] = 0; }
    if (o_verbose) printf("[%8ld] %s\n", g_us / 1000, b);
}

/* ---- the PS5's message buffer ---- */
static char g_msg[131072];
static size_t g_msgn;
static void kmsg(const char *s)
{
    size_t n = strlen(s);
    if (g_msgn + n + 1 > sizeof g_msg) { size_t k = g_msgn + n + 1 - sizeof g_msg; memmove(g_msg, g_msg + k, g_msgn - k); g_msgn -= k; }
    memcpy(g_msg + g_msgn, s, n); g_msgn += n; g_msg[g_msgn++] = '\n';
}

/* ---- the chip and the kernel's USB driver ---- */
#define UGEN 100
#define N_EP 62
typedef struct { void **buf; uint32_t *len; uint32_t nframes, aframes; uint16_t flags, timeout; uint32_t status; uint32_t pad; } fsep;
static uint8_t *k_ep;                   /* what USB_FS_INIT got: 62 x 0x28 */
static int k_open;
static uint8_t k_no[N_EP];              /* endpoint of transfer i */
typedef struct { int len; uint8_t b[1100]; } pkt;
static int k_wait[2][128], k_waitn[2];  /* transfers waiting, in order; -1: a read of the PS5's */
static pkt k_in[2][256]; static int k_inn[2]; static long k_int[2][256];
static struct { int ix, status; pkt p; long t; } k_done[256]; static int k_donen;
static int k_started, k_stops, k_uninit_pending[2], k_uninit, k_closed;
static int k_ps_dead[2];                /* the PS5's read of that endpoint is gone */
static int k_ps_cancel;                 /* times an UNINIT cancelled a read while the PS5's was waiting too */
static uint32_t k_stats[8];
static long g_rx_t[256];                /* when the kernel had the report with that counter */
static int g_rx_ok[256];

static void ps_got(int ep, const pkt *p);
static void serve(int ep)
{
    while (k_inn[ep] && k_waitn[ep]) {
        int ix = k_wait[ep][0];
        pkt p = k_in[ep][0];
        long t = k_int[ep][0];
        memmove(k_wait[ep], k_wait[ep] + 1, sizeof(int) * (size_t)--k_waitn[ep]);
        memmove(k_in[ep], k_in[ep] + 1, sizeof(pkt) * (size_t)--k_inn[ep]);
        memmove(k_int[ep], k_int[ep] + 1, sizeof(long) * (size_t)k_inn[ep]);
        k_stats[ep ? 2 : 3]++;
        if (ix < 0) { ps_got(ep, &p); at(60, A_PSREAD, ep, 0, 0); continue; }
        if (k_donen == 256) { fprintf(stderr, "completion queue full\n"); exit(2); }
        k_done[k_donen].ix = ix; k_done[k_donen].status = 0; k_done[k_donen].p = p; k_done[k_donen++].t = t;
    }
}
static void arrive(int ep, const uint8_t *b, int n)
{
    if (k_inn[ep] == 256) { fprintf(stderr, "endpoint %d full\n", ep); exit(2); }
    k_in[ep][k_inn[ep]].len = n; memcpy(k_in[ep][k_inn[ep]].b, b, (size_t)n);
    k_int[ep][k_inn[ep]++] = g_us;
    serve(ep);
}

/* ---- the PS4 controller ---- */
static const uint8_t PAD[6] = { 0x66, 0x55, 0x44, 0x33, 0x22, 0x11 };
#define HD 0x002
static int d_up, d_enc, d_open[2], d_cfg[2], d_ident = 1, d_full, d_count, d_reports, d_sent11, d_feat;
static uint16_t d_peer[2];              /* AnyPad's channel numbers */
static int d_asked;                      /* AnyPad answered its first question */

static void acl(uint16_t cid, const uint8_t *b, int n)      /* controller -> AnyPad */
{
    uint8_t p[80] = { HD, 0x20, (uint8_t)(n + 4), 0, (uint8_t)n, 0, (uint8_t)cid, (uint8_t)(cid >> 8) };
    memcpy(p + 8, b, (size_t)n);
    arrive(1, p, n + 8);
}
static void sig(long dt, int code, int id, int n, ...)      /* an L2CAP signal, dt us from now */
{
    uint8_t p[80] = { HD, 0x20, (uint8_t)(n + 8), 0, (uint8_t)(n + 4), 0, 1, 0, (uint8_t)code, (uint8_t)id, (uint8_t)n, 0 };
    va_list ap;
    va_start(ap, n);
    for (int i = 0; i < n; i++) p[12 + i] = (uint8_t)va_arg(ap, int);
    va_end(ap);
    at(dt, A_ACL, 0, p, n + 12);
}
static uint32_t crc32_ds4(const uint8_t *b, int n)          /* seed 0xa1, as the pad seals its full report */
{
    uint32_t c = 0xffffffff;
    int i, k;
    uint8_t s = 0xa1;
    c ^= s; for (k = 0; k < 8; k++) c = c >> 1 ^ (c & 1 ? 0xedb88320 : 0);
    for (i = 0; i < n; i++) { c ^= b[i]; for (k = 0; k < 8; k++) c = c >> 1 ^ (c & 1 ? 0xedb88320 : 0); }
    return ~c;
}
/* An Xbox pad sends changes only. While a trigger is held its last bits still move, below what the
 * PS5's 8 bits show: a run of reports that look the same, and then none at all. */
static void report_xbox(void)
{
    long t = (g_us - 1000000000L) / 1000;
    int held = t >= o_hold - 5000, n = d_count & 31, lt = 0, rt = held ? 1023 - (n & 1) : 0, lx = held ? 0xff80 + n : 0x8000;
    uint8_t r[18] = { 0xa1, 0x01, (uint8_t)lx, (uint8_t)(lx >> 8), 0, 0x80, 0, 0x80, 0, 0x80,
                      (uint8_t)lt, (uint8_t)(lt >> 8), (uint8_t)rt, (uint8_t)(rt >> 8), 0, 0, 0, 0 };
    if (t >= o_hold || (!held && d_count >= 3)) return;     /* at rest it is quiet as well */
    d_count++; d_reports++;
    acl(d_peer[1], r, 18);
}
static void report(void)
{
    uint8_t r[80] = { 0xa1, 0x01, 128, 128, 128, 128, 8, 0, 0, 0, 0 };
    int k = ++d_count & 0xff;
    r[2] = (uint8_t)k;                  /* the left stick tells which report this is */
    g_rx_t[k] = g_us; g_rx_ok[k] = 1;
    d_reports++;
    if (d_full) {
        uint8_t f[80] = { 0xa1, 0x11, 0xc0, 0x00 };
        memcpy(f + 4, r + 2, 9);
        f[4 + 6] = (uint8_t)(d_count << 2);
        uint32_t c = crc32_ds4(f + 1, 75);
        /* 0x11 (1) + 73 bytes of data + crc (4) = 78, after 0xa1 */
        c = crc32_ds4(f + 1, 74);
        memcpy(f + 75, &c, 4);
        acl(d_peer[1], f, 72);          /* the model's packets are at most 80 bytes: cut */
        return;
    }
    acl(d_peer[1], r, 11);
}
static void open_chan(int c)
{
    sig(1200, 2, ++d_ident, 4, c ? 0x13 : 0x11, 0, 0x40 + c, 0);
}
static void pad_gets(const uint8_t *p, int n)               /* AnyPad -> controller: an ACL packet */
{
    int cid = p[6] | p[7] << 8, c;
    const uint8_t *s = p + 8;

    if (n < 9) return;
    if (cid == 1) {
        int code = s[0], id = s[1];
        if (code == 0x0b) { if (!d_asked++) open_chan(0); }                 /* its answer to the information request */
        else if (code == 0x02) {                                            /* AnyPad opens a channel itself */
            c = (s[4] | s[5] << 8) == 0x13;
            d_asked = 1;
            d_peer[c] = (uint16_t)(s[6] | s[7] << 8);
            sig(1200, 3, id, 8, 0x40 + c, 0, s[6], s[7], 0, 0, 0, 0);
            sig(1300, 4, ++d_ident, 8, s[6], s[7], 0, 0, 1, 2, 0xa0, 2);
        }
        else if (code == 0x0a) sig(1200, 0x0b, id, 8, s[4], s[5], 0, 0, 0, 0, 0, 0);
        else if (code == 0x03) {                                            /* connection response */
            for (c = 0; c < 2 && (s[6] | s[7] << 8) != 0x40 + c; c++) ;
            if (c < 2 && !s[8] && !s[9]) {
                d_peer[c] = (uint16_t)(s[4] | s[5] << 8);
                sig(1200, 4, ++d_ident, 8, s[4], s[5], 0, 0, 1, 2, 0xa0, 2);
            }
        } else if (code == 0x04) {                                          /* its configuration: accepted */
            c = (s[4] | s[5] << 8) - 0x40;
            if (c < 0 || c > 1) return;
            sig(1200, 5, id, 6, d_peer[c] & 255, d_peer[c] >> 8, 0, 0, 0, 0);
            if (++d_cfg[c] == 2) at(1500, A_OPENED, c, 0, 0);
        } else if (code == 0x05) {
            c = (s[4] | s[5] << 8) - 0x40;
            if (c < 0 || c > 1) return;
            if (++d_cfg[c] == 2) at(1500, A_OPENED, c, 0, 0);
        } else if (code == 0x06) {
            sig(1200, 7, id, 4, s[4], s[5], s[6], s[7]);
        }
        return;
    }
    if (cid == 0x41 && s[0] == 0xa2 && s[1] == 0x11) { d_sent11++; if (o_switch == 1) d_full = 1; }
    if (cid == 0x40 && (s[0] & 0xf0) == 0x40) {             /* GET_REPORT on the control channel */
        uint8_t r[44] = { 0xa3, s[1] };
        d_feat++;
        if (o_switch == 2) d_full = 1;
        acl(d_peer[0], r, 42);
    }
}

/* ---- commands ---- */
static void event(long dt, int n, ...)
{
    uint8_t b[80];
    va_list ap;
    va_start(ap, n);
    for (int i = 0; i < n; i++) b[i] = (uint8_t)va_arg(ap, int);
    va_end(ap);
    at(dt, A_EVENT, 0, b, n);
}
#define A6 PAD[0], PAD[1], PAD[2], PAD[3], PAD[4], PAD[5]
static int g_cmds;
static unsigned g_lastop[64];
static void command(const uint8_t *c, int n)
{
    unsigned op = c[0] | (unsigned)c[1] << 8;
    const uint8_t *p = c + 3;
    (void)n;
    g_lastop[g_cmds++ & 63] = op;
#define CC(k, ...) event(1000, 6 + (k), 0x0e, 4 + (k), 1, op & 255, op >> 8, 0, ##__VA_ARGS__)
#define CS() event(1000, 6, 0x0f, 4, 0, 1, op & 255, op >> 8)
    switch (op) {
    case 0x1005: CC(7, 0xfd, 3, 0xf0, 7, 0, 3, 0); break;
    case 0x0c55: CC(1, 1); break;
    case 0x0c19: CC(1, 2); break;
    case 0x1009: CC(6, 1, 2, 3, 4, 5, 6); break;
    case 0x2002: CC(3, 0, 1, 8); break;
    case 0x2025: CS(); break;
    case 0x0409: CS();
        event(20000, 10, 0x12, 8, 0, A6, 0);
        event(38000, 13, 0x03, 11, 0, HD, 0, A6, 1, 0);
        break;
    case 0x0411: CS(); event(3000, 8, 0x17, 6, A6); break;
    case 0x040b: CC(6, A6); event(60000, 5, 0x06, 3, 0, HD, 0); break;
    case 0x0413: CS(); event(20000, 6, 0x08, 4, 0, HD, 0, 1); break;
    case 0x080d: CC(2, HD, 0); break;
    case 0x0809: CC(3, HD, 0, 1); break;
    case 0x0c37: CC(2, HD, 0); break;
    case 0x1405: CC(3, HD, 0, 0xd0); break;
    case 0x0807: CS(); event(12000, 23, 0x0d, 21, 0, HD, 0, 0, p[3], 0, 0, 0, 0, 0, 0, 0, 0, 0xc4, 9, 0, 0, 0, 0, 0, 0); break;
    case 0x0406: CS();
        d_up = 0;
        event(35000, 6, 0x05, 4, 0, HD, 0, 0x16);
        break;
    case 0x0419: case 0x041b: case 0x041d: case 0x0405: case 0x0401: CS(); break;
    default: CC(0); break;
    }
}

static int g_nstop_reads;
static int k_ioctl(int fd, unsigned long rq, void *arg)
{
    uint8_t *a = arg;
    int i, ep;

    if (fd != UGEN) { bsd_errno = 9; return -1; }
    pass(C_IOCTL);
    if (o_crash && g_us > 1000000000L + o_crash * 1000) { static int once; if (!once++) { line("TEST: crash"); *(volatile int *)8 = 1; } }
    switch (rq) {
    case 0x40125569UL: {
        static const uint8_t dd[18] = { 0x12,1,0,2,0xe0,1,1,0x40,0x86,0x12,0x59,0x20,0,1,0,0,0,1 };
        memcpy(a, dd, 18); return 0; }
    case 0xc020556dUL: {
#include "captured24.h"
        uint16_t n = sizeof captured24;
        memcpy(*(uint8_t **)a, captured24, n); memcpy(a + 12, &n, 2); return 0; }
    case 0x801055c3UL: k_ep = *(uint8_t **)a; return 0;
    case 0xc01055c5UL: k_no[a[11] % N_EP] = a[12]; return 0;
    case 0x800155c0UL: {                                    /* start */
        fsep *e = (fsep *)(k_ep + a[0] * 0x28);
        k_started++;
        if (k_no[a[0]] & 0x80) {
            ep = a[0] >= 40;
            for (i = 0; i < k_waitn[ep]; i++) if (k_wait[ep][i] == a[0]) { line("KERNEL: transfer %d started twice", a[0]); return 0; }
            k_wait[ep][k_waitn[ep]++] = a[0];
            serve(ep);
            return 0;
        }
        pad_gets(e->buf[0], (int)e->len[0]);
        k_done[k_donen].ix = a[0]; k_done[k_donen].status = 0; k_done[k_donen].p.len = 0; k_done[k_donen++].t = g_us;
        event(1500, 7, 0x13, 5, 1, HD, 0, 1, 0);
        return 0; }
    case 0x800155c1UL:                                      /* stop */
        k_stops++;
        ep = a[0] >= 40;
        for (i = 0; i < k_waitn[ep]; i++)
            if (k_wait[ep][i] == a[0]) {
                memmove(k_wait[ep] + i, k_wait[ep] + i + 1, sizeof(int) * (size_t)(--k_waitn[ep] - i));
                k_done[k_donen].ix = a[0]; k_done[k_donen].status = 5; k_done[k_donen].p.len = 0; k_done[k_donen++].t = g_us;
                g_nstop_reads++;
                break;
            }
        return 0;
    case 0x400155c2UL: {                                    /* complete */
        fsep *e;
        if (!k_donen) { bsd_errno = 16; return -1; }
        a[0] = (uint8_t)k_done[0].ix;
        e = (fsep *)(k_ep + a[0] * 0x28);
        e->status = (uint32_t)k_done[0].status;
        e->aframes = k_done[0].status ? 0 : 1;
        if (k_no[a[0]] & 0x80) { memcpy(e->buf[0], k_done[0].p.b, (size_t)k_done[0].p.len); e->len[0] = (uint32_t)k_done[0].p.len; }
        memmove(k_done, k_done + 1, sizeof k_done[0] * (size_t)--k_donen);
        return 0; }
    case 0x800155c4UL:                                      /* uninit: each read is cancelled and waited for */
        k_uninit++;
        for (ep = 0; ep < 2; ep++) {
            int ps = 0, mine = 0;
            for (i = 0; i < k_waitn[ep]; i++) if (k_wait[ep][i] < 0) ps++; else mine++;
            k_uninit_pending[ep] = mine;
            if (mine && ps) k_ps_cancel += mine;
            for (i = 0, mine = 0; i < k_waitn[ep]; i++) if (k_wait[ep][i] < 0) k_wait[ep][mine++] = -1;
            k_waitn[ep] = mine;
        }
        k_donen = 0; k_ep = 0;
        return 0;
    case 0xc018556fUL: command(*(const uint8_t **)a, a[17 + 2]); return 0;
    case 0x40205505UL: memcpy(a, k_stats, sizeof k_stats); return 0;
    default: return 0;
    }
}

/* ---- the PS5's virtual pads ---- */
static int g_stopping;
static int v_dev, v_adds, v_dels, v_inserts, v_first;
static long v_sum, v_max, v_hist[64], v_n;
static int v_last = -1, v_missed;
static int v_lx = -1, v_r2 = -1, v_held, v_let_go;   /* o_hold: what the PS5 has now; it had it held; and then not */
static uint64_t v_id;
static int pad_add(void *p, int type) { (void)p; (void)type; pass(400); v_adds++; v_id = 0x5030dUL + ((uint64_t)(v_adds - 1) << 16); at(330000, A_MSG, 1, 0, 0); return 0; }
static int pad_del(int h) { (void)h; pass(300); v_dels++; v_dev = 0; return 0; }
static int pad_insert(int h, const void *data)
{
    const uint8_t *d = data;
    int k = d[4];
    (void)h;
    if (!v_first) { v_first = (int)(g_us / 1000); }
    if (o_hold && g_running) {
        v_lx = d[4]; v_r2 = d[9];
        if (v_r2 >= 250 && v_lx >= 250) v_held++;
        else if (v_held && !g_stopping && !v_let_go++) line("TEST: let go by itself: lx %d, r2 %d", v_lx, v_r2);
    }
    if (k != v_last && g_rx_ok[k]) {
        long us = g_us - g_rx_t[k];
        if (v_last >= 0) v_missed += ((k - v_last) & 0xff) - 1;
        v_last = k;
        g_rx_ok[k] = 0;
        v_sum += us; v_n++;
        if (us > v_max) v_max = us;
        if (us > 400 && o_verbose > 1) line("TEST: report %d took %ld us", k, us);
        v_hist[us / 50 < 63 ? us / 50 : 63]++;
    }
    v_inserts++;
    pass(C_INSERT);
    return 0;
}

/* ---- the PS5's own Bluetooth: only that it reads ---- */
static int ps_ev, ps_acl;
static void ps_got(int ep, const pkt *p) { (void)p; if (ep) ps_acl++; else ps_ev++; }

/* ---- what is due ---- */
static void ov_starts(void);
static void world(void)
{
    int i, best;
    for (;;) {
        for (i = 0, best = -1; i < 512; i++) if (g_act[i].kind && g_act[i].t <= g_us && (best < 0 || g_act[i].t < g_act[best].t)) best = i;
        if (best < 0) return;
        act a = g_act[best];
        g_act[best].kind = A_NONE;
        switch (a.kind) {
        case A_EVENT:
            if (a.b[0] == 0x05 && o_noevent) { ps_ev++; break; }
            arrive(0, a.b, a.n);
            if (a.b[0] == 0x03) d_up = 1;
            if (a.b[0] == 0x08) { d_enc = 1; at(3000, A_ASK, 0, 0, 0); }
            break;
        case A_ACL: if (d_up) arrive(1, a.b, a.n); break;
        case A_ASK:                                         /* the pad asks again until it gets an answer */
            if (!d_up || d_asked) break;
            sig(0, 0x0a, d_ident, 2, 2, 0);
            at(1000000, A_ASK, 0, 0, 0);
            break;
        case A_OPENED:
            if (d_open[a.a]) break;
            d_open[a.a] = 1;
            if (!a.a) { if (!d_cfg[1] && !d_peer[1]) open_chan(1); } else at(o_period, A_REPORT, 0, 0, 0);
            break;
        case A_REPORT: {                                    /* a.a: how much later than its time */
            static unsigned rnd = 1;
            int late = o_jitter ? (int)((rnd = rnd * 1103515245u + 12345u) >> 8) % (int)o_jitter : 0;
            if (!d_up) break;
            if (o_hold) report_xbox(); else report();
            at(o_period - a.a + late, A_REPORT, late, 0, 0);
            break; }
        case A_PSREAD:
            if (k_ps_dead[a.a]) break;
            k_wait[a.a][k_waitn[a.a]++] = -1;
            serve(a.a);
            break;
        case A_CALL: event(0, 12, 0x04, 10, A6, 8, 0x25, 0, 1); break;
        case A_STOP: g_stopping = 1; *(volatile int *)(BASE + 0x99040) = 1; line("TEST: Encerrar"); break;
        case A_MSG: {
            char m[200];
            snprintf(m, sizeof m, "<118>#LOGIN MGR# Receive Event : SCE_MBUS_EVENT_DEVICE_ADDED [DeviceId:%#llx][type:1][subType:22][capabilityBattery:0]", (unsigned long long)v_id);
            kmsg(m);
            v_dev = 1;
            break; }
        case A_DSOFF:
            kmsg("<118>#LOGIN MGR# Receive Event : SCE_MBUS_EVENT_DEVICE_ADDED [DeviceId:0xc0300][type:1][subType:22][capabilityBattery:1]");
            kmsg("<118>[LoginMgr] sceMbusDisconnectDevice( 0xc0300 )");
            break;
        case A_OVERLAY: ov_starts(); break;                 /* the loader has started the program */
        default: break;
        }
    }
}

/* ---- this PC's side of the imports ---- */
static int my_clock(int c, struct timespec *t)
{
    static int n;
    (void)c;
    if (++n % 8 == 0) pass(1);
    t->tv_sec = g_us / 1000000; t->tv_nsec = g_us % 1000000 * 1000;
    return 0;
}
static int my_usleep(unsigned us) { pass((long)us + C_WAKE); return 0; }
static int *my_error(void) { return &bsd_errno; }
static int err(int r)
{
    if (r < 0) bsd_errno = errno == EAGAIN ? 35 : errno == EINPROGRESS ? 36 : errno == EADDRINUSE ? 48 : errno == ENOTCONN ? 57 : errno == ECONNREFUSED ? 61 : errno;
    return r;
}

/* ---- v2: the payload loader, the overlay program (its port) and its drawing (what it hears) ---- */
static int ov_loader, ov_draw = -1, ov_prog = -1, ov_n, ov_late, ov_gone, ov_bye, ov_shut;
static uint8_t *ov_elf;
static size_t ov_len;
static long ov_t0, ov_last;
static int ov_port(int port)
{
    struct sockaddr_in s = { .sin_family = AF_INET, .sin_port = htons((uint16_t)port), .sin_addr.s_addr = htonl(INADDR_LOOPBACK) };
    int fd = socket(AF_INET, SOCK_DGRAM | SOCK_NONBLOCK, 0);
    if (bind(fd, (struct sockaddr *)&s, sizeof s)) { perror("overlay port"); exit(2); }
    return fd;
}
static void ov_starts(void) { ov_prog = ov_port(39141); }
static void ov_hear(void)
{
    uint8_t m[64];
    ssize_t n;
    while (ov_draw >= 0 && (n = recv(ov_draw, m, sizeof m, 0)) > 0) {
        if (n != 28 || memcmp(m, "APd1", 4) || m[4] > 3) { printf("  FAIL  message to the drawing: %zd bytes\n", n); continue; }
        if (!m[5]) { ov_gone++; continue; }
        ov_n++;
        /* lx is the report's number; before the PS5 has its virtual pad there is nothing to compare with */
        if (v_last >= 0 && ((m[12] - v_last) & 0xff) > 1 + 5000 / o_period) ov_late++;
        ov_last = g_us;
    }
    while (ov_prog >= 0 && (n = recv(ov_prog, m, sizeof m, 0)) > 0) if (n == 4 && !memcmp(m, "APb1", 4)) ov_bye++;
}
static int my_fcntl(int fd, int cmd, ...)
{
    va_list ap;
    int v;
    va_start(ap, cmd); v = va_arg(ap, int); va_end(ap);
    if (cmd == 3) { v = fcntl(fd, F_GETFL); return v < 0 ? v : (v & O_NONBLOCK ? 4 : 0) | 2; }
    if (cmd == 4) return fcntl(fd, F_SETFL, v & 4 ? O_NONBLOCK : 0);
    return -1;
}
static int my_setsockopt(int fd, int level, int opt, const void *v, socklen_t n)
{
    if (level != 0xffff) return -1;
    return opt == 4 ? setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, v, n) : 0;
}
static int my_bind(int fd, const uint8_t *a, socklen_t n)
{
    struct sockaddr_in s = { .sin_family = a[1] };
    memcpy(&s.sin_port, a + 2, 2); memcpy(&s.sin_addr, a + 4, 4);
    (void)n;
    return err(bind(fd, (struct sockaddr *)&s, sizeof s));
}
static ssize_t my_send(int fd, const void *b, size_t n, int flags)
{
    ssize_t r;
    if (ov_loader && fd == ov_loader) {
        if (!ov_len) ov_t0 = g_us;
        ov_elf = realloc(ov_elf, ov_len + n); memcpy(ov_elf + ov_len, b, n); ov_len += n;
        pass(C_PIECE);
        return (ssize_t)n;
    }
    r = send(fd, b, n, MSG_NOSIGNAL | MSG_DONTWAIT); (void)flags; err((int)r);
    if (ov_draw >= 0 && n <= 28) { pass(C_DGRAM); ov_hear(); }
    return r;
}
static ssize_t my_recv(int fd, void *b, size_t n, int flags) { ssize_t r = recv(fd, b, n, MSG_DONTWAIT); (void)flags; err((int)r); return r; }
static int my_accept(int fd, void *a, void *n)
{
    static long last;
    (void)a; (void)n;
    pass(2);
    if (o_page && g_us - last >= 50000) { last = g_us; pass(o_page); }     /* web_poll had a request to answer */
    return err(accept(fd, NULL, NULL));
}
static int my_fflush(FILE *f) { pass(C_LOG); return fflush(f); }
static int my_connect(int fd, const void *a, unsigned n)
{
    const uint8_t *q = a;
    int type = 0, port = q[2] << 8 | q[3];
    socklen_t l = sizeof type;
    getsockopt(fd, SOL_SOCKET, SO_TYPE, &type, &l);
    if (type == SOCK_DGRAM && (port == 39140 || port == 39141)) {
        struct sockaddr_in s = { .sin_family = AF_INET };
        memcpy(&s.sin_port, q + 2, 2); memcpy(&s.sin_addr, q + 4, 4);
        return err(connect(fd, (struct sockaddr *)&s, sizeof s));
    }
    if (o_ov == 1 && port == 9021) { ov_loader = fd; ov_len = 0; return 0; }
    (void)n;
    bsd_errno = 61;
    return -1;
}
static const char *path(const char *p, char *b, size_t n)
{
    if (!strcmp(p, "/data/anypad")) { snprintf(b, n, "%s", g_dir); return b; }
    if (strncmp(p, "/data/anypad/", 13)) return "/nonexistent/anypad-file";
    snprintf(b, n, "%s/%s", g_dir, p + 13);
    return b;
}
static FILE *my_fopen(const char *p, const char *m) { char b[600]; FILE *f = fopen(path(p, b, sizeof b), m); if (!f) err(-1); return f; }
static int my_remove(const char *p) { char b[600]; return err(remove(path(p, b, sizeof b))); }
static int my_access(const char *p, int m) { char b[600]; pass(4); return err(access(path(p, b, sizeof b), m)); }
static int my_mkdir(const char *p, int m) { char b[600]; int r = mkdir(path(p, b, sizeof b), (mode_t)m); if (r < 0) bsd_errno = errno == EEXIST ? 17 : errno; return r; }
static int my_rename(const char *p, const char *q) { char b[600], c[600]; return err(rename(path(p, b, sizeof b), path(q, c, sizeof c))); }
static int my_open(const char *p, int f, ...)
{
    char b[600];
    int r;
    if (!strcmp(p, "/dev/ugen0.2")) { k_open++; return UGEN; }
    r = open(path(p, b, sizeof b), (f & 3) | (f & 8 ? O_APPEND : 0) | (f & 0x200 ? O_CREAT : 0) | (f & 0x400 ? O_TRUNC : 0) | (f & 0x800 ? O_EXCL : 0) | (f & 4 ? O_NONBLOCK : 0), 0644);
    if (r < 0) bsd_errno = errno == EEXIST ? 17 : errno;
    return r;
}
static int my_close(int fd) { if (fd == UGEN) { k_closed++; return 0; } if (fd && fd == ov_loader) ov_loader = 0; return err(close(fd)); }
static int my_sysctl(const int *mib, unsigned n, void *old, size_t *len, const void *nw, size_t nl)
{
    if (n == 2 && mib[0] == 0 && mib[1] == 3) {
        int m[2] = { 77, 1 };
        if (nl != 11 || memcmp(nw, "kern.msgbuf", 11)) { bsd_errno = 2; return -1; }
        memcpy(old, m, sizeof m); *len = sizeof m; return 0;
    }
    if (n == 2 && mib[0] == 77) {
        if (!old) { *len = sizeof g_msg; return 0; }
        pass(o_msg);
        if (*len > g_msgn) *len = g_msgn;
        memcpy(old, g_msg, *len);
        return 0;
    }
    if (n == 2 && mib[0] == 1 && mib[1] == 21) { long tv[2] = { 1700000000, 0 }; memcpy(old, tv, *len < 16 ? *len : 16); return 0; }
    bsd_errno = 2;
    return -1;
}
static int my_kill(int pid, int s) { (void)pid; (void)s; bsd_errno = 3; return -1; }
static void (*g_handler[32])(int);
static int my_signal(int s, void (*h)(int)) { if (s > 0 && s < 32) g_handler[s] = h; return 0; }

static void finish(int ret);
/* ---- the payload SDK's raw system call ---- */
static int g_prio_set, g_selects, g_timer;
static long raw(long n, long a, long b, long c, long d, long e)
{
    (void)d;
    switch (n) {
    case 1: if (o_crash) line("TEST: exit(%ld)", a); finish((int)a); return 0;
    case 4: return write((int)a, (const void *)b, (size_t)c);
    case 83: g_timer++; return 0;
    case 134: if (a == ov_loader && b == 1) { ov_shut++; at(400000, A_OVERLAY, 0, 0, 0); } return 0;
    case 93: {                                              /* select: only the chip's device, both sets */
        uint64_t *rd = (uint64_t *)b, *wr = (uint64_t *)c, bit = 1ull << (UGEN & 63);
        long end = g_us + ((const long *)e)[0] * 1000000 + ((const long *)e)[1];
        g_selects++;
        if (a != UGEN + 1 || !(rd[1] & bit) || !(wr[1] & bit)) return 9;
        pass(2);
        if (!o_sel) return 1;
        if (o_sel == 3) { rd[1] = 0; wr[1] = bit; return 1; }
        while (g_running && (o_sel == 2 || !k_donen)) {     /* to the next thing that happens */
            long next = end + 1;
            for (int i = 0; i < 512; i++) if (g_act[i].kind && g_act[i].t < next) next = g_act[i].t;
            if (next > end) { pass(end > g_us ? end - g_us : 0); break; }
            pass(next > g_us ? next - g_us : 0);
        }
        rd[1] = wr[1] = 0;
        if (o_sel == 2 || !k_donen) { pass(C_WAKE); return 0; }
        wr[1] = bit;                                        /* the kernel marks one of its two sides */
        pass(C_SELWAKE);
        return 1; }
    case 466: {
        uint16_t *p = (uint16_t *)c;
        if (a == 0) { p[0] = 10; p[1] = (uint16_t)o_prio; return 0; }
        g_prio_set = p[1];
        return 0; }
    default: return 0;
    }
}
/* the program's heap: each block ends at a page that cannot be touched, and freed blocks stay that way */
static struct { uint8_t *p, *m; size_t n, all; int dead; } g_blk[4096];
static int g_nblk;
static void *my_malloc(size_t n)
{
    size_t all = (n + 4095 + 15) / 4096 * 4096;
    uint8_t *m = mmap(NULL, all + 4096, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (m == MAP_FAILED || g_nblk == 4096) return NULL;
    mprotect(m + all, 4096, PROT_NONE);
    memset(m, 0xd5, all);
    g_blk[g_nblk].m = m; g_blk[g_nblk].all = all + 4096; g_blk[g_nblk].n = n;
    return g_blk[g_nblk++].p = m + ((all - n) & ~(size_t)15);
}
static void *my_calloc(size_t a, size_t b) { void *p = my_malloc(a * b); if (p) memset(p, 0, a * b); return p; }
static void my_free(void *p)
{
    size_t k;
    int i;
    if (!p) return;
    for (i = 0; i < g_nblk && g_blk[i].p != p; i++) ;
    if (i == g_nblk || g_blk[i].dead) { printf("  FAIL  free(%p): %s\n", p, i == g_nblk ? "not a block of the heap" : "freed twice"); return; }
    for (k = 0; g_blk[i].m + k < g_blk[i].p; k++) if (g_blk[i].m[k] != 0xd5) { printf("  FAIL  block of %zu bytes: byte %zd before it was written\n", g_blk[i].n, g_blk[i].m + k - g_blk[i].p); break; }
    for (k = (size_t)(g_blk[i].p - g_blk[i].m) + g_blk[i].n; k < g_blk[i].all - 4096; k++) if (g_blk[i].m[k] != 0xd5) { printf("  FAIL  block of %zu bytes: byte +%zu written\n", g_blk[i].n, k - (size_t)(g_blk[i].p - g_blk[i].m)); break; }
    g_blk[i].dead = 1;
    if (o_heap) mprotect(g_blk[i].m, g_blk[i].all, PROT_NONE);
}
static int zero(void) { return 0; }
static int minus(void) { return -1; }
static int user(int *u) { *u = 0x11223344; return 0; }
static int users(int *u) { u[0] = 0x11223344; u[1] = u[2] = u[3] = -1; return 0; }
static int vpad_bind(uint64_t dev, int u) { (void)dev; (void)u; return 0; }

static const char *g_missing[128];
static int g_nmissing;
static void missed(int n) { fprintf(stderr, "import not here: %s\n", g_missing[n]); _exit(3); }
#define T1(n) static void miss##n(void) { missed(n); }
#define T8(n) T1(n##0) T1(n##1) T1(n##2) T1(n##3) T1(n##4) T1(n##5) T1(n##6) T1(n##7) T1(n##8) T1(n##9)
T1(0) T1(1) T1(2) T1(3) T1(4) T1(5) T1(6) T1(7) T1(8) T1(9)
T8(1) T8(2) T8(3)
#define N8(n) miss##n##0, miss##n##1, miss##n##2, miss##n##3, miss##n##4, miss##n##5, miss##n##6, miss##n##7, miss##n##8, miss##n##9
static void (*const misses[])(void) = { miss0, miss1, miss2, miss3, miss4, miss5, miss6, miss7, miss8, miss9, N8(1), N8(2), N8(3) };

static void *import(const char *n)
{
    static const struct { const char *n; void *f; } own[] = {
        { "__error", my_error }, { "fcntl", my_fcntl }, { "setsockopt", my_setsockopt }, { "bind", my_bind }, { "send", my_send }, { "recv", my_recv },
        { "accept", my_accept }, { "connect", my_connect }, { "fopen", my_fopen }, { "remove", my_remove }, { "unlink", my_remove }, { "rename", my_rename },
        { "open", my_open }, { "close", my_close }, { "access", my_access }, { "mkdir", my_mkdir }, { "ioctl", k_ioctl }, { "usleep", my_usleep },
        { "clock_gettime", my_clock }, { "malloc", my_malloc }, { "calloc", my_calloc }, { "free", my_free }, { "sysctl", my_sysctl }, { "kill", my_kill }, { "signal", my_signal }, { "fflush", my_fflush },
        { "sceKernelOpenEventFlag", minus }, { "sceKernelPollEventFlag", minus }, { "sceKernelCloseEventFlag", zero },
        { "sceKernelSendNotificationRequest", zero }, { "sceUserServiceInitialize", zero }, { "scePadInit", zero }, { "scePadSetProcessPrivilege", zero },
        { "sceUserServiceGetLoginUserIdList", users }, { "sceUserServiceGetInitialUser", user }, { "sceUserServiceGetForegroundUser", user },
        { "scePadVirtualDeviceAddDevice", pad_add }, { "scePadVirtualDeviceDeleteDevice", pad_del }, { "scePadVirtualDeviceInsertData", pad_insert },
    };
    size_t i;
    void *f;
    for (i = 0; i < sizeof own / sizeof *own; i++) if (!strcmp(own[i].n, n)) return own[i].f;
    if (strncmp(n, "sce", 3) && (f = dlsym(RTLD_DEFAULT, n))) return f;
    if (g_nmissing == (int)(sizeof misses / sizeof *misses)) { fprintf(stderr, "too many imports\n"); exit(2); }
    g_missing[g_nmissing] = n;
    return (void *)misses[g_nmissing++];
}

/* ---- parts of the program that belong to the PS5's kernel or to the SDK ---- */
static void prog_notify(const char *f, ...)
{
    char b[600];
    va_list ap;
    va_start(ap, f); vsnprintf(b, sizeof b, f, ap); va_end(ap);
    line("SCREEN: %s", b);
}
static uint64_t c_auth = 0x4800000000000007ULL;
static uint8_t c_caps[16];
static uint64_t cred_auth(int pid) { (void)pid; return c_auth; }
static int cred_set(int pid, uint64_t a) { (void)pid; c_auth = a; return 0; }
static int cred_caps(int pid, void *c) { (void)pid; memcpy(c, c_caps, 16); return 0; }
static int cred_setcaps(int pid, const void *c) { (void)pid; memcpy(c_caps, c, 16); return 0; }
static void ip(char *b) { strcpy(b, "127.0.0.1"); }
static void *dl(void) { return (void *)vpad_bind; }

static void jump(uint32_t va, void *to) { uint8_t c[12] = { 0x48, 0xb8 }; memcpy(c + 2, &to, 8); c[10] = 0xff; c[11] = 0xe0; memcpy(BASE + va, c, 12); }

static void crashed(int s, siginfo_t *i, void *u)
{
    ucontext_t *c = u;
    uintptr_t ip = (uintptr_t)c->uc_mcontext.gregs[REG_RIP], *sp = (uintptr_t *)c->uc_mcontext.gregs[REG_RSP];
    int k, n = 0;
    if (s < 32 && g_handler[s] && !k_uninit) { line("TEST: signal %d handed to the program", s); g_handler[s](s); }
    printf("  FAIL  the program crashed: signal %d at va %#lx, address %p; called from", s, (unsigned long)(ip - (uintptr_t)BASE), i->si_addr);
    for (k = 0; k < 400 && n < 12; k++) if (sp[k] >= (uintptr_t)BASE && sp[k] < (uintptr_t)BASE + 0x24000) { printf(" %#lx", (unsigned long)(sp[k] - (uintptr_t)BASE)); n++; }
    printf("\n");
    fflush(stdout);
    _exit(1);
}

static void opt(const char *s)
{
    static const struct { const char *n; long *v; } o[] = {
        { "pad", &o_pad }, { "period", &o_period }, { "stop", &o_stop }, { "psread", &o_psread }, { "switch", &o_switch }, { "send", &o_send },
        { "v", &o_verbose }, { "dsoff", &o_ds_off }, { "noevent", &o_noevent }, { "backlog", &o_backlog }, { "page", &o_page }, { "jitter", &o_jitter }, { "msg", &o_msg },
        { "sel", &o_sel }, { "heap", &o_heap }, { "crash", &o_crash }, { "prio", &o_prio }, { "x", &o_seconds }, { "ov", &o_ov }, { "hold", &o_hold },
    };
    const char *e = strchr(s, '=');
    for (size_t i = 0; e && i < sizeof o / sizeof *o; i++)
        if (strlen(o[i].n) == (size_t)(e - s) && !strncmp(o[i].n, s, (size_t)(e - s))) { *o[i].v = atol(e + 1); return; }
    fprintf(stderr, "unknown option %s\n", s);
    exit(2);
}
static void put(const char *name, const void *b, size_t n)
{
    char p[600];
    FILE *f;
    snprintf(p, sizeof p, "%s/%s", g_dir, name);
    if (!(f = fopen(p, "wb")) || fwrite(b, 1, n, f) != n || fclose(f)) { perror(p); exit(2); }
}

int main(int argc, char **argv)
{
    static uint8_t e[SPAN];
    char name[600];
    const Elf64_Ehdr *h = (void *)e;
    const Elf64_Phdr *p;
    const Elf64_Dyn *d = NULL;
    const Elf64_Rela *r = NULL;
    const Elf64_Sym *sym = NULL;
    const char *str = NULL;
    size_t n, nr = 0, i;
    struct sigaction sa = { .sa_flags = SA_SIGINFO };
    FILE *f;
    int k;
    uint8_t db[8 + 0x40] = "ANYPAD02";

    setvbuf(stdout, NULL, _IOLBF, 0);
    if (argc < 3 || !(f = fopen(argv[1], "rb"))) { fprintf(stderr, "usage: run_all AnyPad.elf dir [key=value ...]\n"); return 2; }
    n = fread(e, 1, sizeof e, f); fclose(f);
    g_dir = argv[2]; mkdir(g_dir, 0755);
    for (k = 3; k < argc; k++) opt(argv[k]);
    snprintf(name, sizeof name, "%s/anypad.log", g_dir); remove(name);
    memcpy(db + 8, PAD, 6); memset(db + 14, 0x5a, 16); db[30] = 4;
    db[31] = 0x4c; db[32] = 0x05; db[33] = 0xcc; db[34] = 0x09;
    if (o_hold) { db[31] = 0x5e; db[32] = 0x04; db[33] = 0xfd; db[34] = 0x02; }     /* Xbox One S, Bluetooth */
    put("pads.db", db, sizeof db);
    snprintf(name, sizeof name, "%s/send", g_dir); remove(name);
    snprintf(name, sizeof name, "%s/overlay.cfg", g_dir); remove(name);
    if (o_ov) { put("overlay.cfg", "on=1 pos=7 size=1 op=100 t=1\n", 29); ov_draw = ov_port(39140); }
    if (o_send >= 0) { char b[8]; put("send", b, (size_t)snprintf(b, sizeof b, "%ld\n", o_send)); }
    if (mmap(BASE, SPAN, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != BASE) { perror("mmap"); return 2; }
    p = (void *)(e + h->e_phoff);
    for (i = 0; i < h->e_phnum; i++) {
        if (p[i].p_offset + p[i].p_filesz > n || p[i].p_vaddr + p[i].p_memsz > SPAN) { fprintf(stderr, "bad segment\n"); return 2; }
        if (p[i].p_type == PT_LOAD) memcpy(BASE + p[i].p_vaddr, e + p[i].p_offset, p[i].p_filesz);
        if (p[i].p_type == PT_DYNAMIC) d = (void *)(BASE + p[i].p_vaddr);
    }
    for (; d && d->d_tag; d++) {
        if (d->d_tag == DT_RELA) r = (void *)(BASE + d->d_un.d_ptr);
        if (d->d_tag == DT_RELASZ) nr = d->d_un.d_val / sizeof *r;
        if (d->d_tag == DT_SYMTAB) sym = (void *)(BASE + d->d_un.d_ptr);
        if (d->d_tag == DT_STRTAB) str = (void *)(BASE + d->d_un.d_ptr);
    }
    if (!r || !sym || !str) { fprintf(stderr, "no imports\n"); return 2; }
    for (i = 0; i < nr; i++) {
        uintptr_t v = (uintptr_t)BASE + r[i].r_addend;
        if (ELF64_R_TYPE(r[i].r_info) != R_X86_64_RELATIVE) v = (uintptr_t)import(str + sym[ELF64_R_SYM(r[i].r_info)].st_name);
        memcpy(BASE + r[i].r_offset, &v, 8);
    }
    jump(0x13fe0, (void *)prog_notify);
    jump(0x16320, (void *)raw);
    jump(0x13830, (void *)zero);                            /* sysinfo_log */
    jump(0x136b0, (void *)zero); jump(0x137d0, (void *)zero);   /* the launcher's app */
    jump(0x11b10, (void *)ip);
    jump(0x15970, (void *)dl); jump(0x15990, (void *)dl);   /* dlopen, dlsym: only sceMbusBindDeviceWithUserId */
    jump(0x1b1e0, (void *)cred_auth); jump(0x1b2d0, (void *)cred_set); jump(0x1b340, (void *)cred_caps); jump(0x1b3b0, (void *)cred_setcaps);
    sa.sa_sigaction = crashed;
    sigaction(SIGSEGV, &sa, NULL); sigaction(SIGBUS, &sa, NULL); sigaction(SIGILL, &sa, NULL); sigaction(SIGFPE, &sa, NULL); sigaction(SIGTRAP, &sa, NULL);

    kmsg("<118>PS5 log starts");
    for (k = 0; k < 2; k++) for (i = 0; i < (size_t)o_psread; i++) k_wait[k][k_waitn[k]++] = -1;
    if (o_backlog) {                                        /* the PS5's data read is gone, its controllers called */
        k_waitn[1] = 0; k_ps_dead[1] = 1;
        for (k = 0; k < o_backlog; k++) { uint8_t q[14] = { (uint8_t)(k + 1), 0x20, 10, 0, 6, 0, 1, 0, 0x0a, 1, 2, 0, 2, 0 }; arrive(1, q, 14); }
    }
    g_running = 1;
    if (o_pad) at(3000000, A_CALL, 0, 0, 0);
    if (o_ds_off) at(o_ds_off * 1000, A_DSOFF, 0, 0, 0);
    at(o_stop * 1000, A_STOP, 0, 0, 0);

    finish(((int (*)(void))(BASE + 0x15a10))());
    return 0;
}

static int g_fails;
static void check(int ok, const char *what) { printf("  %s  %s\n", ok ? "ok  " : "FAIL", what); if (!ok) g_fails++; }

static void finish(int ret)
{
    char name[600];
    FILE *f;
    size_t n = 0;
    int k;

    g_running = 0;
    snprintf(name, sizeof name, "%s/anypad.log", g_dir);
    if ((f = fopen(name, "rb"))) { n = fread(g_file, 1, sizeof g_file - 1, f); fclose(f); }
    g_file[n] = 0;
    if (o_verbose) printf("%s", g_file);
    printf("main returned %d after %ld ms\n", ret, g_us / 1000 - 1000000);
    printf("chip: opened %d, uninit %d with %d event and %d ACL reads still pending, closed %d; %d commands, %d reads started, %d stops\n",
           k_open, k_uninit, k_uninit_pending[0], k_uninit_pending[1], k_closed, g_cmds, k_started, k_stops);
    printf("pad: %d reports, %d with 0x11 output, full %d; PS5 read %d events and %d ACL packets\n", d_reports, d_sent11, d_full, ps_ev, ps_acl);
    printf("virtual pad: %d added, %d deleted, %d inserts; %d select calls, priority set to %d\n", v_adds, v_dels, v_inserts, g_selects, g_prio_set);
    if (v_n) {
        long acc = 0, q50 = -1, q99 = -1;
        for (k = 0; k < 64; k++) { acc += v_hist[k]; if (q50 < 0 && acc * 2 >= v_n) q50 = k * 50; if (q99 < 0 && acc * 100 >= v_n * 99) q99 = k * 50; }
        printf("delay (arrival in the kernel -> insert): %ld reports, average %ld us, half under %ld us, 99 %% under %ld%s us, longest %ld us; %d states not sent\n",
               v_n, v_sum / v_n, q50 + 50, q99 + 50, q99 + 50 >= 3200 ? "+" : "", v_max, v_missed);
    }
    if (o_ov) {
        const char *want = getenv("OVERLAY");
        ov_hear();
        printf("overlay: %zu bytes to the loader %ld ms after the start; %d messages of the pad (%d not the newest state), %d goodbye(s) of pads, %d of AnyPad\n",
               ov_len, ov_len ? (ov_t0 - 1000000000L) / 1000 : 0, ov_n, ov_late, ov_gone, ov_bye);
        if (o_ov == 1 && o_stop >= 15000) {
            uint8_t *q = malloc(4u << 20);
            size_t m = 0;
            if (want && (f = fopen(want, "rb"))) { m = fread(q, 1, 4u << 20, f); fclose(f); }
            check(m > 300000 && m == ov_len && !memcmp(q, ov_elf, m) && ov_shut == 1, "the loader got the overlay whole");
            check(ov_t0 >= 1005000000L, "after the controllers had their time to come");
            if (!o_crash) check(ov_bye == 1, "the overlay is told that AnyPad closed");
        }
        if (o_ov == 2) check(!ov_len && strstr(g_file, "overlay: no payload loader took it (9021: 61, 9020: 61)"), "nobody took the overlay, and the log says so");
        if (o_pad && o_stop >= 15000) {
            check(ov_n > v_n / 4 && !ov_late, "the drawing hears of every state in time");
            if (!o_crash) check(ov_gone == v_adds, "and of the pad that left");
        }
    }
    if (!o_crash) {
        check(strstr(g_file, "] stopped") != NULL, "it came to its end (\"stopped\" in the log)");
        check(strstr(g_file, "original credentials restored") != NULL, "the credentials are restored");
        check(v_adds == v_dels, "every virtual pad is taken away");
    } else {
        check(strstr(g_file, "crashed: signal 11, code on the stack:") != NULL && g_timer, "the crash is in the log");
    }
    check(k_uninit == k_open && k_closed == k_open && !k_uninit_pending[0] && !k_uninit_pending[1], "the chip is given back with none of AnyPad's reads left in it");
    if (o_hold) {
        printf("held: %d inserts, at the end lx %d, r2 %d\n", v_held, v_lx, v_r2);
        check(v_held > 0, "the held trigger and stick reach the PS5");
        check(!v_let_go && v_r2 >= 250 && v_lx >= 250, "and stay held while the pad has nothing new to say");
    } else if (o_pad && o_stop >= 15000 && (!o_crash || o_crash >= 15000)) check(v_n > 100, "the controller drives the PS5");
    fflush(stdout);
    _exit(g_fails);
}
