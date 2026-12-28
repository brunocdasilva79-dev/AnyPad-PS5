/* 1.0.2 host tests: one block for each bug fixed in 1.0.2. Every block failed with
 * 1.0.1's inject.c. inject.c is included so its static parts can be reached; built with
 * test/shim.c only (not inject.c again). */
#include "../inject.c"

__attribute__((visibility("default"))) int printf(const char *, ...);
extern long g_us, g_now;
extern int g_nvp, g_vp_slot, g_nrm, g_rm_slot, g_msgbuf_err, g_msgbuf_reads;
extern long g_msgbuf_us;
extern unsigned char g_vp_st[0x30];
extern unsigned char g_host_mem[0x8000];
extern char g_resp_body[16384];
void k_msgbuf(const char *s, size_t n);

static char fx6_text_size[0x4000];      /* only its size: as much as shim.c has at fx6_text */
static int g_fail, g_checks;
#define CHECK(c) do { g_checks++; if (!(c)) { printf("  FAIL %s:%d  %s\n", __FILE__, __LINE__, #c); g_fail++; } } while (0)

static void req(const char *method, const char *path)
{
    static char fr[0x400];
    char *frame = fr + 0x300;
    size_t i;
    for (i = 0; i < sizeof fr; i++) fr[i] = 0;
    for (i = 0; path[i]; i++) frame[-0x1d0 + (long)i] = path[i];
    for (i = 0; method[i]; i++) frame[-0x48 + (long)i] = method[i];
    fx_route((void *)1, 404, "application/json", "{\"error\":\"not found\"}", 21, frame);
}

/* ---- the PS5's side: what it sees of slot 0, ms by ms, while time goes on ---- */

static pad_state g_ps;
static long g_shown[32];                /* ms each button was seen pressed */
static uint32_t seen(void) { return g_vp_st[0] | (uint32_t)g_vp_st[1] << 8 | (uint32_t)g_vp_st[2] << 16; }
static void shown_reset(void) { for (int i = 0; i < 32; i++) g_shown[i] = 0; }
static long shown(uint32_t bit) { for (int i = 0; i < 32; i++) if (bit >> i & 1) return g_shown[i]; return -1; }

static void wait_ms(int ms)             /* no report comes: only the pump turns */
{
    while (ms-- > 0) {
        for (int i = 0; i < 32; i++) if (seen() >> i & 1) g_shown[i]++;
        g_us += 1000;
        g_now = g_us / 1000;
        fx_pump_sleep();
    }
}
static void report(uint32_t b) { g_ps.buttons = b; fx_on_state(NULL, 0, &g_ps); }
static void stream(uint32_t b, int ms)  /* a pad that sends 250 reports a second */
{
    for (; ms > 0; ms -= 4) { report(b); wait_ms(4); }
}
static int near(long v, long want, long by) { return v >= want - by && v <= want + by; }

