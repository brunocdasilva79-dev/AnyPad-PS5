/* fix21 host tests: where the number of a new virtual pad comes from.
 * Built with test/shim.c (fake /dev/klog, sockets, kern.msgbuf) and inject.c;
 * the identification flow below copies fix6's vpad_poll order:
 *   fx_log_open (patched at 0x14b8e), fx_log_read (0x14cc0), g_matches = 0,
 *   g_match_dev = 0, AddDevice, g_pending = slot (0x14d7f), then fx_log_read in
 *   every poll, and at the end g_pending = -1 (0x14a55), fx_log_close (0x14a63). */
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <stdlib.h>

int fx_kl_number(const char *line, const char *key, int base, uint64_t *out);
uint64_t fx_kl_virtual_device(const char *line);
int fx_log_open(void);
void fx_log_read(void);
int fx_log_close(int fd);

extern long g_now;
extern int g_kerrno, g_klog_err, g_inprogress, g_msgbuf_err, g_nclose, g_kopen[], g_log_quiet;
extern char g_all_log[]; extern size_t g_all_len;
extern int fx6_g_log_fd, fx6_g_pending, fx6_g_matches;
extern uint64_t fx6_g_match_dev;
extern long fx6_g_t_match;
extern uint8_t fx6_g_slot[];
void k_reset(void); void k_listen(int port); int k_fd_of_port(int port); void k_push(int fd, const char *s);
void k_msgbuf(const char *s, size_t n);
extern int g_khup[];

static int g_fail, g_checks;
#define CHECK(c) do { g_checks++; if (!(c)) { printf("  FAIL %s:%d  %s\n", __FILE__, __LINE__, #c); g_fail++; } } while (0)
#define KFD_KLOG 100

#define ADDED(id) "<118>#LOGIN MGR# Receive Event : SCE_MBUS_EVENT_DEVICE_ADDED [DeviceId:" id "][type:1][subType:22][capabilityBattery:0]\n"
#define UMM(id) "<118>[Umm] processMbusEvent() event=DEVICE_ADDED deviceId=" id " deviceType=22 userId=0x0(0)\n"
#define NOISE "<118>[SceShellCore] something else happened, nothing to see\n"

static void fresh(void)
{
    k_reset();
    g_msgbuf_err = -1;                  /* no kern.msgbuf unless a test says so */
    k_msgbuf("", 0);
    fx6_g_log_fd = -1; fx6_g_pending = -1; fx6_g_matches = 0; fx6_g_match_dev = 0; fx6_g_t_match = 0;
    memset(fx6_g_slot, 0, 4 * 0x68);
    g_all_len = 0; g_all_log[0] = 0;
    g_now += 10000;
}

static int start(void)
{
    int r = fx_log_open();
    if (r < 0) return r;
    fx_log_read();                      /* the call at 0x14cc0, before AddDevice */
    fx6_g_matches = 0; fx6_g_match_dev = 0;
    fx6_g_pending = 0;                  /* AddDevice answered 0x803b0006: slot 0 waits */
    return 0;
}
static void poll_ms(int ms) { int i; for (i = 0; i < ms; i += 16) { g_now += 16; fx_log_read(); } }
static void finish(void) { fx6_g_pending = -1; if (fx6_g_log_fd >= 0) fx_log_close(fx6_g_log_fd); fx6_g_log_fd = -1; }
static const char *last_line_with(const char *key)
{
    static char out[600];
    const char *p = g_all_log, *hit = 0;
    while ((p = strstr(p, key))) { hit = p; p++; }
    if (!hit) return "";
    { const char *e = strchr(hit, '\n'); size_t n = e ? (size_t)(e - hit) : strlen(hit); if (n >= sizeof out) n = sizeof out - 1; memcpy(out, hit, n); out[n] = 0; }
    return out;
}

