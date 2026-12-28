/* Runs code of an AnyPad ELF on this x86-64 PC: fix6's real vpad_update/send_frame and,
 * for fix13, the injected code reached through the patched jumps (on_state ->
 * fx_on_state, web_poll's 404 -> fx_route), with its constants in the new segment;
 * for fix17 also fix6's PS4 report builders (rate byte + CRC) and the LE / USB hooks.
 * Every PT_LOAD segment is copied to one RWX mapping at BASE + va, the way elfldr lays
 * them out (the code is position independent: rip-relative). now_ms (va 0x0) and
 * log_line (va 0xf0) are replaced by jumps to stubs here; the GOT slots the code uses
 * point at this PC's libc or at stubs that record what the PS5 would get.
 * usage: run_vpad AnyPad.elf [scratch dir]  (x86-64 with AVX2/BMI1, Linux)
 *        the scratch dir stands in for /data/anypad (fix13 checks only) */
#define _GNU_SOURCE
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <signal.h>
#include <sys/mman.h>
#include <time.h>

#define BASE      ((uint8_t *)0x200000000ULL)
#define ELF_MAX   0x400000
#define CHECK(c, what) do { int ok_ = !!(c); printf("  %s  %s\n", ok_ ? "ok  " : "FAIL", what); if (!ok_) fail++; } while (0)
#define SPAN      0x400000
#define G_SLOT    0x98a50
#define SLOT_SZ   0x68
#define VPAD_UPD  0x15070
#define GOT_CLOCK 0x2baf0
#define GOT_INSERT 0x2bd80
#define NEW_LO    0x1f620              /* the new code after fix6's .text (up to 1.0.1: 0x20500) */

static long g_ms = 100000;
static char g_dir[512];                 /* stands in for /data/anypad */
static int g_status; static char g_body[4096];
static char g_raw[0x10000], g_ctype[128]; static long g_len;   /* 1.0.2: a language file is not text */
static int g_nout, g_out_slot; static unsigned char g_out[6];
static uint32_t g_sent;                 /* buttons of the last frame */
static uint8_t g_sticks[4];             /* and its lx ly rx ry */
static int g_nsent, g_nshortcut;
static char g_log[256];
static char g_logall[1 << 20]; static size_t g_logall_len;     /* fix21: every line */

static long stub_now_ms(void) { return g_ms; }
static void stub_log(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(g_log, sizeof g_log, fmt, ap);
    va_end(ap);
    { size_t k = strlen(g_log); if (g_logall_len + k + 2 < sizeof g_logall) { memcpy(g_logall + g_logall_len, g_log, k); g_logall_len += k; g_logall[g_logall_len++] = '\n'; g_logall[g_logall_len] = 0; } }
    if (strstr(g_log, "shortcut")) g_nshortcut++;
}
static int stub_clock(int c, struct timespec *t) { (void)c; t->tv_sec = g_ms / 1000; t->tv_nsec = g_ms % 1000 * 1000000L; return 0; }
static const char *redirect(const char *path, char *buf, size_t n)
{
    if (strncmp(path, "/data/anypad/", 13) != 0) return "/nonexistent/anypad-file";
    snprintf(buf, n, "%s/%s", g_dir, path + 13);
    return buf;
}
static FILE *stub_fopen(const char *path, const char *mode) { char b[600]; return fopen(redirect(path, b, sizeof b), mode); }
static int stub_remove(const char *path) { char b[600]; return remove(redirect(path, b, sizeof b)); }
static void stub_respond(void *client, int status, const char *ctype, const char *body, long len)
{
    (void)client;
    snprintf(g_ctype, sizeof g_ctype, "%s", ctype);
    g_len = len;
    if (len > 0 && len <= (long)sizeof g_raw) memcpy(g_raw, body, (size_t)len);
    g_status = status;
    if (len < 0 || len >= (long)sizeof g_body) len = sizeof g_body - 1;
    memcpy(g_body, body, (size_t)len);
    g_body[len] = 0;
}
static int stub_set_output(void *h, int slot, const unsigned char *out) { (void)h; g_out_slot = slot; memcpy(g_out, out, 6); g_nout++; return 1; }
static int g_nnotes; static char g_note[256];      /* 1.0.2: lines on the PS5's screen */
static void stub_notify(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(g_note, sizeof g_note, fmt, ap);
    va_end(ap);
    g_nnotes++;
}
/* 1.0.3: fix6's raw system call (0x16320), as the PS5 answers it: the errno comes back as a
 * positive number. g_sysmode: 0 select() is refused, 1 a transfer ended, 2 the time is over. */
static int g_sysmode, g_nsel, g_nsys, g_sel_fd = -1, g_rtprio = 767, g_rtset; static long g_sel_us;
static void (*g_sig[32])(int);
static long stub_syscall(long n, long a, long b, long c, long d, long e)
{
    g_nsys++;
    if (n == 93) {                                      /* select(nfds, rd, wr, ex, timeout) */
        uint64_t *rd = (uint64_t *)b, *wr = (uint64_t *)c;
        int fd = (int)a - 1;
        g_nsel++; g_sel_fd = fd; g_sel_us = ((long *)e)[1];
        (void)d;
        if (!g_sysmode) return 78;                      /* ENOSYS */
        rd[0] = rd[1] = wr[0] = wr[1] = 0;
        if (g_sysmode == 1) { wr[fd >> 6] = 1ull << (fd & 63); return 1; }
        return 0;
    }
    if (n == 466) {                                     /* rtprio_thread(function, lwpid, rtp) */
        uint16_t *t = (uint16_t *)c;
        if (a == 0) { t[0] = 2; t[1] = (uint16_t)g_rtprio; } else { g_rtset = t[0] << 16 | t[1]; g_rtprio = t[1]; }
        return 0;
    }
    return 78;
}
static void (*stub_signal(int n, void (*h)(int)))(int) { g_sig[n & 31] = h; return SIG_DFL; }
static int g_nflush;
static int stub_fflush(FILE *f) { (void)f; g_nflush++; return 0; }
static int stub_insert(int handle, const void *data) { (void)handle; memcpy(&g_sent, data, 4); memcpy(g_sticks, (const uint8_t *)data + 4, 4); g_nsent++; return 0; }

static void jmp_to(uint8_t *at, void *target)          /* movabs rax, target; jmp rax */
{
    at[0] = 0x48; at[1] = 0xB8; memcpy(at + 2, &target, 8); at[10] = 0xFF; at[11] = 0xE0;
}

static uint8_t *slot(int s) { return BASE + G_SLOT + s * SLOT_SZ; }
typedef void (*vpad_update_t)(int, const void *);

static void press(int s, uint32_t buttons)
{
    uint8_t st[0x40];
    memset(st, 0, sizeof st);
    memcpy(st, &buttons, 4);
    st[4] = st[5] = st[6] = st[7] = 128;
    g_ms += 4;
    ((vpad_update_t)(BASE + VPAD_UPD))(s, st);
}

/* fix13's injected code, entered the way fix6 enters it */
typedef void (*on_state_t)(void *, int, const void *);
typedef void (*route_t)(void *, int, const char *, const char *, long, char *);
static uint64_t target(uint64_t va, int at)                 /* e8/e9 rel32 at va + at */
{
    int32_t rel; memcpy(&rel, BASE + va + at + 1, 4);
    return va + at + 5 + (int64_t)rel;
}
static void state_st(int s, uint32_t buttons, uint8_t lx, uint8_t ly, uint8_t rx, uint8_t ry)
{
    uint8_t st[0x40];
    memset(st, 0, sizeof st);
    memcpy(st, &buttons, 4);
    st[4] = lx; st[5] = ly; st[6] = rx; st[7] = ry;
    g_ms += 4;
    ((on_state_t)(BASE + 0x162d0))(NULL, s, st);
}
static void state(int s, uint32_t buttons)
{
    uint8_t st[0x40];
    memset(st, 0, sizeof st);
    memcpy(st, &buttons, 4);
    st[4] = st[5] = st[6] = st[7] = 128;
    g_ms += 4;
    ((on_state_t)(BASE + 0x162d0))(NULL, s, st);           /* on_state, patched to jump */
}
static uint64_t g_route;
static void req(const char *method, const char *path)
{
    static char fr[0x400];
    char *frame = fr + 0x300;
    memset(fr, 0, sizeof fr);
    strcpy(frame - 0x1d0, path);
    strcpy(frame - 0x48, method);
    g_status = 0; g_body[0] = 0;
    ((route_t)(BASE + g_route))(NULL, 404, "application/json", "", 0, frame);
}
static int fix17(const char *dir);
static int fix18(const char *dir);
static int fix19(const char *dir);
static int injected(const char *dir)
{
    int fail = 0;
    char p[600];
    uint64_t stub = target(0xf770, 0);                     /* web_poll's 404 call */
#define GOT(va, fn) do { void *f_ = (void *)(fn); memcpy(BASE + (va), &f_, 8); } while (0)
    GOT(0x2bb50, memset); GOT(0x2baf8, snprintf); GOT(0x2bb00, stub_fopen); GOT(0x2bb08, fclose);
    GOT(0x2bb68, fgets); GOT(0x2bb60, strchr); GOT(0x2bb70, strlen); GOT(0x2bb78, strncmp);
    GOT(0x2bb80, sscanf); GOT(0x2bb88, strcmp); GOT(0x2bb18, stub_remove); GOT(0x2bb90, fwrite);
    jmp_to(BASE + 0x10120, (void *)stub_respond);
    snprintf(g_dir, sizeof g_dir, "%s", dir);
    snprintf(p, sizeof p, "%s/touchpad", dir); remove(p);
    snprintf(p, sizeof p, "%s/deadzone", dir); remove(p);
    snprintf(p, sizeof p, "%s/sticks", dir); remove(p);
    CHECK(BASE[stub] == 0x49 && BASE[stub + 3] == 0xE9, "web_poll's 404 goes to the route stub");
    g_route = target(stub, 3);
    printf(" fix13 injected code (fx_on_state 0x%llx, fx_route 0x%llx):\n",
           (unsigned long long)target(0x162d0, 0), (unsigned long long)g_route);

    /* touchpad button: set from the page, used on the next report of a pad */
    req("GET", "/api/touchpad"); CHECK(g_status == 200 && strcmp(g_body, "{\"tp\":0}") == 0, "GET /api/touchpad: off");
    state(1, 0x1); CHECK(g_sent == 0x1, "off: Create reaches the PS5 as Create");
    state(1, 0);
    req("POST", "/api/touchpad?mode=1"); CHECK(g_status == 200 && strcmp(g_body, "{\"tp\":1}") == 0, "POST /api/touchpad?mode=1");
    { FILE *f; char b[16] = ""; snprintf(p, sizeof p, "%s/touchpad", dir);
      CHECK((f = fopen(p, "r")) && fgets(b, sizeof b, f) && strcmp(b, "1\n") == 0, "kept in /data/anypad/touchpad"); if (f) fclose(f); }
    state(1, 0x1); CHECK(g_sent == 0x100000, "Create is the touchpad click");
    state(1, 0x4001); CHECK(g_sent == 0x104000, "with X held too");
    state(1, 0);
    req("POST", "/api/touchpad?mode=9"); CHECK(g_status == 400, "a bad mode is refused");
    req("POST", "/api/touchpad?mode=0"); state(1, 0x1); CHECK(g_sent == 0x1, "mode 0: Create again");
    state(1, 0);

    /* the page's own errors go to the log (fix16) */
    req("POST", "/api/note?erro%3A%20x%0Ay%C3%A9");
    CHECK(g_status == 200 && strcmp(g_body, "{\"ok\":1}") == 0 && strcmp(g_log, "page: erro: x y\xc3\xa9") == 0,
          "POST /api/note writes the page's line to the log");
    req("GET", "/api/note?x"); CHECK(g_status == 404, "GET /api/note is not a route");

    /* precision data, tapped buttons kept between two requests */
    req("GET", "/api/precision?slot=1&since=0");
    state(1, 0x4000); state(1, 0); state(1, 0x20);
    req("GET", "/api/precision?slot=1&since=0");
    CHECK(g_status == 200 && strstr(g_body, "\"b\":32,\"bs\":16416,") && strstr(g_body, "\"s\":[") &&
          g_body[strlen(g_body) - 1] == '}', "GET /api/precision: JSON with b and bs");
    printf("   %.110s...\n", g_body);
    state(1, 0);

    /* vibration: the real host_set_output first (no pad link: refused), then a stub */
    *(uint64_t *)(BASE + 0x99038) = 0;
    req("POST", "/api/rumble?slot=1&s=200&w=90"); CHECK(g_status == 200 && strcmp(g_body, "{\"slot\":1,\"ok\":0}") == 0, "no Bluetooth: ok 0");
    { static uint8_t host[4 * 0x18e8];
      memcpy(host + 0x18e8 + 0xf9c, "\x00\x00\x10\x20\x30\x02", 6);
      *(uint64_t *)(BASE + 0x99038) = (uint64_t)host;
      req("POST", "/api/rumble?slot=1&s=200&w=90"); CHECK(strcmp(g_body, "{\"slot\":1,\"ok\":0}") == 0, "fix6's host_set_output: pad not linked, ok 0");
      jmp_to(BASE + 0x9290, (void *)stub_set_output);
      req("POST", "/api/rumble?slot=1&s=200&w=90");
      CHECK(strcmp(g_body, "{\"slot\":1,\"ok\":1}") == 0 && g_out_slot == 1 && memcmp(g_out, "\xc8\x5a\x10\x20\x30\x02", 6) == 0,
            "linked pad: motors set, light bar kept");
      g_ms += 1600; req("GET", "/api/touchpad");
      CHECK(g_nout == 2 && g_out[0] == 0 && g_out[1] == 0, "stops by itself after 1.5 s (on a page request)");
      req("POST", "/api/rumble?slot=4&s=1&w=1"); CHECK(g_status == 400, "a bad slot is refused");
      *(uint64_t *)(BASE + 0x99038) = 0; }
    if (BASE[0x127a0] == 0xE8) fail += fix17(dir);
    req("GET", "/api/sticks");
    if (g_status == 200) fail += fix18(dir);
    req("GET", "/api/send");
    if (g_status == 200) fail += fix19(dir);
    return fail;
}

