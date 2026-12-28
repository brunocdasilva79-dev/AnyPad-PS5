/* v2-fix4 host tests: USB wired controllers, 2.4 GHz wireless dongles,
 * Xbox One / Series X|S USB (GIP) + extra Bluetooth PIDs, DS4/Switch/HID USB,
 * and external USB Bluetooth HCI dongle discovery & fallback.
 * Built with test/shim.c under ASan+UBSan. */
#include "../inject.c"

__attribute__((visibility("default"))) int printf(const char *, ...);
extern long g_us, g_now;
extern int g_kerrno, g_nvp, g_vp_slot, g_nrm, g_rm_slot;
extern unsigned char g_vp_st[0x30];
extern int g_nvp_add, g_vp_add_slot, g_vp_add_ret;
extern uint16_t g_vp_add_vid, g_vp_add_pid;
extern char g_vp_add_name[64];
extern int (*g_open_hook)(const char *, int);
extern int (*g_close_hook)(int);
extern int (*g_ioctl_hook)(unsigned long, void *);
extern unsigned char g_host_mem[0x8000];

static int g_fail, g_checks;
#define CHECK(c) do { g_checks++; if (!(c)) { printf("  FAIL %s:%d  %s\n", __FILE__, __LINE__, #c); g_fail++; } } while (0)

static void at(long us) { g_us = us; g_now = us / 1000; }

static void reset_all(void)
{
    usb_close_all();
    memset(g_usb_dev, 0, sizeof g_usb_dev);
    memset(g_usb_slot_dev, 0, sizeof g_usb_slot_dev);
    memset(g_usb_slot_sub, 0, sizeof g_usb_slot_sub);
    g_usb_scan_next = 0;
    g_usb_scan_bus = g_usb_scan_addr = g_usb_scan_active = 0;
    g_usb_bt_ext = g_usb_bt_bus = g_usb_bt_addr = 0;
    g_usb_bt_vid = g_usb_bt_pid = 0;
    g_usb_bt_mode = 0;
    g_usb_bt_mode_known = 1;
    g_usb_bt_try = 0;
    g_fn_good = 0;
    g_nvp = g_nrm = g_nvp_add = 0;
    g_vp_slot = g_rm_slot = g_vp_add_slot = -1;
    g_vp_add_ret = 1;
    g_open_hook = 0;
    g_close_hook = 0;
    g_ioctl_hook = 0;
    memset(g_host_mem, 0, sizeof g_host_mem);
    fx6_g_host = g_host_mem;
    at(10000000L);
}

/* ---- Sample USB descriptors ------------------------------------------------ */

static const uint8_t CFG_GIP[] = {
    9, 2, 32, 0, 1, 1, 0, 0x80, 250,
    9, 4, 0, 0, 2, 0xFF, 0x47, 0xD0, 0,
    7, 5, 0x81, 0x03, 64, 0, 4,
    7, 5, 0x01, 0x03, 64, 0, 4
};

static const uint8_t CFG_XINPUT_COMPOSITE[] = {
    9, 2, 57, 0, 2, 1, 0, 0x80, 250,
    /* Interface 0: HID (lower priority than XInput) */
    9, 4, 0, 0, 1, 0x03, 0x00, 0x00, 0,
    7, 5, 0x83, 0x03, 64, 0, 8,
    /* Interface 1: XInput 2.4G */
    9, 4, 1, 0, 2, 0xFF, 0x5D, 0x01, 0,
    7, 5, 0x81, 0x03, 32, 0, 4,
    7, 5, 0x02, 0x03, 32, 0, 8
};

static const uint8_t CFG_X360W[] = {
    9, 2, 101, 0, 4, 1, 0, 0x80, 250,
    9, 4, 0, 0, 2, 0xFF, 0x5D, 0x81, 0,
    7, 5, 0x81, 0x03, 32, 0, 4,
    7, 5, 0x01, 0x03, 32, 0, 8,
    9, 4, 2, 0, 2, 0xFF, 0x5D, 0x81, 0,
    7, 5, 0x83, 0x03, 32, 0, 4,
    7, 5, 0x03, 0x03, 32, 0, 8,
    9, 4, 4, 0, 2, 0xFF, 0x5D, 0x81, 0,
    7, 5, 0x85, 0x03, 32, 0, 4,
    7, 5, 0x05, 0x03, 32, 0, 8,
    9, 4, 6, 0, 2, 0xFF, 0x5D, 0x81, 0,
    7, 5, 0x87, 0x03, 32, 0, 4,
    7, 5, 0x07, 0x03, 32, 0, 8
};

static const uint8_t CFG_HID_PAD[] = {
    9, 2, 25, 0, 1, 1, 0, 0x80, 100,
    9, 4, 0, 0, 1, 0x03, 0x00, 0x00, 0,
    7, 5, 0x81, 0x03, 64, 0, 8
};

static const uint8_t CFG_HID_KEYBOARD[] = {
    9, 2, 25, 0, 1, 1, 0, 0x80, 50,
    9, 4, 0, 0, 1, 0x03, 0x01, 0x01, 0,
    7, 5, 0x81, 0x03, 8, 0, 10
};

static const uint8_t CFG_BT_COMPOSITE[] = {
    9, 2, 39, 0, 1, 1, 0, 0x80, 100,
    9, 4, 0, 0, 3, 0xE0, 0x01, 0x01, 0,
    7, 5, 0x81, 0x03, 16, 0, 1,
    7, 5, 0x82, 0x02, 64, 0, 0,
    7, 5, 0x02, 0x02, 64, 0, 0
};

static const uint8_t RDESC_GAMEPAD[] = {
    0x05, 0x01,       /* Usage Page (Generic Desktop) */
    0x09, 0x05,       /* Usage (Game Pad) */
    0xA1, 0x01,       /* Collection (Application) */
    0x05, 0x09,       /*   Usage Page (Button) */
    0x19, 0x01,       /*   Usage Minimum (1) */
    0x29, 0x10,       /*   Usage Maximum (16) */
    0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x10, 0x81, 0x02,
    0x05, 0x01,       /*   Usage Page (Generic Desktop) */
    0x09, 0x30, 0x09, 0x31, 0x09, 0x32, 0x09, 0x35,
    0x15, 0x00, 0x26, 0xFF, 0x00, 0x75, 0x08, 0x95, 0x04, 0x81, 0x02,
    0xC0
};

