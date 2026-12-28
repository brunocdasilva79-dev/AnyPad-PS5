/* fix26 and 1.0.2: the PS5's own Bluetooth on the endpoints AnyPad reads, through fix6's
 * real pump and USB ring: what opens a window, what AnyPad does in it, how it ends.
 * The packets and the PS5's lines are those of the user's logs. */
static void queue_acl(const char *hex)              /* a packet the USB pump queued from 0x81 */
{
    uint8_t *ctx = BASE + 0x646f0;
    int r = *(int *)(ctx + 0x33f5c), c = *(int *)(ctx + 0x33f60), i = (r + c) % 64, n = 0;
    unsigned v;
    while (sscanf(hex, "%2x", &v) == 1) { ctx[0x22b5c + 0x44c * i + n++] = (uint8_t)v; hex += 2; while (*hex == ' ') hex++; }
    *(int *)(ctx + 0x33e5c + 4 * i) = n;
    *(int *)(ctx + 0x33f60) = c + 1;
}
static void queue_ev(const char *hex)               /* an event from 0x82 */
{
    uint8_t *ctx = BASE + 0x646f0;
    int r = *(int *)(ctx + 0x22b54), c = *(int *)(ctx + 0x22b58), i = (r + c) % 64, n = 0;
    unsigned v;
    while (sscanf(hex, "%2x", &v) == 1) { ctx[0x11754 + 0x44c * i + n++] = (uint8_t)v; hex += 2; while (*hex == ' ') hex++; }
    *(int *)(ctx + 0x22a54 + 4 * i) = n;
    *(int *)(ctx + 0x22b58) = c + 1;
}
static int window_count(void)                      /* /api/btsys: "windows" (g_body keeps the reply) */
{
    const char *p;
    req("GET", "/api/btsys");
    p = strstr(g_body, "\"windows\":");
    return p ? atoi(p + 10) : -1;
}
static uint8_t *g_host26;
static void play(pump_t step, int ms)              /* the DS4 sends, X held */
{
    for (; ms > 0; ms -= 4) { state(0, 0x4000); step(g_host26, 0); }
}
static int cut_sent(int n0, int handle)            /* one Disconnect of that link and nothing else */
{
    return commands == n0 + 1 && last_op == 0x0406 && last_p[0] == handle && !last_p[1] && last_p[2] == 0x13;
}
#define PS5_OFF(id) \
    "<118>[SceShellUI] I/PSM.UI : OnFocusActiveSceneChanged [ReactPopupMenu : PopupModalScene] -> [Noname : ReactModalScene]\n" \
    "<118>SetDeviceIndexBehavior: mode=SpecificUser, param=0x139dc8e9\n" \
    "<118>#LOGIN MGR# : \\mbus_if.cpp(216) : DisconnectDevice : sceMbusDisconnectDevice( " id " )\n" \
    "<118>sceMbusDisconnectDevice( " id " )\n" \
    "<118>@ mbusDisconnectDevice:L2217\n" \
    "<118>* removeDevice:L1906 [MBUS] Receive device disconnect event.(deviceId=" id ")\n" \
    "<118>#LOGIN MGR# Receive Event : SCE_MBUS_EVENT_DEVICE_REMOVED [DeviceId:" id "][SubType:22][REASON:1]\n"
#define PS5_ADDED(id) \
    "<118>#LOGIN MGR# Receive Event : SCE_MBUS_EVENT_DEVICE_ADDED [DeviceId:" id "][type:1][subType:22][capabilityBattery:1]\n"