/* fix18: each stick on its own, as the PS5 gets it (fix6's send_frame -> insert) */
static int fix18(const char *dir)
{
    int fail = 0;
    char p[600];
    FILE *f = NULL;

    snprintf(p, sizeof p, "%s/sticks", dir);
    printf(" fix18 (sticks):\n");
    CHECK(strcmp(g_body, "{\"st\":[0,0,100,0,0,100]}") == 0, "GET /api/sticks: all off");
    state_st(1, 0, 200, 60, 131, 128);
    CHECK(memcmp(g_sticks, "\xc8\x3c\x83\x80", 4) == 0, "all off: the PS5 gets the sticks as they came");
    req("POST", "/api/sticks?v=10,0,100,0,15,80");
    CHECK(g_status == 200 && strcmp(g_body, "{\"st\":[10,0,100,0,15,80]}") == 0, "POST /api/sticks?v=10,0,100,0,15,80");
    { char l[64] = "";
      CHECK((f = fopen(p, "r")) && fgets(l, sizeof l, f) && strcmp(l, "10 0 100 0 15 80\n") == 0, "kept in /data/anypad/sticks"); if (f) fclose(f); }
    state_st(1, 0, 135, 128, 135, 128);
    printf("   left 135 -> %u, right 135 -> %u\n", g_sticks[0], g_sticks[2]);
    CHECK(g_sticks[0] == 128 && g_sticks[1] == 128, "left: inside its 10 % dead zone, rests");
    CHECK(g_sticks[2] >= 147 && g_sticks[2] <= 160 && g_sticks[3] == 128, "right: no dead zone of its own, a light touch starts past 15 %");
    state_st(1, 0, 128, 128, 230, 128);
    CHECK(g_sticks[2] == 255, "right: 80 % reach already is the edge");
    state_st(1, 0, 129, 127, 129, 127);
    CHECK(memcmp(g_sticks, "\x80\x80\x80\x80", 4) == 0, "both let go: centre (anti-dead zone keeps 2 % of rest)");
    req("POST", "/api/deadzone?v=4"); CHECK(strcmp(g_body, "{\"dz\":4}") == 0, "old page's /api/deadzone still works");
    req("GET", "/api/sticks"); CHECK(strcmp(g_body, "{\"st\":[4,0,100,4,15,80]}") == 0, "...and sets both dead zones");
    req("POST", "/api/sticks?v=0,0,100,0,15,49"); CHECK(g_status == 400, "a bad value is refused");
    req("POST", "/api/sticks?v=0,0,100,0,0,100");
    CHECK(g_status == 200 && !(f = fopen(p, "r")), "all off: file gone"); if (f) fclose(f);
    state_st(1, 0, 200, 60, 131, 128);
    CHECK(memcmp(g_sticks, "\xc8\x3c\x83\x80", 4) == 0, "and the sticks pass untouched again");
    return fail;
}

/* fix17: less delay. fix6's own ds4_output / ds4_init build the PS4 pad's report 0x11;
 * its byte 1 (0xC0 | ms between reports) now comes from fx_ds4_seal, and the real CRC
 * still closes the report. The LE and USB hooks are entered through the patched calls. */
static uint32_t crc32_ds4(const uint8_t *b, int n)          /* 0xA2, then the report */
{
    uint32_t c = 0xFFFFFFFFu; int i, k;
    for (i = -1; i < n; i++) {
        c ^= i < 0 ? 0xA2 : b[i];
        for (k = 0; k < 8; k++) c = c & 1 ? (c >> 1) ^ 0xEDB88320u : c >> 1;
    }
    return ~c;
}
static int report_ok(const uint8_t *b, int len, uint8_t b1)
{
    uint32_t c; memcpy(&c, b + len - 4, 4);
    return b[0] == 0x11 && b[1] == b1 && b[3] == 0xF3 && b[6] == 0x5a && b[7] == 0xc8 && b[8] == 0x10 &&
           c == crc32_ds4(b, len - 4);
}
static unsigned g_us_last; static int g_nus;
static int stub_usleep(unsigned us) { g_us_last = us; g_nus++; return 0; }
static unsigned g_cmd_op; static int g_cmd_len, g_ncmd; static uint8_t g_cmd_p[16];
static int stub_send_cmd(void *h, unsigned op, const uint8_t *p, int len)
{ (void)h; g_cmd_op = op; g_cmd_len = len; memcpy(g_cmd_p, p, len < 16 ? len : 16); g_ncmd++; return 1; }
static int g_nmeta;
static void stub_le_on_meta(void *h, const unsigned char *ev, int len) { (void)h; (void)ev; (void)len; g_nmeta++; }
typedef int (*ds4_output_t)(void *, const uint8_t *, uint8_t *, int);
typedef int (*ds4_init_t)(void *, int, const uint8_t *, uint8_t *, int);
typedef int (*send_cmd_t)(void *, unsigned, uint8_t *, int);
typedef void (*le_meta_t)(void *, const unsigned char *, int);
typedef void (*pump_sleep_t)(void);

/* where the injected code lives: .fx after fix6's .text, and fix6's dead bodies it fills */
static int in_new(uint64_t va)
{
    return (va >= NEW_LO && va < 0x24000) || (va >= 0x1e75 && va < 0x30e0) || (va >= 0x30e5 && va < 0x4d43) ||
           (va >= 0x14e26 && va < 0x1504a) || (va >= 0x10e80 && va < 0x1151b) || (va >= 0x155c0 && va < 0x15970) ||
           (va >= 0x163e0 && va < 0x171d0);
}
static int fix17(const char *dir)
{
    int fail = 0, len;
    char p[600];
    uint8_t out[6] = { 0xc8, 0x5a, 0x10, 0x20, 0x30, 0x02 }, b[80];
    uint64_t seal = target(0x12bc, 1), le_cmd = target(0xcec1, 1), le_meta = target(0x70c6, 1), pump = target(0x127a0, 0);

    snprintf(p, sizeof p, "%s/ds4_ms", dir); remove(p);
    printf(" fix17 (fx_ds4_seal 0x%llx, fx_le_send_cmd 0x%llx, fx_le_meta 0x%llx, fx_pump_sleep 0x%llx):\n",
           (unsigned long long)seal, (unsigned long long)le_cmd, (unsigned long long)le_meta, (unsigned long long)pump);
    CHECK(seal >= NEW_LO && seal < 0x24000 && target(0x1331, 1) == seal, "both PS4 report builders call fx_ds4_seal");
    CHECK(in_new(le_cmd) && in_new(le_meta) && le_cmd != 0xcec1 && le_meta != 0x70c6 &&
          in_new(pump) && BASE[0x127a5] == 0x90 && BASE[0x127a7] == 0x90, "LE and USB calls go to the new code");

    /* the PS4 report, built by fix6's code */
    memset(b, 0xEE, sizeof b);
    len = ((ds4_output_t)(BASE + 0x1260))(NULL, out, b, 78);
    CHECK(len == 78 && report_ok(b, 78, 0xC4), "ds4_output: report 0x11 asks for a report every 4 ms, CRC good");
    printf("   %02x %02x %02x %02x .. crc %02x%02x%02x%02x\n", b[0], b[1], b[2], b[3], b[77], b[76], b[75], b[74]);
    memset(b, 0xEE, sizeof b);
    len = ((ds4_init_t)(BASE + 0x12d0))(NULL, 0, out, b, 78);
    CHECK(len == 78 && report_ok(b, 78, 0xC4), "ds4_init: the same at connection");
    req("GET", "/api/ds4rate"); CHECK(g_status == 200 && strcmp(g_body, "{\"ds4\":0}") == 0, "GET /api/ds4rate: default");
    req("POST", "/api/ds4rate?v=2"); CHECK(g_status == 200 && strcmp(g_body, "{\"ds4\":2}") == 0, "POST /api/ds4rate?v=2");
    { FILE *f; char l[16] = "";
      CHECK((f = fopen(p, "r")) && fgets(l, sizeof l, f) && strcmp(l, "2\n") == 0, "kept in /data/anypad/ds4_ms"); if (f) fclose(f); }
    len = ((ds4_output_t)(BASE + 0x1260))(NULL, out, b, 78);
    CHECK(len == 78 && report_ok(b, 78, 0xC2), "the next report asks for every 2 ms, CRC good");
    req("POST", "/api/ds4rate?v=8"); len = ((ds4_init_t)(BASE + 0x12d0))(NULL, 0, out, b, 78);
    CHECK(report_ok(b, 78, 0xC8), "v=8: 8 ms, as fix6");
    req("POST", "/api/ds4rate?v=20"); CHECK(g_status == 400, "a bad value is refused");
    req("POST", "/api/ds4rate?v=0"); len = ((ds4_output_t)(BASE + 0x1260))(NULL, out, b, 78);
    CHECK(report_ok(b, 78, 0xC4) && !fopen(p, "r"), "v=0: back to 4 ms, file gone");
    len = ((ds4_output_t)(BASE + 0x1260))(NULL, out, b, 40);
    CHECK(len == 0, "a buffer too small still gets nothing");

    /* Bluetooth LE */
    CHECK(BASE[0xec14 + 5] == 6 && BASE[0xec14 + 3] == 6, "LE connect asks for 7.5 ms (min and max 6 x 1.25 ms)");
    jmp_to(BASE + 0x4dd0, (void *)stub_send_cmd);
    { uint8_t q[14] = { 0x41, 0x00, 6, 0, 12, 0, 0, 0, 200, 0, 0, 0, 0, 0 };
      ((send_cmd_t)(BASE + le_cmd))(NULL, 0x2013, q, 14);
      CHECK(g_ncmd == 1 && g_cmd_op == 0x2013 && g_cmd_len == 14 && g_cmd_p[2] == 6 && g_cmd_p[4] == 6 && g_cmd_p[8] == 200,
            "pad asks for 7.5..15 ms: the connection update uses 7.5 ms");
      printf("   log: %s\n", g_log); }
    { uint8_t q[4] = { 1, 2, 3, 4 };
      ((send_cmd_t)(BASE + le_cmd))(NULL, 0x0c03, q, 4); CHECK(g_ncmd == 2 && g_cmd_op == 0x0c03 && g_cmd_len == 4, "other commands pass as they are"); }
    jmp_to(BASE + 0xbfe0, (void *)stub_le_on_meta);
    { unsigned char ev[19] = { 0x01, 0x00, 0x41, 0x00, 0, 0, 1, 2, 3, 4, 5, 6, 6, 0, 0, 0, 200, 0, 0 };
      g_log[0] = 0; ((le_meta_t)(BASE + le_meta))(NULL, ev, 19);
      CHECK(g_nmeta == 1 && strstr(g_log, "connected, 7.50 ms"), "LE connection logs its interval, fix6 still gets the event");
      printf("   log: %s\n", g_log); }

    /* USB: shorter waits while reports come */
    GOT(0x2bcc8, stub_usleep);
    state(0, 0);
    *(int *)(BASE + 0x646f0) = 9; g_sysmode = 1;                 /* 1.0.3: the chip's own signal ends the wait */
    ((pump_sleep_t)(BASE + pump))();
    CHECK(g_nsel == 1 && g_sel_fd == 9 && g_sel_us == 250 && !g_nus, "1.0.3: the wait is a select() on the chip, 0.25 ms at most until it has shown that it works");
    g_sysmode = 0;                                                /* a PS5 that refuses it: as in 1.0.2 */
    ((pump_sleep_t)(BASE + pump))(); CHECK(g_nsel == 2 && g_nus == 1 && g_us_last == 250, "select() refused: usleep, after a report 0.25 ms");
    ((pump_sleep_t)(BASE + pump))(); CHECK(g_nsel == 2 && g_nus == 2, "...and it is not asked again");
    *(int *)(BASE + 0x646f0) = 0;
    { int k; for (k = 0; k < 40; k++) { g_ms += 26; ((pump_sleep_t)(BASE + pump))(); } }
    CHECK(g_us_last == 1000, "with no report for a second, 1 ms as before");
    state(0, 0); ((pump_sleep_t)(BASE + pump))(); CHECK(g_us_last == 250, "a new report: 0.25 ms again");
    return fail;
}