static void touchpad_combo(void)
{
    int i;

    req("POST", "/api/touchpad?mode=2");
    /* pads that send all the time */
    stream(0, 2000);
    for (i = 20; i <= 200; i += 20) {   /* a press keeps its length, also a short tap */
        shown_reset();
        stream(PAD_CREATE, i);
        stream(0, 200);
        CHECK(near(shown(PAD_CREATE), i, 5));
        CHECK(shown(PAD_TOUCHPAD) == 0 && shown(PAD_OPTIONS) == 0 && seen() == 0);
    }
    shown_reset();                      /* two quick taps stay two taps */
    stream(PAD_OPTIONS, 40); stream(0, 40);
    CHECK(shown(PAD_OPTIONS) > 0);
    i = (int)shown(PAD_OPTIONS);
    stream(PAD_OPTIONS, 40); stream(0, 200);
    CHECK(near(i, 40, 5) && near(shown(PAD_OPTIONS), 80, 9));
    shown_reset();                      /* the other buttons are not delayed */
    stream(PAD_CREATE | PAD_CROSS, 40);
    CHECK(near(shown(PAD_CROSS), 40, 5));
    stream(0, 200);
    CHECK(near(shown(PAD_CROSS), 40, 5) && near(shown(PAD_CREATE), 40, 5));
    shown_reset();                      /* one, then both 20 ms later: only the touchpad */
    stream(PAD_CREATE, 20); stream(PAD_CREATE | PAD_OPTIONS, 100); stream(PAD_OPTIONS, 20); stream(0, 200);
    CHECK(near(shown(PAD_TOUCHPAD), 120, 5) && shown(PAD_CREATE) == 0 && shown(PAD_OPTIONS) == 0);
    shown_reset();                      /* a tap, then the other button right after */
    stream(PAD_CREATE, 24); stream(PAD_OPTIONS, 100); stream(0, 200);
    CHECK(near(shown(PAD_CREATE), 24, 5) && near(shown(PAD_OPTIONS), 100, 5) && shown(PAD_TOUCHPAD) == 0);

    /* a pad that only reports changes, right after it sent a lot (its rate reads 250/s) */
    stream(0, 2000);
    wait_ms(400);
    shown_reset();
    report(PAD_CREATE); wait_ms(300);   /* pressed and held: one report, then silence */
    CHECK(seen() == PAD_CREATE && shown(PAD_CREATE) >= 245);
    report(0); wait_ms(300);            /* let go: one report, then silence */
    CHECK(seen() == 0 && near(shown(PAD_CREATE), 300, 5));
    shown_reset();
    report(PAD_OPTIONS); wait_ms(30); report(0); wait_ms(300);
    CHECK(seen() == 0 && near(shown(PAD_OPTIONS), 30, 5));

    /* ...and the same one after 5 s at rest, when both come one after the other */
    wait_ms(5000);
    shown_reset();
    report(PAD_CREATE); wait_ms(30); report(PAD_CREATE | PAD_OPTIONS); wait_ms(100); report(PAD_CREATE); wait_ms(20); report(0);
    wait_ms(300);
    CHECK(near(shown(PAD_TOUCHPAD), 120, 5) && shown(PAD_CREATE) == 0 && shown(PAD_OPTIONS) == 0);

    /* the mode changed with the button held: nothing comes back later by itself */
    stream(0, 500);
    stream(PAD_CREATE, 20);
    req("POST", "/api/touchpad?mode=0");
    stream(PAD_CREATE, 100); stream(0, 500);
    shown_reset();
    req("POST", "/api/touchpad?mode=2");
    stream(0, 300);
    CHECK(shown(PAD_CREATE) == 0);

    /* the pad leaves with the button held: the next one starts clean */
    stream(PAD_CREATE, 20);
    fx_vpad_remove(0);
    g_ps.lx = 200;
    shown_reset();
    for (i = 0; i < 0x30; i++) g_vp_st[i] = 0;
    i = g_nvp;
    wait_ms(300);
    CHECK(g_nvp == i);                  /* nothing is sent for a pad that is gone */
    stream(0, 300);
    CHECK(shown(PAD_CREATE) == 0);
    g_ps.lx = 128;

    /* test mode: the PS5 sees nothing of a press that was waiting */
    stream(0, 500);
    stream(PAD_CREATE, 20);
    req("POST", "/api/testmode?slot=0&on=2");
    shown_reset();
    stream(PAD_CREATE, 60); stream(0, 200);
    CHECK(seen() == 0 && shown(PAD_CREATE) == 0);
    req("POST", "/api/testmode?slot=0&on=0");
    stream(0, 200);
    CHECK(shown(PAD_CREATE) == 0);
    /* a DualSense window (neutralize) also clears it, and the sticks stay centred */
    stream(PAD_CREATE, 20);
    neutralize(0);
    shown_reset();
    wait_ms(300);
    CHECK(shown(PAD_CREATE) == 0 && g_vp_st[4] == 128 && g_vp_st[7] == 128);
    req("POST", "/api/touchpad?mode=0");
    stream(0, 200);
}

/* X, Y, Z, Rz (8 bits), hat, 13 buttons, and analog triggers (Rx, Ry) in the same report */
static const uint8_t k_trig[] = {
    0x05, 0x01, 0x09, 0x05, 0xA1, 0x01,
    0x15, 0x00, 0x26, 0xFF, 0x00, 0x75, 0x08, 0x95, 0x04, 0x09, 0x30, 0x09, 0x31, 0x09, 0x32, 0x09, 0x35, 0x81, 0x02,
    0x25, 0x07, 0x75, 0x04, 0x95, 0x01, 0x09, 0x39, 0x81, 0x42,
    0x05, 0x09, 0x19, 0x01, 0x29, 0x0C, 0x25, 0x01, 0x75, 0x01, 0x95, 0x0C, 0x81, 0x02,
    0x05, 0x01, 0x26, 0xFF, 0x00, 0x75, 0x08, 0x95, 0x02, 0x09, 0x33, 0x09, 0x34, 0x81, 0x02, 0xC0,
};