static void t_parser(void)
{
    uint64_t v;
    printf("H parser (lines from the logs)\n");
    CHECK(fx_kl_virtual_device(ADDED("0x9030d")) == 0x9030d);
    CHECK(fx_kl_virtual_device("<118>#LOGIN MGR# Receive Event : SCE_MBUS_EVENT_DEVICE_ADDED [DeviceId:0x11030d][type:1][subType:22][capabilityBattery:0]") == 0x11030d);  /* no '\n': the last number still ends in ']' */
    CHECK(fx_kl_virtual_device(UMM("0x9030d")) == 0);                  /* the [Umm] line is not the one fix6 reads */
    CHECK(fx_kl_virtual_device("<118>#LOGIN MGR# Receive Event : SCE_MBUS_EVENT_DEVICE_ADDED [DeviceId:0x4000000070000][type:0][subType:8][capabilityBattery:0]\n") == 0);
    CHECK(fx_kl_virtual_device("<118>#LOGIN MGR# Receive Event : SCE_MBUS_EVENT_DEVICE_ADDED [DeviceId:0x3000000090100][type:0][subType:7][capabilityBattery:0]\n") == 0);
    CHECK(fx_kl_virtual_device("SCE_MBUS_EVENT_DEVICE_ADDED [DeviceId:0x9030d][type:1][subType:22][capabilityBattery:1]\n") == 0);
    CHECK(fx_kl_virtual_device("SCE_MBUS_EVENT_DEVICE_ADDED [DeviceId:0x9030d][DeviceId:0xa030d][type:1][subType:22][capabilityBattery:0]\n") == 0);
    CHECK(fx_kl_virtual_device("SCE_MBUS_EVENT_DEVICE_ADDED [DeviceId: 0x9030d][type: 1][subType: 22][capabilityBattery: 0]\n") == 0x9030d);
    CHECK(fx_kl_virtual_device("SCE_MBUS_EVENT_DEVICE_ADDED [DeviceId:9030d][type:1][subType:0x16][capabilityBattery:0]\n") == 0x9030d);
    CHECK(fx_kl_virtual_device("SCE_MBUS_EVENT_DEVICE_REMOVED [DeviceId:0x9030d][type:1][subType:22][capabilityBattery:0]\n") == 0);
    CHECK(fx_kl_virtual_device("SCE_MBUS_EVENT_DEVICE_ADDED [DeviceId:0x0][type:1][subType:22][capabilityBattery:0]\n") == 0);
    CHECK(fx_kl_number("x DeviceId:0x10 ", "DeviceId", 16, &v) == 1 && v == 0x10);
    CHECK(fx_kl_number("xDeviceId:0x10 ", "DeviceId", 16, &v) == 0);  /* must follow '[' or a space */
    CHECK(fx_kl_number("[type:12]", "type", 0, &v) == 1 && v == 12);
    CHECK(fx_kl_number("[type:12x]", "type", 0, &v) == 0);
    CHECK(fx_kl_number("[type:12", "type", 0, &v) == 0);                /* no end: no answer (as fix6) */
    CHECK(fx_kl_number("[subType:22][type:1]", "type", 0, &v) == 1 && v == 1);   /* subType is not type */
    CHECK(fx_kl_number("[DeviceId:0x1ffffffffffffffff]", "DeviceId", 16, &v) == 0);  /* too big */
    CHECK(fx_kl_number("[type=017]", "type", 0, &v) == 1 && v == 017);
}

/* A: the logs' failure. Something answers on 3232 and sends nothing (fix6 used
 * only that), /dev/klog has the line. The PS5 gives back a number used earlier
 * (0x9030d in the backlog, from a pad long gone): it must still be found. */
static void t_a(void)
{
    printf("A 3232 silent, /dev/klog has it; the number comes back\n");
    fresh();
    k_listen(3232);
    k_push(KFD_KLOG, NOISE ADDED("0x9030d") UMM("0x9030d") NOISE);
    CHECK(start() == 0);
    CHECK(fx6_g_log_fd == 0x7ffe);
    CHECK(strstr(last_line_with("vpad: kernel log sources:"), "/dev/klog open, 3232 open, 9081 no (61), msgbuf no (2)") != 0);
    CHECK(fx6_g_matches == 0);                              /* backlog is old */
    poll_ms(400);
    CHECK(fx6_g_matches == 0);
    k_push(KFD_KLOG, NOISE UMM("0x9030d") ADDED("0x9030d") NOISE);
    poll_ms(50);
    CHECK(fx6_g_matches == 1 && fx6_g_match_dev == 0x9030d);
    poll_ms(400);
    CHECK(fx6_g_matches == 1);
    finish();
    CHECK(strstr(last_line_with("vpad: kernel log read:"), "/dev/klog 8 lines, 3232 0 lines, msgbuf 0 reads 0 lines 0 lost; 0x9030d from /dev/klog (1+0)") != 0);
    CHECK(strstr(g_all_log, "klog: " NOISE) != 0);          /* /dev/klog lines still copied */
    CHECK(!g_kopen[KFD_KLOG]);
}

/* B: /dev/klog busy (someone else holds it), no servers: kern.msgbuf alone.
 * Old lines in the buffer (also one with the number that comes back) are not counted. */