/* fix19: what goes to the PS5 and when (by the PS5's clock); the Bluetooth link's
 * commands and events, through fix6's real pump with a fake USB transport */
static void st_now(int s, uint32_t buttons, uint8_t lx)      /* a report, same ms */
{
    uint8_t st[0x40];
    memset(st, 0, sizeof st);
    memcpy(st, &buttons, 4);
    st[4] = lx; st[5] = st[6] = st[7] = 128;
    ((on_state_t)(BASE + 0x162d0))(NULL, s, st);
}
static uint8_t g_evq[16][64]; static int g_evn[16], g_evh, g_evt;
static void ev(const char *hex)
{
    int n = 0; unsigned v;
    while (sscanf(hex, "%2x", &v) == 1) { g_evq[g_evt][n++] = (uint8_t)v; hex += 2; while (*hex == ' ') hex++; }
    g_evn[g_evt++] = n;
}
static int ops_pump(void *t) { (void)t; return 0; }
static int ops_event(void *t, uint8_t *buf, int len)
{
    (void)t; (void)len;
    if (g_evh == g_evt) return 0;
    memcpy(buf, g_evq[g_evh], g_evn[g_evh]);
    return g_evn[g_evh++];
}
static int ops_acl(void *t, uint8_t *buf, int len) { (void)t; (void)buf; (void)len; return 0; }
typedef void (*pump_t)(void *, int);