static void digital_triggers(void)
{
    static uint8_t ctx[PROFILE_CTX_MAX];
    uint8_t r[8] = { 128, 128, 128, 128, 0x08, 0, 0, 0 };
    pad_state s;

    memset(&s, 0, sizeof s);
    CHECK(fx_generic_setup(ctx, k_trig, sizeof k_trig, 0x1111, 0x3333, NULL));
    /* the trigger axes are in the report but the pad never moves them: only buttons 7 and 8 */
    CHECK(fx_generic_parse(ctx, r, sizeof r, &s) == PARSE_OK && !s.l2 && !s.r2 && !(s.buttons & (PAD_L2 | PAD_R2)));
    r[5] = 0x04; CHECK(fx_generic_parse(ctx, r, sizeof r, &s) == PARSE_OK);
    CHECK((s.buttons & PAD_L2) && s.l2 == 255 && s.r2 == 0);
    r[5] = 0x08; CHECK(fx_generic_parse(ctx, r, sizeof r, &s) == PARSE_OK);
    CHECK((s.buttons & PAD_R2) && s.r2 == 255 && s.l2 == 0 && !(s.buttons & PAD_L2));
    r[5] = 0; CHECK(fx_generic_parse(ctx, r, sizeof r, &s) == PARSE_OK && !s.l2 && !s.r2 && !(s.buttons & (PAD_L2 | PAD_R2)));
    /* a pad whose axis does move: what it says counts, also 0 with the button down */
    r[6] = 90; CHECK(fx_generic_parse(ctx, r, sizeof r, &s) == PARSE_OK && s.l2 == 90 && (s.buttons & PAD_L2));
    r[6] = 0; r[5] = 0x04; CHECK(fx_generic_parse(ctx, r, sizeof r, &s) == PARSE_OK && s.l2 == 0 && (s.buttons & PAD_L2));
    r[5] = 0x08; CHECK(fx_generic_parse(ctx, r, sizeof r, &s) == PARSE_OK && s.r2 == 255);      /* the other one never moved */
}

static void ds4_link(int slot, int up)
{
    uint8_t *L = link_at(g_host_mem, slot);
    *(int *)L = up; *(int *)(L + 0xc) = up; *(int *)(L + 0x10) = 2 + slot; *(int *)(L + L_READY) = up;
    L[0x64] = 0x4c; L[0x65] = 0x05; L[0x66] = 0xcc; L[0x67] = 0x09;
}

/* 1.0.2: the PS5's own log is looked at all the time, but it never takes more than a twentieth
 * of it, and hardly any while there is nothing to see (sim_ds.h plays the rest) */