static void t_b(void)
{
    static char mb[8192];
    printf("B only kern.msgbuf\n");
    fresh();
    g_klog_err = 16;                                        /* EBUSY */
    g_msgbuf_err = 0;
    strcpy(mb, NOISE ADDED("0xa030d") NOISE ADDED("0x7030d") NOISE);
    k_msgbuf(mb, strlen(mb));
    CHECK(start() == 0);
    CHECK(strstr(last_line_with("vpad: kernel log sources:"), "/dev/klog no (16), 3232 no (61), 9081 no (61), msgbuf 512 KiB") != 0);
    poll_ms(300);
    CHECK(fx6_g_matches == 0);
    strcat(mb, NOISE NOISE);
    k_msgbuf(mb, strlen(mb));
    poll_ms(300);
    CHECK(fx6_g_matches == 0);
    strcat(mb, UMM("0xa030d") ADDED("0xa030d"));
    k_msgbuf(mb, strlen(mb));
    poll_ms(300);
    CHECK(fx6_g_matches == 1 && fx6_g_match_dev == 0xa030d);
    finish();
    CHECK(strstr(last_line_with("vpad: kernel log read:"), "msgbuf ") != 0);
    CHECK(strstr(last_line_with("vpad: kernel log read:"), " 4 lines 0 lost; 0xa030d from msgbuf (1+0)") != 0);
}

/* C: the buffer caught mid-line: the half line waits for its end, counted once. */
static void t_c(void)
{
    static char mb[8192];
    const char *full = ADDED("0xb030d");
    size_t half = 70;
    printf("C kern.msgbuf caught mid-line\n");
    fresh();
    g_klog_err = 16; g_msgbuf_err = 0;
    strcpy(mb, NOISE);
    k_msgbuf(mb, strlen(mb));
    CHECK(start() == 0);
    strncat(mb, full, half);
    k_msgbuf(mb, strlen(mb));
    poll_ms(150);
    CHECK(fx6_g_matches == 0);
    strcat(mb, full + half);
    k_msgbuf(mb, strlen(mb));
    poll_ms(150);
    CHECK(fx6_g_matches == 1 && fx6_g_match_dev == 0xb030d);
    strcat(mb, NOISE);
    k_msgbuf(mb, strlen(mb));
    poll_ms(300);
    CHECK(fx6_g_matches == 1);
    finish();
}

/* D: the same line from /dev/klog, kern.msgbuf and 9081 is one candidate. */
static void t_d(void)
{
    static char mb[8192];
    printf("D same line from three sources\n");
    fresh();
    k_listen(9081); g_msgbuf_err = 0;
    strcpy(mb, NOISE); k_msgbuf(mb, strlen(mb));
    CHECK(start() == 0);
    CHECK(strstr(last_line_with("vpad: kernel log sources:"), "/dev/klog open, 3232 no (61), 9081 open, msgbuf 512 KiB") != 0);
    k_push(k_fd_of_port(9081), ADDED("0xc030d"));
    poll_ms(20);
    CHECK(fx6_g_matches == 1 && fx6_g_match_dev == 0xc030d);       /* tier 1 while tier 0 has none */
    k_push(KFD_KLOG, ADDED("0xc030d"));
    strcat(mb, ADDED("0xc030d")); k_msgbuf(mb, strlen(mb));
    poll_ms(300);
    CHECK(fx6_g_matches == 1 && fx6_g_match_dev == 0xc030d);
    finish();
    CHECK(strstr(last_line_with("vpad: kernel log read:"), "; 0xc030d from /dev/klog (1+1)") != 0);
}

/* E: two different new numbers: ambiguous, as in fix6. */
static void t_e(void)
{
    printf("E two new numbers\n");
    fresh();
    CHECK(start() == 0);
    k_push(KFD_KLOG, ADDED("0xd030d") NOISE ADDED("0xe030d"));
    poll_ms(50);
    CHECK(fx6_g_matches == 2);
    finish();
}

/* F: nothing at all: -1 with /dev/klog's errno, g_log_fd untouched. */
static void t_f(void)
{
    printf("F no source\n");
    fresh();
    g_klog_err = 1;
    CHECK(fx_log_open() == -1);
    CHECK(g_kerrno == 1);
    CHECK(fx6_g_log_fd == -1);
    CHECK(strstr(last_line_with("vpad: kernel log sources:"), "/dev/klog no (1), 3232 no (61), 9081 no (61), msgbuf no (2)") != 0);
    fx_log_read();                                          /* harmless */
    CHECK(fx_log_close(-1) == 0);
}

