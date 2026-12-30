#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <stdint.h>
#include <time.h>
void *(*const got_memset)(void *, int, size_t) = memset;
int (*const got_snprintf)(char *, size_t, const char *, ...) = snprintf;
FILE *(*const got_fopen)(const char *, const char *) = fopen;
int (*const got_fclose)(FILE *) = fclose;
char *(*const got_fgets)(char *, int, FILE *) = fgets;
char *(*const got_strchr)(const char *, int) = strchr;
size_t (*const got_strlen)(const char *) = strlen;
int (*const got_strncmp)(const char *, const char *, size_t) = strncmp;
int (*const got_sscanf)(const char *, const char *, ...) = sscanf;
int (*const got_strcmp)(const char *, const char *) = strcmp;
long g_now = 1000;
long fx6_now_ms(void) { return g_now; }
char g_last_log[512];
char g_all_log[1 << 20]; size_t g_all_len; int g_log_quiet;   /* every line, for the fix21 tests */
void fx6_log_line(const char *fmt, ...) { va_list ap; va_start(ap, fmt); vsnprintf(g_last_log, sizeof g_last_log, fmt, ap); va_end(ap);
    { size_t n = strlen(g_last_log); if (g_all_len + n + 2 < sizeof g_all_log) { memcpy(g_all_log + g_all_len, g_last_log, n); g_all_len += n; g_all_log[g_all_len++] = '\n'; g_all_log[g_all_len] = 0; } }
    if (!g_log_quiet || strncmp(g_last_log, "klog: ", 6) != 0) printf("[log] %s\n", g_last_log); }
