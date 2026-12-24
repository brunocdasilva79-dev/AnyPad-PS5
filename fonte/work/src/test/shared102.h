/* 1.0.2, in the built ELF: a pad that leaves through fix6's own on_disconnect, a short tap
 * of Create with "Create + Options = touchpad", a DS4 out of range with the DS4 guard off. */
static int g_deleted;
static int stub_delete(int handle) { g_deleted = handle; return 0; }
typedef void (*on_disconnect_t)(void *, int);

static int shown102(uint32_t bit, int ms, pump_sleep_t pump)     /* ms the PS5 sees a button, no report coming */
{
    int n = 0;
    while (ms-- > 0) { if (g_sent & bit) n++; g_ms++; pump(); }
    return n;
}

static int fix102(void)
{
    static uint8_t host[0x8000];
    uint8_t *pad = host + 0x5e0;
    pump_sleep_t pump = (pump_sleep_t)(BASE + target(0x127a0, 0));
    pump_t step = (pump_t)(BASE + target(0x626d, 0));
    void *hci[2];
    int fail = 0, i, n, on = 0;

    puts(" 1.0.2: a pad leaves; short taps; a PS4 pad out of range");
    CHECK(BASE[0x162ea] == 0x67 && in_new(target(0x162ea, 1)), "fix6's on_disconnect goes through the new code");
    /* what fix6 has when a pad goes: its virtual pad ready, X held */
    g_nnotes = 0;
    GOT(0x2bd70, stub_delete);
    for (i = 0; i < 400; i++) { state(1, 0x4000); pump(); }
    req("GET", "/api/precision?slot=1&since=0");
    CHECK(strstr(g_body, "\"hz\":250,") && strstr(g_body, "\"live\":1,") && strstr(g_body, "\"b\":16384,"), "J2 plays at 250 Hz, X held");
    st_now(1, 0x4000, 90); st_now(1, 0x4000, 80);               /* one state waits for its 4 ms */
    n = g_nsent;
    ((on_disconnect_t)(BASE + 0x162e0))(NULL, 1);
    CHECK(g_deleted == 7 && g_nnotes == 1 && *(int *)slot(1) == 0, "fix6 still deletes the virtual pad and tells the user");
    g_ms += 10; pump();
    CHECK(g_nsent == n, "nothing more is sent for it");
    req("GET", "/api/precision?slot=1&since=0");
    CHECK(strstr(g_body, "\"hz\":0,") && strstr(g_body, "\"live\":0,") && strstr(g_body, "\"b\":0,\"bs\":0,"),
          "the page sees no pad there: no rate, no button");
    *(uint32_t *)slot(1) = 3; *(uint32_t *)(slot(1) + 8) = 7; *(uint32_t *)(slot(1) + 0x60) = 1;
    state(1, 0x20); CHECK(g_sent == 0x20, "the next pad in the slot plays at once");
    state(1, 0);

    /* the touchpad combo: a 20 ms tap of Create, on a pad that only reports changes */
    req("POST", "/api/touchpad?mode=2");
    g_ms += 3000; st_now(1, 0x1, 128); on = shown102(0x1, 20, pump);
    st_now(1, 0, 128); on += shown102(0x1, 200, pump);
    printf("   a 20 ms tap: %d ms on the PS5\n", on);
    CHECK(on >= 19 && on <= 21 && !g_sent, "a 20 ms tap of Create reaches the PS5 as 20 ms");
    st_now(1, 0x1, 128); shown102(0x1, 20, pump); st_now(1, 0x9, 128); on = shown102(0x100000, 50, pump);
    CHECK(on == 50 && g_sent == 0x100000, "Create, Options 20 ms later: the touchpad, no Create before it");
    st_now(1, 0, 128); shown102(0x1, 60, pump);
    req("POST", "/api/touchpad?mode=0");

    /* a DS4 goes out of range with btyield = 1 (no DS4 guard) */
    GOT(0x2bcc0, stub_ioctl23);
    i = open23(hci);
    GOT(0x2bcc0, io24);
    memset(host, 0, sizeof host);
    *(void **)host = hci[0];
    *(void **)(host + 8) = hci[1];
    *(uint8_t **)(BASE + 0x99038) = host;
    req("POST", "/api/btyield?v=1");
    *(int *)pad = 1; *(int *)(pad + 0xc) = 1; *(int *)(pad + 0x10) = 2; *(int *)(pad + 0x580) = 1;
    memcpy(pad + 0x64, "\x4c\x05\xcc\x09", 4);
    for (n = 0; n < 200; n++) { state_st(0, 0x4000, 128, 0, 128, 128); step(host, 0); }
    CHECK(i == 1 && g_sent == 0x4000 && g_sticks[1] == 0, "a PS4 pad holds the stick forward and X");
    g_logall_len = 0; g_logall[0] = 0;
    g_ms += 990; step(host, 0);
    CHECK(g_sent == 0x4000 && g_sticks[1] == 0, "0.99 s without a report: as it was");
    g_ms += 10; step(host, 0);
    CHECK(!g_sent && g_sticks[1] == 128 && strstr(g_logall, "bt: pad 1 sent nothing for 1 s: centred until it is back"),
          "1 s: stick centred, X let go (fix6 held them until the chip gave the link up)");
    state_st(0, 0x4000, 128, 0, 128, 128);
    CHECK(g_sent == 0x4000 && g_sticks[1] == 0, "the signal is back: it plays on");
    state(0, 0);
    req("POST", "/api/btyield?v=0");
    *(void **)(BASE + 0x99038) = NULL;
    GOT(0x2bcc0, stub_ioctl23);
    return fail;
}
