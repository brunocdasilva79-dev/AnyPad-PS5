/* fix26: the system's L2CAP set-up on the shared ACL endpoint (0x81) opens the
 * DualSense window by itself, through fix6's real pump and USB ring. */
static void queue_acl(const char *hex)              /* a packet the USB pump queued from 0x81 */
{
    uint8_t *ctx = BASE + 0x646f0;
    int r = *(int *)(ctx + 0x33f5c), c = *(int *)(ctx + 0x33f60), i = (r + c) % 64, n = 0;
    unsigned v;
    while (sscanf(hex, "%2x", &v) == 1) { ctx[0x22b5c + 0x44c * i + n++] = (uint8_t)v; hex += 2; while (*hex == ' ') hex++; }
    *(int *)(ctx + 0x33e5c + 4 * i) = n;
    *(int *)(ctx + 0x33f60) = c + 1;
}
static int window_count(void)                      /* /api/btsys: "windows" (g_body keeps the reply) */
{
    const char *p;
    req("GET", "/api/btsys");
    p = strstr(g_body, "\"windows\":");
    return p ? atoi(p + 10) : -1;
}
static int fix26(void)
{
    static uint8_t host[0x8000];
    uint8_t *ctx = BASE + 0x646f0, *pad = host + 0x5e0;
    int fail = 0, w0, sd, se, st0, ok, i;
    char want[256];
    void *hci[2];
    pump_t step = (pump_t)(BASE + target(0x626d, 0));

    puts(" fix26: the system setting up an L2CAP channel on 0x81 opens the DualSense window");
    g_ms += 60000;                              /* a new minute for the log's line limit */
    GOT(0x2bcc0, stub_ioctl23);
    CHECK(open23(hci) && opened_on(0, 0x82, 0x81, 0x01), "Bluetooth up again on interface 0");
    GOT(0x2bcc0, io24);
    memset(host, 0, sizeof host);
    *(void **)host = hci[0];
    *(void **)(host + 8) = hci[1];
    *(uint8_t **)(BASE + 0x99038) = host;
    *(int *)(host + 0x5d8) = 1;
    memcpy(host + 0x238 + 0x18, "\x4c\x05\xcc\x09", 4);
    g_ms += 500; step(host, 0);
    w0 = window_count();
    CHECK(strstr(g_body, "\"guard\":0,\"listen\":20,") && strstr(g_body, "\"auto\":0,") && w0 >= 1,
          "ready: the 20 s window for the saved DS4 (the page's window of the test above counted)");
    printf("   %s\n", g_body);

    /* the listen window: AnyPad holds every read; the system's set-up is only logged */
    sd = stop_data; se = stop_ev;
    queue_acl("01 20 0c 00 08 00 01 00 02 05 04 00 11 00 41 00");
    g_ms += 4; step(host, 0);
    CHECK(strstr(g_logall, "bt system ACL: handle 0x001 pb 2, 16 bytes, channel 0x0001: 0205040011004100\n") &&
          stop_data == sd && stop_ev == se && window_count() == w0 && strstr(g_body, "\"guard\":0,"),
          "listen window: a connection request of the system is logged (handle, flags, channel, 8 bytes), no window");

    /* the DS4 reconnects and plays: no event reads, 20 ACL reads (Fix24's DS4 guard) */
    memset(pad, 0, 0x18e8);
    *(int *)pad = 1; *(int *)(pad + 0xc) = 1; *(int *)(pad + 0x10) = 2;
    memcpy(pad + 0x64, host + 0x238 + 0x18, 4);
    step(host, 0);
    *(int *)(pad + 0x580) = 1;
    g_ms += 110; state(0, 0x4000); step(host, 0);
    g_ms += 260; state(0, 0x4000); step(host, 0);
    req("GET", "/api/btsys");
    CHECK(strstr(g_body, "\"guard\":1,\"listen\":0,\"pending\":0,") && *(int *)(ctx + CTX_NACL) == 20 &&
          !*(int *)(ctx + CTX_NEV) && g_sent == 0x4000 && stop_ev == se + 40 && stop_data == sd,
          "the DS4 plays: event reads released, its 20 ACL reads kept");

    /* the system's packets that set up nothing: logged, the DS4 keeps playing */
    queue_acl("01 20 0c 00 08 00 01 00 08 07 04 00 de ad be ef");          /* echo request */
    queue_acl("01 20 0c 00 08 00 01 00 07 03 04 00 01 00 40 00");          /* invalid destination CID */
    queue_acl("01 20 0c 00 08 00 01 00 06 04 04 00 41 00 40 00");          /* disconnection request */
    queue_acl("01 20 0e 00 0a 00 01 00 01 05 06 00 02 00 41 00 40 00");    /* command reject */
    queue_acl("01 10 08 00 02 05 04 00 11 00 41 00");                      /* continuation: no L2CAP header */
    queue_acl("01 20 08 00 04 00 41 00 a1 31 00 00");                      /* data on a channel */
    queue_acl("01 20 04 00 08 00 01 00");                                  /* an L2CAP header alone */
    g_ms += 4; state(0, 0x4000); step(host, 0); step(host, 0); step(host, 0);
    CHECK(stop_data == sd && *(int *)(ctx + CTX_NACL) == 20 && window_count() == w0 && strstr(g_body, "\"guard\":1,") &&
          g_sent == 0x4000, "echo, bad CID, close request, reject, continuation, channel data: no window");
    CHECK(strstr(g_logall, "bt system ACL: handle 0x001 pb 2, 16 bytes, channel 0x0001: 08070400deadbeef\n") &&
          strstr(g_logall, "bt system ACL: handle 0x001 pb 1, 12 bytes, channel 000000: 1100410000000000\n") &&
          strstr(g_logall, "bt system ACL: handle 0x001 pb 2, 12 bytes, channel 0x0041: a131000000000000\n"),
          "each system packet in the log; a continuation shows no channel");

    /* Incomplete or inconsistent signalling packets must leave the pad alone. */
    queue_acl("01 20 05 00 01 00 01 00 02");
    queue_acl("01 20 0c 00 08 00 01 00 07 04 04 00 42 00");
    queue_acl("01 20 0c 00 08 00 01 00 07 00 04 00 42 00 42 00");
    queue_acl("01 20 0c 00 08 00 01 00 07 04 05 00 42 00 42 00");
    queue_acl("01 20 0c 00 09 00 01 00 07 04 04 00 42 00 42 00");
    queue_acl("01 20 0d 00 08 00 01 00 07 04 04 00 42 00 42 00");
    queue_acl("01 10 0c 00 08 00 01 00 07 04 04 00 42 00 42 00");
    queue_acl("01 60 0c 00 08 00 01 00 07 04 04 00 42 00 42 00");
    queue_acl("01 20 0c 00 08 00 40 00 07 04 04 00 42 00 42 00");
    state(0, 0x4000);
    for (i = 0; i < 4; ++i) step(host, 0);
    CHECK(window_count() == w0 && stop_data == sd && g_sent == 0x4000,
          "malformed, fragmented, broadcast and non-signalling packets leave the DS4 running");

    /* Rebuild the ACL and L2CAP headers from the Fix25 log. The first signal
     * came at 2015520 ms, followed by an SDP connection request at 2019716 ms.
     * Only the first eight payload bytes were logged for the 20-byte frame. */
    const char *close = "01 20 0c 00 08 00 01 00 07 04 04 00 42 00 42 00";
    const char *setup = "03 20 0c 00 08 00 01 00 02 01 04 00 01 00 40 00";
    const char *config = "04 20 10 00 0c 00 01 00 04 05 08 00 44 00 00 00 01 02 a0 02";
    const char *close2 = "04 20 0c 00 08 00 01 00 07 0a 04 00 43 00 46 00";
    queue_acl(close);
    state_st(0, 0x4000, 226, 5, 248, 8);
    step(host, 0);
    CHECK(window_count() == w0 + 1 && strstr(g_body, "\"early\":1") && strstr(g_body, "\"left\":20,") &&
          strstr(g_body, "\"auto\":1,") && strstr(g_body, "\"guard\":3,") && strstr(g_body, "\"total\":20,"),
          "Fix25 trace: a valid channel close response opens a 20 s early window (1.0: 12 s)");
    CHECK(!g_sent && g_sticks[0] == 128 && g_sticks[1] == 128 && g_sticks[2] == 128 && g_sticks[3] == 128,
          "held buttons released and both sticks centred");
    CHECK(stop_data == sd + 20 && stop_ev == se + 40 && !*(int *)(ctx + CTX_NACL),
          "all 20 ACL reads cancelled, no event reads reclaimed");
    st0 = start_data;
    g_ms += 251; step(host, 0);
    g_ms += 3945; step(host, 0);
    CHECK(window_count() == w0 + 1 && strstr(g_body, "\"left\":16,") &&
          strstr(g_body, "\"pending\":0,\"stopping\":0") && start_data == st0 && !n_complete,
          "at +4196 ms the two queues have no pending reads from AnyPad");
    queue_acl(setup); /* simulate a residual packet despite the stop */
    step(host, 0);
    CHECK(window_count() == w0 + 1 && start_data == st0, "a queued packet cannot extend the early window");
    g_ms += 15803; st_now(0, 0x4000, 228); step(host, 0);
    CHECK(start_data == st0 && !g_sent, "19999 ms: still neutral");
    g_ms++; step(host, 0);
    CHECK(start_data == st0 + 20 && !*(int *)(ctx + CTX_NEV) &&
          *(int *)(ctx + CTX_NACL) == 20 && window_count() == w0 + 1 && strstr(g_body, "\"early\":0"),
          "20000 ms: DS4 data resumed, event reads stay off");

    g_ms += 12; st_now(0, 0x4000, 128); queue_acl(config); step(host, 0);
    CHECK(window_count() == w0 + 1 && g_sent == 0x4000 && strstr(g_logall, "1.0 DS4 input after window") &&
          strstr(g_logall, "cooldown 7988 ms"), "the configuration packet 12 ms after resume cannot pause the DS4 again");
    g_ms += 4122; st_now(0, 0x4000, 128); queue_acl(close2); step(host, 0);
    CHECK(window_count() == w0 + 1 && g_sent == 0x4000, "the second close during cooldown cannot pause the DS4");
    g_ms += 3865; st_now(0, 0x4000, 128); queue_acl(setup); step(host, 0);
    CHECK(window_count() == w0 + 1 && g_sent == 0x4000, "7999 ms: automatic pauses still blocked");
    g_ms++; queue_acl(setup); step(host, 0);
    CHECK(window_count() == w0 + 2 && strstr(g_body, "\"left\":45,") && strstr(g_body, "\"early\":0"),
          "8000 ms: setup without an early warning starts a retry window (45 s)");
    g_ms += 300; step(host, 0);
    snprintf(want, sizeof want, "/api/resume?id=%d", w0 + 1);
    req("POST", want);
    CHECK(g_status == 409 && !*(int *)(ctx + CTX_NACL), "a stale resume request cannot end a new window");
    snprintf(want, sizeof want, "/api/resume?id=%d", w0 + 2);
    req("GET", want);
    CHECK(g_status == 404, "resume requires POST");
    req("POST", "/api/resume?id=");
    CHECK(g_status == 409, "resume requires a window number");
    req("POST", want);
    CHECK(g_status == 200 && !strcmp(g_body, "{\"ok\":1}"), "the page can resume the active window early");
    req("POST", want);
    CHECK(g_status == 409, "repeated resume ignored even before the pump ticks");
    step(host, 0);
    CHECK(*(int *)(ctx + CTX_NACL) == 20 && !*(int *)(ctx + CTX_NEV) && start_data == st0 + 40,
          "manual resume restarts exactly 20 ACL reads once");
    state(0, 0x4000); queue_acl(close); step(host, 0);
    CHECK(g_sent == 0x4000 && window_count() == w0 + 2, "manual resume also starts cooldown");
    req("POST", "/api/dualsense");
    CHECK(g_status == 200 && window_count() == w0 + 3 && strstr(g_body, "\"auto\":0,"),
          "the page can request a window during cooldown");
    g_ms += 300; step(host, 0);
    g_ms += 29700; step(host, 0);
    g_ms += 8000; state(0, 0x4000); step(host, 0);
    w0 += 3;

    /* a connection request (HID control) from the system's pad: the window opens */
    sd = stop_data;
    queue_acl("01 20 0c 00 08 00 01 00 02 05 04 00 11 00 41 00");
    g_ms += 4; state(0, 0x4000); CHECK(g_sent == 0x4000, "a button held just before");
    step(host, 0);
    req("GET", "/api/btsys");
    CHECK(stop_data == sd + 20 && !*(int *)(ctx + CTX_NACL) && !*(int *)(ctx + CTX_NEV) && !g_sent &&
          strstr(g_body, "\"guard\":3,") && strstr(g_body, "\"left\":45,") && strstr(g_body, "\"auto\":1,"),
          "the system's connection request: every ACL read cancelled for 45 s, the DS4 centred");
    CHECK(window_count() == w0 + 1, "the window counted");
    st0 = start_data;
    snprintf(want, sizeof want, "bt: 1.0 DualSense window %d (retry): data and events released for 45 s\n"
             "bt: 1.0 L2CAP on handle 0x001 (code 0x02)\n", w0 + 1);
    CHECK(strstr(g_logall, want) != NULL, "both lines in the log");
    printf("   %s", want);

    /* during the window: one at a time; the page's button refused; reads drained */
    queue_acl("01 20 10 00 0c 00 01 00 04 06 08 00 40 00 00 00 01 02 a0 02");   /* already queued */
    step(host, 0);
    CHECK(window_count() == w0 + 1 && stop_data == sd + 20, "a configuration request already queued opens no second window");
    req("POST", "/api/dualsense");
    CHECK(g_status == 409 && stop_data == sd + 20, "the page's button cannot stack a window on it");
    g_ms += 300; step(host, 0);
    req("GET", "/api/btsys");
    CHECK(strstr(g_body, "\"guard\":3,") && strstr(g_body, "\"left\":45,") && strstr(g_body, "\"pending\":0,\"stopping\":0,"),
          "every read drained, 45 s shown (rounded up)");
    g_ms += 44699; st_now(0, 0x4000, 250); step(host, 0);
    CHECK(!g_sent && start_data == st0 && !*(int *)(ctx + CTX_NACL), "44.999 s: still no DS4 input, no reads");
    snprintf(want, sizeof want, "bt: 1.0 DualSense window %d over, DS4 data resumed\n", w0 + 1);
    CHECK(!strstr(g_logall, want), "not over yet");
    g_ms++; step(host, 0);
    CHECK(start_data == st0 + 20 && *(int *)(ctx + CTX_NACL) == 20 && !*(int *)(ctx + CTX_NEV) && strstr(g_logall, want),
          "45 s: the 20 ACL reads come back, the event reads stay with the PS5");
    state(0, 0x4000); step(host, 0);
    req("GET", "/api/btsys");
    CHECK(g_sent == 0x4000 && strstr(g_body, "\"guard\":1,") && strstr(g_body, "\"auto\":0,"), "the DS4 plays again");

    /* later: a connection response (the PS5 opened a channel) on another handle opens a second one */
    for (ok = 1, i = 0; i < 16; i++) {
        g_ms += 500; state(0, i & 1 ? 0x4000 : 0); step(host, 0);
        if (*(int *)(ctx + CTX_NACL) != 20) ok = 0;
    }
    CHECK(ok, "8 s of play after the window: the guard holds");
    sd = stop_data;
    queue_acl("04 20 10 00 0c 00 01 00 03 02 08 00 40 00 41 00 00 00 00 00");
    g_ms += 4; step(host, 0);
    CHECK(window_count() == w0 + 2 && strstr(g_body, "\"guard\":3,") && strstr(g_body, "\"auto\":1,") && stop_data == sd + 20,
          "a connection response on handle 0x004: a second window");
    snprintf(want, sizeof want, "on handle 0x004 (code 0x03)\n");
    CHECK(strstr(g_logall, want) != NULL, "its line names the handle and the code");
    g_ms += 300; step(host, 0);
    g_ms += 44700; step(host, 0);
    CHECK(*(int *)(ctx + CTX_NACL) == 20 && window_count() == w0 + 2 && strstr(g_body, "\"guard\":1,"), "and it ends after 45 s");

    /* the page's button still works, as the page's window (30 s; 1.0: 15 s) */
    state(0, 0x4000); step(host, 0);
    req("POST", "/api/dualsense");
    CHECK(g_status == 200 && window_count() == w0 + 3 && strstr(g_body, "\"auto\":0,") && strstr(g_body, "\"left\":30,") &&
          strstr(g_body, "\"total\":30,"), "the page's button: a 30 s window, not marked automatic");
    snprintf(want, sizeof want, "bt: 1.0 DualSense window %d (page): data and events released for 30 s\n", w0 + 3);
    CHECK(strstr(g_logall, want) != NULL, "its line says page");
    g_ms += 300; step(host, 0);
    g_ms += 29700; step(host, 0);
    CHECK(*(int *)(ctx + CTX_NACL) == 20, "the page's window ends after 30 s");
    state(0, 0x4000); step(host, 0);

    /* 1.0.1: during a window the PS5's own log (kern.msgbuf) is watched: its device lines go
     * to AnyPad's log, and a controller it adds that is not one of AnyPad's (...030d) ends
     * the window 10 s later; the watch goes on 30 s after the window */
    g_mb_off = 0;
    snprintf(g_mb, sizeof g_mb, "%s", "<118>[SceShellCore] before the window\n" LINE_ADDED("0x5030d"));
    g_ms += 500; state(0, 0x4000); step(host, 0);
    req("POST", "/api/dualsense");
    CHECK(g_status == 200 && window_count() == w0 + 4 && strstr(g_body, "\"left\":30,") && strstr(g_body, "\"seen\":0"),
          "another page window: 30 s, nothing seen yet (older lines are not read)");
    strcat(g_mb, "<118>[Umm] processMbusEvent() event=DEVICE_ADDED deviceId=0x50300 deviceType=1 userId=0x0(0)\n"
                 LINE_ADDED("0x6030d")
                 "<118>#LOGIN MGR# Receive Event : SCE_MBUS_EVENT_DEVICE_ADDED [DeviceId:0x50300][type:1][subType:1][capabilityBattery:1]\n"
                 "<118>[SceShellCore] something else\n");
    g_ms += 2000; step(host, 0);
    CHECK(strstr(g_logall, "ps5: <118>[Umm] processMbusEvent() event=DEVICE_ADDED deviceId=0x50300 deviceType=1 userId=0x0(0)\n") &&
          strstr(g_logall, "ps5: <118>#LOGIN MGR# Receive Event : SCE_MBUS_EVENT_DEVICE_ADDED [DeviceId:0x50300]") &&
          !strstr(g_logall, "something else") && !strstr(g_logall, "before the window"),
          "the PS5's device lines go to the log as \"ps5: ...\", nothing else");
    snprintf(want, sizeof want, "bt: 1.0.1 the PS5 added controller 0x50300 during DualSense window %d\n", w0 + 4);
    CHECK(strstr(g_logall, want) != NULL, "the controller the PS5 added is named (AnyPad's own 0x6030d is not taken for it)");
    printf("   %s", want);
    req("GET", "/api/btsys");
    CHECK(strstr(g_body, "\"guard\":3,") && strstr(g_body, "\"left\":10,") && strstr(g_body, "\"seen\":1"),
          "the window now ends 10 s later (the page says the PS5 found it)");
    g_ms += 9999; step(host, 0);
    CHECK(!*(int *)(ctx + CTX_NACL), "9.999 s: still the DualSense's");
    g_ms += 1; step(host, 0);
    CHECK(*(int *)(ctx + CTX_NACL) == 20, "10 s: the DS4's reads come back");
    strcat(g_mb, "<118>[mbus:327] sceBtGetJackStatus failed\n");
    for (i = 0; i < 4; i++) { g_ms += 250; state(0, 0x4000); step(host, 0); }
    CHECK(strstr(g_logall, "ps5: <118>[mbus:327] sceBtGetJackStatus failed\n") != NULL, "still watched after the window");
    for (i = 0; i < 30; i++) { g_ms += 1000; state(0, 0x4000); step(host, 0); }
    CHECK(strstr(g_logall, "bt: 1.0.1 system log watch over: 4 line(s), the PS5 added a controller\n") != NULL,
          "30 s after the window the watch ends, summed up");
    printf("   %s\n", logline("system log watch over"));
    w0++;

    /* a set-up packet during a pause that is not the DS4 guard (idle, no pad): nothing */
    *(int *)pad = 0;
    g_ms += 1500; step(host, 0);
    g_ms += 21000; step(host, 0);
    g_ms += 300; step(host, 0);
    req("GET", "/api/btsys");
    sd = stop_data; i = window_count();
    queue_acl("01 20 0c 00 08 00 01 00 02 07 04 00 13 00 42 00");
    g_ms += 4; step(host, 0);
    CHECK(window_count() == i && i == w0 + 3 && stop_data == sd && strstr(g_body, "\"guard\":2,"),
          "no pad of AnyPad's: a set-up packet left in the ring opens nothing");
    printf("   %s\n", g_body);
    *(void **)(BASE + 0x99038) = NULL;
    GOT(0x2bcc0, stub_ioctl23);
    return fail;
}