/* G: a number a live slot already holds is not the new pad. */
static void t_g(void)
{
    printf("G a pad AnyPad holds is left out\n");
    fresh();
    *(int32_t *)(fx6_g_slot + 1 * 0x68) = 3;
    *(uint64_t *)(fx6_g_slot + 1 * 0x68 + 0x10) = 0x5030d;
    *(int32_t *)(fx6_g_slot + 2 * 0x68) = 4;                /* failed slot: its number is free */
    *(uint64_t *)(fx6_g_slot + 2 * 0x68 + 0x10) = 0x6030d;
    CHECK(start() == 0);
    k_push(KFD_KLOG, ADDED("0x5030d"));
    poll_ms(50);
    CHECK(fx6_g_matches == 0);
    k_push(KFD_KLOG, ADDED("0x6030d"));
    poll_ms(50);
    CHECK(fx6_g_matches == 1 && fx6_g_match_dev == 0x6030d);
    finish();
}

/* I: a line split across reads, and a line longer than the buffer. */
static void t_i(void)
{
    static char big[5000];
    printf("I split and long lines\n");
    fresh();
    CHECK(start() == 0);
    memset(big, 'x', sizeof big - 2); big[sizeof big - 2] = '\n'; big[sizeof big - 1] = 0;
    k_push(KFD_KLOG, big);
    k_push(KFD_KLOG, "<118>#LOGIN MGR# Receive Event : SCE_MBUS_EVENT_DEVICE_ADDED [Devi");
    poll_ms(20);
    CHECK(fx6_g_matches == 0);
    k_push(KFD_KLOG, "ceId:0x11030d][type:1][subType:22][capabilityBattery:0]\n");
    poll_ms(20);
    CHECK(fx6_g_matches == 1 && fx6_g_match_dev == 0x11030d);
    finish();
}

/* J: a server that hangs up, one that refuses after a pending connect. */
static void t_j(void)
{
    int fd;
    printf("J servers that hang up or refuse\n");
    fresh();
    k_listen(9081);
    g_inprogress = 1;                                       /* 3232: EINPROGRESS, then refused on read */
    CHECK(start() == 0);
    CHECK(strstr(last_line_with("vpad: kernel log sources:"), "3232 open, 9081 open") != 0);
    fd = k_fd_of_port(9081);
    CHECK(fd > 0);
    g_khup[fd] = 1;
    poll_ms(20);
    CHECK(!g_kopen[fd]);                                    /* 9081 closed after hang-up */
    CHECK(k_fd_of_port(3232) < 0);                          /* 3232 closed after the refusal */
    k_push(KFD_KLOG, ADDED("0x12030d"));
    poll_ms(20);
    CHECK(fx6_g_matches == 1);
    finish();
    CHECK(strstr(last_line_with("vpad: kernel log read:"), "/dev/klog 1 lines, msgbuf") != 0);
}

/* K: a server's late old line does not beat (or spoil) what /dev/klog says. */
static void t_k(void)
{
    printf("K tiers: a server's old line\n");
    fresh();
    k_listen(3232);
    CHECK(start() == 0);
    k_push(k_fd_of_port(3232), ADDED("0x3030d"));          /* old line, sent late */
    poll_ms(20);
    CHECK(fx6_g_matches == 1 && fx6_g_match_dev == 0x3030d);   /* all there is, for now */
    k_push(KFD_KLOG, ADDED("0x4030d"));
    k_push(k_fd_of_port(3232), ADDED("0x4030d"));
    poll_ms(20);
    CHECK(fx6_g_matches == 1 && fx6_g_match_dev == 0x4030d);   /* /dev/klog decides */
    finish();
    CHECK(strstr(last_line_with("vpad: kernel log read:"), "; 0x4030d from /dev/klog (1+2)") != 0);

    fresh();                                                /* /dev/klog works (it has a backlog) */
    k_listen(3232);
    k_push(KFD_KLOG, NOISE NOISE);
    CHECK(start() == 0);
    k_push(k_fd_of_port(3232), ADDED("0x3030d"));
    poll_ms(400);
    CHECK(fx6_g_matches == 0);                              /* not taken: /dev/klog decides */
    k_push(KFD_KLOG, ADDED("0x4030d"));
    poll_ms(20);
    CHECK(fx6_g_matches == 1 && fx6_g_match_dev == 0x4030d);
    finish();
}