static int looks(long ms)
{
    int n = g_msgbuf_reads;
    for (long end = g_us + ms * 1000; g_us < end; ) { g_us += 1000; g_now = g_us / 1000; dw_tick(fx6_g_ctx); }
    return g_msgbuf_reads - n;
}
static void log_watch(void)
{
    static const char old[] =
        "<118>[SceShellCore] boot\n"
        "<118>#LOGIN MGR# Receive Event : SCE_MBUS_EVENT_DEVICE_ADDED [DeviceId:0x30300][type:1][subType:22][capabilityBattery:1]\n"
        "<118>#LOGIN MGR# Receive Event : SCE_MBUS_EVENT_DEVICE_ADDED [DeviceId:0x50300][type:1][subType:22][capabilityBattery:1]\n"
        "<118>#LOGIN MGR# Receive Event : SCE_MBUS_EVENT_DEVICE_ADDED [DeviceId:0x5030d][type:1][subType:22][capabilityBattery:0]\n"
        "<118>#LOGIN MGR# : \\mbus_if.cpp(216) : DisconnectDevice : sceMbusDisconnectDevice( 0x30300 )\n"
        "<118>#LOGIN MGR# Receive Event : SCE_MBUS_EVENT_DEVICE_REMOVED [DeviceId:0x30300][SubType:22][REASON:1]\n";
    static const char off[] =
        "<118>#LOGIN MGR# Receive Event : SCE_MBUS_EVENT_DEVICE_REMOVED [DeviceId:0x50300][SubType:22][REASON:1]\n";
    static char two[sizeof old + sizeof off];
    int *nev = (int *)(fx6_g_ctx + CTX_NEV), *nacl = (int *)(fx6_g_ctx + CTX_NACL), n;

    reset_transport();
    *nev = 0; *nacl = 20;                                               /* a DS4 plays */
    k_msgbuf(old, sizeof old - 1);
    g_msgbuf_err = 1; g_msgbuf_us = 0;                                  /* a log that cannot be read: once and never again */
    looks(10);
    CHECK(g_dw_on == -1 && looks(5000) == 0 && !g_ps_known);
    reset_transport();                                                  /* a new start tries again */
    g_msgbuf_err = 0; g_msgbuf_us = 200;
    looks(5);
    CHECK(g_dw_on == 1 && g_ps_known && g_ps_n == 1 && g_ps_dev[0] == 0x50300);     /* who is on, from the old lines */
    CHECK(!g_off_t && !g_add_t && g_guard == GUARD_OFF);                /* and nothing else is made of them */
    n = looks(10000); CHECK(n > 1900 && n < 2500);                      /* 0.2 ms a look: every 4 ms */
    g_msgbuf_us = 3000;
    looks(3000); n = looks(10000); CHECK(n > 140 && n < 175);           /* 3 ms a look: every 60 ms */
    g_msgbuf_us = 20000;
    looks(5000); n = looks(10000); CHECK(n > 75 && n <= 100);           /* 20 ms: ten times a second at most */
    g_msgbuf_us = 200;
    looks(5000); CHECK(looks(1000) > 190);
    *nacl = 0;
    n = looks(10000); CHECK(n >= 38 && n <= 41);                        /* AnyPad reads nothing: every 250 ms */
    *nacl = 20;
    memcpy_small(two, old, sizeof old - 1); memcpy_small(two + sizeof old - 1, off, sizeof off - 1);
    k_msgbuf(two, sizeof old + sizeof off - 2);
    looks(100);
    CHECK(g_ps_known && !g_ps_n);
    n = looks(10000); CHECK(n >= 38 && n <= 41);                        /* none of the PS5's on: the same */
    *nev = *nacl = 0;
    reset_transport();
}

/* a DS4 out of range or with a flat battery, where the DS4 guard is not on (another chip,
 * btyield = 1, or another kind of pad connected too): fix6 holds its last state until the
 * chip gives the link up, about 20 s */
static void silent_ds4(void)
{
    int i, n;

    g_shared = 0;
    ds4_link(0, 1);
    g_ps.lx = 0; g_ps.ly = 128;
    for (i = 0; i < 100; i++) { report(PAD_CROSS); wait_ms(4); fx_pump(g_host_mem, 4); }
    CHECK(g_vp_st[4] == 0 && seen() == PAD_CROSS);
    for (i = 0; i < 225; i++) { wait_ms(4); fx_pump(g_host_mem, 4); }
    CHECK(g_vp_st[4] == 0 && seen() == PAD_CROSS);                    /* 0.9 s: not yet */
    n = g_nvp;
    for (i = 0; i < 50; i++) { wait_ms(4); fx_pump(g_host_mem, 4); }
    CHECK(g_vp_st[4] == 128 && seen() == 0 && g_nvp == n + 1);        /* 1.1 s: centred, no button */
    for (i = 0; i < 500; i++) { wait_ms(4); fx_pump(g_host_mem, 4); }
    CHECK(g_nvp == n + 1);                                            /* once */
    report(PAD_CROSS); CHECK(g_vp_st[4] == 0 && seen() == PAD_CROSS);  /* the signal is back */
    /* another kind of pad may only report changes: left as it is */
    link_at(g_host_mem, 0)[0x66] = 0x34;
    for (i = 0; i < 1000; i++) { wait_ms(4); fx_pump(g_host_mem, 4); }
    CHECK(g_vp_st[4] == 0 && seen() == PAD_CROSS);
    ds4_link(0, 0);
    g_ps.lx = 128;
    report(0);
}