static int fix19(const char *dir)
{
    int fail = 0, i, n0;
    char p[600];
    uint64_t fxp = target(0x626d, 0), sleep = target(0x127a0, 0);
    static uint8_t host[0x8000];
    static void *ops[8];
    uint8_t *L = host + 0x5e0 + 0x18e8;                 /* links[1] */
    int32_t tab[0x3e];

    printf(" fix19 (fx_pump 0x%llx):\n", (unsigned long long)fxp);
    memcpy(tab, BASE + 0x30888, sizeof tab);
    CHECK(fxp >= NEW_LO && fxp < 0x24000, "host_poll's call to pump goes to fx_pump");
    CHECK(0x30888 + tab[0x0e - 1] != 0x7886 && 0x30888 + tab[0x0f - 1] != 0x7b14 && 0x30888 + tab[0x14 - 1] != 0x7000 &&
          0x30888 + tab[0x0d - 1] != 0x7000 && 0x30888 + tab[0x12 - 1] != 0x7000 && 0x30888 + tab[0x01 - 1] == 0x705f,
          "HCI events 0x0d 0x0e 0x0f 0x12 0x14 pass the new code first, the others as before");
    snprintf(p, sizeof p, "%s/send", dir); remove(p);
    snprintf(p, sizeof p, "%s/btlink", dir); remove(p);
    CHECK(strcmp(g_body, "{\"send\":0}") == 0, "GET /api/send: 0 (at most every 4 ms) by default");

    /* bunches: only the newest goes, when its 4 ms come */
    g_ms += 4000; st_now(1, 0, 100);
    g_ms += 4; n0 = g_nsent;
    for (i = 0; i < 5; i++) st_now(1, 0, (uint8_t)(110 + i));
    CHECK(g_nsent == n0 + 2 && g_sticks[0] == 111, "5 reports at once: two go at once (1.0.3: one in advance)");
    ((pump_sleep_t)(BASE + sleep))();
    CHECK(g_nsent == n0 + 2, "the rest wait (4 ms not passed)");
    g_ms += 4; ((pump_sleep_t)(BASE + sleep))();
    CHECK(g_nsent == n0 + 3 && g_sticks[0] == 114, "4 ms later the pump's wait sends only the newest (2 never sent)");
    ((pump_sleep_t)(BASE + sleep))(); CHECK(g_nsent == n0 + 3, "and nothing more");
    g_ms += 1000; st_now(1, 0, 128);
    req("GET", "/api/precision?slot=1&since=0");
    CHECK(strstr(g_body, "\"sm\":0,") && strstr(g_body, "\"bp\":83,\"bm\":5,\"rp\":33,") && strstr(g_body, "\"dm\":4000,"),
          "precision: 83 % in bunches, 5 at most, 33 % replaced, 4 ms the longest wait");
    printf("   %s\n", strstr(g_body, "\"st\":"));
    CHECK(NULL != strstr(g_body, "\"ns\":4,") && NULL != strstr(g_body, "\"lk\":0,\"lm\":-1,\"li\":0,\"sn\":0,\"ro\":-1,\"lp\":-1,\"qs\":-1,"),
          "4 sent a second; no link known: mode, role and answers -1");
    /* a change of buttons never waits and is never lost */
    g_ms += 4; n0 = g_nsent;
    st_now(1, 0, 128); st_now(1, 0x4000, 128); st_now(1, 0, 128); st_now(1, 0, 90);
    CHECK(g_nsent == n0 + 3 && g_sent == 0, "X pressed and let go in one bunch: both reach the PS5 at once");
    g_ms += 4; ((pump_sleep_t)(BASE + sleep))(); CHECK(g_nsent == n0 + 4 && g_sticks[0] == 90, "the stick after them, 4 ms later");
    /* 8 ms */
    req("POST", "/api/send?v=1"); CHECK(strcmp(g_body, "{\"send\":1}") == 0, "POST /api/send?v=1 (8 ms)");
    { FILE *f = NULL; char l[8] = ""; snprintf(p, sizeof p, "%s/send", dir);
      CHECK((f = fopen(p, "r")) && fgets(l, sizeof l, f) && strcmp(l, "1\n") == 0, "kept in /data/anypad/send"); if (f) fclose(f); }
    g_ms += 100; n0 = g_nsent;
    for (i = 0; i < 20; i++) { st_now(1, 0, (uint8_t)i); ((pump_sleep_t)(BASE + sleep))(); g_ms += 4; }
    CHECK(g_nsent == n0 + 11, "a report every 4 ms: 11 of 20 reach the PS5 (one every 8 ms, one in advance)");
    st_now(1, 0x20, 0); CHECK(g_nsent == n0 + 12 && g_sent == 0x20, "a button still goes at once");
    req("POST", "/api/send?v=3"); n0 = g_nsent;
    g_ms += 4; st_now(1, 0, 1); st_now(1, 0, 2); st_now(1, 0, 3);
    CHECK(g_nsent == n0 + 3, "v=3: every report as it comes (fix18)");
    req("POST", "/api/send?v=4"); CHECK(g_status == 200 && !strcmp(g_body,"{\"send\":4}"), "direct mode available");
    g_ms += 4; n0 = g_nsent;
    st_now(1,0,150); g_ms++; st_now(1,0,180); st_now(1,0,195);
    CHECK(g_nsent==n0+2 && g_sticks[0]==180, "direct: one in advance, the next waits until 2 ms");
    g_ms++; ((pump_sleep_t)(BASE + sleep))();
    CHECK(g_nsent==n0+3 && g_sticks[0]==195, "direct: newest at 2 ms");
    {
      uint8_t st[0x40] = {0};
      on_state_t feed=(on_state_t)(BASE + 0x162d0);
      st[4]=110; st[5]=st[7]=128; st[6]=160;
      g_ms+=10; feed(NULL,1,st);
      CHECK(g_sticks[2]==160 && g_sticks[0]==110,"direct: both sticks unchanged");
      st[6]=186; feed(NULL,1,st);
      n0=g_nsent; st[6]=128; feed(NULL,1,st);
      CHECK(g_nsent==n0+1 && g_sticks[2]==128,"direct: release arrives in same ms without waiting");
      g_ms+=4; ((pump_sleep_t)(BASE + sleep))();
      CHECK(g_nsent==n0+1,"direct: no replay after release");
      req("POST", "/api/send?v=5");
      CHECK(g_status==200 && !strcmp(g_body,"{\"send\":5}"), "fine mode available");
      st[6]=160; feed(NULL,1,st);
      CHECK(g_sticks[2]==154 && g_sticks[0]==110 && g_sticks[3]==128,"fine: softer aim, unchanged movement");
      n0=g_nsent; st[6]=128; feed(NULL,1,st); feed(NULL,1,st);
      CHECK(g_nsent==n0+1 && g_sticks[2]==128,"fine: only first neutral bypasses gap");
      g_ms+=2; st[6]=96; feed(NULL,1,st);
      CHECK(g_sticks[2]==102,"fine: symmetric negative movement");
      g_ms+=2; st[6]=255; feed(NULL,1,st);
      CHECK(g_sticks[2]==255,"fine: full reach");
      st[0]=0x20; feed(NULL,1,st); st[0]=0; feed(NULL,1,st);
      CHECK(g_nsent==n0+5 && !g_sent,"fine: both button edges arrive immediately");
    }
    req("POST", "/api/send?v=6"); CHECK(g_status == 400, "a bad value is refused");
    req("POST", "/api/send?v=0"); CHECK(strcmp(g_body, "{\"send\":0}") == 0 && !fopen(p, "r"), "v=0: back to 4 ms, file gone");

    /* the link: fix6's pump, a fake transport, events from the chip */
    GOT(0x2bb58, memcpy);
    jmp_to(BASE + 0x4dd0, (void *)stub_send_cmd);
    ops[0] = (void *)stub_send_cmd; ops[2] = (void *)ops_pump; ops[3] = (void *)ops_event; ops[4] = (void *)ops_acl;
    memset(host, 0, sizeof host);
    *(void **)host = ops; *(void **)(host + 8) = host;
    *(int *)L = 1; memcpy(L + 4, "\x11\x22\x33\x44\x55\x66", 6); *(int *)(L + 0xc) = 1; *(int *)(L + 0x10) = 0x41;
    g_ncmd = 0;
    ((pump_t)(BASE + fxp))(host,4);
    CHECK(g_ncmd == 0, "a new classic link: nothing at once");
    g_ms += 150; ((pump_t)(BASE + fxp))(host,4); CHECK(g_ncmd == 0, "nor 150 ms later");
    g_ms += 50; ((pump_t)(BASE + fxp))(host,4);
    CHECK(g_ncmd == 1 && g_cmd_op == 0x080d && g_cmd_len == 4 && memcmp(g_cmd_p, "\x41\x00\x01\x00", 4) == 0,
          "200 ms: Write Link Policy, role switch only (no sniff)");
    ev("0e 06 01 0d 08 00 41 00"); ev("14 06 00 41 00 02 12 00");
    g_ms += 50; ((pump_t)(BASE + fxp))(host,4);
    CHECK(g_evh == 2 && *(uint32_t *)(host + 0x6984) == 0x080d, "fix6's pump read both events; its own Command Complete handler still ran");
    CHECK(g_ncmd == 2 && g_cmd_op == 0x0809 && g_cmd_len == 2, "50 ms later: Role Discovery");
    printf("   log: %s\n", g_log);
    ev("0e 07 01 09 08 00 41 00 00");
    g_ms += 50; ((pump_t)(BASE + fxp))(host,4);
    CHECK(g_ncmd == 3 && g_cmd_op == 0x0804 && g_cmd_p[0] == 0x41, "the link dozes (sniff): Exit Sniff");
    ev("0f 04 00 01 04 08"); ev("14 06 00 41 00 00 00 00");
    g_ms += 50; ((pump_t)(BASE + fxp))(host,4);
    CHECK(g_ncmd == 4 && g_cmd_op == 0x0807 && g_cmd_len == 20 && g_cmd_p[3] == 1 && g_cmd_p[12] == 0xc4 && g_cmd_p[13] == 0x09,
          "QoS Setup: best effort (1.0.1 default, nothing reserved), 2.5 ms asked");
    ev("0d 15 00 41 00 00 01 00 7d 00 00 00 00 00 00 c4 09 00 00 ff ff ff ff"); ev("12 08 00 11 22 33 44 55 66 00");
    g_ms += 50; ((pump_t)(BASE + fxp))(host,4);
    g_ms += 1000; ((pump_t)(BASE + fxp))(host,4);
    CHECK(g_ncmd == 4, "then nothing more while the link stays awake");
    req("GET", "/api/precision?slot=1&since=0");
    CHECK(NULL != strstr(g_body, "\"lk\":1,\"lm\":0,\"li\":0,\"sn\":1,\"ro\":0,\"lp\":0,\"qs\":0,\"ql\":2500,\"ts\":5}"),
          "precision: awake, slept once, PS5 central, policy ok, QoS 2.5 ms");
    printf("   %s\n", strstr(g_body, "\"lk\":"));
    ev("14 06 00 41 00 02 20 03");
    g_ms += 10; ((pump_t)(BASE + fxp))(host,4);
    CHECK(g_ncmd == 5 && g_cmd_op == 0x0804, "dozes again: Exit Sniff again");
    g_ms += 100; ((pump_t)(BASE + fxp))(host,4); CHECK(g_ncmd == 5, "not again within 0.5 s");
    g_ms += 500; ((pump_t)(BASE + fxp))(host,4); CHECK(g_ncmd == 6, "still dozing after 0.5 s: once more");
    printf("   log: %s\n", g_log);
    /* a new link while btlink=1: nothing; an LE link: nothing */
    req("POST", "/api/btlink?v=1"); CHECK(strcmp(g_body, "{\"btlink\":1}") == 0, "POST /api/btlink?v=1: leave the links as they are");
    *(int *)(L + 0x10) = 0x42; g_ncmd = 0;
    for (i = 0; i < 10; i++) { g_ms += 100; ((pump_t)(BASE + fxp))(host,4); }
    CHECK(g_ncmd == 0, "a new link gets no command");
    req("POST", "/api/btlink?v=0");
    *(int *)(L + 0x11f0) = 1; *(int *)(L + 0x10) = 0x43;
    for (i = 0; i < 10; i++) { g_ms += 100; ((pump_t)(BASE + fxp))(host,4); }
    CHECK(g_ncmd == 0, "an LE link gets none either (fix17 handles LE)");
    *(int *)(L + 0x11f0) = 0;
    for (i = 0; i < 10; i++) { g_ms += 100; ((pump_t)(BASE + fxp))(host,4); }
    CHECK(g_ncmd == 3 && g_cmd_op == 0x0807 && g_cmd_p[3] == 1,
          "btlink=0 and a classic link: its 3 commands (awake: no Exit Sniff), QoS best effort");
    ev("0d 15 2a 43 00 00 01 00 7d 00 00 00 00 00 00 c4 09 00 00 ff ff ff ff");
    for (i = 0; i < 4; i++) { g_ms += 50; ((pump_t)(BASE + fxp))(host,4); }
    CHECK(g_ncmd == 3, "best effort refused (0x2a): not asked again");
    /* 1.0.1: 2 = the guaranteed QoS of fix19..1.0 (the radio reserved for the pad) */
    req("POST", "/api/btlink?v=2"); CHECK(g_status == 200 && strcmp(g_body, "{\"btlink\":2}") == 0, "POST /api/btlink?v=2: Máximo");
    req("POST", "/api/btlink?v=3"); CHECK(g_status == 400, "v=3 refused");
    *(int *)(L + 0x10) = 0x44; g_ncmd = 0;
    for (i = 0; i < 10; i++) { g_ms += 100; ((pump_t)(BASE + fxp))(host,4); }
    CHECK(g_ncmd == 3 && g_cmd_op == 0x0807 && g_cmd_p[3] == 2 && g_cmd_p[0] == 0x44, "btlink=2: QoS guaranteed, as up to 1.0");
    ev("0d 15 2a 44 00 00 02 00 7d 00 00 00 00 00 00 c4 09 00 00 ff ff ff ff");
    for (i = 0; i < 4; i++) { g_ms += 50; ((pump_t)(BASE + fxp))(host,4); }
    CHECK(g_ncmd == 4 && g_cmd_op == 0x0807 && g_cmd_p[3] == 1, "refused (0x2a): once more, best effort");
    req("POST", "/api/btlink?v=0"); CHECK(strcmp(g_body, "{\"btlink\":0}") == 0, "back to 0");
    ev("01"); ev("0e 02 01"); ev("14 03 00 41 00");
    ((pump_t)(BASE + fxp))(host,4); CHECK(g_evh == g_evt, "short events are read and left alone");
    return fail;
}

/* fix21: fix6's vpad_poll now calls fx_log_open (0x14b8e), log_source_read jumps to
 * fx_log_read (0x14e20), and both close(g_log_fd) call fx_log_close (0x14a63, 0x14d4c).
 * Fake kernel log sources, FreeBSD errno numbers. */