static int fix26(void)
{
    static uint8_t host[0x8000];
    uint8_t *ctx = BASE + 0x646f0, *pad = host + 0x5e0;
    int fail = 0, w0, sd, se, st0, c0, n0, i;
    char want[256];
    void *hci[2];
    pump_t step = (pump_t)(BASE + target(0x626d, 0));
    /* the packets of the Fix25 log (2015520, 2019716, 2093323 ms); of the 20-byte one only
     * the first eight bytes of the payload were logged */
    const char *close = "01 20 0c 00 08 00 01 00 07 04 04 00 42 00 42 00";
    const char *setup = "03 20 0c 00 08 00 01 00 02 01 04 00 01 00 40 00";
    const char *config = "04 20 10 00 0c 00 01 00 04 05 08 00 44 00 00 00 01 02 a0 02";

    puts(" fix26, 1.0.2: AnyPad gets out of the way of the PS5's own controllers");
    g_host26 = host;
    g_ms += 60000;                              /* a new minute for the log's line limit */
    g_mb[0] = 0; g_mb_off = 0;
    strcpy(g_mb, "<118>[SceShellCore] boot\n" PS5_ADDED("0x30300") PS5_OFF("0x30300") PS5_ADDED("0x50300") LINE_ADDED("0x5030d"));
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
    printf("   %s\n   %s\n", g_body, logline("watching the PS5's log"));
    CHECK(strstr(logline("watching the PS5's log"), "controllers of the PS5's on: 1") &&
          !strstr(logline("watching the PS5's log"), "not known"),
          "the PS5's log from before: one controller off again, one on (0x50300); AnyPad's own 0x5030d not counted");

    /* waiting for the saved DS4, AnyPad holds every read: a DualSense that connects loses its first packet */
    sd = stop_data; se = stop_ev; n0 = g_nnotes; c0 = commands;
    queue_acl("01 20 0c 00 08 00 01 00 02 05 04 00 11 00 41 00");
    g_ms += 4; step(host, 0);
    CHECK(strstr(g_logall, "bt system ACL: handle 0x001 pb 2, 16 bytes, channel 0x0001: 0205040011004100\n") &&
          stop_data == sd + 20 && stop_ev == se + 40 && window_count() == w0 + 1 && strstr(g_body, "\"guard\":3,"),
          "a connection step of the PS5's taken while AnyPad waits for a pad: everything released");
    for (i = 0; i < 3; i++) { g_ms += 4; step(host, 0); }
    CHECK(cut_sent(c0, 1) && g_nnotes == n0 + 1 && strstr(g_note, "PS") && strstr(g_note, "DualSense"),
          "with AnyPad's event reads gone, that link is closed (0x0406) and the screen asks for the PS button");
    printf("   screen: %s\n", g_note);
    g_ms += 30000; step(host, 0); step(host, 0);
    req("GET", "/api/btsys");
    CHECK(strstr(g_body, "\"guard\":0,") && *(int *)(ctx + CTX_NEV) == 40 && *(int *)(ctx + CTX_NACL) == 20 &&
          !strstr(g_body, "\"listen\":0,"), "30 s: every read is back and the wait for the DS4 goes on where it was");

    /* the DS4 reconnects and plays: no event reads, 20 ACL reads (Fix24's DS4 guard) */
    sd = stop_data; se = stop_ev;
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
    w0 = window_count();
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

    /* ---- the PS5 turns its DualSense off: its log says so first ---- */
    g_ms += 60000; play(step, 16000);           /* a new minute; nothing being set up for 16 s */
    c0 = commands; sd = stop_data; n0 = g_nnotes; st0 = start_data;
    strcat(g_mb, "<118>[SceShellCore] something else\n" PS5_OFF("0x50300"));
    state(0, 0x4000); CHECK(g_sent == 0x4000, "X held on the DS4");
    step(host, 0);
    CHECK(window_count() == w0 + 1 && strstr(g_body, "\"guard\":3,") && strstr(g_body, "\"left\":2,") && strstr(g_body, "\"why\":4,") &&
          stop_data == sd + 20 && !*(int *)(ctx + CTX_NACL) && !*(int *)(ctx + CTX_NEV),
          "the PS5's line (fix9 log, 881802): in the same turn AnyPad stops reading, before the DualSense can answer");
    CHECK(!g_sent && g_sticks[0] == 128 && g_sticks[1] == 128 && g_sticks[2] == 128 && g_sticks[3] == 128,
          "the DS4 rests: buttons up, sticks centred");
    CHECK(strstr(g_logall, "bt: 1.0.2 the PS5 turns off controller 0x50300: AnyPad steps aside\n") &&
          strstr(g_logall, "ps5: <118>sceMbusDisconnectDevice( 0x50300 )\n") &&
          strstr(g_logall, "ps5: <118>#LOGIN MGR# Receive Event : SCE_MBUS_EVENT_DEVICE_REMOVED [DeviceId:0x50300]") &&
          !strstr(g_logall, "something else") && !strstr(g_logall, "SCE_MBUS_EVENT_DEVICE_ADDED [DeviceId:0x30300]"),
          "in the log, with the PS5's lines about devices; no others and no old ones");
    g_ms += 1495; step(host, 0);
    CHECK(!*(int *)(ctx + CTX_NACL) && start_data == st0, "1.495 s: still out of the way");
    g_ms += 10; step(host, 0);
    state(0, 0x4000); step(host, 0);
    CHECK(*(int *)(ctx + CTX_NACL) == 20 && start_data == st0 + 20 && !*(int *)(ctx + CTX_NEV) && g_sent == 0x4000 &&
          commands == c0 && g_nnotes == n0, "1.5 s: the DS4 plays again; nothing had to be closed, nothing on the screen");

    /* the answer comes late and AnyPad gets it: the link is closed for the PS5 */
    c0 = commands;
    queue_acl(close); state(0, 0x4000); step(host, 0);
    CHECK(cut_sent(c0, 1) && window_count() == w0 + 2 && strstr(g_body, "\"why\":2,"),
          "the DualSense's answer taken 1.5 s after the line: AnyPad closes that link, so the PS5 is through with it");
    g_ms += 3000; step(host, 0); play(step, 16000);

    /* a PS5 that says nothing (Fix25 trace): an answer that belongs to no connection being made */
    w0 = window_count(); c0 = commands; sd = stop_data;
    queue_acl(close); state_st(0, 0x4000, 226, 5, 248, 8); step(host, 0);
    CHECK(window_count() == w0 + 1 && strstr(g_body, "\"left\":3,") && strstr(g_body, "\"auto\":1,") && strstr(g_body, "\"total\":3,") &&
          stop_data == sd + 20 && cut_sent(c0, 1) && !g_sent && g_sticks[0] == 128,
          "the same answer without the PS5's line: released for 3 s, the link closed (1.0.1: 20 s, never closed)");
    g_ms += 260; step(host, 0); req("GET", "/api/btsys");
    CHECK(strstr(g_body, "\"pending\":0,\"stopping\":0,"), "both queues empty");
    g_ms += 2741; step(host, 0); state(0, 0x4000); step(host, 0);
    CHECK(g_sent == 0x4000 && *(int *)(ctx + CTX_NACL) == 20, "3 s: the DS4 is back");
    CHECK(strstr(g_logall, "1.0 DS4 input after window") != NULL, "the first input after the window is in the log");

    /* ---- it comes back (4196 ms after the first packet, as in that log) ---- */
    g_ms += 1190; state(0, 0x4000);
    w0 = window_count(); c0 = commands; sd = stop_data; n0 = g_nnotes;
    queue_acl(setup); step(host, 0);
    CHECK(window_count() == w0 + 1 && strstr(g_body, "\"left\":30,") && strstr(g_body, "\"why\":1,") && stop_data == sd + 20 &&
          cut_sent(c0, 3) && g_nnotes == n0 + 1,
          "its first packet taken: 30 s for it, the lost attempt closed (handle 3), the PS button asked for");
    snprintf(want, sizeof want, "bt: 1.0 DualSense window %d (retry): data and events released for 30000 ms\n", w0 + 1);
    CHECK(strstr(g_logall, want) != NULL, "the window in the log");
    g_ms += 5000; step(host, 0);
    strcat(g_mb, "<118>[MBUS] SCE_MBUS_EVENT_DEVICE_ADDED [DeviceId:0x4000000070000][type:0][subType:8][capabilityBattery:0]\n"
                 LINE_ADDED("0x6030d"));
    g_ms += 250; step(host, 0); req("GET", "/api/btsys");
    CHECK(strstr(g_body, "\"left\":25,") && strstr(g_body, "\"seen\":0"),
          "something else the PS5 adds, or a virtual pad of AnyPad's: the window goes on");
    strcat(g_mb, PS5_ADDED("0x70300"));
    g_ms += 250; step(host, 0); req("GET", "/api/btsys");
    CHECK(strstr(g_body, "\"left\":4,") && strstr(g_body, "\"seen\":1"), "the PS5 has the DualSense: 4 s more (1.0.1: 10 s)");
    snprintf(want, sizeof want, "bt: 1.0.1 the PS5 added controller 0x70300 during DualSense window %d\n", w0 + 1);
    CHECK(strstr(g_logall, want) != NULL, "named in the log");
    g_ms += 3999; step(host, 0);
    CHECK(!*(int *)(ctx + CTX_NACL), "3.999 s: still the DualSense's");
    g_ms += 1; step(host, 0);
    CHECK(*(int *)(ctx + CTX_NACL) == 20, "4 s: the DS4's reads come back");
    state(0, 0x4000); c0 = commands; n0 = g_nnotes;
    queue_acl("05 20 0c 00 08 00 01 00 02 03 04 00 13 00 42 00"); step(host, 0);
    CHECK(window_count() == w0 + 2 && commands == c0 && g_nnotes == n0 && strstr(g_body, "\"left\":3,"),
          "another step right after it was added: released for 3 s only, its link stays");
    snprintf(want, sizeof want, "/api/resume?id=%d", w0 + 2);
    req("POST", want); step(host, 0);
    g_ms += 60000; play(step, 16000);

    /* ---- a configuration request: the DualSense repeats it by itself (Fix25 trace) ---- */
    w0 = window_count(); c0 = commands; n0 = g_nnotes; st0 = start_data;
    strcat(g_mb, PS5_OFF("0x70300")); g_ms += 4; state(0, 0x4000); step(host, 0);
    g_ms += 1500; step(host, 0); play(step, 4000);
    CHECK(window_count() == w0 + 1, "turned off again");
    w0++; st0 = start_data; c0 = commands;
    queue_acl(config); state(0, 0x4000); step(host, 0);
    CHECK(window_count() == w0 + 1 && strstr(g_body, "\"left\":30,") && commands == c0 && g_nnotes == n0,
          "a configuration request taken: 30 s, the link stays, nothing on the screen");
    snprintf(want, sizeof want, "/api/resume?id=%d", w0);
    req("POST", want);
    CHECK(g_status == 409 && !*(int *)(ctx + CTX_NACL), "a stale resume request cannot end a new window");
    snprintf(want, sizeof want, "/api/resume?id=%d", w0 + 1);
    req("GET", want);
    CHECK(g_status == 404, "resume requires POST");
    req("POST", "/api/resume?id=");
    CHECK(g_status == 409, "resume requires a window number");
    req("POST", want);
    CHECK(g_status == 200 && !strcmp(g_body, "{\"ok\":1}"), "the page can resume the active window early");
    req("POST", want);
    CHECK(g_status == 409, "repeated resume ignored even before the pump ticks");
    step(host, 0);
    CHECK(*(int *)(ctx + CTX_NACL) == 20 && !*(int *)(ctx + CTX_NEV) && start_data == st0 + 20,
          "manual resume restarts exactly 20 ACL reads once");

    /* ---- two windows in a row for nothing: for a minute they are short and rare ---- */
    play(step, 1000);
    queue_acl(config); state(0, 0x4000); step(host, 0);
    CHECK(window_count() == w0 + 2, "a second one (no fixed 8 s in which the DualSense is ignored any more)");
    g_ms += 30001; step(host, 0); play(step, 100);
    c0 = commands;
    queue_acl(setup); state(0, 0x4000); step(host, 0);
    CHECK(window_count() == w0 + 3 && strstr(g_body, "\"left\":10,") && strstr(g_body, "\"why\":8,") && cut_sent(c0, 3),
          "neither brought a controller: the next attempt is closed as well, but gets 10 s only");
    g_ms += 10000; step(host, 0); play(step, 100);
    c0 = commands;
    queue_acl(config); queue_acl(setup); state(0, 0x4000); step(host, 0); step(host, 0);
    CHECK(window_count() == w0 + 3 && g_sent == 0x4000 && commands == c0 && strstr(g_logall, "again and again: left alone for now"),
          "and what calls again within 30 s is left alone: the DS4 plays");
    w0++;
    req("POST", "/api/dualsense"); step(host, 0);
    CHECK(window_count() == w0 + 3 && strstr(g_body, "\"auto\":0,") && strstr(g_body, "\"left\":30,") && strstr(g_body, "\"total\":30,") &&
          strstr(g_body, "\"why\":3,") && last_op == 0x0c1a && last_p[0] == 2 && commands == c0 + 1,
          "but the page's button opens one: 30 s, and controllers may call (Write Scan Enable 2)");
    req("POST", "/api/dualsense");
    CHECK(g_status == 409 && window_count() == w0 + 3, "a second press cannot stack one on it");
    g_ms += 30000; step(host, 0); play(step, 100);
    strcat(g_mb, PS5_ADDED("0x30300")); g_ms += 250; play(step, 8);
    strcat(g_mb, PS5_OFF("0x30300")); play(step, 8);
    CHECK(window_count() == w0 + 4 && strstr(g_body, "\"why\":4,"), "and so does a controller the PS5 turns off");
    g_ms += 1500; step(host, 0);
    g_ms += 60000; play(step, 4000);
    c0 = commands;
    queue_acl(setup); state(0, 0x4000); step(host, 0);
    CHECK(window_count() == w0 + 5 && cut_sent(c0, 3), "after the minute windows open by themselves again");
    g_ms += 30001; step(host, 0); play(step, 100);

    /* ---- a menu of the PS5's closes: maybe "turn off" ---- */
    strcat(g_mb, PS5_ADDED("0x50300")); g_ms += 250; play(step, 8);
    w0 = window_count(); sd = stop_data;
    strcat(g_mb, "<118>[SceShellUI] I/PSM.UI : OnFocusActiveSceneChanged [ReactPopupMenu : PopupModalScene] -> [Noname : ReactModalScene]\n");
    state(0, 0x4000); step(host, 0);
    CHECK(stop_data == sd + 20 && window_count() == w0 && g_sent == 0x4000, "the data reads stop at once; the DS4 keeps its state, no window yet");
    strcat(g_mb, "<118>#LOGIN MGR# : \\mbus_if.cpp(216) : DisconnectDevice : sceMbusDisconnectDevice( 0x5030d )\n");
    g_ms += 4; step(host, 0);
    CHECK(window_count() == w0 && g_sent == 0x4000, "AnyPad's own virtual pad (0x5030d) going is none");
    strcat(g_mb, "<118>#LOGIN MGR# : \\mbus_if.cpp(216) : DisconnectDevice : sceMbusDisconnectDevice( 0x50300 )\n");
    g_ms += 4; step(host, 0);
    CHECK(window_count() == w0 + 1 && !g_sent && stop_data == sd + 20, "the line within 200 ms: now it is a window");
    g_ms += 1500; step(host, 0); play(step, 100);
    CHECK(*(int *)(ctx + CTX_NACL) == 20 && g_sent == 0x4000, "1.5 s, and the DS4 plays");
    strcat(g_mb, PS5_ADDED("0x50300")); g_ms += 250; play(step, 8);
    sd = stop_data; st0 = start_data; w0 = window_count();
    strcat(g_mb, "<118>[SceShellUI] I/PSM.UI : OnFocusActiveSceneChanged [ReactPopupMenu : PopupModalScene] -> [Noname : ReactModalScene]\n");
    state(0, 0x4000); step(host, 0);
    g_ms += 200; step(host, 0);
    CHECK(stop_data == sd + 20 && start_data == st0 + 20 && window_count() == w0 && g_sent == 0x4000,
          "a menu that closes for something else: 0.2 s without new input, no more");
    snprintf(g_mb, sizeof g_mb, "<118>[SceShellCore] the kernel's buffer went round\n" PS5_OFF("0x50300"));
    g_ms += 4; play(step, 8);
    g_ms += 250; play(step, 8);

    /* ---- a DualSense calls while the DS4 plays: AnyPad reads no events then, the kernel counts them ---- */
    strcat(g_mb, "<118>[SceShellCore] and goes on\n" PS5_ADDED("0x50300") PS5_OFF("0x50300"));
    for (i = 0; i < 40; i++) { g_ms += 250; play(step, 4); }    /* no controller of the PS5's on, all quiet */
    w0 = window_count(); sd = stop_data; n0 = g_nnotes; c0 = commands;
    g_irq += 2; play(step, 400);
    CHECK(window_count() == w0, "two events of the PS5's: nothing");
    play(step, 1000);
    g_irq += 1; play(step, 20); g_irq += 1; play(step, 20); g_irq += 1; state(0, 0x4000); step(host, 0);
    CHECK(window_count() == w0 + 1 && strstr(g_body, "\"why\":5,") && strstr(g_body, "\"left\":3,") && stop_data == sd + 20,
          "three within 50 ms: a controller connects; the reads stop before its first packet");
    g_ms += 1500; g_irq += 1; step(host, 0); g_ms += 1500; step(host, 0); req("GET", "/api/btsys");
    CHECK(strstr(g_body, "\"guard\":3,") != NULL, "events go on: the window too");
    strcat(g_mb, PS5_ADDED("0x70300")); g_ms += 250; g_irq += 9; step(host, 0); req("GET", "/api/btsys");
    CHECK(strstr(g_body, "\"left\":4,") && strstr(g_body, "\"seen\":1"), "the PS5 has it: 4 s more");
    g_ms += 4000; step(host, 0); play(step, 100);
    CHECK(*(int *)(ctx + CTX_NACL) == 20 && commands == c0 && g_nnotes == n0, "the DS4 plays; nothing closed, nothing on the screen");
    w0 = window_count();
    for (i = 0; i < 500; i++) { g_irq += 3; play(step, 4); }
    CHECK(window_count() == w0, "with a controller of the PS5's on, its events open nothing");
    strcat(g_mb, PS5_OFF("0x70300")); play(step, 8);
    g_ms += 1500; step(host, 0); play(step, 4000);
    w0 = window_count();
    for (i = 0; i < 3; i++) { g_irq += 5; play(step, 8); g_ms += 2600; step(host, 0); g_ms += 61000; play(step, 4000); }
    CHECK(window_count() == w0 + 3 && strstr(g_logall, "three windows by the event counter brought no controller: counter off"),
          "three times for nothing (a keyboard on the same bus, say): the counter is off");
    g_irq += 50; play(step, 100);
    CHECK(window_count() == w0 + 3, "and opens nothing any more");

    /* ---- another kind of pad: AnyPad keeps its event reads and takes the DualSense's call itself ---- */
    memcpy(pad + 0x64, "\x79\x00\x06\x00", 4);
    memcpy(host + 0x238 + 0x18, "\x79\x00\x06\x00", 4);
    g_ms += 60000; play(step, 500);
    req("GET", "/api/btsys");
    CHECK(strstr(g_body, "\"guard\":0,") && *(int *)(ctx + CTX_NEV) == 40, "a generic pad plays: AnyPad reads the events as well");
    w0 = window_count(); c0 = commands; n0 = g_nnotes;
    queue_ev("04 0a 11 22 33 44 55 66 08 25 00 01"); state(0, 0x4000); step(host, 0);
    for (i = 0; i < 3; i++) { g_ms += 4; step(host, 0); }
    CHECK(window_count() == w0 + 1 && strstr(g_body, "\"why\":6,") && commands == c0 + 1 && last_op == 0x040a &&
          !memcmp(last_p, "\x11\x22\x33\x44\x55\x66\x0d", 7) && g_nnotes == n0 + 1,
          "the DualSense's call taken: refused at once (0x040A) so that it can call again, everything released");
    g_ms += 30000; step(host, 0); play(step, 400);
    CHECK(*(int *)(ctx + CTX_NEV) == 40 && *(int *)(ctx + CTX_NACL) == 20 && g_sent == 0x4000, "30 s: the generic pad plays again");
    w0 = window_count(); c0 = commands;
    strcat(g_mb, PS5_ADDED("0x30300")); g_ms += 250; play(step, 8);
    strcat(g_mb, PS5_OFF("0x30300")); play(step, 8);
    for (i = 0; i < 3; i++) { g_ms += 4; step(host, 0); }
    CHECK(window_count() == w0 + 1 && strstr(g_body, "\"why\":4,") && !*(int *)(ctx + CTX_NEV) && !*(int *)(ctx + CTX_NACL) &&
          commands == c0 + 1 && last_op == 0x1405, "the PS5 turns one off: released from here too, and one command for the PS5's queue");
    g_ms += 1500; step(host, 0); play(step, 400);
    CHECK(*(int *)(ctx + CTX_NEV) == 40 && *(int *)(ctx + CTX_NACL) == 20 && g_sent == 0x4000, "1.5 s: the generic pad plays again");
    memcpy(pad + 0x64, "\x4c\x05\xcc\x09", 4);
    memcpy(host + 0x238 + 0x18, "\x4c\x05\xcc\x09", 4);

    /* a set-up packet left in the ring while AnyPad has no pad and reads nothing: nothing */
    *(int *)pad = 0;
    g_ms += 1500; step(host, 0);
    g_ms += 21000; step(host, 0);
    g_ms += 300; step(host, 0);
    req("GET", "/api/btsys");
    sd = stop_data; i = window_count();
    queue_acl("01 20 0c 00 08 00 01 00 02 07 04 00 13 00 42 00");
    g_ms += 4; step(host, 0);
    CHECK(window_count() == i && stop_data == sd && strstr(g_body, "\"guard\":2,"),
          "no pad of AnyPad's: a set-up packet left in the ring opens nothing");
    printf("   %s\n", g_body);
    *(void **)(BASE + 0x99038) = NULL;
    GOT(0x2bcc0, stub_ioctl23);
    return fail;
}