/* a pad that leaves takes everything of it along */
static void pad_leaves(void)
{
    report(PAD_CROSS);
    for (int i = 0; i < 300; i++) { wait_ms(4); report(PAD_CROSS); }
    CHECK(g_prec[0].hz > 200 && g_prec[0].btn == PAD_CROSS);
    req("POST", "/api/testmode?slot=0&on=2");
    g_nrm = 0;
    fx_vpad_remove(0);
    CHECK(g_nrm == 1 && g_rm_slot == 0);
    req("GET", "/api/precision?slot=0&since=0");
    CHECK(got_strstr(g_resp_body, "\"hz\":0,") && got_strstr(g_resp_body, "\"live\":0,") && got_strstr(g_resp_body, "\"b\":0,\"bs\":0,\"test\":0,"));
    CHECK(g_prec[0].seq > 300);                                       /* the page counts on with it */
    req("POST", "/api/testmode?slot=0&on=1");                         /* and says why the test is over */
    CHECK(got_strstr(g_resp_body, "\"on\":0,\"why\":5") != NULL);
    report(PAD_PS); CHECK(seen() == PAD_PS);                          /* the next pad in this slot is not muted */
    report(0);
    fx_vpad_remove(-1); fx_vpad_remove(4); CHECK(g_nrm == 3);         /* any number: only passed on */
}

/* ---- languages: the setting as a new start of AnyPad finds it ---- */
static int lang_from(const char *text, size_t n)
{
    FILE *f = fopen(LANG_FILE, "w");
    got_fwrite(text, 1, n, f);
    fclose(f);
    g_lang = g_lang_known = 0;
    return lang_now();
}
static int same(const char *a, const char *b) { return got_strcmp(a, b) == 0; }

static void languages(void)
{
    char big[600];
    int i, k, n;

    got_remove(LANG_FILE);
    g_lang = g_lang_known = 0;
    CHECK(lang_now() == 0 && same(k_lang[0].code, "pt-BR") && k_lang[0].len == 0);
    CHECK(got_strncmp(notice(0), "AnyPad: parou", 13) == 0);
    for (i = 0; i < LANG_N; i++) {                                    /* each code is found by itself */
        n = got_snprintf(big, sizeof big, "%s\n", k_lang[i].code);
        CHECK(lang_from(big, (size_t)n) == i);
        CHECK(lang_from(big, (size_t)n - 1) == i);
        n = got_snprintf(big, sizeof big, "%s\r\n", k_lang[i].code);  /* written on a PC */
        CHECK(lang_from(big, (size_t)n) == i);
        for (k = 0; k < NOTES_N; k++) CHECK(got_strncmp(notice(k), "AnyPad", 6) == 0 && notice(k)[-1] == (i || k ? 0 : notice(0)[-1]));
    }
    CHECK(lang_from("", 0) == 0 && lang_from("\n", 1) == 0 && lang_from("xx\n", 3) == 0 && lang_from("e", 1) == 0 && lang_from("english\n", 8) == 0);
    for (i = 0; i < (int)sizeof big; i++) big[i] = (char)(i * 37 + 1);
    CHECK(lang_from(big, sizeof big) == 0);                           /* a broken file: Portuguese */
    for (i = 0; i < (int)sizeof big; i++) big[i] = 'a';
    CHECK(lang_from(big, sizeof big) == 0);
    /* the text for a call of fix6's notify: only its own 15 change (the last two are AnyPad's) */
    CHECK(lang_from("en", 2) == 2);
    for (i = k = 0; i < (int)sizeof fx6_text_size; i++) {
        const char *t = fx_notice(fx6_text + i);
        if (t != fx6_text + i) { CHECK(k < NOTES_N - 2 && i == k_notice_at[k] && t == notice(k)); k++; }
    }
    CHECK(k == NOTES_N - 2);
    CHECK(fx_notice(notice(NOTICE_STOPPED)) == notice(NOTICE_STOPPED) && NOTICE_STOPPED == NOTES_N - 1);
    CHECK(fx_notice(notice(NOTICE_AGAIN)) == notice(NOTICE_AGAIN));
    /* the last notice, from start to end */
    CHECK(notice(NOTICE_AGAIN)[got_strlen(notice(NOTICE_AGAIN)) + 1] != 0);
    got_remove(LANG_FILE);
    g_lang = g_lang_known = 0;
}

int main(void)
{
    got_remove(TP_FILE); got_remove(SEND_FILE); got_remove(ST_FILE); got_remove(DZ_FILE); got_remove(YIELD_FILE);
    g_ps.lx = g_ps.ly = g_ps.rx = g_ps.ry = 128;
    g_us = 100000000; g_now = 100000;
    touchpad_combo();
    digital_triggers();
    log_watch();
    silent_ds4();
    pad_leaves();
    languages();
    printf("test_102: %d checks, %d failed\n", g_checks, g_fail);
    return g_fail ? 1 : 0;
}