static const uint8_t RDESC_KEYBOARD[] = {
    0x05, 0x01, 0x09, 0x06, 0xA1, 0x01, 0xC0
};

/* ---- 1. Descriptor & BT Dongle Matching Tests ------------------------------ */

static void test_descriptors(void)
{
    usb_dev_desc_t dd;
    usb_match_t m;

    /* Xbox Series X|S USB (GIP) */
    memset(&dd, 0, sizeof dd);
    dd.idVendor = 0x045e; dd.idProduct = 0x0b12;
    CHECK(usb_match_device(&dd, CFG_GIP, sizeof CFG_GIP, &m) == 1);
    CHECK(m.proto == USB_PROTO_GIP);
    CHECK(m.ep_in == 0x81 && m.ep_out == 0x01);
    CHECK(strcmp(usb_proto_name(m.proto, dd.idVendor, dd.idProduct), "Xbox Series USB") == 0);

    /* Composite 2.4 GHz dongle: XInput beats HID */
    dd.idVendor = 0x2dc8; dd.idProduct = 0x3106;
    CHECK(usb_match_device(&dd, CFG_XINPUT_COMPOSITE, sizeof CFG_XINPUT_COMPOSITE, &m) == 1);
    CHECK(m.proto == USB_PROTO_XINPUT);
    CHECK(m.iface == 1 && m.ep_in == 0x81 && m.ep_out == 0x02);

    /* Xbox 360 2.4 GHz Wireless Receiver (4 sub-channels) */
    dd.idVendor = 0x045e; dd.idProduct = 0x0719;
    CHECK(usb_match_device(&dd, CFG_X360W, sizeof CFG_X360W, &m) == 1);
    CHECK(m.proto == USB_PROTO_X360W);
    CHECK(m.n_sub == 4);
    CHECK(m.sub_in[0] == 0x81 && m.sub_in[3] == 0x87);

    /* DualShock 4 USB & Switch Pro USB */
    dd.idVendor = 0x054c; dd.idProduct = 0x09cc;
    CHECK(usb_match_device(&dd, CFG_HID_PAD, sizeof CFG_HID_PAD, &m) == 1);
    CHECK(m.proto == USB_PROTO_DS4);

    dd.idVendor = 0x057e; dd.idProduct = 0x2009;
    CHECK(usb_match_device(&dd, CFG_HID_PAD, sizeof CFG_HID_PAD, &m) == 1);
    CHECK(m.proto == USB_PROTO_SWITCH);

    /* Generic USB / 2.4G HID Gamepad */
    dd.idVendor = 0x0079; dd.idProduct = 0x0006;
    CHECK(usb_match_device(&dd, CFG_HID_PAD, sizeof CFG_HID_PAD, &m) == 1);
    CHECK(m.proto == USB_PROTO_HID);
    CHECK(usb_rdesc_is_gamepad(RDESC_GAMEPAD, sizeof RDESC_GAMEPAD) == 1);
    CHECK(usb_rdesc_is_gamepad(RDESC_KEYBOARD, sizeof RDESC_KEYBOARD) == 0);

    /* MUST REJECT: PS5 internal BT chip, native DualSense/Edge/Access, Hub, Keyboard, BT dongle */
    dd.idVendor = 0x1286; dd.idProduct = 0x2059;
    CHECK(usb_match_device(&dd, CFG_GIP, sizeof CFG_GIP, &m) == 0);
    CHECK(usb_desc_is_bt_hci(&dd, CFG_BT_COMPOSITE, sizeof CFG_BT_COMPOSITE) == 0);

    dd.idVendor = 0x054c; dd.idProduct = 0x0ce6;
    CHECK(usb_match_device(&dd, CFG_HID_PAD, sizeof CFG_HID_PAD, &m) == 0);
    dd.idProduct = 0x0df2;
    CHECK(usb_match_device(&dd, CFG_HID_PAD, sizeof CFG_HID_PAD, &m) == 0);
    dd.idProduct = 0x0e5f;
    CHECK(usb_match_device(&dd, CFG_HID_PAD, sizeof CFG_HID_PAD, &m) == 0);

    memset(&dd, 0, sizeof dd);
    dd.idVendor = 0x1234; dd.idProduct = 0x5678; dd.bDeviceClass = 0x09;
    CHECK(usb_match_device(&dd, CFG_HID_PAD, sizeof CFG_HID_PAD, &m) == 0);

    memset(&dd, 0, sizeof dd);
    dd.idVendor = 0x046d; dd.idProduct = 0xc31c;
    CHECK(usb_match_device(&dd, CFG_HID_KEYBOARD, sizeof CFG_HID_KEYBOARD, &m) == 0);

    /* External USB BT dongle (device-level E0/01/01 AND interface-level E0/01/01) */
    memset(&dd, 0, sizeof dd);
    dd.idVendor = 0x0a12; dd.idProduct = 0x0001;
    dd.bDeviceClass = 0xE0; dd.bDeviceSubClass = 0x01; dd.bDeviceProtocol = 0x01;
    CHECK(usb_desc_is_bt_hci(&dd, 0, 0) == 1);
    CHECK(usb_match_device(&dd, CFG_BT_COMPOSITE, sizeof CFG_BT_COMPOSITE, &m) == 0);

    memset(&dd, 0, sizeof dd);
    dd.idVendor = 0x2357; dd.idProduct = 0x0604; /* TP-Link UB500 composite */
    CHECK(usb_desc_is_bt_hci(&dd, CFG_BT_COMPOSITE, sizeof CFG_BT_COMPOSITE) == 1);
}

/* ---- 2. Protocol Parser Tests ---------------------------------------------- */