#define G_PENDING 0x64014
#define G_LOG_FD  0x64038
#define G_MATCHES 0x99014
#define G_MATCHDEV 0x99018
#define G_TMATCH  0x99020
static int g_refuse_all;
static int g_kerr, g_klog_busy, g_open_flags, g_ports[4], g_nports, g_closed[8], g_nclosed, g_sock_next;
static char g_kq[4096]; static size_t g_kq_len, g_kq_pos;
static char g_mb[32768]; static int g_mb_off;
static int *stub_error(void) { return &g_kerr; }
static int stub_open(const char *path, int flags, ...)
{
    g_open_flags = flags;
    if (strcmp(path, "/dev/klog") || g_klog_busy) { g_kerr = 16; return -1; }
    return 50;
}
static long stub_read(int fd, void *buf, size_t n)
{
    if (fd == 50 && g_kq_pos < g_kq_len) {
        size_t k = g_kq_len - g_kq_pos; if (k > n) k = n;
        memcpy(buf, g_kq + g_kq_pos, k); g_kq_pos += k; return (long)k;
    }
    g_kerr = 35; return -1;                         /* EAGAIN: 3232 answers and says nothing */
}
static int stub_close(int fd) { if (g_nclosed < 8) g_closed[g_nclosed++] = fd; return 0; }
static int stub_socket(int d, int t, int p) { (void)d; (void)t; (void)p; return g_sock_next++; }
static int stub_connect(int fd, const void *sa, unsigned len)
{
    const unsigned char *b = sa; int port = b[2] << 8 | b[3];
    (void)fd;
    if (g_nports < 4) g_ports[g_nports++] = port;
    if (len != 16 || b[1] != 2 || b[4] != 127 || b[7] != 1) { g_kerr = 22; return -1; }
    if (port == 3232 && !g_refuse_all) return 0;
    g_kerr = 61; return -1;                         /* ECONNREFUSED */
}
static int stub_fcntl(int fd, int cmd, ...) { (void)fd; return cmd == 3 ? 2 : 0; }
static int stub_sysctl(const int *mib, unsigned n, void *old, size_t *oldlen, const void *nw, size_t nwlen)
{
    if (n == 2 && mib[0] == 0 && mib[1] == 3) {
        if (g_mb_off || nwlen != 11 || memcmp(nw, "kern.msgbuf", 11)) { g_kerr = 2; return -1; }
        ((int *)old)[0] = 1; ((int *)old)[1] = 777; *oldlen = 8; return 0;
    }
    if (n == 2 && mib[0] == 1 && mib[1] == 777) {
        size_t l = strlen(g_mb);
        if (g_mb_off) { g_kerr = 2; return -1; }       /* known name, no buffer */
        if (!old) { *oldlen = l; return 0; }
        if (*oldlen < l) { g_kerr = 12; return -1; }
        memcpy(old, g_mb, l); *oldlen = l; return 0;
    }
    g_kerr = 2; return -1;
}
static void kq(const char *s) { size_t k = strlen(s); memcpy(g_kq + g_kq_len, s, k); g_kq_len += k; }
static const char *logline(const char *key)
{
    static char out[400]; const char *p = g_logall, *hit = 0, *e;
    while ((p = strstr(p, key))) { hit = p; p++; }
    if (!hit) return "";
    e = strchr(hit, '\n'); snprintf(out, sizeof out, "%.*s", (int)(e ? e - hit : (long)strlen(hit)), hit);
    return out;
}
typedef int (*log_open_t)(void);
typedef void (*log_read_t)(void);
typedef int (*log_close_t)(int);
#define LINE_ADDED(id) "<118>#LOGIN MGR# Receive Event : SCE_MBUS_EVENT_DEVICE_ADDED [DeviceId:" id "][type:1][subType:22][capabilityBattery:0]\n"
static int fix21(void)
{
    int fail = 0, i, r;
    log_open_t lopen = (log_open_t)(BASE + target(0x14b8e, 0));
    log_read_t lread = (log_read_t)(BASE + 0x14e20);       /* fix6's log_source_read, patched */
    log_close_t lclose1 = (log_close_t)(BASE + target(0x14a63, 0)), lclose2 = (log_close_t)(BASE + target(0x14d4c, 0));
#define I32(va) (*(int32_t *)(BASE + (va)))
#define U64(va) (*(uint64_t *)(BASE + (va)))

    printf(" fix21 (kernel log sources, fx_log_open 0x%llx):\n", (unsigned long long)target(0x14b8e, 0));
    GOT(0x2bb50, memset); GOT(0x2baf8, snprintf); GOT(0x2bb70, strlen); GOT(0x2bb58, memcpy);
    GOT(0x2bbe0, stub_open); GOT(0x2bbe8, stub_read); GOT(0x2bbf0, stub_close); GOT(0x2bbf8, stub_socket);
    GOT(0x2bca8, stub_connect); GOT(0x2bc18, stub_fcntl); GOT(0x2bb98, stub_error); GOT(0x2bc70, stub_sysctl);
    GOT(0x2bc48, malloc); GOT(0x2bbd8, strstr);
    CHECK(lclose1 == lclose2, "both close(g_log_fd) sites call the same fx_log_close");

    /* the logs' failure: 3232 answers and is silent; /dev/klog and kern.msgbuf have the line;
       the old line in both carries the same number the PS5 gives again */
    g_sock_next = 60; g_nports = 0; g_nclosed = 0; g_logall_len = 0; g_logall[0] = 0;
    g_kq_len = g_kq_pos = 0;
    kq("<118>[SceShellCore] boot noise\n" LINE_ADDED("0x9030d"));
    snprintf(g_mb, sizeof g_mb, "%s", "<118>older\n" LINE_ADDED("0x9030d") "<118>[SceShellCore] boot noise\n");
    I32(G_PENDING) = -1; I32(G_LOG_FD) = -1;
    r = lopen();
    CHECK(r == 0 && I32(G_LOG_FD) == 0x7ffe, "fx_log_open: 0, g_log_fd holds the sentinel");
    CHECK(g_open_flags == 4 && g_nports == 2 && g_ports[0] == 3232 && g_ports[1] == 9081, "/dev/klog O_NONBLOCK, then 127.0.0.1:3232 and :9081");
    CHECK(strstr(logline("vpad: kernel log sources:"), "/dev/klog open, 3232 open, 9081 no (61), msgbuf 512 KiB") != NULL, "the sources line");
    printf("   log: %s\n", logline("vpad: kernel log sources:"));
    CHECK(strstr(g_logall, "klog: <118>[SceShellCore] boot noise") != NULL, "/dev/klog lines still copied into the log");
    lread();                                                /* the call at 0x14cc0 */
    I32(G_MATCHES) = 0; U64(G_MATCHDEV) = 0;                /* 0x14cd6, 0x14ce0 */
    I32(G_PENDING) = 0;                                     /* AddDevice 0x803b0006: 0x14d7f */
    for (i = 0; i < 20; i++) { g_ms += 16; lread(); }
    CHECK(I32(G_MATCHES) == 0, "old lines (backlog, the buffer as it was) are not counted");
    kq("<118>[Umm] processMbusEvent() event=DEVICE_ADDED deviceId=0x9030d deviceType=22 userId=0x0(0)\n" LINE_ADDED("0x9030d"));
    strcat(g_mb, LINE_ADDED("0x9030d"));
    g_ms += 16; lread();
    CHECK(I32(G_MATCHES) == 1 && U64(G_MATCHDEV) == 0x9030d && *(long *)(BASE + G_TMATCH) == g_ms, "the new line: 1 candidate, 0x9030d, g_t_match now");
    for (i = 0; i < 20; i++) { g_ms += 16; lread(); }
    CHECK(I32(G_MATCHES) == 1, "kern.msgbuf's copy of the same line: still 1");
    I32(G_PENDING) = -1;                                    /* 0x14a55 */
    g_nclosed = 0;
    r = lclose1(0x7ffe);
    CHECK(r == 0 && g_nclosed == 2 && g_closed[0] == 50 && g_closed[1] == 60, "fx_log_close closes /dev/klog and the 3232 socket");
    CHECK(strstr(logline("vpad: kernel log read:"), "/dev/klog 4 lines, 3232 0 lines, msgbuf ") != NULL &&
          strstr(logline("vpad: kernel log read:"), "; 0x9030d from /dev/klog (1+0)") != NULL, "the read line");
    printf("   log: %s\n", logline("vpad: kernel log read:"));
    g_nclosed = 0; lclose2(0x7ffe); lread();
    CHECK(g_nclosed == 0, "closed twice or read after: nothing happens");

    /* nothing at all: -1 and /dev/klog's errno, the way fix6's "no kernel log" path wants */
    g_klog_busy = 1; g_mb_off = 1; g_refuse_all = 1; g_sock_next = 70; g_nports = 0; g_nclosed = 0;
    I32(G_LOG_FD) = -1; g_kerr = 0;
    r = lopen();
    CHECK(r == -1 && g_kerr == 16 && I32(G_LOG_FD) == -1, "no source: -1, errno EBUSY from /dev/klog, g_log_fd untouched");
    CHECK(g_nclosed == 2, "the two refused sockets are closed");
    CHECK(strstr(logline("vpad: kernel log sources:"), "/dev/klog no (16), 3232 no (61), 9081 no (61), msgbuf no (2)") != NULL, "its sources line");
    g_nclosed = 0; lclose1(-1); CHECK(g_nclosed == 0, "fx_log_close then closes nothing");
    g_klog_busy = 0; g_mb_off = 0; g_refuse_all = 0;
    return fail;
}

/* fix22: fix6's USB ops table (k_usb_ops, filled by the loader from .rela.dyn) now
 * sends cmd, next_event and next_acl through the new code. Here: the table as the
 * loader would fill it, fix6's real op_cmd / ring_get / xfer_start behind the wrappers,
 * fix6's real pump reading the events, a fake usb_ctx and ioctl. */