int g_cmds[64][2]; unsigned char g_cmdp[64][8]; int g_ncmd;
int (*g_cmd_hook)(unsigned, const void *, int);
int fx6_send_cmd(void *h, unsigned op, const void *p, int len) { (void)h; if (g_cmd_hook) return g_cmd_hook(op, p, len); g_cmds[g_ncmd][0]=op; g_cmds[g_ncmd][1]=len; memcpy(g_cmdp[g_ncmd], p, len>8?8:len); g_ncmd++; return 1; }
int g_classic;
int fx6_host_pairing_classic(void *h) { (void)h; return g_classic; }
int g_lepoll;
void fx6_le_poll(void *h, long now) { (void)h; (void)now; g_lepoll++; }
int (*const got_remove)(const char *) = remove;
size_t (*const got_fwrite)(const void *, size_t, size_t, FILE *) = fwrite;
int32_t g_bind_ret, g_bind_user; uint64_t g_bind_dev; int g_nbind;
static int32_t fake_bind(uint64_t dev, int32_t user) { g_bind_dev = dev; g_bind_user = user; g_nbind++; return g_bind_ret; }
int32_t (*fx6_g_bind)(uint64_t, int32_t) = fake_bind;
int32_t g_main_user = 0x1000;
int32_t fx6_main_user(void) { return g_main_user; }
int g_resp_status; char g_resp_body[16384]; long g_resp_len;
void fx6_respond(void *client, int status, const char *ctype, const char *body, long len)
{ (void)client; (void)ctype; g_resp_status = status; g_resp_len = len; memcpy(g_resp_body, body, len); g_resp_body[len] = 0; }
struct fx_timespec { long tv_sec; long tv_nsec; };
long g_us = 5000000;
static int fake_clock(int c, struct fx_timespec *t) { (void)c; t->tv_sec = g_us / 1000000; t->tv_nsec = (g_us % 1000000) * 1000; return 0; }
int (*const got_clock_gettime)(int, struct fx_timespec *) = fake_clock;
int g_vp_slot; unsigned char g_vp_st[0x30]; int g_nvp;
int g_nrm, g_rm_slot = -1;               /* 1.0.2: pads that left */
void fx6_vpad_remove(int slot) { g_rm_slot = slot; g_nrm++; }
void fx6_vpad_update(int slot, const void *st) { g_vp_slot = slot; if (st) memcpy(g_vp_st, st, 0x2c); g_nvp++; }
/* fix6's host_t, only what rumble() reads: links[slot].out at slot * 0x18e8 + 0xf9c */
unsigned char g_host_mem[0x8000];
uint8_t *fx6_g_host = g_host_mem;
int g_set_slot = -1, g_nset, g_set_ret = 1; unsigned char g_set_out[6];
int fx6_host_set_output(void *h, int slot, const void *out)
{ (void)h; g_set_slot = slot; memcpy(g_set_out, out, 6); memmove(g_host_mem + slot * 0x18e8 + 0xf9c, out, 6); g_nset++; return g_set_ret; }
/* fix17 */
int g_nseal, g_seal_len; unsigned char g_seal_b1;
void fx6_crc32_seal_output(uint8_t *b, int len) { g_nseal++; g_seal_len = len; g_seal_b1 = b[1]; }
int g_nmeta;
void fx6_le_on_meta(void *h, const unsigned char *ev, int len) { (void)h; (void)ev; (void)len; g_nmeta++; }
unsigned g_usleep_last; int g_nusleep;
static int fake_usleep(unsigned us) { g_usleep_last = us; g_nusleep++; return 0; }
int (*const got_usleep)(unsigned) = fake_usleep;
/* fix19: fix6's pump and the event handlers the stub goes on to (never reached here) */
int g_npump;
void (*g_pump_hook)(void *, int);        /* 1.0.2: the Bluetooth simulator of test_ds.c */
void fx6_pump(void *h,int wait_ms) { g_npump++; if (g_pump_hook) g_pump_hook(h, wait_ms); }
void fx6_ev_none(void) {}
void fx6_ev_cc(void) {}
void fx6_ev_cs(void) {}
/* fix21: fake kernel log sources (FreeBSD errno values, as the PS5 has them) */
#define K_EAGAIN 35
#define K_EINPROGRESS 36
#define K_ECONNREFUSED 61
#define K_EBUSY 16
int g_kerrno;
static int *fake_error(void) { return &g_kerrno; }
int *(*const got___error)(void) = fake_error;
char *(*const got_strstr)(const char *, const char *) = strstr;
void *(*const got_malloc)(size_t) = malloc;
#define KFD_KLOG 100
#define KFD_MAX 140
int g_klog_err;                          /* 0: /dev/klog opens; else its errno */
int g_listen[65536 / 32];                /* ports that accept (bit set) */
int g_inprogress;                        /* connect answers EINPROGRESS */
int g_refuse_on_read[KFD_MAX];           /* read gives ECONNREFUSED once */
char *g_kq[KFD_MAX]; size_t g_kq_len[KFD_MAX], g_kq_pos[KFD_MAX];
int g_kopen[KFD_MAX], g_khup[KFD_MAX], g_kport[KFD_MAX], g_next_fd = KFD_KLOG + 1, g_nclose;
void k_reset(void)
{
    int i;
    for (i = 0; i < KFD_MAX; i++) { free(g_kq[i]); g_kq[i] = 0; g_kq_len[i] = g_kq_pos[i] = 0; g_kopen[i] = g_khup[i] = g_kport[i] = 0; g_refuse_on_read[i] = 0; }
    memset(g_listen, 0, sizeof g_listen); g_klog_err = 0; g_inprogress = 0; g_next_fd = KFD_KLOG + 1; g_nclose = 0;
}
void k_listen(int port) { g_listen[port / 32] |= 1 << (port % 32); }
int k_fd_of_port(int port) { int i; for (i = 0; i < KFD_MAX; i++) if (g_kopen[i] && g_kport[i] == port) return i; return -1; }
void k_push(int fd, const char *s)
{
    size_t n = strlen(s);
    if (fd < 0) return;
    g_kq[fd] = realloc(g_kq[fd], g_kq_len[fd] + n);
    memcpy(g_kq[fd] + g_kq_len[fd], s, n); g_kq_len[fd] += n;
}
int (*g_open_hook)(const char *, int);
static int fake_open(const char *p, int fl, ...)
{
    if (g_open_hook) return g_open_hook(p, fl);
    if (strcmp(p, "/dev/klog") != 0) { g_kerrno = 2; return -1; }
    if (g_klog_err) { g_kerrno = g_klog_err; return -1; }
    g_kopen[KFD_KLOG] = 1; g_kport[KFD_KLOG] = 0;
    return KFD_KLOG;
}
int (*const got_open)(const char *, int, ...) = fake_open;
static long fake_read(int fd, void *buf, size_t n)
{
    size_t k;
    if (fd < 0 || fd >= KFD_MAX || !g_kopen[fd]) { g_kerrno = 9; return -1; }
    if (g_refuse_on_read[fd]) { g_refuse_on_read[fd] = 0; g_kerrno = K_ECONNREFUSED; return -1; }
    if (g_kq_pos[fd] >= g_kq_len[fd]) {
        if (g_khup[fd]) return 0;
        g_kerrno = K_EAGAIN; return -1;
    }
    k = g_kq_len[fd] - g_kq_pos[fd]; if (k > n) k = n;
    memcpy(buf, g_kq[fd] + g_kq_pos[fd], k); g_kq_pos[fd] += k;
    return (long)k;
}
long (*const got_read)(int, void *, size_t) = fake_read;
int (*g_close_hook)(int);
static int fake_close(int fd) { if (g_close_hook) return g_close_hook(fd); if (fd >= 0 && fd < KFD_MAX) g_kopen[fd] = 0; g_nclose++; return 0; }
int (*const got_close)(int) = fake_close;
int g_ktype[KFD_MAX];                    /* v2: 1 TCP, 2 UDP */
static int fake_socket(int d, int t, int p)
{
    int i = g_next_fd;
    (void)d; (void)p;
    if (i >= KFD_MAX) for (i = KFD_KLOG + 1; g_kopen[i]; i++) if (i == KFD_MAX - 1) { g_kerrno = 24; return -1; }
    if (i == g_next_fd) g_next_fd++;
    g_kopen[i] = 1; g_kport[i] = -1; g_ktype[i] = t;
    return i;
}
int (*const got_socket)(int, int, int) = fake_socket;
static int fake_connect(int fd, const void *sa, unsigned len)
{
    const unsigned char *s = sa;
    int port = s[2] << 8 | s[3];
    if (len != 16 || s[1] != 2 || s[4] != 127 || s[5] || s[6] || s[7] != 1) { g_kerrno = 22; return -1; }
    g_kport[fd] = port;
    if (g_ktype[fd] == 2) return 0;      /* UDP: nobody has to be there */
    if (!(g_listen[port / 32] & (1 << (port % 32)))) {
        if (g_inprogress) { g_refuse_on_read[fd] = 1; g_kerrno = K_EINPROGRESS; return -1; }
        g_kerrno = K_ECONNREFUSED; return -1;
    }
    if (g_inprogress) { g_kerrno = K_EINPROGRESS; return -1; }
    return 0;
}
int (*const got_connect)(int, const void *, unsigned) = fake_connect;
/* v2: ports somebody holds, what goes out through UDP, and a payload loader on TCP */
int g_held[65536 / 32];
static int fake_bind_port(int fd, const void *sa, unsigned len)
{
    const unsigned char *s = sa;
    int port = s[2] << 8 | s[3];
    if (len != 16 || s[1] != 2 || s[4] != 127 || s[7] != 1) { g_kerrno = 22; return -1; }
    if (g_held[port / 32] & (1 << (port % 32))) { g_kerrno = 48; return -1; }
    g_kport[fd] = port;
    return 0;
}
int (*const got_bind)(int, const void *, unsigned) = fake_bind_port;
void k_hold(int port, int on) { if (on) g_held[port / 32] |= 1 << (port % 32); else g_held[port / 32] &= ~(1 << (port % 32)); }
struct { int port, len; unsigned char b[64]; } g_dg[4096]; int g_ndg;
char *g_tcp; size_t g_tcp_len, g_tcp_room = 1u << 30; int g_tcp_port, g_nsend, g_send_flags; int (*g_send_hook)(int, size_t);
static long fake_send(int fd, const void *b, size_t n, int flags)
{
    g_send_flags = flags;
    if (fd < 0 || fd >= KFD_MAX || !g_kopen[fd]) { g_kerrno = 9; return -1; }
    if (g_ktype[fd] == 2) {
        if (g_ndg < 4096 && n <= 64) { g_dg[g_ndg].port = g_kport[fd]; g_dg[g_ndg].len = (int)n; memcpy(g_dg[g_ndg++].b, b, n); }
        return (long)n;
    }
    g_nsend++;
    if (g_send_hook) { int e = g_send_hook(g_kport[fd], n); if (e) { g_kerrno = e; return -1; } }
    if (g_refuse_on_read[fd]) { g_kerrno = K_ECONNREFUSED; return -1; }
    if (!g_tcp_room) { g_kerrno = K_EAGAIN; return -1; }
    if (n > g_tcp_room) n = g_tcp_room;
    g_tcp_room -= n;
    g_tcp = realloc(g_tcp, g_tcp_len + n); memcpy(g_tcp + g_tcp_len, b, n); g_tcp_len += n; g_tcp_port = g_kport[fd];
    return (long)n;
}
long (*const got_send)(int, const void *, size_t, int) = fake_send;
static int fake_fcntl(int fd, int cmd, ...) { (void)fd; return cmd == 3 ? 2 : 0; }
int (*const got_fcntl)(int, int, ...) = fake_fcntl;
long g_msgbuf_us;                         /* 1.0.2: how long one copy of it takes */
char *g_msgbuf; int g_msgbuf_err = -1, g_msgbuf_names, g_msgbuf_reads, g_msgbuf_noname;   /* err -1: its size query says ENOENT */
size_t g_msgbuf_len;
void k_msgbuf(const char *s, size_t n) { free(g_msgbuf); g_msgbuf = malloc(n + 1); memcpy(g_msgbuf, s, n); g_msgbuf[n] = 0; g_msgbuf_len = n; }
static int fake_sysctl(const int *mib, unsigned n, void *old, size_t *oldlen, const void *nw, size_t nwlen)
{
    if (n == 2 && mib[0] == 0 && mib[1] == 3) {
        g_msgbuf_names++;
        if (g_msgbuf_noname || nwlen != 11 || memcmp(nw, "kern.msgbuf", 11) != 0) { g_kerrno = 2; return -1; }
        if (*oldlen < 2 * sizeof(int)) { g_kerrno = 12; return -1; }
        ((int *)old)[0] = 1; ((int *)old)[1] = 777; *oldlen = 2 * sizeof(int); return 0;
    }
    if (n == 2 && mib[0] == 1 && mib[1] == 777) {
        if (g_msgbuf_err == -1) { g_kerrno = 2; return -1; }
        if (g_msgbuf_err > 0) { g_kerrno = g_msgbuf_err; return -1; }
        if (!old) { *oldlen = g_msgbuf_len; return 0; }
        if (*oldlen < g_msgbuf_len) { memcpy(old, g_msgbuf, *oldlen); g_kerrno = 12; return -1; }
        memcpy(old, g_msgbuf, g_msgbuf_len); *oldlen = g_msgbuf_len; g_msgbuf_reads++;
        if (g_msgbuf_us) { g_us += g_msgbuf_us; g_now = g_us / 1000; }
        return 0;
    }
    g_kerrno = 2; return -1;
}
int (*const got_sysctl)(const int *, unsigned, void *, size_t *, const void *, size_t) = fake_sysctl;
int fx6_g_log_fd = -1, fx6_g_pending = -1, fx6_g_matches;
uint64_t fx6_g_match_dev;
long fx6_g_t_match;
uint8_t fx6_g_slot[4 * 0x68] __attribute__((aligned(16)));
/* fix22: fix6's USB ops (cmd, next_event, next_acl), xfer_start, db_find, addr_str, ioctl */
#include <stdarg.h>
int g_nopcmd; unsigned g_opcmd[64]; uint8_t g_opcmd_p[64][8]; int g_opcmd_len[64];
int (*g_opcmd_hook)(unsigned, const uint8_t *, int);
int fx6_op_cmd(void *ctx, unsigned op, const void *p, int len)
{ (void)ctx; if (g_opcmd_hook) return g_opcmd_hook(op, p, len); if (g_nopcmd < 64) { g_opcmd[g_nopcmd] = op; g_opcmd_len[g_nopcmd] = len;
    memset(g_opcmd_p[g_nopcmd], 0, 8); if (p && len > 0) memcpy(g_opcmd_p[g_nopcmd], p, (size_t)(len < 8 ? len : 8)); }
  g_nopcmd++; return 1; }