static void test_parsers(void)
{
    pad_state st;
    uint8_t guide = 0, pkt[64], out[32];

    /* GIP Xbox Series X|S input + Share + Guide + ACK + Rumble */
    memset(&st, 0, sizeof st);
    memset(pkt, 0, sizeof pkt);
    pkt[0] = 0x20; pkt[1] = 0x00; pkt[2] = 0x01; pkt[3] = 0x14;
    pkt[4] = 0x10 | 0x04 | 0x08;  /* A + Menu + View */
    pkt[5] = 0x01 | 0x10 | 0x20;  /* Up + LB + RB */
    pkt[6] = 0xFF; pkt[7] = 0x03; /* LT = 1023 -> 255 */
    pkt[8] = 0x00; pkt[9] = 0x02; /* RT = 512 -> 128 */
    /* LX = +32767 (full right), LY = +32767 (full up -> PS5 0!), RX = 0 (128), RY = -32768 (full down -> PS5 255!) */
    pkt[10] = 0xFF; pkt[11] = 0x7F;
    pkt[12] = 0xFF; pkt[13] = 0x7F;
    pkt[14] = 0x00; pkt[15] = 0x00;
    pkt[16] = 0x00; pkt[17] = 0x80;
    pkt[22] = 0x01;               /* Series X|S Share -> Touchpad */
    CHECK(usb_parse_gip(pkt, 24, &guide, &st) == 1);
    CHECK((st.buttons & (PAD_CROSS | PAD_OPTIONS | PAD_CREATE | PAD_UP | PAD_L1 | PAD_R1 | PAD_L2 | PAD_R2 | PAD_TOUCHPAD)) ==
          (PAD_CROSS | PAD_OPTIONS | PAD_CREATE | PAD_UP | PAD_L1 | PAD_R1 | PAD_L2 | PAD_R2 | PAD_TOUCHPAD));
    CHECK(!(st.buttons & PAD_PS));
    CHECK(st.l2 == 255 && st.r2 == 128);
    CHECK(st.lx == 255 && st.ly == 0 && st.rx == 128 && st.ry == 255);

    /* GIP Guide 0x07 with ACK required (flags 0x30) */
    uint8_t g_on[6] = { 0x07, 0x30, 0x05, 0x02, 0x01, 0x5b };
    CHECK(usb_gip_build_ack(g_on, sizeof g_on, out) == 13);
    CHECK(out[0] == 0x01 && out[2] == 0x05 && out[5] == 0x07 && out[7] == 0x02);
    CHECK(usb_parse_gip(g_on, sizeof g_on, &guide, &st) == 1);
    CHECK(guide == 1 && (st.buttons & PAD_PS));
    /* Subsequent 0x20 report preserves Guide latched state */
    CHECK(usb_parse_gip(pkt, 18, &guide, &st) == 1);
    CHECK(st.buttons & PAD_PS);
    g_on[4] = 0x00;
    CHECK(usb_parse_gip(g_on, sizeof g_on, &guide, &st) == 1);
    CHECK(guide == 0 && !(st.buttons & PAD_PS));

    /* GIP Rumble */
    uint8_t seq = 7;
    CHECK(usb_build_rumble(USB_PROTO_GIP, &seq, 255, 128, out, sizeof out) == 13);
    CHECK(out[0] == 0x09 && out[2] == 7 && seq == 8 && out[5] == 0x0f && out[8] == 100 && out[9] == 50);

    /* XInput 2.4G / Wired parser */
    memset(&st, 0, sizeof st);
    memset(pkt, 0, sizeof pkt);
    pkt[0] = 0x00; pkt[1] = 0x14;
    pkt[2] = 0x02 | 0x10 | 0x40; /* Down + Start + L3 */
    pkt[3] = 0x04 | 0x20 | 0x80; /* Guide + B + Y */
    pkt[4] = 200; pkt[5] = 10;   /* LT pressed, RT not >32 */
    pkt[6] = 0x00; pkt[7] = 0x80; /* LX = -32768 -> 0 */
    pkt[8] = 0x00; pkt[9] = 0x00; /* LY = 0 -> 128 */
    pkt[10] = 0xFF; pkt[11] = 0x7F; /* RX = +32767 -> 255 */
    pkt[12] = 0xFF; pkt[13] = 0x7F; /* RY = +32767 -> 0 (UP) */
    CHECK(usb_parse_xinput(pkt, 20, &st) == 1);
    CHECK((st.buttons & (PAD_DOWN | PAD_OPTIONS | PAD_L3 | PAD_PS | PAD_CIRCLE | PAD_TRIANGLE | PAD_L2)) ==
          (PAD_DOWN | PAD_OPTIONS | PAD_L3 | PAD_PS | PAD_CIRCLE | PAD_TRIANGLE | PAD_L2));
    CHECK(!(st.buttons & PAD_R2));
    CHECK(st.lx == 0 && st.ly == 128 && st.rx == 255 && st.ry == 0);
    CHECK(usb_build_rumble(USB_PROTO_XINPUT, 0, 180, 90, out, sizeof out) == 8);
    CHECK(out[1] == 0x08 && out[3] == 180 && out[4] == 90);
    CHECK(usb_build_rumble(USB_PROTO_X360W, 0, 180, 90, out, sizeof out) == 12);
    CHECK(out[1] == 0x01 && out[5] == 180 && out[6] == 90);

    /* DualShock 4 USB parser */
    memset(&st, 0, sizeof st);
    memset(pkt, 0, sizeof pkt);
    pkt[0] = 0x01; pkt[1] = 10; pkt[2] = 240; pkt[3] = 128; pkt[4] = 128;
    pkt[5] = 0x02 | 0x20; /* Hat Right + Cross */
    pkt[6] = 0x01 | 0x20; /* L1 + Options */
    pkt[7] = 0x03;        /* PS + Touchpad */
    pkt[8] = 250; pkt[9] = 0;
    pkt[30] = 0x18;       /* charging, level 8 -> 85% */
    pkt[35] = 0x01; pkt[36] = 0x20; pkt[37] = 0x43; pkt[38] = 0x05;
    CHECK(usb_parse_ds4(pkt, 64, &st) == 1);
    CHECK((st.buttons & (PAD_RIGHT | PAD_CROSS | PAD_L1 | PAD_OPTIONS | PAD_PS | PAD_TOUCHPAD | PAD_L2)) ==
          (PAD_RIGHT | PAD_CROSS | PAD_L1 | PAD_OPTIONS | PAD_PS | PAD_TOUCHPAD | PAD_L2));
    CHECK(st.has_battery && st.charging && st.battery_pct == 85);
    CHECK(st.has_touch && st.touch[0].down == 1 && st.touch[0].x == 0x320);

    /* Nintendo Switch Pro USB parser */
    memset(&st, 0, sizeof st);
    memset(pkt, 0, sizeof pkt);
    pkt[0] = 0x30; pkt[2] = 0x90; /* battery lvl 4 + charging */
    pkt[3] = 0x04 | 0x80;         /* B (Cross) + ZR (R2) */
    pkt[4] = 0x10 | 0x20;         /* Home (PS) + Capture (Touchpad) */
    pkt[5] = 0x02 | 0x40;         /* Up + L (L1) */
    /* LX = 2048, LY = 3598 (UP -> ~0), RX = 2048, RY = 2048 */
    pkt[6] = 0x00; pkt[7] = 0xE8; pkt[8] = 0xE0;
    pkt[9] = 0x00; pkt[10] = 0x08; pkt[11] = 0x80;
    CHECK(usb_parse_switch(pkt, 49, &st) == 1);
    CHECK((st.buttons & (PAD_CROSS | PAD_R2 | PAD_PS | PAD_TOUCHPAD | PAD_UP | PAD_L1)) ==
          (PAD_CROSS | PAD_R2 | PAD_PS | PAD_TOUCHPAD | PAD_UP | PAD_L1));
    CHECK(st.lx == 128 && st.ly <= 2 && st.rx == 128 && st.ry == 128);
    CHECK(st.has_battery && st.charging && st.battery_pct == 100);
}