#define CTX_BUSY 0x11708
#define CTX_NEV  0x11748
#define CTX_NACL 0x1174c
static int g_nio, g_io_ix[512], g_acl_out = -1; static unsigned long g_io_req[512]; static unsigned g_io_op[512];
static uint8_t g_io_rt[512];                                /* fix23: USB_DO_REQUEST's bmRequestType */
static uint8_t g_io_p[512][4];                              /* a command's parameter length and first 3 bytes */
static int stub_ioctl(int fd, unsigned long req, void *arg)
{
    int k = g_nio++;

    (void)fd;
    if (k < 512) { g_io_req[k] = req; g_io_ix[k] = -1; g_io_op[k] = 0; memset(g_io_p[k], 0, 4); }
    if (req == 0x800155c0UL || req == 0x800155c1UL) {      /* USB_FS_START, USB_FS_STOP: a transfer index */
        uint8_t ix = *(uint8_t *)arg;
        if (k < 512) g_io_ix[k] = ix;
        if (req == 0x800155c0UL && ix >= 60) g_acl_out = ix;
        return 0;
    }
    if (req == 0xc018556fUL) {                             /* USB_DO_REQUEST (op_cmd): ucr_data first */
        const uint8_t *pkt = *(const uint8_t **)arg;
        if (k < 512) { g_io_op[k] = pkt[0] | (unsigned)pkt[1] << 8; memcpy(g_io_p[k], pkt + 2, 4); g_io_rt[k] = ((uint8_t *)arg)[13]; }
        return 0;
    }
    if (req == 0x400155c2UL && g_acl_out >= 0) {           /* USB_FS_COMPLETE: the ACL out written */
        *(uint8_t *)arg = (uint8_t)g_acl_out;
        g_acl_out = -1;
        return 0;
    }
    return -1;                                              /* nothing (else) completed */
}
static uint8_t g_ctx[0x34400];                              /* fix6's usb_ctx is 0x34330 bytes */
static void ring_put(int acl, const char *hex)             /* what reap would have queued */
{
    uint32_t pk = acl ? 0x22b5c : 0x11754, ln = acl ? 0x33e5c : 0x22a54, hd = acl ? 0x33f5c : 0x22b54, ct = acl ? 0x33f60 : 0x22b58;
    int idx = (*(int *)(g_ctx + hd) + *(int *)(g_ctx + ct)) % 64, n = 0; unsigned v;
    while (sscanf(hex, "%2x", &v) == 1) { g_ctx[pk + idx * 0x44c + n++] = (uint8_t)v; hex += 2; while (*hex == ' ') hex++; }
    *(int *)(g_ctx + ln + idx * 4) = n;
    (*(int *)(g_ctx + ct))++;
}
static int count_io(unsigned long req, int first, int n)    /* those calls for indexes first.. first+n-1, in order */
{
    int i, k = 0;
    for (i = 0; i < g_nio && i < 512; i++)
        if (g_io_req[i] == req) { if (g_io_ix[i] != first + k) return -1; k++; }
    return k == n ? n : -1 - k;
}
typedef int (*op_cmd_t)(void *, unsigned, const void *, int);
static int fix22(const uint8_t *elf, const char *dir)
{
    int fail = 0, i, ok;
    char p[600];
    static uint8_t host[0x8000];
    static void *ops[8];
    uint64_t fxp = target(0x626d, 0), fn[7];
    static const uint64_t old_fn[7] = { 0x124b0, 0x125e0, 0x12750, 0x12880, 0x12900, 0x12470, 0x12980 };

    printf(" fix22 (k_usb_ops: cmd 0x%llx, next_event 0x%llx, next_acl 0x%llx):\n",
           (unsigned long long)*(uint64_t *)(elf + 0x2d3c8), (unsigned long long)*(uint64_t *)(elf + 0x2d410),
           (unsigned long long)*(uint64_t *)(elf + 0x2d428));
    for (ok = 1, i = 0; i < 7; i++) {
        uint64_t off = *(uint64_t *)(elf + 0x2d3b8 + i * 24), info = *(uint64_t *)(elf + 0x2d3b8 + i * 24 + 8);
        fn[i] = *(uint64_t *)(elf + 0x2d3b8 + i * 24 + 16);
        if (off != 0x2b1f8 + (uint64_t)i * 8 || info != 8) ok = 0;
        if ((i == 2 || i == 6) ? fn[i] != old_fn[i] : !(in_new(fn[i]) && fn[i] != old_fn[i])) ok = 0;
    }
    CHECK(ok, "RELA: cmd, acl_send, next_event, next_acl, close (1.0.3) go to the new code; pump, diag as in fix6");
    /* the table as the loader fills it; pump is a stub (nothing to reap here) */
    for (i = 0; i < 7; i++) *(uint64_t *)(BASE + 0x2b1f8 + i * 8) = (uint64_t)(BASE + fn[i]);
    for (i = 0; i < 7; i++) ops[i] = BASE + fn[i];
    ops[2] = (void *)ops_pump;
    memcpy(BASE + 0x4dd0, elf + 0x4000 + 0x4dd0, 12);           /* fix6's send_cmd again (fix17 stubbed it) */
    GOT(0x2bcc0, stub_ioctl); GOT(0x2bb58, memcpy); GOT(0x2bb50, memset); GOT(0x2baf8, snprintf); GOT(0x2bb98, stub_error);
    snprintf(p, sizeof p, "%s/btyield", dir); remove(p);
    memset(g_ctx, 0, sizeof g_ctx); *(int *)g_ctx = 9;
    *(int *)(g_ctx + CTX_NEV) = 40; *(int *)(g_ctx + CTX_NACL) = 20; *(int *)(g_ctx + 0x33f78) = 0x104;
    for (i = 0; i < 60; i++) g_ctx[CTX_BUSY + i] = 1;            /* every read pending */
    memset(host, 0, sizeof host);
    *(void **)host = ops; *(void **)(host + 8) = g_ctx;
    *(uint64_t *)(BASE + 0x99038) = (uint64_t)host;              /* g_host */
    /* AnyPad's saved DS4 and the PS5's DualSense in fix6's pad list (h+0x238, 0x3a each, count h+0x5d8) */
    memcpy(host + 0x238, "\x01\x02\x03\x04\x05\x06", 6); *(uint16_t *)(host + 0x238 + 0x18) = 0x054c; *(uint16_t *)(host + 0x238 + 0x1a) = 0x09cc;
    *(int *)(host + 0x5d8) = 1;

    /* fix23: the first pump with the host up: fix6's diag describes the chip, once */
    g_nio = 0; g_logall_len = 0; g_logall[0] = 0;
    ((pump_t)(BASE + fxp))(host,4);
    if (elf[0x4000 + 0x11fff] == 0xE8) {
        CHECK(strstr(g_logall, "diag: the device descriptor could not be read\n") &&
              strstr(g_logall, "diag: 0 reads finished (0 empty or failed); 0 events and 0 ACL packets seen\n") &&
              strstr(g_logall, "diag: the configuration descriptor could not be read"),
              "fix23: Bluetooth up: fix6's diag ran (its lines in the log; this test's chip answers nothing)");
        printf("   log: %s\n", logline("diag:"));
        g_logall_len = 0; g_logall[0] = 0; ((pump_t)(BASE + fxp))(host,4);
        CHECK(!strstr(g_logall, "diag:"), "fix23: only once");
    }
    /* AnyPad's own command and its reply: no pause */
    g_nio = 0; g_logall_len = 0; g_logall[0] = 0;
    i = ((op_cmd_t)ops[0])(g_ctx, 0x0c1a, "\x03", 1);
    CHECK(i == 1 && g_nio == 1 && g_io_op[0] == 0x0c1a, "fx_op_cmd: fix6's op_cmd sends the command (USB_DO_REQUEST)");
    ring_put(0, "0e 04 01 1a 0c 00");
    g_ms += 10; ((pump_t)(BASE + fxp))(host,4);
    CHECK(*(uint32_t *)(host + 0x6984) == 0x0c1a && *(int *)(g_ctx + CTX_NEV) == 40 && g_nio == 1,
          "its Command Complete: fix6's handler ran, no pause");
    if (elf[0x4000 + 0x11fff] == 0xE8)
        CHECK(g_io_rt[0] == 0x21 && strstr(g_logall, "usb: HCI function 1 answers commands sent to the interface (0x21)"),
              "fix23: on the second function the command went to its interface (0x21); the reply came: logged, kept");
    /* the DS4 reconnecting is AnyPad's: fix6 accepts it, no pause */
    ring_put(0, "04 0a 01 02 03 04 05 06 08 05 00 01");
    g_ms += 10; ((pump_t)(BASE + fxp))(host,4);
    CHECK(g_nio == 2 && g_io_op[1] == 0x0409 && *(int *)(g_ctx + CTX_NEV) == 40 && strstr(g_logall, "reconnecting"),
          "AnyPad's DS4 asks to connect: fix6 accepts (0x0409) through fx_op_cmd, no pause");
    *(int *)(host + 0x5e0) = 0;                                   /* forget that link again */
    /* the PS5's DualSense asks to connect: logged, and the chip's events left to the system */
    g_nio = 0;
    ring_put(0, "04 0a 11 22 33 44 55 66 08 05 00 01");
    g_ms += 10; ((pump_t)(BASE + fxp))(host,4);
    CHECK(*(int *)(g_ctx + CTX_NEV) == 0 && *(int *)(g_ctx + CTX_NACL) == 0, "the PS5's DualSense: event and data reads given up (no pad of AnyPad's)");
    CHECK(count_io(0x800155c1UL, 0, 60) == 60, "USB_FS_STOP for the 40 event and 20 ACL reads, in order");
    CHECK(strstr(g_logall, "bt system: connection request from 66:55:44:33:22:11, class 000508, type 1") != NULL,
          "logged with fix6's address format");
    printf("   log: %s\n", logline("bt: pause 1"));
    CHECK(*(long *)(host + 0x7438) == g_ms, "fix6's silent-controller clock kept fresh");
    g_ms += 20000; ((pump_t)(BASE + fxp))(host,4);
    CHECK(*(long *)(host + 0x7438) == g_ms && *(int *)(g_ctx + CTX_NEV) == 0, "20 s later: still paused, no silence probe");
    req("GET", "/api/btsys");
    CHECK(g_status == 200 && strcmp(g_body, "{\"btyield\":0,\"pauses\":1,\"left\":10,\"sys_ev\":1,\"sys_acl\":0,\"own_ev\":2,\"own_acl\":0,\"func\":1,\"nfunc\":2}") == 0,
          "GET /api/btsys: 1 pause, 10 s left");
    printf("   %s\n", g_body);
    /* a command of AnyPad's (here through fix6's send_cmd) ends it: the reads start again at once */
    for (i = 0; i < 60; i++) g_ctx[CTX_BUSY + i] = 0;             /* the cancelled reads were reaped */
    g_nio = 0;
    i = ((op_cmd_t)(BASE + 0x4dd0))(host, 0x0c1a, "\x03", 1);
    CHECK(i == 1 && *(int *)(g_ctx + CTX_NEV) == 40 && *(int *)(g_ctx + CTX_NACL) == 20, "AnyPad sends a command: n_event 40, n_acl 20");
    CHECK(count_io(0x800155c0UL, 0, 60) == 60 && g_io_op[60] == 0x0c1a, "fix6's xfer_start: 60 reads started first, then the command");
    CHECK(*(uint32_t *)(g_ctx + 0xba8) == 0x104 && *(uint32_t *)(g_ctx + 0xba8 + 40 * 4) == 0x44c && g_ctx[CTX_BUSY] == 1 && g_ctx[CTX_BUSY + 59] == 1,
          "with fix6's lengths (event 0x104, ACL 0x44c), marked busy");
    CHECK(strstr(logline("bt: pause 1 over"), "AnyPad sends a command") != NULL, "logged");
    /* the PS5's data on this function: counted */
    ring_put(1, "0b 20 04 00 a1 01 00 00");
    g_ms += 10; ((pump_t)(BASE + fxp))(host,4);
    /* a disconnection of the PS5's, then 30 s */
    ring_put(0, "05 04 00 0b 00 13");
    g_ms += 10; g_nio = 0; ((pump_t)(BASE + fxp))(host,4);
    CHECK(*(int *)(g_ctx + CTX_NEV) == 0 && strstr(g_logall, "bt system: disconnection, handle 0x00b, reason 0x13"), "the PS5's disconnection: pause 2");
    for (i = 0; i < 60; i++) g_ctx[CTX_BUSY + i] = 0;
    g_ms += 29990; ((pump_t)(BASE + fxp))(host,4); CHECK(*(int *)(g_ctx + CTX_NEV) == 0, "29.99 s: still paused");
    g_ms += 10; ((pump_t)(BASE + fxp))(host,4);
    CHECK(*(int *)(g_ctx + CTX_NEV) == 40 && strstr(logline("bt: pause 2 over"), "(30 s)"), "30 s: over");
    req("GET", "/api/btsys");
    CHECK(strstr(g_body, "\"pauses\":2,\"left\":0,\"sys_ev\":2,\"sys_acl\":1,") != NULL, "2 pauses, the PS5's ACL packet counted");
    /* turned off from the page: logged, no pause */
    req("POST", "/api/btyield?v=1");
    { FILE *f = NULL; char l[8] = ""; CHECK(g_status == 200 && strcmp(g_body, "{\"btyield\":1}") == 0 && (f = fopen(p, "r")) && fgets(l, sizeof l, f) &&
            strcmp(l, "1\n") == 0, "POST /api/btyield?v=1: kept in /data/anypad/btyield"); if (f) fclose(f); }
    ring_put(0, "04 0a 11 22 33 44 55 66 08 05 00 01");
    g_ms += 10; ((pump_t)(BASE + fxp))(host,4);
    CHECK(*(int *)(g_ctx + CTX_NEV) == 40, "btyield=1: the DualSense's request is only logged");
    req("POST", "/api/btyield?v=0"); CHECK(strcmp(g_body, "{\"btyield\":0}") == 0 && !fopen(p, "r"), "v=0: file gone");
    /* minute's sum */
    g_ms += 60000; ((pump_t)(BASE + fxp))(host,4);
    printf("   log: %.200s...\n", logline("bt system, a minute's sum"));
    CHECK(strstr(logline("bt system, a minute's sum"), "3 events (connection 0, request 2, disconnection 1,") != NULL, "a minute's sum in the log");
    /* a pad of AnyPad's that left during a pause, its Disconnection Complete taken by the
     * system: at the end of the pause its link is asked about (Read RSSI); "unknown
     * connection" goes to fix6 as that link's Disconnection Complete, and fix6 ends it */
    {
        uint8_t *L = host + 0x5e0;
        int k, at;
        static const char *reply[2] = { "0e 07 01 05 14 00 0c 00 d8", "0e 07 01 05 14 02 0c 00 00" };

        memset(L, 0, 0x18e8);
        *(int *)L = 1; memcpy(L + 4, "\x01\x02\x03\x04\x05\x06", 6); *(int *)(L + 0xc) = 1;
        *(int *)(L + 0x10) = 0x00c; *(int *)(L + 0x580) = 1;      /* the DS4: up, handle 0x00c, ready */
        for (k = 0; k < 2; k++) {
            for (i = 0; i < 60; i++) g_ctx[CTX_BUSY + i] = 1;
            g_logall_len = 0; g_logall[0] = 0;
            ring_put(0, "04 0a 11 22 33 44 55 66 08 05 00 01");   /* the DualSense again: a pause */
            g_ms += 10; ((pump_t)(BASE + fxp))(host,4);
            CHECK(*(int *)(g_ctx + CTX_NEV) == 0 && *(int *)(g_ctx + CTX_NACL) == 20,
                  k ? "pause 4, the same" : "pause 3 with the DS4 up: events left to the system, its data kept");
            for (i = 0; i < 60; i++) g_ctx[CTX_BUSY + i] = 0;
            g_nio = 0;
            g_ms += 30000; ((pump_t)(BASE + fxp))(host,4);
            for (at = -1, i = 0; i < g_nio && i < 512; i++)
                if (g_io_req[i] == 0xc018556fUL && g_io_op[i] == 0x1405) { at = i; break; }
            CHECK(at >= 0 && g_io_p[at][0] == 2 && g_io_p[at][1] == 0x0c && g_io_p[at][2] == 0 &&
                  strstr(logline("over (30 s)"), "asking the chip about its pads' links"),
                  "30 s: the DS4's link asked about (Read RSSI, handle 0x00c), logged");
            ring_put(0, reply[k]);
            g_ms += 10; ((pump_t)(BASE + fxp))(host,4);
            if (!k) CHECK(*(int *)L == 1 && *(int *)(L + 0xc) == 1 && !strstr(g_logall, "is gone"), "reply status 0: the link stays");
        }
        CHECK(strstr(g_logall, "bt: pad link 0x00c (slot 0) is gone; its disconnection went to the system during the pause") &&
              strstr(g_logall, "pad 06:05:04:03:02:01: disconnected (reason 0x08)") && *(int *)L == 0,
              "reply \"unknown connection\": fix6 ends the link (its own \"disconnected\" line)");
        printf("   log: %s\n", logline("disconnected (reason 0x08)"));
        g_ms += 10; ((pump_t)(BASE + fxp))(host,4);
        CHECK(*(int *)L == 0 && *(int *)(g_ctx + CTX_NEV) == 40, "nothing more");
    }
    *(uint64_t *)(BASE + 0x99038) = 0;
    return fail;
}