uint8_t g_ev[300]; int g_ev_len;
int fx6_op_next_event(void *ctx, uint8_t *out, int max) { int n = g_ev_len; (void)ctx; if (n > max) return 0; memcpy(out, g_ev, (size_t)n); g_ev_len = 0; return n; }
uint8_t g_acl[64]; int g_acl_len;
int fx6_op_next_acl(void *ctx, uint8_t *out, int max) { int n = g_acl_len; (void)ctx; if (n > max) return 0; memcpy(out, g_acl, (size_t)n); g_acl_len = 0; return n; }
int g_nxs, g_xs_ix[256], g_xs_len[256];
int g_naclsend;
int fx6_op_acl_send(void *ctx, const uint8_t *pkt, int len) { (void)ctx; (void)pkt; (void)len; g_naclsend++; return 1; }
const char fx6_text[0x4000];              /* 1.0.2: fix6's texts start here */
int g_nnotify; char g_notify[512];       /* 1.0.2: lines on the PS5's screen */
void fx6_notify(const char *fmt, ...) { va_list ap; va_start(ap, fmt); vsnprintf(g_notify, sizeof g_notify, fmt, ap); va_end(ap); g_nnotify++; }
int (*g_xfer_hook)(int);
int fx6_xfer_start(void *ctx, int index, int length)
{ if (g_xfer_hook) { ((uint8_t *)ctx)[0x11708 + index] = 1; return g_xfer_hook(index); } if (g_nxs < 256) { g_xs_ix[g_nxs] = index; g_xs_len[g_nxs] = length; } g_nxs++; ((uint8_t *)ctx)[0x11708 + index] = 1; return 1; }
uint8_t g_db[4][0x3a]; int g_db_n;
const uint8_t *fx6_db_find(void *h, const uint8_t *a)
{ int i; (void)h; for (i = 0; i < g_db_n; i++) if (memcmp(g_db[i], a, 6) == 0) return g_db[i]; return NULL; }
const char *fx6_addr_str(const uint8_t *a)
{ static char b[4][18]; static int k; k = (k + 1) & 3;
  snprintf(b[k], sizeof b[k], "%02x:%02x:%02x:%02x:%02x:%02x", a[5], a[4], a[3], a[2], a[1], a[0]); return b[k]; }