/* ---- 3. End-to-End USBFS Simulation (GIP, X360W, Slot Sharing, BT Dongle) - */

typedef struct {
    int            present;
    int            fd;
    char           path[24];
    usb_dev_desc_t dd;
    const uint8_t *cfg;
    int            cfg_len;
    usb_fs_ep_t   *eps;
    int            ep_max;
    int            armed[USB_EP_MAX];
    int            ready_ep;
    uint8_t        rx_buf[USB_BUF_SIZE];
    int            rx_len;
    uint8_t        first_out[USB_BUF_SIZE];
    int            first_out_len;
    uint8_t        last_out[USB_BUF_SIZE];
    int            last_out_len;
    int            n_out;
    int            dead;
    int            closed;
} fake_usb_t;

static fake_usb_t g_fusb[4];

static fake_usb_t *fusb_by_fd(int fd)
{
    for (int i = 0; i < 4; i++) if (g_fusb[i].present && g_fusb[i].fd == fd) return &g_fusb[i];
    return 0;
}

static int sim_open(const char *p, int fl)
{
    (void)fl;
    for (int i = 0; i < 4; i++) {
        if (g_fusb[i].present && !g_fusb[i].dead && strcmp(g_fusb[i].path, p) == 0)
            return g_fusb[i].fd;
    }
    if (strcmp(p, "/dev/ugen0.2") == 0) return 20; /* internal PS5 BT */
    g_kerrno = 2;
    return -1;
}

static int sim_close(int fd)
{
    fake_usb_t *f = fusb_by_fd(fd);
    if (f) f->closed++;
    return 0;
}

static int sim_ioctl_fd;
static int sim_ioctl_fn(unsigned long req, void *arg)
{
    /* Intercept via matching active device fd (in our simulation, single active fd or check all) */
    fake_usb_t *f = fusb_by_fd(sim_ioctl_fd);
    if (!f) {
        for (int i = 0; i < 4; i++) if (g_fusb[i].present && !g_fusb[i].closed) { f = &g_fusb[i]; break; }
    }
    if (!f) { g_kerrno = 9; return -1; }
    if (f->dead && req == USB_IOCTL_FS_COMPLETE) { g_kerrno = 6; return -1; } /* ENXIO */
    if (req == USB_IOCTL_GET_DEV_DESC) {
        got_memcpy(arg, &f->dd, sizeof f->dd);
        return 0;
    }
    if (req == USB_IOCTL_GET_FULL_DESC) {
        usb_gen_desc_t *gd = arg;
        int n = f->cfg_len < gd->ugd_maxlen ? f->cfg_len : gd->ugd_maxlen;
        got_memcpy(gd->ugd_data, f->cfg, (size_t)n);
        gd->ugd_actlen = (uint16_t)n;
        return 0;
    }
    if (req == USB_IOCTL_FS_INIT) {
        usb_fs_init_t *in = arg;
        f->eps = in->pEndpoints;
        f->ep_max = in->ep_index_max;
        return 0;
    }
    if (req == USB_IOCTL_FS_OPEN || req == USB_IOCTL_FS_STOP || req == USB_IOCTL_FS_UNINIT)
        return 0;
    if (req == USB_IOCTL_FS_START) {
        uint8_t ep = *(uint8_t *)arg;
        f->armed[ep] = 1;
        /* Odd endpoints in single-pad setups are OUT: capture & auto-complete */
        if ((ep & 1) == 1 && f->eps) {
            int n = (int)*f->eps[ep].pLength;
            if (n > USB_BUF_SIZE) n = USB_BUF_SIZE;
            if (f->n_out == 0) {
                got_memcpy(f->first_out, *f->eps[ep].ppBuffer, (size_t)n);
                f->first_out_len = n;
            }
            got_memcpy(f->last_out, *f->eps[ep].ppBuffer, (size_t)n);
            f->last_out_len = n;
            f->n_out++;
            f->ready_ep = ep;
        }
        return 0;
    }
    if (req == USB_IOCTL_FS_COMPLETE) {
        if (f->ready_ep >= 0) {
            uint8_t ep = (uint8_t)f->ready_ep;
            f->ready_ep = -1;
            *(uint8_t *)arg = ep;
            if ((ep & 1) == 0 && f->rx_len > 0 && f->eps) {
                got_memcpy(*f->eps[ep].ppBuffer, f->rx_buf, (size_t)f->rx_len);
                *f->eps[ep].pLength = (uint32_t)f->rx_len;
                f->eps[ep].status = 0;
                f->rx_len = 0;
            }
            return 0;
        }
        g_kerrno = 16; /* EBUSY: nothing ready */
        return -1;
    }
    return 0;
}