/* fix23: hci_usb_open's choice of HCI function (fix6's real hci_usb_open, through the
 * patched call to fx_use_fn) and op_cmd's request type (fix6's real op_cmd, through
 * fx_op_cmd and fx_cmd_ioctl), with a chip like the user's: 1286:2059, two HCI
 * functions (interfaces 0 and 2) and their voice interfaces (1 and 3). */
static int g_n23, g_fail21; static unsigned long g_r23[512]; static uint8_t g_rt23[512], g_ep23[512], g_ix23[512]; static unsigned g_wi23[512], g_op23[512];
static const uint8_t k_cfg23[] = {
    0x09,0x02,0x00,0x00,0x04,0x01,0x00,0xe0,0x32,
    0x09,0x04,0x00,0x00,0x03,0xe0,0x01,0x01,0x00, 0x07,0x05,0x82,0x03,0x40,0x00,0x01, 0x07,0x05,0x81,0x02,0x00,0x02,0x00, 0x07,0x05,0x01,0x02,0x00,0x02,0x00,
    0x09,0x04,0x01,0x00,0x02,0xe0,0x01,0x01,0x00, 0x07,0x05,0x83,0x01,0x00,0x00,0x01, 0x07,0x05,0x03,0x01,0x00,0x00,0x01,
    0x09,0x04,0x02,0x00,0x03,0xe0,0x01,0x01,0x00, 0x07,0x05,0x85,0x03,0x40,0x00,0x01, 0x07,0x05,0x84,0x02,0x00,0x02,0x00, 0x07,0x05,0x04,0x02,0x00,0x02,0x00,
    0x09,0x04,0x03,0x00,0x02,0xe0,0x01,0x01,0x00, 0x07,0x05,0x86,0x01,0x00,0x00,0x01, 0x07,0x05,0x06,0x01,0x00,0x00,0x01,
};
/* Exercise the original selection on an unrelated simulated Marvell PID.
 * The exact 1286:2059 configuration from the log is tested separately below. */
static uint16_t g_vid23 = 0x1286;
static int replay24;
#include "captured24.h"
static int stub_open23(const char *path, int flags, ...) { (void)flags; return strcmp(path, "/dev/ugen0.2") ? -1 : 5; }
static int stub_ioctl23(int fd, unsigned long rq, void *arg)
{
    int k = g_n23++;
    uint8_t *a = arg;

    (void)fd;
    if (k < 512) { g_r23[k] = rq; g_rt23[k] = 0; g_ep23[k] = 0; g_ix23[k] = 0; g_wi23[k] = 0; g_op23[k] = 0; }
    if (rq == 0x40125569UL) {                               /* USB_GET_DEVICE_DESC */
        uint8_t dd[18] = { 0x12,0x01,0x00,0x02,0xe0,0x01,0x01,0x40,0,0,0x59,0x20,0x00,0x01,0,0,0,1 };
        if (!replay24) dd[10] = 0x58;
        dd[8] = (uint8_t)g_vid23; dd[9] = (uint8_t)(g_vid23 >> 8);
        memcpy(a, dd, 18);
        return 0;
    }
    if (rq == 0xc020556dUL) {                               /* USB_GET_FULL_DESC: data, maxlen @10, actlen @12 */
        uint8_t *d = *(uint8_t **)a;
        uint16_t n = replay24 ? sizeof captured24 : sizeof k_cfg23;
        memcpy(d, replay24 ? captured24 : k_cfg23, n);
        d[2] = (uint8_t)n; d[3] = (uint8_t)(n >> 8);
        memcpy(a + 12, &n, 2);
        return 0;
    }
    if (rq == 0x801055c3UL) return 0;                       /* USB_FS_INIT */
    if (rq == 0xc01055c5UL) {                               /* USB_FS_OPEN: ep_index @11, ep_no @12 */
        if (k < 512) { g_ix23[k] = a[11]; g_ep23[k] = a[12]; }
        return 0;
    }
    if (rq == 0xc018556fUL) {                               /* USB_DO_REQUEST: data, ..., request @13 */
        const uint8_t *pkt = *(const uint8_t **)a;
        if (k < 512) { g_rt23[k] = a[13]; g_wi23[k] = a[17] | (unsigned)a[18] << 8; g_op23[k] = pkt[0] | (unsigned)pkt[1] << 8; }
        return g_fail21 && a[13] == 0x21 ? -1 : 0;
    }
    return -1;
}
typedef int (*open_t)(void *);
static int open23(void **hci)
{
    g_n23 = 0; g_logall_len = 0; g_logall[0] = 0; hci[0] = hci[1] = NULL;
    return ((open_t)(BASE + 0x11e30))(hci);
}
static int opened_on(int iface, int ev, int in, int out)   /* g_ctx and the 61 transfers USB_FS_OPEN got */
{
    uint8_t *c = BASE + 0x646f0;
    int i, k = 0, ix, ep;

    if (*(int *)(c + 0x33f64) != iface || c[0x33f68] != ev || c[0x33f69] != in || c[0x33f6a] != out) return 0;
    for (i = 0; i < g_n23 && i < 512; i++) {
        if (g_r23[i] != 0xc01055c5UL) continue;
        ix = g_ix23[i]; ep = g_ep23[i];
        if (ix < 40) {
            if (ep != ev) return 0;
        } else if (ix < 60) {
            if (ep != in) return 0;
        } else if (ix == 60) {
            if (ep != out) return 0;
        } else if (!replay24 || ix != 61 || ep != 2) return 0;
        k++;
    }
    /* The captured descriptor has a second bulk OUT endpoint (0x02). */
    return k == (replay24 ? 62 : 61);
}
static int cmd23(unsigned op, int *rt, int *wi, int *n)     /* one command through the ops table: its USB_DO_REQUESTs */
{
    int i, r, first = g_n23;

    r = ((op_cmd_t)*(uint64_t *)(BASE + 0x2b1f8))(BASE + 0x646f0, op, NULL, 0);
    *n = 0;
    for (i = first; i < g_n23 && i < 512; i++)
        if (g_r23[i] == 0xc018556fUL && g_op23[i] == op && *n < 4) { rt[*n] = g_rt23[i]; wi[*n] = (int)g_wi23[i]; (*n)++; }
    return r;
}
static int reply23(const uint8_t *ev, int len)              /* an event on the function AnyPad reads: fix6's ring, then fx_op_next_event */
{
    uint8_t *c = BASE + 0x646f0, out[300];
    int idx = (*(int *)(c + 0x22b54) + *(int *)(c + 0x22b58)) % 64, r, k;

    memcpy(c + 0x11754 + idx * 0x44c, ev, (size_t)len); *(int *)(c + 0x22a54 + idx * 4) = len; (*(int *)(c + 0x22b58))++;
    for (k = 0; k < 8; k++) {                               /* past any Disconnection Complete fix22 still had to give */
        r = ((int (*)(void *, uint8_t *, int))*(uint64_t *)(BASE + 0x2b210))(c, out, sizeof out);
        if (r != 6 || out[0] != 0x05) break;
    }
    return r == len && memcmp(out, ev, (size_t)len) == 0;
}
static int fix23(const uint8_t *elf, const char *dir)
{
    int fail = 0, r, n, rt[4], wi[4], i;
    void *hci[2];
    char p[600];
    FILE *f = NULL;

    printf(" fix23 (hci_usb_open f[0] -> 0x%llx, op_cmd ioctl -> 0x%llx):\n",
           (unsigned long long)target(0x11fff, 0), (unsigned long long)target(0x12567, 0));
    for (i = 0; i < 7; i++)                                 /* k_usb_ops as the loader fills it */
        *(uint64_t *)(BASE + 0x2b1f8 + i * 8) = (uint64_t)(BASE + *(uint64_t *)(elf + 0x2d3b8 + i * 24 + 16));
    GOT(0x2bbe0, stub_open23); GOT(0x2bcc0, stub_ioctl23); GOT(0x2bbf0, stub_close); GOT(0x2bb98, stub_error);
    GOT(0x2bb50, memset); GOT(0x2bb58, memcpy); GOT(0x2baf8, snprintf);
    snprintf(p, sizeof p, "%s/btfunc", dir); remove(p);

    /* automatic, chip 1286: the second function */
    r = open23(hci);
    CHECK(r == 1 && hci[1] == BASE + 0x646f0 && hci[0] == BASE + 0x2b1f8, "hci_usb_open opens the chip (ops, ctx)");
    CHECK(opened_on(2, 0x85, 0x84, 0x04), "automatic, other Marvell product: interface 2; events 0x85, ACL in 0x84, ACL out 0x04 (61 transfers)");
    CHECK(strstr(g_logall, "usb: HCI function 0: interface 0, events 0x82 (64 bytes), ACL in 0x81, ACL out 0x1\n"
                           "usb: HCI function 1: interface 2, events 0x85 (64 bytes), ACL in 0x84, ACL out 0x4\n") &&
          strstr(g_logall, "usb: AnyPad uses HCI function 1 of 2, interface 2 (automatic: on this chip the system uses the first)\n") &&
          strstr(g_logall, "usb: controller open beside the system: 40 event reads, 20 ACL reads"), "logged after fix6's list of the functions");
    printf("   log: %s\n", logline("AnyPad uses"));
    CHECK(*(int *)(BASE + 0x646f0 + 0x33f78) == 0x40 && *(int *)(BASE + 0x646f0 + 0x33f7c) == 2,
          "fix6 takes the event size (64) from the same entry; 2 functions counted");
    /* its commands: to interface 2 (0x21); sent again without a reply: the other form */
    r = cmd23(0x1005, rt, wi, &n);
    CHECK(r == 1 && n == 1 && rt[0] == 0x21 && wi[0] == 2, "first command: a request to interface 2 (0x21)");
    r = cmd23(0x1005, rt, wi, &n);
    CHECK(r == 1 && n == 1 && rt[0] == 0x20 && wi[0] == 2, "sent again, no reply yet: to the device (0x20), wIndex 2");
    r = cmd23(0x1005, rt, wi, &n);
    CHECK(r == 1 && n == 1 && rt[0] == 0x21, "and again: back to 0x21");
    g_fail21 = 1;
    r = open23(hci);
    CHECK(r == 1 && opened_on(0, 0x82, 0x81, 0x01) && strstr(g_logall, "AnyPad uses HCI function 0 of 2, interface 0 (automatic: the second gave no answer)"),
          "next try (the second gave no answer): the first function");
    r = cmd23(0x1005, rt, wi, &n);
    CHECK(r == 1 && n == 1 && rt[0] == 0x20 && wi[0] == 0, "first function: commands as fix6 sends them (0x20, wIndex 0)");
    r = open23(hci);
    CHECK(r == 1 && opened_on(2, 0x85, 0x84, 0x04), "third try: the second function again");
    g_logall_len = 0; g_logall[0] = 0;
    r = cmd23(0x1005, rt, wi, &n);
    CHECK(r == 1 && n == 2 && rt[0] == 0x21 && rt[1] == 0x20 && wi[1] == 2 && !strstr(g_logall, "errno") &&
          strstr(g_logall, "usb: HCI function 1: the chip refuses commands sent to its interface (0x21); they go to the device (0x20)"),
          "the chip refuses 0x21: the same command at once as 0x20, no error; logged");
    r = cmd23(0x1005, rt, wi, &n);
    CHECK(r == 1 && n == 1 && rt[0] == 0x20, "sent again: 0x20 only");
    g_fail21 = 0;
    /* chosen on the page */
    req("GET", "/api/btfunc"); CHECK(g_status == 200 && strcmp(g_body, "{\"btfunc\":0}") == 0, "GET /api/btfunc: 0 (automatic)");
    req("POST", "/api/btfunc?v=3"); CHECK(g_status == 400, "v=3: 400");
    req("POST", "/api/btfunc?v=1");
    CHECK(g_status == 200 && strcmp(g_body, "{\"btfunc\":1}") == 0 && (f = fopen(p, "r")) && fgetc(f) == '1', "POST v=1: kept in /data/anypad/btfunc");
    if (f) fclose(f);
    r = open23(hci);
    CHECK(r == 1 && opened_on(0, 0x82, 0x81, 0x01) && strstr(g_logall, "(chosen on the page)"), "btfunc=1: the first function");
    req("POST", "/api/btfunc?v=2"); r = open23(hci);
    CHECK(r == 1 && opened_on(2, 0x85, 0x84, 0x04) && strstr(g_logall, "function 1 of 2, interface 2 (chosen on the page)"), "btfunc=2: the second");
    req("POST", "/api/btfunc?v=0"); f = fopen(p, "r"); CHECK(!f, "v=0: file gone"); if (f) fclose(f);
    /* another chip: the first function, as fix6 */
    g_vid23 = 0x0e8d; r = open23(hci);
    CHECK(r == 1 && opened_on(0, 0x82, 0x81, 0x01) && strstr(g_logall, "function 0 of 2, interface 0 (automatic)\n"), "chip 0e8d (MediaTek): the first function, as fix6");
    g_vid23 = 0x1286; r = open23(hci);
    CHECK(r == 1 && opened_on(2, 0x85, 0x84, 0x04), "the user's chip again: the second (fix22's checks run on it)");
    req("GET", "/api/btsys");
    CHECK(strstr(g_body, "\"func\":1,\"nfunc\":2}") != NULL, "GET /api/btsys: the function in use");
    printf("   %s\n", g_body);
    return fail;
}
/* after fix22 ran fix6's pump on the second function: it stays, the reply shows which
 * form reaches it, and the first Read Scan Enable reply is logged */