/* Z: no kern.msgbuf name at all: looked up once, not again. */
extern int g_msgbuf_noname, g_msgbuf_names;
static void t_z(void)
{
    int names;
    printf("Z kern.msgbuf unknown\n");
    fresh();
    g_msgbuf_noname = 1; g_msgbuf_err = 0;
    CHECK(start() == 0);
    CHECK(strstr(last_line_with("vpad: kernel log sources:"), "msgbuf no (2)") != 0);
    finish();
    names = g_msgbuf_names;
    CHECK(start() == 0);
    CHECK(g_msgbuf_names == names);
    CHECK(strstr(last_line_with("vpad: kernel log sources:"), "msgbuf no (2)") != 0);
    k_push(KFD_KLOG, ADDED("0x17030d"));
    poll_ms(20);
    CHECK(fx6_g_matches == 1);
    finish();
}

/* L: a NUL inside the buffer; M: the buffer rewritten past the anchor. */
static void t_lm(void)
{
    static char mb[8192];
    size_t n;
    printf("L/M kern.msgbuf: NUL inside, anchor lost\n");
    fresh();
    g_klog_err = 16; g_msgbuf_err = 0;
    strcpy(mb, NOISE); n = strlen(mb);
    k_msgbuf(mb, n);
    CHECK(start() == 0);
    memcpy(mb + n, "abc\0" ADDED("0x13030d"), 4 + strlen(ADDED("0x13030d"))); n += 4 + strlen(ADDED("0x13030d"));
    k_msgbuf(mb, n);
    poll_ms(150);
    CHECK(fx6_g_matches == 1 && fx6_g_match_dev == 0x13030d);
    finish();

    fresh();
    g_klog_err = 16; g_msgbuf_err = 0;
    strcpy(mb, NOISE "<118>one\n"); k_msgbuf(mb, strlen(mb));
    CHECK(start() == 0);
    strcpy(mb, "<118>all new text, the old end is gone\n" ADDED("0x14030d")); k_msgbuf(mb, strlen(mb));
    poll_ms(150);
    CHECK(fx6_g_matches == 0);                              /* not counted: could be old */
    strcat(mb, ADDED("0x15030d")); k_msgbuf(mb, strlen(mb));
    poll_ms(150);
    CHECK(fx6_g_matches == 1 && fx6_g_match_dev == 0x15030d);
    finish();
    CHECK(strstr(last_line_with("vpad: kernel log read:"), " 1 lost;") != 0);
}

/* N: identifications one after another, the same number given again. */
static void t_n(void)
{
    int round;
    printf("N three pads in a row, number reused\n");
    fresh();
    for (round = 0; round < 3; round++) {
        CHECK(start() == 0);
        k_push(KFD_KLOG, ADDED("0x9030d"));
        poll_ms(400);
        CHECK(fx6_g_matches == 1 && fx6_g_match_dev == 0x9030d);
        finish();
        CHECK(!g_kopen[KFD_KLOG]);
        k_push(KFD_KLOG, NOISE);                            /* arrives while closed: backlog next time */
    }
}

/* O: kern.msgbuf too big for us, and one that fails later. */
static void t_o(void)
{
    static char mb[64];
    printf("O kern.msgbuf limits\n");
    fresh();
    g_msgbuf_err = 0;
    {   /* a 3 MiB buffer would need 6 MiB: left out */
        char *b = calloc(3u << 20, 1);
        memset(b, 'a', (3u << 20) - 1); b[(3u << 20) - 2] = '\n';
        k_msgbuf(b, 3u << 20);
        free(b);
    }
    CHECK(start() == 0);
    CHECK(strstr(last_line_with("vpad: kernel log sources:"), "msgbuf no (-1)") != 0);
    finish();
    fresh();
    g_msgbuf_err = 0;
    strcpy(mb, NOISE); k_msgbuf(mb, strlen(mb));
    CHECK(start() == 0);
    g_msgbuf_err = 5;                                       /* EIO from now on */
    poll_ms(300);
    k_push(KFD_KLOG, ADDED("0x16030d"));
    poll_ms(20);
    CHECK(fx6_g_matches == 1);
    finish();
}

int main(int argc, char **argv)
{
    g_log_quiet = 1;
    if (argc > 1 && !strcmp(argv[1], "z")) t_z();      /* its own process: the name is looked up once */
    else { t_parser(); t_a(); t_b(); t_c(); t_d(); t_e(); t_f(); t_g(); t_i(); t_j(); t_k(); t_lm(); t_n(); t_o(); }
    if (g_fail) { printf("%d of %d klog checks FAILED\n", g_fail, g_checks); return 1; }
    printf("all %d klog checks passed\n", g_checks);
    return 0;
}