static void test_e2e_xbox_series_usb(void)
{
    reset_all();
    memset(g_fusb, 0, sizeof g_fusb);
    g_fusb[0].present = 1;
    g_fusb[0].fd = 50;
    g_fusb[0].ready_ep = -1;
    snprintf(g_fusb[0].path, sizeof g_fusb[0].path, "/dev/ugen0.5");
    g_fusb[0].dd.idVendor = 0x045e;
    g_fusb[0].dd.idProduct = 0x0b12; /* Xbox Series X|S USB */
    g_fusb[0].cfg = CFG_GIP;
    g_fusb[0].cfg_len = sizeof CFG_GIP;
    sim_ioctl_fd = 50;
    g_open_hook = sim_open;
    g_close_hook = sim_close;
    g_ioctl_hook = sim_ioctl_fn;

    /* Simulate BT already occupying slot 0 -> USB must allocate slot 1! */
    *(int *)link_at(g_host_mem, 0) = 1;

    /* Run scanner until /dev/ugen0.5 is found */
    for (int i = 0; i < 6; i++) { at(g_us + 20000); usb_poll(g_us, 1); }

    CHECK(usb_active_count() == 1);
    CHECK(g_nvp_add == 1 && g_vp_add_slot == 1);
    CHECK(g_vp_add_vid == 0x045e && g_vp_add_pid == 0x0b12);
    CHECK(strcmp(g_vp_add_name, "Xbox Series USB") == 0);
    /* GIP Power-On (05 20) and LED/enable (06 20) packets were sent automatically on connect! */
    CHECK(g_fusb[0].n_out >= 1 && g_fusb[0].first_out[0] == 0x05 && g_fusb[0].first_out[1] == 0x20);

    /* Reap OUT completion so out_busy clears */
    usb_poll(g_us + 10000, 0);

    /* Inject GIP input report (A + full LT + right stick UP) */
    memset(g_fusb[0].rx_buf, 0, 24);
    g_fusb[0].rx_buf[0] = 0x20;
    g_fusb[0].rx_buf[4] = 0x10; /* A -> CROSS */
    g_fusb[0].rx_buf[6] = 0xFF; g_fusb[0].rx_buf[7] = 0x03; /* LT = 1023 */
    g_fusb[0].rx_buf[16] = 0xFF; g_fusb[0].rx_buf[17] = 0x7F; /* RY = +32767 -> UP (0) */
    g_fusb[0].rx_len = 24;
    g_fusb[0].ready_ep = 0;
    at(g_us + 20000);
    usb_poll(g_us, 0);
    out_flush(g_us + 5000);

    CHECK(g_nvp >= 1 && g_vp_slot == 1);
    uint32_t btns = (uint32_t)g_vp_st[0] | ((uint32_t)g_vp_st[1] << 8) |
                    ((uint32_t)g_vp_st[2] << 16) | ((uint32_t)g_vp_st[3] << 24);
    CHECK((btns & (PAD_CROSS | PAD_L2)) == (PAD_CROSS | PAD_L2));

    /* Check Web Panel visibility via fx_host_pad_get even with h == NULL! */
    usb_pad_info_t pi;
    pad_state ps;
    CHECK(fx_host_pad_get(0, 1, &pi, &ps) == 1);
    CHECK(pi.vid == 0x045e && pi.pid == 0x0b12);
    CHECK(strcmp(pi.name, "Xbox Series USB") == 0);
    CHECK((ps.buttons & PAD_CROSS) != 0);

    /* Check rumble via Web Panel rumble() helper */
    int prev_out = g_fusb[0].n_out;
    CHECK(rumble(1, 255, 128) == 1);
    CHECK(g_fusb[0].n_out == prev_out + 1);
    CHECK(g_fusb[0].last_out[0] == 0x09 && g_fusb[0].last_out[8] == 100 && g_fusb[0].last_out[9] == 50);

    /* Simulate unplug (ENXIO) -> clean disconnect & vpad_remove(1)! */
    g_fusb[0].dead = 1;
    usb_poll(g_us + 10000, 0);
    CHECK(usb_active_count() == 0);
    CHECK(g_nrm == 1 && g_rm_slot == 1);
    CHECK(g_fusb[0].closed == 1);
    CHECK(fx_host_pad_get(0, 1, &pi, &ps) == 0);
}

