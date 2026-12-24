/* The real USB pump reaps cancellations, not just a test that inspects counters. */
static unsigned char completed[64];
static int n_complete, start_ev, start_data, stop_ev, stop_data, commands, last_op;
static uint8_t last_p[8];                           /* the last command's parameters */
static uint32_t g_irq;                              /* interrupt transfers the kernel counted on the chip's bus */
static int fail_one_stop;
static int io24(int fd, unsigned long rq, void *arg)
{
    uint8_t *ctx = BASE + 0x646f0;
    int i = *(uint8_t *)arg;
    if (rq == 0x800155c0UL && i < 60) {
        if (i < 40) ++start_ev;
        else ++start_data;
        return 0;
    }
    if (rq == 0x800155c1UL && i < 60) {
        if (i < 40) ++stop_ev;
        else ++stop_data;
        if (fail_one_stop && i == 1) { fail_one_stop = 0; return -1; }
        if (n_complete >= 64) abort();
        completed[n_complete++] = (uint8_t)i;
        return 0;
    }
    if (rq == 0x400155c2UL && n_complete) {
        i = completed[--n_complete];
        *(uint8_t *)arg = (uint8_t)i;
        *(int *)(ctx+0x28+40*i) = 5;
        return 0;
    }
    if (rq == 0xc018556fUL) {
        commands++;
        uint8_t *buf = *(uint8_t **)arg;
        last_op = buf[0] + 256*buf[1];
        memset(last_p, 0, sizeof last_p);
        memcpy(last_p, buf + 3, buf[2] < 8 ? buf[2] : 8);
    }
    if (rq == 0x40205505UL) {                       /* USB_DEVICESTATS: ok[4], fail[4] */
        memset(arg, 0, 32);
        ((uint32_t *)arg)[3] = g_irq;
        return 0;
    }
    return stub_ioctl(fd, rq, arg);
}
static int fix24(void)
{
    static uint8_t host[0x8000];
    uint8_t *ctx = BASE+0x646f0;
    uint8_t *pad = host+0x5e0;
    int fail = 0, n, rt[4], wi[4];
    void *hci[2];
    pump_t step = (pump_t)(BASE + target(0x626d,0));
    static const uint8_t buffers[] = { 0x0e,0x0b,1,5,0x10,0,0xfd,0x03,0xf0,7,0,3,0 };
    static const uint8_t unknown[] = { 0x0e,0x07,1,5,0x14,2,2,0,0 };
    puts(" fix24: device 1286:2059 with the 359-byte descriptor from Fix23");
    replay24 = 1;
    req("POST","/api/btfunc?v=2");
    CHECK(g_status==200,"restore the last saved Fix23 choice btfunc=2");
    for (int attempt = 0; attempt<5; ++attempt) {
        CHECK(open23(hci) && opened_on(0,0x82,0x81,0x01) && strstr(g_logall,"1.0: 1286:2059"),
              "saved setting and retries: only interface 0, never 0x85 or 0x84");
        if (!attempt) {
            printf("diag %s\n",g_logall);
            for (int j=0;j<g_n23;j++)
                if (g_r23[j]==0xc01055c5UL && g_ix23[j]>=59)
                    printf("transfer %d uses %x\n",g_ix23[j],g_ep23[j]);
        }
    }
    req("POST","/api/btfunc?v=0");
    CHECK(open23(hci) && opened_on(0,0x82,0x81,0x01),"automatic mode picks interface 0 too");
    CHECK(cmd23(0x1005,rt,wi,&n) && n==1 && rt[0]==0x20 && wi[0]==0, "Read Buffer Size uses the working route");
    CHECK(reply23(buffers,sizeof buffers),"the exact Read Buffer Size response from the capture is accepted");
    req("POST","/api/listen");
    CHECK(g_status==409,"reject listen while Bluetooth is down");
    req("POST","/api/dualsense");
    CHECK(g_status==409,"reject a full handoff without a live DS4");
    GOT(0x2bcc0,io24);
    *(void **)host = hci[0];
    *(void **)(host+8) = hci[1];
    *(uint8_t **)(BASE+0x99038) = host;
    *(int *)(host+0x5d8) = 1;
    memcpy(host+0x238+0x18,"\x4c\x05\xcc\x09",4);
    g_ms+=500;
    step(host,0);
    req("GET","/api/btsys");
    CHECK(strstr(g_body,"\"shared\":1,\"guard\":0,\"listen\":20,\"pending\":40") &&
          start_ev==40 && start_data==20, "ready: 20 seconds to reconnect a saved DS4");
    g_ms+=3149;
    memset(pad,0,0x18e8);
    *(int *)pad=1; *(int *)(pad+0xc)=1; *(int *)(pad+0x10)=2;
    memcpy(pad+0x64,host+0x238+0x18,4);
    step(host,0);
    CHECK(!stop_ev,"keep event reads through DS4 setup");
    *(int *)(pad+0x580) = 1;
    g_ms+=110;
    state(0,0x4000);
    step(host,0);
    CHECK(stop_ev==40 && stop_data==0 && *(int *)(ctx+CTX_NEV)==0 &&
          *(int *)(ctx+CTX_NACL)==20 && g_sent==0x4000, "proactive release on DS4 input before any DualSense event");
    int cmds=commands;
    g_ms+=260;
    state(0,0);
    step(host,0);
    req("GET","/api/btsys");
    CHECK(strstr(g_body,"\"guard\":1,\"listen\":0,\"pending\":0") && !n_complete &&
          strstr(g_logall,"1.0 event reads pending: 0"), "cancellation completions reaped; zero pending event reads");
    printf("   %s\n",g_body);
    CHECK(commands==cmds+1 && last_op==0x1405 && last_p[0]==2 && !last_p[1],
          "1.0.2: then one Read RSSI of the DS4: its answer lets a command of the PS5's that waits go on");
    cmds=commands;
    int valid=1;
    /* Also run the enclosing host_poll, including the original probe logic
       and both HID channels. Use the connected state after device setup. */
    pump_t poll_host=(pump_t)(BASE + 0x6250);
    *(int *)(pad+0x2c)=1;
    *(int *)(pad+0x34)=1;
    *(long *)(pad+0x40)=g_ms-150;
    *(int *)(pad+0x60)=1;
    *(uint8_t **)(pad+0x68)=BASE+0x2ab00;
    *(int *)(pad+0x11d8)=1;
    *(int *)(host+0xb0c)=3;
    *(int *)(host+0xb3c)=3;
    /* 180 s with input each 8 ms. Includes the original disconnection,
     * two 30 s pauses and the later reconnection attempt at +132 s. */
    for (int i=0;i<22500;i++) {
        g_ms+=4;
        state(0,i%2 ? 0x4000 : 0);
        poll_host(host,0);
        if (g_sent!=(i%2 ? 0x4000 : 0) || *(int *)(ctx+CTX_NEV) || start_ev!=40 ||
            *(int *)(ctx+CTX_NACL)!=20 || commands!=cmds || start_data!=20) valid=0;
    }
    CHECK(valid,"180 s and 22500 reports: buttons delivered, event reads stay disabled, no background HCI commands");
    CHECK(!*(int *)(pad+0x584) && !*(int *)(host+0x7424) && !*(int *)(host+0x7448) &&
          *(long *)(host+0x7438)==g_ms, "host_poll keeps both HID channels connected without a silence probe");
    req("GET","/api/dualsense");
    CHECK(g_status==404 && !stop_data, "a page refresh cannot suspend inputs");
    req("POST","/api/dualsense");
    CHECK(g_status==200 && stop_data==20 && !g_sent && !*(int *)(ctx+CTX_NACL),
          "explicit handoff cancels ACL and neutralizes the DS4");
    req("POST","/api/dualsense");
    CHECK(g_status==409 && stop_data==20, "a duplicate request cannot extend the handoff");
    step(host,0);
    g_ms+=300; step(host,0);
    req("GET","/api/btsys");
    CHECK(strstr(g_body,"\"guard\":3") && strstr(g_body,"\"left\":30") &&
          strstr(g_body,"\"pending\":0,\"stopping\":0"), "page reports all reads drained and time left");
    g_ms+=29699; st_now(0,0x4000,250); poll_host(host,0);
    CHECK(!g_sent && start_data==20 && start_ev==40, "no leaked input at 29.999 s");
    g_ms++; poll_host(host,0);
    CHECK(start_data==40 && start_ev==40 && *(int *)(ctx+CTX_NACL)==20 &&
          !*(int *)(ctx+CTX_NEV), "30 s (1.0: 15 s): only the data reads resume");
    state(0,0x4000); step(host,0);
    CHECK(g_sent==0x4000 && commands==cmds+1 && last_op==0x0c1a && last_p[0]==2,
          "next button works without reclaiming events; the page's window sent one Write Scan Enable (2)");
    req("POST","/api/listen");
    CHECK(g_status==409, "a second window cannot disrupt a running DS4");
    *(long *)(host+0x73f8) = g_ms+60000;
    step(host,0);
    CHECK(start_ev==80 && *(int *)(ctx+CTX_NEV)==40,"explicit pairing rearms event reads");
    *(long *)(host+0x73f8) = 0;
    g_ms+=200;
    state(0,0);
    step(host,0);
    CHECK(stop_ev==80 && stop_data==20,"ending discovery restores protection");
    step(host,0);
    req("POST","/api/btyield?v=1");
    CHECK(start_ev==120 && *(int *)(ctx+CTX_NEV)==40,"turning protection off on page restores reads");
    req("POST","/api/btyield?v=0");
    g_ms+=210;
    state(0,0x4000);
    step(host,0);
    CHECK(stop_ev==120 && g_sent==0x4000,"turning protection back on with a button pressed");
    step(host,0);
    g_ms+=1001;
    step(host,0);
    printf("stale: %x %d %d event starts %d last cmd %x pad %d\n",g_sent,g_sticks[0],g_sticks[1],start_ev,last_op,*(int*)pad);
    CHECK(g_sent==0 && g_sticks[0]==128 && g_sticks[1]==128 && start_ev==160 &&
          last_op==0x1405 && *(int *)pad==1, "quiet DS4: clear held input, query RSSI, keep link pending confirmation");
    uint8_t *entry = ctx+0x11754+0x44c*(*(int *)(ctx+0x22b54)%64);
    memcpy(entry,unknown,sizeof unknown);
    *(int *)(ctx+0x22a54+4*(*(int *)(ctx+0x22b54)%64)) = sizeof unknown;
    *(int *)(ctx+0x22b58) = 1;
    g_ms+=10; step(host,0);
    CHECK(!*(int *)pad && strstr(g_logall,"is gone"),"confirmed unknown handle 0x002 drops only the stale DS4");
    g_ms+=20001; step(host,0);
    CHECK(stop_ev==160 && stop_data==40 && !*(int *)(ctx+CTX_NACL),
          "empty after reconnect window: release data reads too");
    g_ms+=300; step(host,0);
    req("GET","/api/btsys");
    CHECK(strstr(g_body,"\"guard\":2,\"listen\":0,\"pending\":0"),"page shows idle with zero event reads");
    req("GET","/api/listen"); CHECK(g_status==404,"listen requires POST");
    req("POST","/api/listen");
    CHECK(g_status==200 && !strcmp(g_body,"{\"ok\":1}") && start_ev==200 && start_data==60,
          "reconnect button restores both queues");
    g_ms+=19999; step(host,0);
    CHECK(*(int *)(ctx+CTX_NEV)==40, "window still open just before 20 seconds");
    g_ms++; step(host,0);
    CHECK(!*(int *)(ctx+CTX_NEV) && !*(int *)(ctx+CTX_NACL), "window ends at exactly 20 seconds");
    g_ms+=500; step(host,0);
    *(long *)(host+0x73f8)=g_ms+60000;
    step(host,0);
    CHECK(*(int *)(ctx+CTX_NEV)==40 && *(int *)(ctx+CTX_NACL)==20, "pairing request from idle restores both queues");
    *(long *)(host+0x73f8)=0;
    host[0x238+0x1c] = 1;
    g_ms+=60000; step(host,0);
    CHECK(*(int *)(ctx+CTX_NEV)==40 && *(int *)(ctx+CTX_NACL)==20, "waiting for a saved LE pad preserves discovery");
    host[0x238+0x1c] = 0;
    fail_one_stop = 1;
    step(host,0);
    g_ms+=300; step(host,0);
    req("GET","/api/btsys");
    CHECK(strstr(g_logall,"USB_FS_STOP failed") && strstr(g_body,"\"pending\":1,"),
          "an incomplete USB cancellation is visible in the log and on the page");
    g_ms+=550; step(host,0); req("GET","/api/btsys");
    CHECK(strstr(g_body,"\"guard\":2") && strstr(g_body,"\"pending\":0,\"stopping\":0"),
          "the missed cancellation is retried and reaped");
    *(void **)(BASE+0x99038)=NULL;
    GOT(0x2bcc0,stub_ioctl23);
    CHECK(open23(hci) && opened_on(0,0x82,0x81,0x01), "reopening during a hold resets stale transfer state");
    req("GET","/api/btsys");
    CHECK(strstr(g_body,"\"guard\":0,\"listen\":0,\"pending\":-1"), "no false protection before host is ready");
    return fail;
}