static int fix23b(void)
{
    static const uint8_t cc1005[] = { 0x0e, 0x0b, 0x01, 0x05, 0x10, 0x00, 0xfd, 0x03, 0x40, 0x07, 0x00, 0x00, 0x00 };
    static const uint8_t cc0c19[] = { 0x0e, 0x05, 0x01, 0x19, 0x0c, 0x00, 0x03 };
    int fail = 0, r, n, rt[4], wi[4];
    void *hci[2];

    printf(" fix23, after Bluetooth was up:\n");
    *(uint64_t *)(BASE + 0x99038) = 0;                      /* fix6's host_open sends its commands before g_host is set */
    GOT(0x2bbe0, stub_open23); GOT(0x2bcc0, stub_ioctl23); GOT(0x2bb58, memcpy);
    r = open23(hci);
    CHECK(r == 1 && opened_on(2, 0x85, 0x84, 0x04) && strstr(g_logall, "function 1 of 2, interface 2 (Bluetooth worked on it)"),
          "a new opening keeps that function (alternating would give the first now)");
    r = cmd23(0x1005, rt, wi, &n); r = cmd23(0x1005, rt, wi, &n);
    CHECK(r == 1 && n == 1 && rt[0] == 0x20, "sent twice without a reply: 0x20");
    g_logall_len = 0; g_logall[0] = 0;
    CHECK(reply23(cc1005, sizeof cc1005) && strstr(g_logall, "usb: HCI function 1 answers commands sent to the device (0x20)"),
          "its reply (fix6's ring, fx_op_next_event; no g_host yet, as in host_open): which form reached it, logged");
    r = cmd23(0x1005, rt, wi, &n); r = cmd23(0x1005, rt, wi, &n);
    CHECK(r == 1 && n == 1 && rt[0] == 0x20, "then that form stays");
    r = cmd23(0x0c19, rt, wi, &n);
    CHECK(reply23(cc0c19, sizeof cc0c19) && strstr(g_logall, "controller: scan enable at start 0x3 (status 0)"), "Read Scan Enable at start: logged");
    printf("   log: %s\n", logline("scan enable at start"));
    g_logall_len = 0; g_logall[0] = 0; r = cmd23(0x0c19, rt, wi, &n);
    CHECK(reply23(cc0c19, sizeof cc0c19) && !strstr(g_logall, "scan enable"), "once");
    return fail;
}
#include "shared24.h"
#include "shared26.h"
#include "shared102.h"
#include "shared103.h"
#include "lang102.h"
int main(int argc, char **argv)
{
    FILE *f = NULL;
    static uint8_t elf[ELF_MAX];
    size_t n;
    int i, fail = 0;
    uint64_t ph;

    if (argc < 2 || !(f = fopen(argv[1], "rb"))) { fprintf(stderr, "usage: run_vpad AnyPad.elf\n"); return 2; }
    n = fread(elf, 1, sizeof elf, f);
    fclose(f);
    if (mmap(BASE, SPAN, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != BASE) {
        perror("mmap");
        return 2;
    }
    if (n == sizeof elf) { fprintf(stderr, "ELF too big\n"); return 2; }
    memcpy(&ph, elf + 0x20, 8);
    for (i = 0; i < *(uint16_t *)(elf + 0x38); i++) {   /* e_phnum: fix13 has 5 headers */
        uint32_t type; uint64_t off, va, fsz;
        memcpy(&type, elf + ph + i * 56, 4);
        memcpy(&off, elf + ph + i * 56 + 8, 8);
        memcpy(&va, elf + ph + i * 56 + 16, 8);
        memcpy(&fsz, elf + ph + i * 56 + 32, 8);
        if (type == 1 && off + fsz <= n && va + fsz <= SPAN) memcpy(BASE + va, elf + off, fsz);
    }
    jmp_to(BASE + 0x0, (void *)stub_now_ms);
    jmp_to(BASE + 0xf0, (void *)stub_log);
    jmp_to(BASE + 0x13fe0, (void *)stub_notify);
    { void *p = (void *)stub_clock; memcpy(BASE + GOT_CLOCK, &p, 8); }
    { void *p = (void *)stub_insert; memcpy(BASE + GOT_INSERT, &p, 8); }
    jmp_to(BASE + 0x16320, (void *)stub_syscall);           /* 1.0.3 */
    { void *p = (void *)stub_signal; memcpy(BASE + 0x2bde8, &p, 8); }
    { void *p = (void *)stub_fflush; memcpy(BASE + 0x2bb48, &p, 8); }

#define CHECK(c, what) do { int ok_ = !!(c); printf("  %s  %s\n", ok_ ? "ok  " : "FAIL", what); if (!ok_) fail++; } while (0)
    for (i = 0; i < 2; i++) {               /* slot 0: DS4 mark (+0x54 = 1), slot 1: generic */
        *(uint32_t *)(slot(i) + 0x00) = 3;  /* ready */
        *(uint32_t *)(slot(i) + 0x08) = 7;  /* handle */
        /* what this ELF's vpad_add writes for a DS4 (mov ecx, imm at va 0x1481c) */
        *(uint32_t *)(slot(i) + 0x54) = i == 0 ? elf[0x4000 + 0x1481d] : 0;
        *(uint32_t *)(slot(i) + 0x60) = 1;  /* first report already logged */
    }
    printf("%s\n", argv[1]);
    printf(" PS4 controller (vpad_add mark %u):\n", *(uint32_t *)(slot(0) + 0x54));
    g_nshortcut = 0;
    press(0, 0x6);  CHECK(g_sent == 0x6 && !*(uint64_t *)(slot(0) + 0x48), "L3+R3 reaches the PS5 as L3+R3, no Home");
    { int k; for (k = 0; k < 500; k++) press(0, 0x6); }
    CHECK(g_sent == 0x6 && g_nshortcut == 0, "held L3+R3 for 2 s: still L3+R3, no shortcut");
    press(0, 0);
    press(0, 0x1002); CHECK(g_sent == 0x1002 && g_nshortcut == 0, "L3+Triangle reaches the PS5, no quick menu");
    press(0, 0);
    press(0, 0x10000); CHECK(g_sent == 0x10000, "PS reaches the PS5 as PS");
    press(0, 0x4000); CHECK(g_sent == 0x4000, "X reaches the PS5");
    *(uint64_t *)(slot(0) + 0x48) = g_ms + 700; *(uint32_t *)(slot(0) + 0x50) = 1;   /* page's "Pressionar PS" */
    press(0, 0); CHECK(g_sent == 0x10000, "the page's Pressionar PS still presses PS");
    *(uint64_t *)(slot(0) + 0x48) = 0; *(uint32_t *)(slot(0) + 0x50) = 0;

    printf(" generic controller (not marked):\n");
    g_nshortcut = 0;
    press(1, 0x6); CHECK(g_nshortcut == 1 && *(uint64_t *)(slot(1) + 0x48) != 0, "L3+R3 starts the Home shortcut");
    CHECK((g_sent & 0x10006) == 0x10000, "the PS5 gets PS, not L3/R3");
    printf("   log: %s\n", g_log);
    press(1, 0); g_ms += 3000; press(1, 0); *(uint64_t *)(slot(1) + 0x48) = 0; *(uint32_t *)(slot(1) + 0x50) = 0;

    if (argc > 2 && elf[0x4000 + 0x162d0] == 0xE9) fail += injected(argv[2]);
    if (argc > 2 && elf[0x4000 + 0x14b8e] == 0xE8) fail += fix21();
    if (argc > 2 && elf[0x4000 + 0x11fff] == 0xE8) fail += fix23(elf, argv[2]);
    if (argc > 2 && *(uint64_t *)(elf + 0x2d3c8) != 0x124b0) fail += fix22(elf, argv[2]);
    if (argc > 2 && elf[0x4000 + 0x11fff] == 0xE8) fail += fix23b();
    if (argc > 2) fail += fix24();
    if (argc > 2) fail += fix26();
    if (argc > 2) fail += fix102();
    if (argc > 2) fail += fix103(elf);
    if (argc > 2) fail += lang102(elf, argv[2]);
    return fail ? 1 : 0;
}