static void test_e2e_x360_wireless_24g(void)
{
    reset_all();
    memset(g_fusb, 0, sizeof g_fusb);
    g_fusb[0].present = 1;
    g_fusb[0].fd = 55;
    g_fusb[0].ready_ep = -1;
    snprintf(g_fusb[0].path, sizeof g_fusb[0].path, "/dev/ugen0.3");
    g_fusb[0].dd.idVendor = 0x045e;
    g_fusb[0].dd.idProduct = 0x0719;
    g_fusb[0].cfg = CFG_X360W;
    g_fusb[0].cfg_len = sizeof CFG_X360W;
    sim_ioctl_fd = 55;
    g_open_hook = sim_open;
    g_close_hook = sim_close;
    g_ioctl_hook = sim_ioctl_fn;

    for (int i = 0; i < 4; i++) { at(g_us + 20000); usb_poll(g_us, 1); }
    CHECK(usb_active_count() == 1);
    CHECK(g_nvp_add == 0); /* Wireless pad not powered on yet */

    /* Wireless pad #1 connects on channel 0 (ep 0) */
    g_fusb[0].rx_buf[0] = 0x08; g_fusb[0].rx_buf[1] = 0x80;
    g_fusb[0].rx_len = 2;
    g_fusb[0].ready_ep = 0;
    usb_poll(g_us + 5000, 0);
    CHECK(g_nvp_add == 1 && g_vp_add_slot == 0);
    CHECK(strcmp(g_vp_add_name, "Xbox 360 2.4G") == 0);

    /* Wireless pad #1 sends XInput report at offset +4 */
    memset(g_fusb[0].rx_buf, 0, 29);
    g_fusb[0].rx_buf[0] = 0x00; g_fusb[0].rx_buf[1] = 0x01;
    g_fusb[0].rx_buf[4] = 0x00; g_fusb[0].rx_buf[5] = 0x14;
    g_fusb[0].rx_buf[7] = 0x10; /* A -> CROSS */
    g_fusb[0].rx_len = 29;
    g_fusb[0].ready_ep = 0;
    at(g_us + 20000);
    usb_poll(g_us, 0);
    out_flush(g_us + 5000);
    CHECK(g_nvp >= 1 && g_vp_slot == 0);

    /* Wireless pad #1 powers off (0x08 0x00) -> vpad_remove(0), receiver stays open */
    g_fusb[0].rx_buf[0] = 0x08; g_fusb[0].rx_buf[1] = 0x00;
    g_fusb[0].rx_len = 2;
    g_fusb[0].ready_ep = 0;
    usb_poll(g_us + 5000, 0);
    CHECK(g_nrm == 1 && g_rm_slot == 0);
    CHECK(usb_active_count() == 1);
}

static void test_bt_dongle_and_xbox_profiles(void)
{
    reset_all();
    memset(g_fusb, 0, sizeof g_fusb);
    g_fusb[0].present = 1;
    g_fusb[0].fd = 60;
    g_fusb[0].ready_ep = -1;
    snprintf(g_fusb[0].path, sizeof g_fusb[0].path, "/dev/ugen0.4");
    g_fusb[0].dd.idVendor = 0x0a12;
    g_fusb[0].dd.idProduct = 0x0001; /* CSR USB BT 4.0/5.0 dongle */
    g_fusb[0].dd.bDeviceClass = 0xE0;
    g_fusb[0].dd.bDeviceSubClass = 0x01;
    g_fusb[0].dd.bDeviceProtocol = 0x01;
    g_fusb[0].cfg = CFG_BT_COMPOSITE;
    g_fusb[0].cfg_len = sizeof CFG_BT_COMPOSITE;
    sim_ioctl_fd = 60;
    g_open_hook = sim_open;
    g_close_hook = sim_close;
    g_ioctl_hook = sim_ioctl_fn;

    /* First attempt picks external USB BT dongle */
    int fd1 = fx_bt_open("/dev/ugen0.2", 2);
    CHECK(fd1 == 60);
    CHECK(g_usb_bt_ext == 1 && g_usb_bt_vid == 0x0a12 && g_usb_bt_pid == 0x0001);

    /* If external dongle did NOT come up (!g_fn_good), next attempt falls back to internal /dev/ugen0.2 */
    int fd2 = fx_bt_open("/dev/ugen0.2", 2);
    CHECK(fd2 == 20 && g_usb_bt_ext == 0);

    /* If external dongle DID work (g_fn_good == 1), it stays on external dongle! */
    g_fn_good = 1;
    int fd3 = fx_bt_open("/dev/ugen0.2", 2);
    CHECK(fd3 == 60 && g_usb_bt_ext == 1);
    int fd4 = fx_bt_open("/dev/ugen0.2", 2);
    CHECK(fd4 == 60 && g_usb_bt_ext == 1);

    /* Extra Xbox Bluetooth / HID PIDs in fx_profile_find */
    CHECK(fx_profile_find(0x045e, 0x0b13) == fx6_k_profiles + 2 * 0x40);
    CHECK(fx_profile_find(0x045e, 0x0b12) == fx6_k_profiles + 2 * 0x40);
    CHECK(fx_profile_find(0x045e, 0x02d1) == fx6_k_profiles + 2 * 0x40);
    CHECK(fx_profile_find(0x045e, 0x02ea) == fx6_k_profiles + 2 * 0x40);
    CHECK(fx_profile_find(0x045e, 0x0b23) == fx6_k_profiles + 2 * 0x40);
    /* Licensed PS4 & Nintendo Switch BT profiles */
    CHECK(fx_profile_find(0x146b, 0x0d02) == fx6_k_profiles + 0 * 0x40);
    CHECK(fx_profile_find(0x9886, 0x0025) == fx6_k_profiles + 0 * 0x40);
    CHECK(fx_profile_find(0x057e, 0x2019) == fx6_k_profiles + 3 * 0x40);
    CHECK(fx_profile_find(0x1234, 0x5678) == 0);
}