int g_nioctl, g_ioctl_ix[256], g_ioctl_fd; unsigned long g_ioctl_req[256];
int g_ioctl_rt[256], g_fail_rt = -1;    /* fix23: USB_DO_REQUEST's bmRequestType; one the chip refuses */
int (*g_ioctl_hook)(unsigned long, void *);
static int fake_ioctl(int fd, unsigned long req, ...)
{ va_list ap; uint8_t *ix; int dr = req == 0xc018556fUL; va_start(ap, req); ix = va_arg(ap, uint8_t *); va_end(ap);
  if (g_ioctl_hook) return g_ioctl_hook(req, ix);
  if (g_nioctl < 256) { g_ioctl_req[g_nioctl] = req; g_ioctl_ix[g_nioctl] = *ix; g_ioctl_rt[g_nioctl] = dr ? ix[13] : -1; }
  g_nioctl++; g_ioctl_fd = fd; return dr && g_fail_rt >= 0 && ix[13] == g_fail_rt ? -1 : 0; }
int (*const got_ioctl)(int, unsigned long, ...) = fake_ioctl;
/* fix23: fix6's usb_ctx (the device descriptor) and its diag */
uint8_t fx6_g_ctx[0x34330] __attribute__((aligned(16)));
int g_ndiag; void *g_diag_ctx;
void fx6_op_diag(void *ctx) { g_ndiag++; g_diag_ctx = ctx; }
/* 1.0.3: the raw system call, the end of the program and its log file */
long (*g_sys_hook)(long, long, long, long, long, long);
int g_nsys;
long fx6_syscall(long n, long a, long b, long c, long d, long e) { g_nsys++; return g_sys_hook ? g_sys_hook(n, a, b, c, d, e) : 78; }
int g_nhclose, g_nopclose, g_nreap, g_nwebpoll, g_nflush;
int (*g_reap_hook)(void *);
void (*g_hclose_hook)(void *);
void fx6_host_close(void *h) { g_nhclose++; if (g_hclose_hook) g_hclose_hook(h); }
void fx6_op_close(void *ctx) { (void)ctx; g_nopclose++; }
int fx6_reap(void *ctx) { g_nreap++; return g_reap_hook ? g_reap_hook(ctx) : 0; }
void fx6_web_poll(void *w) { (void)w; g_nwebpoll++; }
FILE *fx6_g_log;
static int fake_fflush(FILE *f) { (void)f; g_nflush++; return 0; }
int (*const got_fflush)(FILE *) = fake_fflush;
void (*g_sig[32])(int);
static void (*fake_signal(int s, void (*h)(int)))(int) { g_sig[s & 31] = h; return 0; }
void (*(*const got_signal)(int, void (*)(int)))(int) = fake_signal;
/* v2-fix4: USB / 2.4G / Xbox / external BT dongle shim symbols */
void *(*const got_memcpy)(void *, const void *, size_t) = memcpy;
int g_nvp_add, g_vp_add_slot = -1, g_vp_add_ret = 1;
uint16_t g_vp_add_vid, g_vp_add_pid;
char g_vp_add_name[64];
int fx6_vpad_add(int slot, const void *info)
{
    const uint8_t *p = info;
    g_nvp_add++;
    g_vp_add_slot = slot;
    if (p) {
        g_vp_add_vid = (uint16_t)(p[0] | (p[1] << 8));
        g_vp_add_pid = (uint16_t)(p[2] | (p[3] << 8));
        const char *nm = *(const char *const *)(p + 8);
        snprintf(g_vp_add_name, sizeof g_vp_add_name, "%s", nm ? nm : "");
    }
    return g_vp_add_ret;
}
int g_nhpg;
int fx6_host_pad_get(void *h, int slot, void *info, void *st)
{ (void)h; (void)slot; (void)info; (void)st; g_nhpg++; return 0; }
/* v3: what fx_kernel_init_14xx fills in, and where it goes on to (never reached here) */
uint64_t fx6_ktext_base, fx6_kdata_base, fx6_kallproc, fx6_ksec_flags, fx6_krootvnode;
void fx6_kinit_tail(void) { abort(); }
void fx6_kinit_fail(void) { abort(); }
uint8_t fx6_k_profiles[4 * 0x40];
const void *fx6_profile_find(unsigned vid, unsigned pid)
{
    if (vid == 0x045e && (pid == 0x02e0 || pid == 0x02fd || pid == 0x0b05 || pid == 0x0b13 || pid == 0x0b20 || pid == 0x0b22))
        return fx6_k_profiles + 2 * 0x40;
    return NULL;
}