static void test_universal_controllers_and_cod(void)
{
    usb_dev_desc_t dd;
    usb_match_t m;
    pad_state st;
    uint8_t pkt[64], out[32];

    /* Bluetooth Classic CoD filter (accepts generic/uncategorized/remote/combo, rejects pure KB/Mouse/Audio) */
    CHECK(fx_cod_is_gamepad(0x002508u) == 1); /* Gamepad */
    CHECK(fx_cod_is_gamepad(0x002504u) == 1); /* Joystick */
    CHECK(fx_cod_is_gamepad(0x002548u) == 1); /* Combo KB+Gamepad */
    CHECK(fx_cod_is_gamepad(0x002588u) == 1); /* Combo Mouse+Gamepad */
    CHECK(fx_cod_is_gamepad(0x00250Cu) == 1); /* Remote/Gamepad */
    CHECK(fx_cod_is_gamepad(0x002500u) == 1); /* Uncategorized Peripheral (ShanWan/iPega/Terios) */
    CHECK(fx_cod_is_gamepad(0x000500u) == 1); /* Uncategorized Peripheral */
    CHECK(fx_cod_is_gamepad(0x002540u) == 0); /* Pure BT Keyboard -> REJECT */
    CHECK(fx_cod_is_gamepad(0x002580u) == 0); /* Pure BT Mouse -> REJECT */
    CHECK(fx_cod_is_gamepad(0x002404u) == 0); /* Audio Headset -> REJECT */

    /* Original Xbox Controller (Duke / Controller S XID 58/42/00) */
    static const uint8_t CFG_XBOX_OG[] = {
        9, 2, 32, 0, 1, 1, 0, 0x80, 100,
        9, 4, 0, 0, 2, 0x58, 0x42, 0x00, 0,
        7, 5, 0x81, 0x03, 32, 0, 4,
        7, 5, 0x02, 0x03, 32, 0, 4
    };
    memset(&dd, 0, sizeof dd);
    dd.idVendor = 0x045e; dd.idProduct = 0x0289;
    CHECK(usb_match_device(&dd, CFG_XBOX_OG, sizeof CFG_XBOX_OG, &m) == 1);
    CHECK(m.proto == USB_PROTO_XBOX_OG);
    memset(&st, 0, sizeof st);
    memset(pkt, 0, sizeof pkt);
    pkt[1] = 0x14; pkt[2] = 0x11; /* Up + Start */
    pkt[4] = 255; pkt[8] = 100; pkt[9] = 100; /* A + Black(L1) + White(R1) */
    pkt[10] = 200; pkt[11] = 0;
    pkt[14] = 0xFF; pkt[15] = 0x7F; /* LY = +32767 -> UP (0) */
    CHECK(usb_parse_xbox_og(pkt, 20, &st) == 1);
    CHECK((st.buttons & (PAD_UP | PAD_OPTIONS | PAD_CROSS | PAD_L1 | PAD_R1 | PAD_L2)) ==
          (PAD_UP | PAD_OPTIONS | PAD_CROSS | PAD_L1 | PAD_R1 | PAD_L2));
    CHECK(st.ly == 0);
    CHECK(usb_build_rumble(USB_PROTO_XBOX_OG, 0, 150, 80, out, sizeof out) == 6);
    CHECK(out[1] == 6 && out[3] == 150 && out[5] == 80);

    /* PlayStation 3 DualShock 3 / Sixaxis USB */
    dd.idVendor = 0x054c; dd.idProduct = 0x0268;
    CHECK(usb_match_device(&dd, CFG_HID_PAD, sizeof CFG_HID_PAD, &m) == 1);
    CHECK(m.proto == USB_PROTO_DS3);
    memset(&st, 0, sizeof st);
    memset(pkt, 0, sizeof pkt);
    pkt[0] = 0x01; pkt[2] = 0x19; /* Select + Start + Up */
    pkt[3] = 0x44; /* Cross + L1 */
    pkt[4] = 0x01; /* PS */
    pkt[6] = 10; pkt[7] = 240; pkt[8] = 128; pkt[9] = 128;
    pkt[18] = 220; pkt[19] = 0; pkt[30] = 0xee; /* charging */
    CHECK(usb_parse_ds3(pkt, 49, &st) == 1);
    CHECK((st.buttons & (PAD_CREATE | PAD_OPTIONS | PAD_UP | PAD_CROSS | PAD_L1 | PAD_PS | PAD_L2)) ==
          (PAD_CREATE | PAD_OPTIONS | PAD_UP | PAD_CROSS | PAD_L1 | PAD_PS | PAD_L2));
    CHECK(st.lx == 10 && st.ly == 240 && st.l2 == 220 && st.has_battery && st.charging);

    /* Licensed PS4 USB (Nacon, Astro C40, Qanba) */
    dd.idVendor = 0x146b; dd.idProduct = 0x0d09;
    CHECK(usb_match_device(&dd, CFG_HID_PAD, sizeof CFG_HID_PAD, &m) == 1);
    CHECK(m.proto == USB_PROTO_DS4);

    /* Nintendo Switch Horipad / Pokken / PowerA Wired USB */
    dd.idVendor = 0x0f0d; dd.idProduct = 0x00c1;
    CHECK(usb_match_device(&dd, CFG_HID_PAD, sizeof CFG_HID_PAD, &m) == 1);
    CHECK(m.proto == USB_PROTO_SWITCH_HORI);
    memset(&st, 0, sizeof st);
    memset(pkt, 0, sizeof pkt);
    pkt[0] = 0x02 | 0x10; /* B(Cross) + L(L1) */
    pkt[1] = 0x10 | 0x20; /* Home(PS) + Capture(Touchpad) */
    pkt[2] = 0x00;        /* Hat UP */
    pkt[3] = 128; pkt[4] = 0; pkt[5] = 255; pkt[6] = 128;
    CHECK(usb_parse_switch_hori(pkt, 8, &st) == 1);
    CHECK((st.buttons & (PAD_CROSS | PAD_L1 | PAD_PS | PAD_TOUCHPAD | PAD_UP)) ==
          (PAD_CROSS | PAD_L1 | PAD_PS | PAD_TOUCHPAD | PAD_UP));
    CHECK(st.ly == 0 && st.rx == 255);

    /* Switch Pro simple 0x3f fallback + Switch HD rumble */
    memset(&st, 0, sizeof st);
    memset(pkt, 0, sizeof pkt);
    pkt[0] = 0x3f; pkt[1] = 0x01; pkt[2] = 0x10; pkt[3] = 0x04;
    pkt[5] = 128; pkt[7] = 128; pkt[9] = 128; pkt[11] = 128;
    CHECK(usb_parse_switch(pkt, 12, &st) == 1);
    CHECK((st.buttons & (PAD_CROSS | PAD_PS | PAD_DOWN)) == (PAD_CROSS | PAD_PS | PAD_DOWN));
    uint8_t sseq = 3;
    CHECK(usb_build_rumble(USB_PROTO_SWITCH, &sseq, 200, 100, out, sizeof out) == 10);
    CHECK(out[0] == 0x10 && out[1] == 3);

    /* Nintendo GameCube 4-Port USB Adapter */
    dd.idVendor = 0x057e; dd.idProduct = 0x0337;
    CHECK(usb_match_device(&dd, CFG_HID_PAD, sizeof CFG_HID_PAD, &m) == 1);
    CHECK(m.proto == USB_PROTO_GAMECUBE && m.n_sub == 4);
    uint8_t gc_port[9] = { 0x14, 0x81, 0x03, 128, 228, 128, 128, 200, 0 }; /* connected, A+Up, Start+Z, Stick Y UP, L=200 */
    memset(&st, 0, sizeof st);
    CHECK(usb_parse_gamecube_port(gc_port, &st) == 1);
    CHECK((st.buttons & (PAD_CROSS | PAD_UP | PAD_OPTIONS | PAD_R1 | PAD_L2)) ==
          (PAD_CROSS | PAD_UP | PAD_OPTIONS | PAD_R1 | PAD_L2));
    CHECK(st.ly == 0 && st.l2 == 200);

    /* Google Stadia USB */
    dd.idVendor = 0x18d1; dd.idProduct = 0x9400;
    CHECK(usb_match_device(&dd, CFG_HID_PAD, sizeof CFG_HID_PAD, &m) == 1);
    CHECK(m.proto == USB_PROTO_STADIA);
    memset(&st, 0, sizeof st);
    uint8_t stadia[10] = { 0x03, 0x00, 0x11, 0x44, 128, 128, 128, 128, 0, 255 }; /* Up, Stadia+Capture, A+L1, RT=255 */
    CHECK(usb_parse_stadia(stadia, sizeof stadia, &st) == 1);
    CHECK((st.buttons & (PAD_UP | PAD_PS | PAD_TOUCHPAD | PAD_CROSS | PAD_L1 | PAD_R2)) ==
          (PAD_UP | PAD_PS | PAD_TOUCHPAD | PAD_CROSS | PAD_L1 | PAD_R2));
    CHECK(usb_build_rumble(USB_PROTO_STADIA, 0, 200, 100, out, sizeof out) == 5);
    CHECK(out[0] == 0x05 && out[1] == 200 && out[3] == 100);

    /* Valve Steam Controller 2.4 GHz Dongle */
    static const uint8_t CFG_STEAM[] = {
        9, 2, 50, 0, 2, 1, 0, 0x80, 100,
        9, 4, 0, 0, 1, 0x03, 0x01, 0x01, 0, /* kb */
        7, 5, 0x81, 0x03, 8, 0, 10,
        9, 4, 1, 0, 1, 0x03, 0x00, 0x00, 0, /* controller */
        7, 5, 0x82, 0x03, 64, 0, 4
    };
    dd.idVendor = 0x28de; dd.idProduct = 0x1142;
    CHECK(usb_match_device(&dd, CFG_STEAM, sizeof CFG_STEAM, &m) == 1);
    CHECK(m.proto == USB_PROTO_STEAM && m.iface == 1 && m.ep_in == 0x82);
    memset(&st, 0, sizeof st);
    memset(pkt, 0, sizeof pkt);
    pkt[0] = 0x01; pkt[2] = 0x01; pkt[8] = 0x84; /* A + RB */
    pkt[9] = 0x21; /* Steam(PS) + Up */
    pkt[11] = 180;
    pkt[18] = 0xFF; pkt[19] = 0x7F; /* LY UP -> 0 */
    CHECK(usb_parse_steam(pkt, 64, &st) == 1);
    CHECK((st.buttons & (PAD_CROSS | PAD_R1 | PAD_PS | PAD_UP | PAD_L2)) ==
          (PAD_CROSS | PAD_R1 | PAD_PS | PAD_UP | PAD_L2));
    CHECK(st.ly == 0);

    /* Extra built-in generic HID maps (Logitech F710 DInput & DragonRise PS clone) */
    generic_ctx g;
    uint8_t hrep[8] = { 128, 128, 128, 128, 0x18, 0x00, 0x00, 0x00 }; /* hat=8(idle), button1 pressed (bit 4 of byte 4) */
    CHECK(fx_generic_setup(&g, USB_FALLBACK_HID_RDESC, sizeof USB_FALLBACK_HID_RDESC, 0x046d, 0xc219, 0) == 1);
    memset(&st, 0, sizeof st);
    CHECK(fx_generic_parse(&g, hrep, sizeof hrep, &st) == PARSE_OK);
    CHECK((st.buttons & PAD_SQUARE) != 0);
    CHECK(fx_generic_setup(&g, USB_FALLBACK_HID_RDESC, sizeof USB_FALLBACK_HID_RDESC, 0x0079, 0x0006, 0) == 1);
    memset(&st, 0, sizeof st);
    CHECK(fx_generic_parse(&g, hrep, sizeof hrep, &st) == PARSE_OK);
    CHECK((st.buttons & PAD_TRIANGLE) != 0);
    /* PS5 FW 14.00 .. 14.42 support check */
    CHECK(usb_fw_14xx_supported(0x14000000u) == 1);
    CHECK(usb_fw_14xx_supported(0x14100001u) == 1);
    CHECK(usb_fw_14xx_supported(0x14200000u) == 1);
    CHECK(usb_fw_14xx_supported(0x14220000u) == 1);
    CHECK(usb_fw_14xx_supported(0x14230000u) == 1);
    CHECK(usb_fw_14xx_supported(0x14400000u) == 1);
    CHECK(usb_fw_14xx_supported(0x14420000u) == 1);
    CHECK(usb_fw_14xx_supported(0x13600000u) == 0);
    CHECK(usb_fw_14xx_supported(0x15000000u) == 0);
}

int main(void)
{
    test_descriptors();
    test_parsers();
    test_e2e_xbox_series_usb();
    test_e2e_x360_wireless_24g();
    test_bt_dongle_and_xbox_profiles();
    test_universal_controllers_and_cod();
    printf("test_usb: %d checks, %d failed\n", g_checks, g_fail);
    return g_fail ? 1 : 0;
}
