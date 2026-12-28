/* AnyPad PS5 v2-fix5 (Universal Edition):
 *  - All PS5 hardware revisions & external USB Bluetooth HCI dongles
 *  - Universal Bluetooth Classic CoD discovery & expanded BT/BLE profiles + 50+ built-in maps
 *  - 12 native USB wired & 2.4 GHz wireless controller protocols:
 *      1. Microsoft GIP (Xbox One 2013/S/X, Elite 1/2, Series X|S, PDP/PowerA/Hori/Razer/GameSir/8BitDo)
 *      2. XInput USB Wired & 2.4 GHz Wireless Dongles (8BitDo, GameSir, Flydigi, Gulikit, EasySMX, Xbox 360, etc.)
 *      3. Xbox 360 2.4 GHz Wireless Gaming Receiver (up to 4 simultaneous wireless players)
 *      4. Original Xbox Controller (Duke / Controller S XID)
 *      5. Sony DualShock 3 / Sixaxis USB (with mandatory Feature 0xF4 unlock + rumble/LED)
 *      6. Sony DualShock 4 USB + DS4 2.4G Adaptor + Licensed PS4 USB Pads & Arcade Sticks
 *      7. Nintendo Switch Pro & Joy-Con Grip USB (handshake + 0x30/0x3f + USB HD rumble)
 *      8. Nintendo Switch Licensed Wired USB (Horipad / Pokken / PowerA / PDP / 8BitDo Switch)
 *      9. Nintendo GameCube 4-Port USB Adapter (Official & Mayflash, up to 4 players + rumble)
 *     10. Google Stadia Controller USB (with rumble)
 *     11. Valve Steam Controller USB & 2.4 GHz Dongle
 *     12. Universal USB & 2.4 GHz HID / DInput Gamepads (SET_IDLE + Report Descriptor + cheap-pad fallback)
 *
 * Included by inject.c. All functions live in .fx2 (PT_LOAD 3, RX @ 0x280000).
 * Hard constraints: SIZEOF(.fxdata) == 0, zero pointers in .fxro, freestanding C11.
 */

#ifndef USB_PADS_C_INCLUDED
#define USB_PADS_C_INCLUDED

/* ---- FreeBSD / PS5 USBFS ioctls & structs (byte-matched to Fix23) ---------- */

#define USB_IOCTL_GET_DEV_DESC   0x40125569UL
#define USB_IOCTL_GET_FULL_DESC  0xc020556dUL
#define USB_IOCTL_DO_REQUEST     0xc018556fUL
#define USB_IOCTL_FS_START       0x800155c0UL
#define USB_IOCTL_FS_STOP        0x800155c1UL
#define USB_IOCTL_FS_COMPLETE    0x400155c2UL
#define USB_IOCTL_FS_INIT        0x801055c3UL
#define USB_IOCTL_FS_UNINIT      0x800155c4UL
#define USB_IOCTL_FS_OPEN        0xc01055c5UL

#define USB_FS_FLAG_SHORT_OK     0x0001u
#define USB_FS_FLAG_CLEAR_STALL  0x0004u

#ifndef BTDONGLE_FILE
#define BTDONGLE_FILE "/data/anypad/btdongle"
#endif

typedef struct {
    uint8_t  bLength;
    uint8_t  bDescriptorType;
    uint16_t bcdUSB;
    uint8_t  bDeviceClass;
    uint8_t  bDeviceSubClass;
    uint8_t  bDeviceProtocol;
    uint8_t  bMaxPacketSize0;
    uint16_t idVendor;
    uint16_t idProduct;
    uint16_t bcdDevice;
    uint8_t  iManufacturer;
    uint8_t  iProduct;
    uint8_t  iSerialNumber;
    uint8_t  bNumConfigurations;
} __attribute__((packed)) usb_dev_desc_t;

typedef struct {
    void    *ugd_data;
    uint16_t ugd_lang_id;
    uint16_t ugd_maxlen;
    uint16_t ugd_actlen;
    uint16_t ugd_offset;
    uint8_t  ugd_config_index;
    uint8_t  ugd_string_index;
    uint8_t  ugd_iface_index;
    uint8_t  ugd_altif_index;
    uint8_t  ugd_endpt_index;
    uint8_t  ugd_report_type;
    uint8_t  reserved[8];
} usb_gen_desc_t;

typedef struct {
    void    *ucr_data;
    uint16_t ucr_flags;
    uint16_t ucr_actlen;
    uint8_t  ucr_addr;
    uint8_t  bmRequestType;
    uint8_t  bRequest;
    uint16_t wValue;
    uint16_t wIndex;
    uint16_t wLength;
    uint8_t  pad[3];
} __attribute__((packed)) usb_ctl_req_t;

typedef struct {
    void     **ppBuffer;
    uint32_t  *pLength;
    uint32_t   nFrames;
    uint32_t   aFrames;
    uint16_t   flags;
    uint16_t   timeout;
    uint32_t   isoc_time;
    int32_t    status;
    uint32_t   pad;
} usb_fs_ep_t;

typedef struct {
    usb_fs_ep_t *pEndpoints;
    uint8_t      ep_index_max;
    uint8_t      pad[7];
} usb_fs_init_t;

typedef struct {
    uint32_t max_bufsize;
    uint32_t max_frames;
    uint16_t max_packet_length;
    uint8_t  dev_index;
    uint8_t  ep_index;
    uint8_t  ep_no;
    uint8_t  pad[3];
} usb_fs_open_t;

_Static_assert(sizeof(usb_dev_desc_t) == 18, "usb_dev_desc_t size");
_Static_assert(sizeof(usb_gen_desc_t) == 32, "usb_gen_desc_t size");
_Static_assert(sizeof(usb_ctl_req_t)  == 24, "usb_ctl_req_t size");
_Static_assert(sizeof(usb_fs_ep_t)    == 40, "usb_fs_ep_t size");
_Static_assert(sizeof(usb_fs_init_t)  == 16, "usb_fs_init_t size");
_Static_assert(sizeof(usb_fs_open_t)  == 16, "usb_fs_open_t size");

/* ---- Fix23 external symbols ------------------------------------------------ */

typedef struct {
    uint16_t    vid;
    uint16_t    pid;
    uint32_t    pad;
    const char *name;
    uint8_t     addr[6];
    uint8_t     pad2[2];
} usb_pad_info_t;

extern void *(*const got_memcpy)(void *, const void *, size_t) HIDDEN;
extern int fx6_vpad_add(int slot, const void *info) HIDDEN;
extern int fx6_host_pad_get(void *h, int slot, void *info, void *st) HIDDEN;
extern const void *fx6_profile_find(unsigned vid, unsigned pid) HIDDEN;
extern uint8_t fx6_k_profiles[] HIDDEN;

/* ---- Protocol kinds -------------------------------------------------------- */

enum {
    USB_PROTO_NONE        = 0,
    USB_PROTO_GIP         = 1,  /* Xbox One / Series X|S / Elite / Licensed Xbox USB */
    USB_PROTO_XINPUT      = 2,  /* XInput USB wired & 2.4 GHz wireless dongles */
    USB_PROTO_X360W       = 3,  /* Xbox 360 2.4 GHz Wireless Receiver (up to 4 pads) */
    USB_PROTO_DS4         = 4,  /* DualShock 4 USB / Adaptor / Licensed PS4 USB */
    USB_PROTO_SWITCH      = 5,  /* Nintendo Switch Pro / Joy-Con Grip USB */
    USB_PROTO_HID         = 6,  /* Universal USB & 2.4 GHz HID / DInput Gamepads */
    USB_PROTO_DS3         = 7,  /* PlayStation 3 DualShock 3 / Sixaxis USB */
    USB_PROTO_XBOX_OG     = 8,  /* Original Xbox Controller (Duke / S) */
    USB_PROTO_GAMECUBE    = 9,  /* Nintendo / Mayflash GameCube 4-Port USB Adapter */
    USB_PROTO_SWITCH_HORI = 10, /* Horipad / Pokken / PowerA / PDP Switch Wired USB */
    USB_PROTO_STADIA      = 11, /* Google Stadia Controller USB */
    USB_PROTO_STEAM       = 12  /* Valve Steam Controller Wired & 2.4 GHz Dongle */
};

#define USB_MAX_DEVS    4
#define USB_EP_MAX      8
#define USB_BUF_SIZE    128
#define USB_SCAN_US     1500000L
#define USB_BUS_MAX     4
#define USB_ADDR_MAX    16

typedef struct {
    int      proto;
    uint8_t  iface;
    uint8_t  ep_in;
    uint8_t  ep_out;
    uint16_t mps_in;
    uint16_t mps_out;
    int      n_sub;
    uint8_t  sub_iface[4];
    uint8_t  sub_in[4];
    uint8_t  sub_out[4];
    uint16_t sub_mps_in[4];
    uint16_t sub_mps_out[4];
} usb_match_t;

typedef struct {
    uint8_t   active;
    int8_t    slot;
    uint8_t   in_idx;
    uint8_t   out_idx;
    uint8_t   in_armed;
    uint8_t   out_busy;
    uint8_t   seq;
    uint8_t   guide_down;
    uint8_t   init_step;
    uint8_t   err_cnt;
    uint8_t   rumble_on;
    long      t_init;
    pad_state st;
    uint8_t   hid_ctx[PROFILE_CTX_MAX];
} usb_sub_t;

typedef struct {
    uint8_t      used;
    uint8_t      bus;
    uint8_t      addr;
    uint8_t      proto;
    uint8_t      iface;
    uint16_t     vid;
    uint16_t     pid;
    int          fd;
    int          n_ep;
    int          n_sub;
    usb_fs_ep_t  eps[USB_EP_MAX];
    void        *buf_ptrs[USB_EP_MAX];
    uint32_t     buf_lens[USB_EP_MAX];
    uint8_t      bufs[USB_EP_MAX][USB_BUF_SIZE];
    usb_sub_t    sub[4];
} usb_dev_t;

static usb_dev_t g_usb_dev[USB_MAX_DEVS];
static uint8_t   g_usb_slot_dev[PREC_SLOTS];
static uint8_t   g_usb_slot_sub[PREC_SLOTS];
static long      g_usb_scan_next;
static int       g_usb_scan_bus;
static int       g_usb_scan_addr;
static int       g_usb_scan_active;

/* External / fallback Bluetooth HCI dongle state */
static int       g_usb_bt_ext;
static int       g_usb_bt_bus;
static int       g_usb_bt_addr;
static uint16_t  g_usb_bt_vid;
static uint16_t  g_usb_bt_pid;
static int       g_usb_bt_mode;
static int       g_usb_bt_mode_known;
static int       g_usb_bt_try;

/* ---- Small helpers (all in .text.usb_*) ------------------------------------ */

static int16_t usb_le16s(const uint8_t *p)
{
    return (int16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

static uint16_t usb_le16u(const uint8_t *p)
{
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

static uint8_t usb_s16_to_u8(int16_t v, int inv)
{
    int32_t x = inv ? -(int32_t)v : (int32_t)v;
    if (x > 32767) x = 32767;
    if (x < -32768) x = -32768;
    return (uint8_t)((x + 32768) >> 8);
}

static uint8_t usb_u12_to_u8(int v, int inv)
{
    int d = v - 2048;
    int scaled;
    if (inv) d = -d;
    scaled = 128 + (d * 128) / 1550;
    if (scaled < 0) scaled = 0;
    if (scaled > 255) scaled = 255;
    return (uint8_t)scaled;
}

static uint8_t usb_gc_axis(uint8_t v, int inv)
{
    /* GameCube sticks typically span ~28..228 centered near 128 */
    int d = (int)v - 128;
    int scaled;
    if (inv) d = -d;
    scaled = 128 + (d * 128) / 100;
    if (scaled < 0) scaled = 0;
    if (scaled > 255) scaled = 255;
    return (uint8_t)scaled;
}

static uint32_t usb_hat8_to_dpad(uint8_t hat)
{
    static const uint32_t tab[8] = {
        PAD_UP, PAD_UP | PAD_RIGHT, PAD_RIGHT, PAD_DOWN | PAD_RIGHT,
        PAD_DOWN, PAD_DOWN | PAD_LEFT, PAD_LEFT, PAD_UP | PAD_LEFT
    };
    return hat < 8 ? tab[hat] : 0;
}

/* ---- Known VID:PID Classifiers --------------------------------------------- */

static int usb_is_ds4_id(uint16_t vid, uint16_t pid)
{
    if (vid == 0x054c)
        return pid == 0x05c4 || pid == 0x09cc || pid == 0x0ba0;
    if (vid == 0x146b) /* Nacon PS4 wired/wireless */
        return pid == 0x0d01 || pid == 0x0d02 || pid == 0x0d08 || pid == 0x0d09 ||
               pid == 0x0d10 || pid == 0x0d13 || pid == 0x1103 || pid == 0x0603;
    if (vid == 0x0f0d) /* Hori PS4 pads & RAP fightsticks */
        return pid == 0x0055 || pid == 0x005e || pid == 0x0066 || pid == 0x0084 ||
               pid == 0x008a || pid == 0x009c || pid == 0x00ee || pid == 0x00f6;
    if (vid == 0x1532) /* Razer Raiju / Panthera PS4 */
        return pid == 0x0401 || pid == 0x1000 || pid == 0x1004 || pid == 0x1007 ||
               pid == 0x1008 || pid == 0x1009 || pid == 0x100a || pid == 0x1100;
    if (vid == 0x9886 && pid == 0x0025) return 1; /* Astro C40 TR */
    if (vid == 0x2e95 && pid == 0x7725) return 1; /* Scuf Vantage */
    if (vid == 0x2c22) /* Qanba PS4 fightsticks */
        return pid == 0x2000 || pid == 0x2003 || pid == 0x2300 || pid == 0x2302 || pid == 0x2500;
    if (vid == 0x0738) /* Mad Catz PS4 fightsticks */
        return pid == 0x8180 || pid == 0x8384 || pid == 0x8480 || pid == 0x8481;
    if (vid == 0x0e6f && (pid == 0x0203 || pid == 0x0207)) return 1; /* Victrix Pro FS */
    return 0;
}

static int usb_is_switch_hori_id(uint16_t vid, uint16_t pid)
{
    if (vid == 0x0f0d && (pid == 0x0092 || pid == 0x00c1 || pid == 0x00dc || pid == 0x0121))
        return 1; /* Pokken / Horipad S / Mario Kart / Split Pad */
    if (vid == 0x20d6 && pid >= 0xa711 && pid <= 0xa719)
        return 1; /* PowerA Wired Switch / GameCube-style Switch */
    if (vid == 0x0e6f && pid >= 0x0180 && pid <= 0x0189)
        return 1; /* PDP Faceoff / Afterglow Switch */
    return 0;
}

static int usb_is_cheap_hid_vid(uint16_t vid)
{
    return vid == 0x0079 || vid == 0x0810 || vid == 0x0e8f || vid == 0x2563 ||
           vid == 0x11ff || vid == 0x1a34 || vid == 0x046d || vid == 0x20bc;
}

static const char *usb_proto_name(int proto, uint16_t vid, uint16_t pid)
{
    switch (proto) {
    case USB_PROTO_GIP:
        if (vid == 0x045e && pid == 0x0b12) return "Xbox Series USB";
        if (vid == 0x045e && pid == 0x0b00) return "Xbox Elite 2 USB";
        if (vid == 0x045e && pid == 0x02e3) return "Xbox Elite USB";
        if (vid == 0x0e6f) return "PDP Xbox USB";
        if (vid == 0x20d6 || vid == 0x24c6) return "PowerA Xbox USB";
        if (vid == 0x3537) return "GameSir Xbox USB";
        if (vid == 0x2dc8) return "8BitDo Xbox USB";
        return "Xbox One USB";
    case USB_PROTO_XINPUT:
        if (vid == 0x045e && pid == 0x028e) return "Xbox 360 USB";
        if (vid == 0x2dc8) return "8BitDo 2.4G/USB";
        if (vid == 0x3537) return "GameSir 2.4G/USB";
        if (vid == 0x046d) return "Logitech XInput";
        if (vid == 0x1532) return "Razer XInput";
        return "XInput 2.4G/USB";
    case USB_PROTO_X360W:
        return "Xbox 360 2.4G";
    case USB_PROTO_XBOX_OG:
        return "Xbox Original USB";
    case USB_PROTO_DS3:
        return "DualShock 3 USB";
    case USB_PROTO_DS4:
        return "DualShock 4";
    case USB_PROTO_SWITCH:
        return "Switch Pro USB";
    case USB_PROTO_SWITCH_HORI:
        return "Switch Wired USB";
    case USB_PROTO_GAMECUBE:
        return "GameCube USB";
    case USB_PROTO_STADIA:
        return "Stadia USB";
    case USB_PROTO_STEAM:
        return "Steam Controller";
    case USB_PROTO_HID:
        if (vid == 0x046d) return "Logitech HID";
        if (vid == 0x2dc8) return "8BitDo HID/2.4G";
        if (vid == 0x3537) return "GameSir HID/2.4G";
        if (vid == 0x0171 || vid == 0x1949) return "Amazon Luna USB";
        if (vid == 0x0955) return "NVIDIA Shield USB";
        return "USB/2.4G HID Pad";
    default:
        return "USB Controller";
    }
}

/* ---- Descriptor analyzers (pure functions, unit-testable!) ----------------- */

static int usb_desc_has_bt_hci_any(const usb_dev_desc_t *dd, const uint8_t *cfg, int cfg_len)
{
    int pos = 0, in_bt = 0, has_ev = 0, has_in = 0, has_out = 0;

    if (!dd) return 0;
    if (dd->idVendor == 0x054c) return 0;   /* Sony devices */
    if (dd->bDeviceClass == 0x09) return 0; /* USB Hub */
    if (dd->bDeviceClass == 0xE0 && dd->bDeviceSubClass == 0x01 && dd->bDeviceProtocol == 0x01)
        return 1;
    if (!cfg || cfg_len < 9) return 0;
    while (pos + 2 <= cfg_len) {
        int dlen = cfg[pos], dtype = cfg[pos + 1];
        if (dlen < 2 || pos + dlen > cfg_len) break;
        if (dtype == 4 && dlen >= 9) {
            in_bt = (cfg[pos + 3] == 0 && cfg[pos + 5] == 0xE0 &&
                     cfg[pos + 6] == 0x01 && cfg[pos + 7] == 0x01);
        } else if (dtype == 5 && dlen >= 7 && in_bt) {
            uint8_t addr = cfg[pos + 2], attr = cfg[pos + 3] & 3;
            if (attr == 3 && (addr & 0x80)) has_ev = 1;
            else if (attr == 2 && (addr & 0x80)) has_in = 1;
            else if (attr == 2 && !(addr & 0x80)) has_out = 1;
        }
        pos += dlen;
    }
    return has_ev && has_in && has_out;
}

/* 1 if external USB Bluetooth HCI dongle (excludes PS5 internal Marvell 1286:2059) */
int usb_desc_is_bt_hci(const usb_dev_desc_t *dd, const uint8_t *cfg, int cfg_len)
{
    if (!dd) return 0;
    if (dd->idVendor == 0x1286 && dd->idProduct == 0x2059) return 0;
    return usb_desc_has_bt_hci_any(dd, cfg, cfg_len);
}

/* Check if a HID report descriptor declares a Gamepad / Joystick / Multi-axis controller */
int usb_rdesc_is_gamepad(const uint8_t *rd, int len)
{
    int pos = 0;
    uint32_t page = 0;
    int has_pad = 0, has_kb_mouse = 0;

    if (!rd || len < 4) return 0;
    while (pos < len) {
        uint8_t b = rd[pos++];
        int sz, tag, type;
        uint32_t val = 0;

        if (b == 0xFE) {
            if (pos + 2 > len) break;
            pos += 2 + rd[pos];
            continue;
        }
        sz = b & 3;
        if (sz == 3) sz = 4;
        type = (b >> 2) & 3;
        tag = (b >> 4) & 0x0f;
        if (pos + sz > len) break;
        for (int i = 0; i < sz; i++) val |= (uint32_t)rd[pos + i] << (8 * i);
        pos += sz;
        if (type == 1 && tag == 0) {
            page = val;
        } else if (type == 2 && tag == 0) {
            if (page == 0x01) {
                if (val == 0x04 || val == 0x05 || val == 0x08) has_pad = 1;
                else if (val == 0x02 || val == 0x06) has_kb_mouse = 1;
            }
        }
    }
    return has_pad && !has_kb_mouse;
}

/* Parse USB device + config descriptors into a matched controller interface */
int usb_match_device(const usb_dev_desc_t *dd, const uint8_t *cfg, int cfg_len, usb_match_t *out)
{
    int pos = 0;
    int cur_if = -1, cur_alt = 0, cur_cls = 0, cur_sub = 0, cur_pro = 0;
    uint8_t cur_in = 0, cur_out = 0;
    uint16_t cur_mps_in = 0, cur_mps_out = 0;
    usb_match_t best;
    int best_prio = 0;

    if (!dd || !cfg || cfg_len < 9 || !out) return 0;
    memset(out, 0, sizeof *out);
    memset(&best, 0, sizeof best);

    /* Never touch PS5 internal BT/WiFi, native DualSense/Edge/Access, Hubs, or BT dongles */
    if (dd->idVendor == 0x1286 && dd->idProduct == 0x2059) return 0;
    if (dd->idVendor == 0x054c &&
        (dd->idProduct == 0x0ce6 || dd->idProduct == 0x0df2 || dd->idProduct == 0x0e5f))
        return 0;
    if (dd->bDeviceClass == 0x09) return 0;
    if (dd->bDeviceClass == 0xE0 && dd->bDeviceSubClass == 0x01 && dd->bDeviceProtocol == 0x01)
        return 0;

    for (;;) {
        int end = (pos + 2 > cfg_len);
        int dlen = end ? 0 : cfg[pos];
        int dtype = end ? 0 : cfg[pos + 1];
        if (!end && (dlen < 2 || pos + dlen > cfg_len)) end = 1;

        if (end || (dtype == 4 && dlen >= 9)) {
            if (cur_if >= 0 && cur_alt == 0 && cur_in != 0) {
                int proto = USB_PROTO_NONE, prio = 0;

                if (cur_cls == 0xFF && cur_sub == 0x47 && cur_pro == 0xD0 && cur_out != 0) {
                    proto = USB_PROTO_GIP;
                    prio = 60;
                } else if (cur_cls == 0xFF && cur_sub == 0x5D && cur_pro == 0x81) {
                    proto = USB_PROTO_X360W;
                    prio = 55;
                } else if (cur_cls == 0xFF && cur_sub == 0x5D && cur_pro == 0x01) {
                    proto = USB_PROTO_XINPUT;
                    prio = 50;
                } else if (cur_cls == 0x58 && cur_sub == 0x42 && cur_pro == 0x00) {
                    proto = USB_PROTO_XBOX_OG;
                    prio = 48;
                } else if (cur_cls == 0x03 && dd->idVendor == 0x054c && dd->idProduct == 0x0268) {
                    proto = USB_PROTO_DS3;
                    prio = 45;
                } else if (cur_cls == 0x03 && usb_is_ds4_id(dd->idVendor, dd->idProduct)) {
                    proto = USB_PROTO_DS4;
                    prio = 45;
                } else if (cur_cls == 0x03 && dd->idVendor == 0x057e && dd->idProduct == 0x0337) {
                    proto = USB_PROTO_GAMECUBE;
                    prio = 45;
                } else if (cur_cls == 0x03 && dd->idVendor == 0x057e &&
                           (dd->idProduct == 0x2009 || dd->idProduct == 0x200e)) {
                    proto = USB_PROTO_SWITCH;
                    prio = 44;
                } else if (cur_cls == 0x03 && usb_is_switch_hori_id(dd->idVendor, dd->idProduct)) {
                    proto = USB_PROTO_SWITCH_HORI;
                    prio = 42;
                } else if (cur_cls == 0x03 && dd->idVendor == 0x18d1 && dd->idProduct == 0x9400 &&
                           cur_sub == 0 && cur_pro == 0) {
                    proto = USB_PROTO_STADIA;
                    prio = 42;
                } else if (cur_cls == 0x03 && dd->idVendor == 0x28de &&
                           (dd->idProduct == 0x1102 || dd->idProduct == 0x1142) &&
                           cur_sub == 0 && cur_pro == 0 && cur_if >= 1) {
                    proto = USB_PROTO_STEAM;
                    prio = 40;
                } else if (cur_cls == 0x03 && !(cur_sub == 0x01 && (cur_pro == 0x01 || cur_pro == 0x02))) {
                    proto = USB_PROTO_HID;
                    prio = 10;
                }

                if (proto == USB_PROTO_X360W) {
                    if (best.proto != USB_PROTO_X360W) {
                        memset(&best, 0, sizeof best);
                        best.proto = USB_PROTO_X360W;
                        best_prio = prio;
                    }
                    if (best.n_sub < 4) {
                        int k = best.n_sub++;
                        best.sub_iface[k]   = (uint8_t)cur_if;
                        best.sub_in[k]      = cur_in;
                        best.sub_out[k]     = cur_out;
                        best.sub_mps_in[k]  = cur_mps_in ? cur_mps_in : 32;
                        best.sub_mps_out[k] = cur_mps_out ? cur_mps_out : 32;
                    }
                } else if (prio > best_prio) {
                    memset(&best, 0, sizeof best);
                    best.proto   = proto;
                    best.iface   = (uint8_t)cur_if;
                    best.ep_in   = cur_in;
                    best.ep_out  = cur_out;
                    best.mps_in  = cur_mps_in ? cur_mps_in : 64;
                    best.mps_out = cur_mps_out ? cur_mps_out : 64;
                    best.n_sub   = (proto == USB_PROTO_GAMECUBE) ? 4 : 1;
                    best.sub_iface[0]   = best.iface;
                    best.sub_in[0]      = best.ep_in;
                    best.sub_out[0]     = best.ep_out;
                    best.sub_mps_in[0]  = best.mps_in;
                    best.sub_mps_out[0] = best.mps_out;
                    best_prio = prio;
                }
            }
            if (end) break;
            cur_if  = cfg[pos + 2];
            cur_alt = cfg[pos + 3];
            cur_cls = cfg[pos + 5];
            cur_sub = cfg[pos + 6];
            cur_pro = cfg[pos + 7];
            cur_in = cur_out = 0;
            cur_mps_in = cur_mps_out = 0;
        } else if (dtype == 5 && dlen >= 7 && cur_if >= 0 && cur_alt == 0) {
            uint8_t addr = cfg[pos + 2];
            uint8_t attr = cfg[pos + 3] & 0x03;
            uint16_t mps = usb_le16u(cfg + pos + 4) & 0x07FFu;
            if (mps > USB_BUF_SIZE) mps = USB_BUF_SIZE;
            if (attr == 3) {
                if ((addr & 0x80) && !cur_in) { cur_in = addr; cur_mps_in = mps; }
                else if (!(addr & 0x80) && !cur_out) { cur_out = addr; cur_mps_out = mps; }
            }
        }
        pos += dlen;
    }

    if (best.proto == USB_PROTO_NONE) return 0;
    *out = best;
    return 1;
}

/* ---- Protocol Parsers (pure functions, unit-testable!) --------------------- */

int usb_gip_build_ack(const uint8_t *in, int in_len, uint8_t *out)
{
    if (!in || in_len < 4 || !out) return 0;
    if (!(in[1] & 0x10)) return 0;
    memset(out, 0, 13);
    out[0] = 0x01;
    out[1] = 0x20;
    out[2] = in[2];
    out[3] = 0x09;
    out[4] = 0x00;
    out[5] = in[0];
    out[6] = 0x20;
    out[7] = in[3];
    return 13;
}

int usb_parse_gip(const uint8_t *pkt, int len, uint8_t *guide_latch, pad_state *st)
{
    uint32_t btn;
    uint16_t lt10, rt10;

    if (!pkt || len < 5 || !st) return 0;
    if (pkt[0] == 0x07) {
        int down = (pkt[4] & 0x01) ? 1 : 0;
        if (guide_latch) *guide_latch = (uint8_t)down;
        if (down) st->buttons |= PAD_PS;
        else st->buttons &= ~PAD_PS;
        return 1;
    }
    if (pkt[0] != 0x20 || len < 18) return 0;

    btn = (guide_latch && *guide_latch) ? PAD_PS : 0;
    if (pkt[4] & 0x04) btn |= PAD_OPTIONS;
    if (pkt[4] & 0x08) btn |= PAD_CREATE;
    if (pkt[4] & 0x10) btn |= PAD_CROSS;
    if (pkt[4] & 0x20) btn |= PAD_CIRCLE;
    if (pkt[4] & 0x40) btn |= PAD_SQUARE;
    if (pkt[4] & 0x80) btn |= PAD_TRIANGLE;

    if (pkt[5] & 0x01) btn |= PAD_UP;
    if (pkt[5] & 0x02) btn |= PAD_DOWN;
    if (pkt[5] & 0x04) btn |= PAD_LEFT;
    if (pkt[5] & 0x08) btn |= PAD_RIGHT;
    if (pkt[5] & 0x10) btn |= PAD_L1;
    if (pkt[5] & 0x20) btn |= PAD_R1;
    if (pkt[5] & 0x40) btn |= PAD_L3;
    if (pkt[5] & 0x80) btn |= PAD_R3;

    if (len >= 23 && (pkt[22] & 0x01)) btn |= PAD_TOUCHPAD;

    lt10 = usb_le16u(pkt + 6) & 0x03FFu;
    rt10 = usb_le16u(pkt + 8) & 0x03FFu;
    st->l2 = (uint8_t)(lt10 >> 2);
    st->r2 = (uint8_t)(rt10 >> 2);
    if (st->l2 > 32) btn |= PAD_L2;
    if (st->r2 > 32) btn |= PAD_R2;

    st->buttons = btn;
    st->lx = usb_s16_to_u8(usb_le16s(pkt + 10), 0);
    st->ly = usb_s16_to_u8(usb_le16s(pkt + 12), 1);
    st->rx = usb_s16_to_u8(usb_le16s(pkt + 14), 0);
    st->ry = usb_s16_to_u8(usb_le16s(pkt + 16), 1);
    return 1;
}

int usb_parse_xinput(const uint8_t *pkt, int len, pad_state *st)
{
    uint32_t btn = 0;

    if (!pkt || len < 14 || !st) return 0;
    if (pkt[0] != 0x00 || pkt[1] < 0x14) return 0;

    if (pkt[2] & 0x01) btn |= PAD_UP;
    if (pkt[2] & 0x02) btn |= PAD_DOWN;
    if (pkt[2] & 0x04) btn |= PAD_LEFT;
    if (pkt[2] & 0x08) btn |= PAD_RIGHT;
    if (pkt[2] & 0x10) btn |= PAD_OPTIONS;
    if (pkt[2] & 0x20) btn |= PAD_CREATE;
    if (pkt[2] & 0x40) btn |= PAD_L3;
    if (pkt[2] & 0x80) btn |= PAD_R3;

    if (pkt[3] & 0x01) btn |= PAD_L1;
    if (pkt[3] & 0x02) btn |= PAD_R1;
    if (pkt[3] & 0x04) btn |= PAD_PS;
    if (pkt[3] & 0x10) btn |= PAD_CROSS;
    if (pkt[3] & 0x20) btn |= PAD_CIRCLE;
    if (pkt[3] & 0x40) btn |= PAD_SQUARE;
    if (pkt[3] & 0x80) btn |= PAD_TRIANGLE;

    st->l2 = pkt[4];
    st->r2 = pkt[5];
    if (st->l2 > 32) btn |= PAD_L2;
    if (st->r2 > 32) btn |= PAD_R2;

    st->buttons = btn;
    st->lx = usb_s16_to_u8(usb_le16s(pkt + 6), 0);
    st->ly = usb_s16_to_u8(usb_le16s(pkt + 8), 1);
    st->rx = usb_s16_to_u8(usb_le16s(pkt + 10), 0);
    st->ry = usb_s16_to_u8(usb_le16s(pkt + 12), 1);
    return 1;
}

/* Original Xbox Controller (Duke / Controller S) 20-byte XID packet */
int usb_parse_xbox_og(const uint8_t *pkt, int len, pad_state *st)
{
    uint32_t btn = 0;

    if (!pkt || len < 20 || !st || pkt[1] < 0x14) return 0;
    if (pkt[2] & 0x01) btn |= PAD_UP;
    if (pkt[2] & 0x02) btn |= PAD_DOWN;
    if (pkt[2] & 0x04) btn |= PAD_LEFT;
    if (pkt[2] & 0x08) btn |= PAD_RIGHT;
    if (pkt[2] & 0x10) btn |= PAD_OPTIONS;
    if (pkt[2] & 0x20) btn |= PAD_CREATE;
    if (pkt[2] & 0x40) btn |= PAD_L3;
    if (pkt[2] & 0x80) btn |= PAD_R3;

    if (pkt[4] > 0) btn |= PAD_CROSS;
    if (pkt[5] > 0) btn |= PAD_CIRCLE;
    if (pkt[6] > 0) btn |= PAD_SQUARE;
    if (pkt[7] > 0) btn |= PAD_TRIANGLE;
    if (pkt[8] > 0) btn |= PAD_L1;  /* Black */
    if (pkt[9] > 0) btn |= PAD_R1;  /* White */

    st->l2 = pkt[10];
    st->r2 = pkt[11];
    if (st->l2 > 32) btn |= PAD_L2;
    if (st->r2 > 32) btn |= PAD_R2;

    st->buttons = btn;
    st->lx = usb_s16_to_u8(usb_le16s(pkt + 12), 0);
    st->ly = usb_s16_to_u8(usb_le16s(pkt + 14), 1);
    st->rx = usb_s16_to_u8(usb_le16s(pkt + 16), 0);
    st->ry = usb_s16_to_u8(usb_le16s(pkt + 18), 1);
    return 1;
}

/* PlayStation 3 DualShock 3 / Sixaxis 49-byte USB report 0x01 */
int usb_parse_ds3(const uint8_t *pkt, int len, pad_state *st)
{
    uint32_t btn = 0;

    if (!pkt || len < 20 || !st || pkt[0] != 0x01) return 0;
    if (pkt[2] & 0x01) btn |= PAD_CREATE;
    if (pkt[2] & 0x02) btn |= PAD_L3;
    if (pkt[2] & 0x04) btn |= PAD_R3;
    if (pkt[2] & 0x08) btn |= PAD_OPTIONS;
    if (pkt[2] & 0x10) btn |= PAD_UP;
    if (pkt[2] & 0x20) btn |= PAD_RIGHT;
    if (pkt[2] & 0x40) btn |= PAD_DOWN;
    if (pkt[2] & 0x80) btn |= PAD_LEFT;

    if (pkt[3] & 0x01) btn |= PAD_L2;
    if (pkt[3] & 0x02) btn |= PAD_R2;
    if (pkt[3] & 0x04) btn |= PAD_L1;
    if (pkt[3] & 0x08) btn |= PAD_R1;
    if (pkt[3] & 0x10) btn |= PAD_TRIANGLE;
    if (pkt[3] & 0x20) btn |= PAD_CIRCLE;
    if (pkt[3] & 0x40) btn |= PAD_CROSS;
    if (pkt[3] & 0x80) btn |= PAD_SQUARE;

    if (pkt[4] & 0x01) btn |= PAD_PS;

    st->lx = pkt[6];
    st->ly = pkt[7];
    st->rx = pkt[8];
    st->ry = pkt[9];
    st->l2 = pkt[18];
    st->r2 = pkt[19];
    if ((btn & PAD_L2) && st->l2 == 0) st->l2 = 255;
    if ((btn & PAD_R2) && st->r2 == 0) st->r2 = 255;
    if (st->l2 > 32) btn |= PAD_L2;
    if (st->r2 > 32) btn |= PAD_R2;
    st->buttons = btn;

    if (len >= 31) {
        uint8_t bat = pkt[30];
        st->has_battery = 1;
        if (bat == 0xee) { st->charging = 1; st->battery_pct = 80; }
        else if (bat == 0xef) { st->charging = 1; st->battery_pct = 100; }
        else { st->charging = 0; st->battery_pct = (uint8_t)(bat >= 5 ? 100 : bat * 20); }
    }
    return 1;
}

int usb_parse_ds4(const uint8_t *pkt, int len, pad_state *st)
{
    uint32_t btn = 0;

    if (!pkt || len < 10 || !st || pkt[0] != 0x01) return 0;
    st->lx = pkt[1];
    st->ly = pkt[2];
    st->rx = pkt[3];
    st->ry = pkt[4];

    btn |= usb_hat8_to_dpad(pkt[5] & 0x0f);
    if (pkt[5] & 0x10) btn |= PAD_SQUARE;
    if (pkt[5] & 0x20) btn |= PAD_CROSS;
    if (pkt[5] & 0x40) btn |= PAD_CIRCLE;
    if (pkt[5] & 0x80) btn |= PAD_TRIANGLE;

    if (pkt[6] & 0x01) btn |= PAD_L1;
    if (pkt[6] & 0x02) btn |= PAD_R1;
    if (pkt[6] & 0x04) btn |= PAD_L2;
    if (pkt[6] & 0x08) btn |= PAD_R2;
    if (pkt[6] & 0x10) btn |= PAD_CREATE;
    if (pkt[6] & 0x20) btn |= PAD_OPTIONS;
    if (pkt[6] & 0x40) btn |= PAD_L3;
    if (pkt[6] & 0x80) btn |= PAD_R3;

    if (pkt[7] & 0x01) btn |= PAD_PS;
    if (pkt[7] & 0x02) btn |= PAD_TOUCHPAD;

    st->l2 = pkt[8];
    st->r2 = pkt[9];
    if (st->l2 > 32) btn |= PAD_L2;
    if (st->r2 > 32) btn |= PAD_R2;
    st->buttons = btn;

    if (len >= 31) {
        int lv = pkt[30] & 0x0f;
        int chg = (pkt[30] & 0x10) ? 1 : 0;
        st->has_battery = 1;
        st->charging = (uint8_t)chg;
        st->battery_pct = (uint8_t)(lv >= 10 ? 100 : lv * 10 + 5);
    }
    if (len >= 42) {
        st->has_touch = 1;
        for (int f = 0; f < 2; f++) {
            const uint8_t *t = pkt + 35 + f * 4;
            st->touch[f].down = (t[0] & 0x80) ? 0 : 1;
            st->touch[f].x = (uint16_t)(t[1] | ((t[2] & 0x0f) << 8));
            st->touch[f].y = (uint16_t)((t[2] >> 4) | (t[3] << 4));
        }
    }
    return 1;
}

int usb_parse_switch(const uint8_t *pkt, int len, pad_state *st)
{
    uint32_t btn = 0;

    if (!pkt || len < 12 || !st) return 0;
    if (pkt[0] == 0x3f) { /* Simple HID report fallback */
        if (pkt[1] & 0x01) btn |= PAD_CROSS;    /* B */
        if (pkt[1] & 0x02) btn |= PAD_CIRCLE;   /* A */
        if (pkt[1] & 0x04) btn |= PAD_SQUARE;   /* Y */
        if (pkt[1] & 0x08) btn |= PAD_TRIANGLE; /* X */
        if (pkt[1] & 0x10) btn |= PAD_L1;
        if (pkt[1] & 0x20) btn |= PAD_R1;
        if (pkt[1] & 0x40) btn |= PAD_L2;
        if (pkt[1] & 0x80) btn |= PAD_R2;
        if (pkt[2] & 0x01) btn |= PAD_CREATE;
        if (pkt[2] & 0x02) btn |= PAD_OPTIONS;
        if (pkt[2] & 0x04) btn |= PAD_L3;
        if (pkt[2] & 0x08) btn |= PAD_R3;
        if (pkt[2] & 0x10) btn |= PAD_PS;
        if (pkt[2] & 0x20) btn |= PAD_TOUCHPAD;
        btn |= usb_hat8_to_dpad(pkt[3] & 0x0f);
        st->buttons = btn;
        st->l2 = (btn & PAD_L2) ? 255 : 0;
        st->r2 = (btn & PAD_R2) ? 255 : 0;
        st->lx = pkt[5];
        st->ly = pkt[7];
        st->rx = pkt[9];
        st->ry = pkt[11];
        return 1;
    }
    if (pkt[0] != 0x30) return 0;

    if (pkt[3] & 0x01) btn |= PAD_SQUARE;
    if (pkt[3] & 0x02) btn |= PAD_TRIANGLE;
    if (pkt[3] & 0x04) btn |= PAD_CROSS;
    if (pkt[3] & 0x08) btn |= PAD_CIRCLE;
    if (pkt[3] & 0x40) btn |= PAD_R1;
    if (pkt[3] & 0x80) btn |= PAD_R2;

    if (pkt[4] & 0x01) btn |= PAD_CREATE;
    if (pkt[4] & 0x02) btn |= PAD_OPTIONS;
    if (pkt[4] & 0x04) btn |= PAD_R3;
    if (pkt[4] & 0x08) btn |= PAD_L3;
    if (pkt[4] & 0x10) btn |= PAD_PS;
    if (pkt[4] & 0x20) btn |= PAD_TOUCHPAD;

    if (pkt[5] & 0x01) btn |= PAD_DOWN;
    if (pkt[5] & 0x02) btn |= PAD_UP;
    if (pkt[5] & 0x04) btn |= PAD_RIGHT;
    if (pkt[5] & 0x08) btn |= PAD_LEFT;
    if (pkt[5] & 0x40) btn |= PAD_L1;
    if (pkt[5] & 0x80) btn |= PAD_L2;

    st->buttons = btn;
    st->l2 = (btn & PAD_L2) ? 255 : 0;
    st->r2 = (btn & PAD_R2) ? 255 : 0;

    {
        int lx = pkt[6] | ((pkt[7] & 0x0f) << 8);
        int ly = (pkt[7] >> 4) | (pkt[8] << 4);
        int rx = pkt[9] | ((pkt[10] & 0x0f) << 8);
        int ry = (pkt[10] >> 4) | (pkt[11] << 4);
        st->lx = usb_u12_to_u8(lx, 0);
        st->ly = usb_u12_to_u8(ly, 1);
        st->rx = usb_u12_to_u8(rx, 0);
        st->ry = usb_u12_to_u8(ry, 1);
    }

    st->has_battery = 1;
    st->charging = (pkt[2] & 0x10) ? 1 : 0;
    {
        int lv = (pkt[2] >> 5) & 0x07;
        st->battery_pct = (uint8_t)(lv >= 4 ? 100 : lv * 25);
    }
    return 1;
}

/* Horipad / Pokken / PowerA / PDP Switch Wired 8-byte HID format */
int usb_parse_switch_hori(const uint8_t *pkt, int len, pad_state *st)
{
    uint32_t btn = 0;

    if (!pkt || len < 7 || !st) return 0;
    if (pkt[0] & 0x01) btn |= PAD_SQUARE;   /* Y */
    if (pkt[0] & 0x02) btn |= PAD_CROSS;    /* B */
    if (pkt[0] & 0x04) btn |= PAD_CIRCLE;   /* A */
    if (pkt[0] & 0x08) btn |= PAD_TRIANGLE; /* X */
    if (pkt[0] & 0x10) btn |= PAD_L1;
    if (pkt[0] & 0x20) btn |= PAD_R1;
    if (pkt[0] & 0x40) btn |= PAD_L2;
    if (pkt[0] & 0x80) btn |= PAD_R2;

    if (pkt[1] & 0x01) btn |= PAD_CREATE;
    if (pkt[1] & 0x02) btn |= PAD_OPTIONS;
    if (pkt[1] & 0x04) btn |= PAD_L3;
    if (pkt[1] & 0x08) btn |= PAD_R3;
    if (pkt[1] & 0x10) btn |= PAD_PS;
    if (pkt[1] & 0x20) btn |= PAD_TOUCHPAD;

    btn |= usb_hat8_to_dpad(pkt[2] & 0x0f);
    st->buttons = btn;
    st->l2 = (btn & PAD_L2) ? 255 : 0;
    st->r2 = (btn & PAD_R2) ? 255 : 0;
    st->lx = pkt[3];
    st->ly = pkt[4];
    st->rx = pkt[5];
    st->ry = pkt[6];
    return 1;
}

/* GameCube 9-byte port slice (from 37-byte report 0x21) */
int usb_parse_gamecube_port(const uint8_t *g, pad_state *st)
{
    uint32_t btn = 0;

    if (!g || !st || !(g[0] & 0x30)) return 0;
    if (g[1] & 0x01) btn |= PAD_CROSS;    /* A */
    if (g[1] & 0x02) btn |= PAD_CIRCLE;   /* B */
    if (g[1] & 0x04) btn |= PAD_SQUARE;   /* X */
    if (g[1] & 0x08) btn |= PAD_TRIANGLE; /* Y */
    if (g[1] & 0x10) btn |= PAD_LEFT;
    if (g[1] & 0x20) btn |= PAD_RIGHT;
    if (g[1] & 0x40) btn |= PAD_DOWN;
    if (g[1] & 0x80) btn |= PAD_UP;

    if (g[2] & 0x01) btn |= PAD_OPTIONS;  /* Start */
    if (g[2] & 0x02) btn |= PAD_R1;       /* Z */
    if (g[2] & 0x04) btn |= PAD_R2;       /* R click */
    if (g[2] & 0x08) btn |= PAD_L2;       /* L click */

    st->lx = usb_gc_axis(g[3], 0);
    st->ly = usb_gc_axis(g[4], 1);
    st->rx = usb_gc_axis(g[5], 0);
    st->ry = usb_gc_axis(g[6], 1);
    st->l2 = g[7];
    st->r2 = g[8];
    if (st->l2 > 40) btn |= PAD_L2;
    if (st->r2 > 40) btn |= PAD_R2;
    st->buttons = btn;
    return 1;
}

/* Google Stadia USB 10-byte Report 0x03 */
int usb_parse_stadia(const uint8_t *pkt, int len, pad_state *st)
{
    uint32_t btn = 0;

    if (!pkt || len < 10 || !st || pkt[0] != 0x03) return 0;
    btn |= usb_hat8_to_dpad(pkt[1] & 0x0f);
    if (pkt[2] & 0x01) btn |= PAD_TOUCHPAD; /* Capture */
    if (pkt[2] & 0x02) btn |= PAD_CREATE;   /* Assistant */
    if (pkt[2] & 0x04) btn |= PAD_R2;
    if (pkt[2] & 0x08) btn |= PAD_L2;
    if (pkt[2] & 0x10) btn |= PAD_PS;       /* Stadia */
    if (pkt[2] & 0x20) btn |= PAD_OPTIONS;  /* Menu */
    if (pkt[2] & 0x40) btn |= PAD_CREATE;   /* Options/View */
    if (pkt[2] & 0x80) btn |= PAD_R3;

    if (pkt[3] & 0x01) btn |= PAD_L3;
    if (pkt[3] & 0x02) btn |= PAD_R1;
    if (pkt[3] & 0x04) btn |= PAD_L1;
    if (pkt[3] & 0x08) btn |= PAD_TRIANGLE; /* Y */
    if (pkt[3] & 0x10) btn |= PAD_SQUARE;   /* X */
    if (pkt[3] & 0x20) btn |= PAD_CIRCLE;   /* B */
    if (pkt[3] & 0x40) btn |= PAD_CROSS;    /* A */

    st->lx = pkt[4];
    st->ly = pkt[5];
    st->rx = pkt[6];
    st->ry = pkt[7];
    st->l2 = pkt[8];
    st->r2 = pkt[9];
    if (st->l2 > 32) btn |= PAD_L2;
    if (st->r2 > 32) btn |= PAD_R2;
    st->buttons = btn;
    return 1;
}

/* Valve Steam Controller 64-byte input report (Wired & 2.4 GHz Dongle) */
int usb_parse_steam(const uint8_t *pkt, int len, pad_state *st)
{
    uint32_t btn = 0;

    if (!pkt || len < 24 || !st || pkt[0] != 0x01 || pkt[2] != 0x01) return 0;
    if (pkt[8] & 0x01) btn |= PAD_R2;
    if (pkt[8] & 0x02) btn |= PAD_L2;
    if (pkt[8] & 0x04) btn |= PAD_R1;
    if (pkt[8] & 0x08) btn |= PAD_L1;
    if (pkt[8] & 0x10) btn |= PAD_TRIANGLE;
    if (pkt[8] & 0x20) btn |= PAD_CIRCLE;
    if (pkt[8] & 0x40) btn |= PAD_SQUARE;
    if (pkt[8] & 0x80) btn |= PAD_CROSS;

    if (pkt[9] & 0x01) btn |= PAD_UP;
    if (pkt[9] & 0x02) btn |= PAD_RIGHT;
    if (pkt[9] & 0x04) btn |= PAD_LEFT;
    if (pkt[9] & 0x08) btn |= PAD_DOWN;
    if (pkt[9] & 0x10) btn |= PAD_CREATE;
    if (pkt[9] & 0x20) btn |= PAD_PS;
    if (pkt[9] & 0x40) btn |= PAD_OPTIONS;
    if (pkt[9] & 0x80) btn |= PAD_L3;

    if (pkt[10] & 0x01) btn |= PAD_R3;
    if (pkt[10] & 0x04) btn |= PAD_R3;
    if (pkt[10] & 0x40) btn |= PAD_L3;

    st->l2 = pkt[11];
    st->r2 = pkt[12];
    if (st->l2 > 32) btn |= PAD_L2;
    if (st->r2 > 32) btn |= PAD_R2;

    st->buttons = btn;
    st->lx = usb_s16_to_u8(usb_le16s(pkt + 16), 0);
    st->ly = usb_s16_to_u8(usb_le16s(pkt + 18), 1);
    st->rx = usb_s16_to_u8(usb_le16s(pkt + 20), 0);
    st->ry = usb_s16_to_u8(usb_le16s(pkt + 22), 1);
    return 1;
}

/* Build rumble output packet for any supported USB protocol */
int usb_build_rumble(int proto, uint8_t *seq, int strong, int weak, uint8_t *out, int out_max)
{
    if (!out || out_max < 32) return 0;
    if (strong < 0) strong = 0;
    if (strong > 255) strong = 255;
    if (weak < 0) weak = 0;
    if (weak > 255) weak = 255;
    switch (proto) {
    case USB_PROTO_GIP:
        memset(out, 0, 13);
        out[0]  = 0x09;
        out[1]  = 0x00;
        out[2]  = seq ? (*seq)++ : 0;
        out[3]  = 0x09;
        out[4]  = 0x00;
        out[5]  = 0x0f;
        out[8]  = (uint8_t)((strong * 100) / 255);
        out[9]  = (uint8_t)((weak * 100) / 255);
        out[10] = 0xff;
        out[11] = 0x00;
        out[12] = 0xeb;
        return 13;
    case USB_PROTO_XINPUT:
        memset(out, 0, 8);
        out[0] = 0x00;
        out[1] = 0x08;
        out[3] = (uint8_t)strong;
        out[4] = (uint8_t)weak;
        return 8;
    case USB_PROTO_X360W:
        memset(out, 0, 12);
        out[0] = 0x00;
        out[1] = 0x01;
        out[2] = 0x0f;
        out[3] = 0xc0;
        out[5] = (uint8_t)strong;
        out[6] = (uint8_t)weak;
        return 12;
    case USB_PROTO_XBOX_OG:
        memset(out, 0, 6);
        out[1] = 0x06;
        out[3] = (uint8_t)strong;
        out[5] = (uint8_t)weak;
        return 6;
    case USB_PROTO_DS4:
        memset(out, 0, 32);
        out[0] = 0x05;
        out[1] = 0xff;
        out[4] = (uint8_t)weak;
        out[5] = (uint8_t)strong;
        out[6] = 0x00;
        out[7] = 0x18;
        out[8] = 0x50;
        return 32;
    case USB_PROTO_SWITCH:
        memset(out, 0, 10);
        out[0] = 0x10;
        out[1] = seq ? ((*seq)++ & 0x0f) : 0;
        if (strong > 0) { out[2] = 0x00; out[3] = 0x01; out[4] = 0x40; out[5] = (uint8_t)(0x40 + (strong >> 3)); }
        else { out[2] = 0x00; out[3] = 0x01; out[4] = 0x40; out[5] = 0x40; }
        if (weak > 0) { out[6] = 0x74; out[7] = (uint8_t)(0x04 + (weak >> 2)); out[8] = 0x40; out[9] = 0x40; }
        else { out[6] = 0x00; out[7] = 0x01; out[8] = 0x40; out[9] = 0x40; }
        return 10;
    case USB_PROTO_STADIA:
        memset(out, 0, 5);
        out[0] = 0x05;
        out[1] = (uint8_t)strong;
        out[2] = (uint8_t)strong;
        out[3] = (uint8_t)weak;
        out[4] = (uint8_t)weak;
        return 5;
    default:
        return 0;
    }
}

/* ---- Extra Built-In Generic HID Mappings (50+ Worldwide BT/USB/2.4G Pads) -- */

static void usb_apply_map_str(generic_ctx *g, const char *src)
{
    char buf[512], *line, *next;

    if (!g || !src || !*src) return;
    snprintf(buf, sizeof buf, "%s", src);
    for (line = buf; line && *line; line = next) {
        next = strchr(line, '\n');
        if (next) *next++ = '\0';
        map_line(g, line);
    }
}

static void usb_apply_extra_map(generic_ctx *g, uint16_t vid, uint16_t pid)
{
    /* Standard Android/XBox-order generic HID (A=1, B=2, X=4, Y=5, L1=7, R1=8, View=11, Menu=12) */
    static const char MAP_ANDROID[] =
        "button1=cross\nbutton2=circle\nbutton4=square\nbutton5=triangle\n"
        "button7=l1\nbutton8=r1\nbutton9=l2\nbutton10=r2\n"
        "button11=create\nbutton12=options\nbutton13=ps\nbutton14=l3\nbutton15=r3\n";
    /* Classic DInput / PS-order (Logitech F310/F510/F710/Dual Action, DragonRise, Twin USB PS2, ShanWan) */
    static const char MAP_DINPUT[] =
        "button1=square\nbutton2=cross\nbutton3=circle\nbutton4=triangle\n"
        "button5=l1\nbutton6=r1\nbutton7=l2\nbutton8=r2\n"
        "button9=create\nbutton10=options\nbutton11=l3\nbutton12=r3\nbutton13=ps\n";
    /* DragonRise / Generic Chinese PS-clone USB (Triangle=1, Circle=2, Cross=3, Square=4) */
    static const char MAP_PS_CLONE[] =
        "button1=triangle\nbutton2=circle\nbutton3=cross\nbutton4=square\n"
        "button5=l1\nbutton6=r1\nbutton7=l2\nbutton8=r2\n"
        "button9=create\nbutton10=options\nbutton11=l3\nbutton12=r3\nbutton13=ps\n";
    /* Google Stadia BLE */
    static const char MAP_STADIA[] =
        "button1=cross\nbutton2=circle\nbutton4=square\nbutton5=triangle\n"
        "button7=l1\nbutton8=r1\nbutton11=create\nbutton12=options\n"
        "button13=ps\nbutton14=l3\nbutton15=r3\nbutton19=touchpad\n";
    /* Amazon Luna USB / BLE */
    static const char MAP_LUNA[] =
        "button1=cross\nbutton2=circle\nbutton4=square\nbutton5=triangle\n"
        "button7=l1\nbutton8=r1\nbutton12=options\nbutton13=ps\n"
        "button14=l3\nbutton15=r3\nbutton16=create\n";

    if (vid == 0x18d1 && pid == 0x9400) { usb_apply_map_str(g, MAP_STADIA); return; }
    if ((vid == 0x0171 || vid == 0x1949) && pid == 0x0419) { usb_apply_map_str(g, MAP_LUNA); return; }

    /* Logitech Dual Action / RumblePad 2 / F310 / F510 / F710 DInput */
    if (vid == 0x046d && (pid == 0xc216 || pid == 0xc218 || pid == 0xc219 || pid == 0xc21a)) {
        usb_apply_map_str(g, MAP_DINPUT);
        return;
    }

    /* DragonRise / Twin USB PS1/PS2 / GreenAsia / Generic PS-layout clones */
    if ((vid == 0x0079 && (pid == 0x0006 || pid == 0x0011 || pid == 0x1804 || pid == 0x1844)) ||
        (vid == 0x0810 && (pid == 0x0001 || pid == 0x0003 || pid == 0xe501)) ||
        (vid == 0x0e8f && (pid == 0x0003 || pid == 0x0008 || pid == 0x3013))) {
        usb_apply_map_str(g, MAP_PS_CLONE);
        return;
    }

    /* 8BitDo (SN30/Pro+/Pro 2/Ultimate/M30/Lite/Zero 2/Arcade Stick in DInput/Android BT/USB) */
    if (vid == 0x2dc8) { usb_apply_map_str(g, MAP_ANDROID); return; }

    /* GameSir (Nova/Cyclone/T4/X2/X3/G8/G4/Kaleid/Tarantula) */
    if (vid == 0x3537) { usb_apply_map_str(g, MAP_ANDROID); return; }

    /* Flydigi / EasySMX / ShanWan / Machenike / BigBig Won / Beitong / Backbone / Razer Kishi / OUYA */
    if (vid == 0x04b4 || vid == 0x2563 || vid == 0x20bc || vid == 0x358a ||
        vid == 0x2836 || (vid == 0x1532 && (pid == 0x0705 || pid == 0x0707 || pid == 0x0708 || pid == 0x070f)) ||
        (vid == 0x1038 && (pid == 0x1430 || pid == 0x1431 || pid == 0x1420))) {
        usb_apply_map_str(g, MAP_ANDROID);
        return;
    }
}

/* ---- USBFS Low-Level Helpers ----------------------------------------------- */

static int usb_xfer_start(usb_dev_t *d, uint8_t ep_idx, int len)
{
    uint8_t ix = ep_idx;
    if (d->fd < 0 || ep_idx >= d->n_ep) return 0;
    d->buf_lens[ep_idx] = (uint32_t)len;
    d->eps[ep_idx].nFrames = 1;
    d->eps[ep_idx].aFrames = 0;
    d->eps[ep_idx].status = 0;
    return got_ioctl(d->fd, USB_IOCTL_FS_START, &ix) == 0;
}

static int usb_send_out(usb_dev_t *d, usb_sub_t *s, const uint8_t *data, int len)
{
    if (!d || !s || s->out_idx == 0xff || s->out_busy || len <= 0 || len > USB_BUF_SIZE)
        return 0;
    got_memcpy(d->bufs[s->out_idx], data, (size_t)len);
    if (usb_xfer_start(d, s->out_idx, len)) {
        s->out_busy = 1;
        return 1;
    }
    return 0;
}

static int usb_ctl_req(int fd, uint8_t rt, uint8_t breq, uint16_t wval, uint16_t widx, void *data, uint16_t wlen)
{
    usb_ctl_req_t req;
    memset(&req, 0, sizeof req);
    req.ucr_data      = data;
    req.bmRequestType = rt;
    req.bRequest      = breq;
    req.wValue        = wval;
    req.wIndex        = widx;
    req.wLength       = wlen;
    if (got_ioctl(fd, USB_IOCTL_DO_REQUEST, &req) != 0)
        return -1;
    return (int)req.ucr_actlen;
}

static int usb_ds3_send_output(usb_dev_t *d, int slot, int strong, int weak)
{
    uint8_t b[48];
    static const uint8_t led_cfg[5] = { 0xff, 0x27, 0x10, 0x00, 0x32 };
    int i;

    memset(b, 0, sizeof b);
    b[1] = weak > 0 ? 0xfe : 0x00;
    b[2] = weak > 0 ? 0x01 : 0x00;
    b[3] = strong > 0 ? 0xfe : 0x00;
    b[4] = (uint8_t)(strong > 255 ? 255 : strong < 0 ? 0 : strong);
    b[9] = (uint8_t)(2u << (slot & 3));
    for (i = 0; i < 4; i++) got_memcpy(b + 10 + i * 5, led_cfg, 5);
    return usb_ctl_req(d->fd, 0x21, 0x09, 0x0201, d->iface, b, sizeof b) >= 0;
}

static int usb_slot_is_bt_used(int slot)
{
    uint8_t *h = fx6_g_host;
    if (!h || slot < 0 || slot >= PREC_SLOTS) return 0;
    return *(int *)link_at(h, slot) != 0;
}

static int usb_alloc_slot(int dev_idx, int sub_idx)
{
    int s;
    for (s = 0; s < PREC_SLOTS; s++) {
        if (g_usb_slot_dev[s] == 0 && !usb_slot_is_bt_used(s)) {
            g_usb_slot_dev[s] = (uint8_t)(dev_idx + 1);
            g_usb_slot_sub[s] = (uint8_t)sub_idx;
            return s;
        }
    }
    return -1;
}

static void usb_free_slot(int slot)
{
    if (slot >= 0 && slot < PREC_SLOTS) {
        g_usb_slot_dev[slot] = 0;
        g_usb_slot_sub[slot] = 0;
        fx_vpad_remove(slot);
    }
}

static void usb_sub_register_vpad(usb_dev_t *d, int dev_idx, int sub_idx)
{
    usb_sub_t *s = &d->sub[sub_idx];
    usb_pad_info_t info;
    int slot;

    if (s->active && s->slot >= 0) return;
    slot = usb_alloc_slot(dev_idx, sub_idx);
    if (slot < 0) {
        log_line("usb-pad: no free slot for /dev/ugen%u.%u (%04x:%04x)", d->bus, d->addr, d->vid, d->pid);
        return;
    }
    memset(&info, 0, sizeof info);
    info.vid  = d->vid;
    info.pid  = d->pid;
    info.name = usb_proto_name(d->proto, d->vid, d->pid);
    info.addr[0] = (uint8_t)sub_idx;
    info.addr[1] = d->addr;
    info.addr[2] = d->bus;
    info.addr[3] = 0x55;
    info.addr[4] = 0x53;
    info.addr[5] = 0x42;

    memset(&s->st, 0, sizeof s->st);
    s->st.lx = s->st.ly = s->st.rx = s->st.ry = 128;
    if (fx6_vpad_add(slot, &info)) {
        s->slot = (int8_t)slot;
        s->active = 1;
        log_line("usb-pad: connected %s (%04x:%04x) on /dev/ugen%u.%u -> slot %d",
                 info.name, d->vid, d->pid, d->bus, d->addr, slot + 1);
        fx6_notify("AnyPad: %s (USB)", info.name);
        if (d->proto == USB_PROTO_DS3) usb_ds3_send_output(d, slot, 0, 0);
    } else {
        g_usb_slot_dev[slot] = 0;
        g_usb_slot_sub[slot] = 0;
        log_line("usb-pad: vpad_add failed for slot %d (%04x:%04x)", slot + 1, d->vid, d->pid);
    }
}

static void usb_dev_close(int dev_idx)
{
    usb_dev_t *d = &g_usb_dev[dev_idx];
    int i;
    uint8_t dummy = 0;

    if (!d->used) return;
    for (i = 0; i < d->n_sub; i++) {
        if (d->sub[i].active && d->sub[i].slot >= 0) {
            int slot = d->sub[i].slot;
            d->sub[i].active = 0;
            d->sub[i].slot = -1;
            usb_free_slot(slot);
            log_line("usb-pad: disconnected /dev/ugen%u.%u (%04x:%04x) slot %d",
                     d->bus, d->addr, d->vid, d->pid, slot + 1);
        }
    }
    if (d->fd >= 0) {
        for (i = 0; i < d->n_ep; i++) {
            uint8_t ix = (uint8_t)i;
            got_ioctl(d->fd, USB_IOCTL_FS_STOP, &ix);
        }
        got_ioctl(d->fd, USB_IOCTL_FS_UNINIT, &dummy);
        got_close(d->fd);
    }
    memset(d, 0, sizeof *d);
    d->fd = -1;
}

static void usb_sub_init_kick(usb_dev_t *d, int sub_idx, long now)
{
    usb_sub_t *s = &d->sub[sub_idx];
    uint8_t pkt[20];

    if (s->out_idx == 0xff || s->out_busy) return;
    if (d->proto == USB_PROTO_GIP) {
        if (s->init_step == 0) {
            pkt[0] = 0x05; pkt[1] = 0x20; pkt[2] = s->seq++; pkt[3] = 0x01; pkt[4] = 0x00;
            if (usb_send_out(d, s, pkt, 5)) { s->init_step = 1; s->t_init = now; }
        } else if (s->init_step == 1 && now - s->t_init >= 80000L) {
            if (d->vid == 0x0e6f) { /* PDP licensed Xbox One/Series vendor wakeup */
                static const uint8_t pdp[15] = {
                    0x05, 0x20, 0x00, 0x0f, 0x06, 0x00, 0x00, 0x00,
                    0x00, 0x00, 0x00, 0x55, 0x53, 0x00, 0x00
                };
                got_memcpy(pkt, pdp, sizeof pdp);
                pkt[2] = s->seq++;
                if (usb_send_out(d, s, pkt, (int)sizeof pdp)) { s->init_step = 2; s->t_init = now; }
            } else {
                pkt[0] = 0x06; pkt[1] = 0x20; pkt[2] = s->seq++; pkt[3] = 0x02; pkt[4] = 0x01; pkt[5] = 0x00;
                if (usb_send_out(d, s, pkt, 6)) { s->init_step = 2; s->t_init = now; }
            }
        }
    } else if (d->proto == USB_PROTO_XINPUT) {
        if (s->init_step == 0 && s->slot >= 0) {
            pkt[0] = 0x01; pkt[1] = 0x03; pkt[2] = (uint8_t)(0x06 + (s->slot & 3));
            if (usb_send_out(d, s, pkt, 3)) { s->init_step = 2; s->t_init = now; }
        }
    } else if (d->proto == USB_PROTO_X360W) {
        if (s->init_step == 0) {
            memset(pkt, 0, 12);
            pkt[0] = 0x08; pkt[2] = 0x0f; pkt[3] = 0xc0;
            if (usb_send_out(d, s, pkt, 12)) { s->init_step = 2; s->t_init = now; }
        }
    } else if (d->proto == USB_PROTO_SWITCH) {
        if (s->init_step == 0) {
            pkt[0] = 0x80; pkt[1] = 0x02; /* USB handshake */
            if (usb_send_out(d, s, pkt, 2)) { s->init_step = 1; s->t_init = now; }
        } else if (s->init_step == 1 && now - s->t_init >= 50000L) {
            pkt[0] = 0x80; pkt[1] = 0x04; /* Disable USB timeout */
            if (usb_send_out(d, s, pkt, 2)) { s->init_step = 2; s->t_init = now; }
        } else if (s->init_step == 2 && now - s->t_init >= 50000L) {
            /* Subcommand 0x03: set standard full input report mode 0x30 */
            memset(pkt, 0, 12);
            pkt[0] = 0x01; pkt[1] = s->seq++ & 0x0f;
            pkt[10] = 0x03; pkt[11] = 0x30;
            if (usb_send_out(d, s, pkt, 12)) { s->init_step = 3; s->t_init = now; }
        } else if (s->init_step == 3 && now - s->t_init >= 50000L && s->slot >= 0) {
            /* Subcommand 0x30: set Player LED */
            memset(pkt, 0, 12);
            pkt[0] = 0x01; pkt[1] = s->seq++ & 0x0f;
            pkt[10] = 0x30; pkt[11] = (uint8_t)(1u << (s->slot & 3));
            if (usb_send_out(d, s, pkt, 12)) { s->init_step = 4; s->t_init = now; }
        }
    } else if (d->proto == USB_PROTO_GAMECUBE) {
        if (sub_idx == 0 && s->init_step == 0) {
            pkt[0] = 0x13; /* GameCube USB adapter polling enable */
            if (usb_send_out(d, s, pkt, 1)) { s->init_step = 4; s->t_init = now; }
        }
    }
}

/* Fallback standard 8-byte generic USB HID gamepad descriptor for cheap pads that reject GET_DESCRIPTOR */
static const uint8_t USB_FALLBACK_HID_RDESC[] = {
    0x05, 0x01, 0x09, 0x05, 0xA1, 0x01,
    0x09, 0x30, 0x09, 0x31, 0x09, 0x32, 0x09, 0x35,
    0x15, 0x00, 0x26, 0xFF, 0x00, 0x75, 0x08, 0x95, 0x04, 0x81, 0x02,
    0x09, 0x39, 0x15, 0x00, 0x25, 0x07, 0x75, 0x04, 0x95, 0x01, 0x81, 0x42,
    0x05, 0x09, 0x19, 0x01, 0x29, 0x0C, 0x15, 0x00, 0x25, 0x01,
    0x75, 0x01, 0x95, 0x0C, 0x81, 0x02,
    0xC0
};

static int usb_dev_open(int dev_idx, int fd, int bus, int addr,
                        const usb_dev_desc_t *dd, const usb_match_t *m)
{
    usb_dev_t *d = &g_usb_dev[dev_idx];
    usb_fs_init_t init;
    int i, ep = 0, n_hw_sub;
    uint8_t rdesc[512];
    int rlen = 0;

    if (m->proto == USB_PROTO_DS3) {
        /* Mandatory PS3 DualShock 3 / Sixaxis operational unlock */
        uint8_t unlock[4] = { 0x42, 0x0c, 0x00, 0x00 };
        (void)usb_ctl_req(fd, 0x21, 0x09, 0x03f4, m->iface, unlock, sizeof unlock);
    } else if (m->proto == USB_PROTO_HID) {
        /* SET_IDLE(0) so HID gamepads stream continuously */
        (void)usb_ctl_req(fd, 0x21, 0x0a, 0x0000, m->iface, 0, 0);
        rlen = usb_ctl_req(fd, 0x81, 0x06, 0x2200, m->iface, rdesc, sizeof rdesc);
        if (rlen < 6)
            rlen = usb_ctl_req(fd, 0x80, 0x06, 0x2200, m->iface, rdesc, sizeof rdesc);
        if (rlen >= 6) {
            if (!usb_rdesc_is_gamepad(rdesc, rlen))
                return 0;
        } else if (usb_is_cheap_hid_vid(dd->idVendor)) {
            got_memcpy(rdesc, USB_FALLBACK_HID_RDESC, sizeof USB_FALLBACK_HID_RDESC);
            rlen = (int)sizeof USB_FALLBACK_HID_RDESC;
        } else {
            return 0;
        }
    }

    memset(d, 0, sizeof *d);
    d->used  = 1;
    d->bus   = (uint8_t)bus;
    d->addr  = (uint8_t)addr;
    d->proto = (uint8_t)m->proto;
    d->iface = m->iface;
    d->vid   = dd->idVendor;
    d->pid   = dd->idProduct;
    d->fd    = fd;
    d->n_sub = m->n_sub;
    n_hw_sub = (m->proto == USB_PROTO_GAMECUBE) ? 1 : m->n_sub;

    for (i = 0; i < d->n_sub; i++) {
        d->sub[i].slot    = -1;
        d->sub[i].in_idx  = 0xff;
        d->sub[i].out_idx = 0xff;
    }

    for (i = 0; i < n_hw_sub && ep < USB_EP_MAX; i++) {
        d->sub[i].in_idx = (uint8_t)ep;
        d->buf_ptrs[ep] = d->bufs[ep];
        d->buf_lens[ep] = m->sub_mps_in[i];
        d->eps[ep].ppBuffer = &d->buf_ptrs[ep];
        d->eps[ep].pLength  = &d->buf_lens[ep];
        d->eps[ep].nFrames  = 1;
        d->eps[ep].flags    = USB_FS_FLAG_SHORT_OK;
        d->eps[ep].timeout  = 0;
        ep++;

        if (m->sub_out[i] && ep < USB_EP_MAX) {
            d->sub[i].out_idx = (uint8_t)ep;
            d->buf_ptrs[ep] = d->bufs[ep];
            d->buf_lens[ep] = m->sub_mps_out[i];
            d->eps[ep].ppBuffer = &d->buf_ptrs[ep];
            d->eps[ep].pLength  = &d->buf_lens[ep];
            d->eps[ep].nFrames  = 1;
            d->eps[ep].flags    = USB_FS_FLAG_CLEAR_STALL;
            d->eps[ep].timeout  = 500;
            ep++;
        }
    }
    d->n_ep = ep;

    memset(&init, 0, sizeof init);
    init.pEndpoints = d->eps;
    init.ep_index_max = (uint8_t)ep;
    if (got_ioctl(fd, USB_IOCTL_FS_INIT, &init) != 0) {
        d->used = 0;
        d->fd = -1;
        return 0;
    }

    for (i = 0; i < n_hw_sub; i++) {
        usb_fs_open_t op;
        memset(&op, 0, sizeof op);
        op.max_bufsize = USB_BUF_SIZE;
        op.max_frames  = 1;
        op.ep_index    = d->sub[i].in_idx;
        op.ep_no       = m->sub_in[i];
        if (got_ioctl(fd, USB_IOCTL_FS_OPEN, &op) != 0) {
            usb_dev_close(dev_idx);
            return 0;
        }
        if (d->sub[i].out_idx != 0xff) {
            memset(&op, 0, sizeof op);
            op.max_bufsize = USB_BUF_SIZE;
            op.max_frames  = 1;
            op.ep_index    = d->sub[i].out_idx;
            op.ep_no       = m->sub_out[i];
            if (got_ioctl(fd, USB_IOCTL_FS_OPEN, &op) != 0) {
                d->sub[i].out_idx = 0xff;
            }
        }
    }

    if (m->proto == USB_PROTO_HID) {
        if (!fx_generic_setup(d->sub[0].hid_ctx, rdesc, rlen, dd->idVendor, dd->idProduct, "/data/anypad/maps")) {
            usb_dev_close(dev_idx);
            return 0;
        }
    }

    if (m->proto != USB_PROTO_X360W && m->proto != USB_PROTO_GAMECUBE) {
        usb_sub_register_vpad(d, dev_idx, 0);
    } else if (m->proto == USB_PROTO_X360W) {
        log_line("usb-pad: Xbox 360 2.4G receiver on /dev/ugen%d.%d (%04x:%04x, %d ch)",
                 bus, addr, dd->idVendor, dd->idProduct, m->n_sub);
    } else {
        log_line("usb-pad: GameCube 4-port USB adapter on /dev/ugen%d.%d (%04x:%04x)",
                 bus, addr, dd->idVendor, dd->idProduct);
    }

    for (i = 0; i < n_hw_sub; i++) {
        if (usb_xfer_start(d, d->sub[i].in_idx, USB_BUF_SIZE))
            d->sub[i].in_armed = 1;
        usb_sub_init_kick(d, i, now_us());
    }
    return 1;
}

static int usb_is_already_open(int bus, int addr)
{
    int i;
    if (bus == 0 && addr == 2) return 1;
    if (g_usb_bt_ext && g_usb_bt_bus == bus && g_usb_bt_addr == addr) return 1;
    for (i = 0; i < USB_MAX_DEVS; i++)
        if (g_usb_dev[i].used && g_usb_dev[i].bus == bus && g_usb_dev[i].addr == addr)
            return 1;
    return 0;
}

static int usb_free_dev_slot(void)
{
    int i;
    for (i = 0; i < USB_MAX_DEVS; i++)
        if (!g_usb_dev[i].used) return i;
    return -1;
}

static void usb_scan_step(long now)
{
    int probes = 0;

    if (!g_usb_scan_active) {
        if (now - g_usb_scan_next < 0) return;
        if (usb_free_dev_slot() < 0) {
            g_usb_scan_next = now + USB_SCAN_US;
            return;
        }
        g_usb_scan_active = 1;
        g_usb_scan_bus = 0;
        g_usb_scan_addr = 1;
    }

    while (probes < 4 && g_usb_scan_active) {
        int bus = g_usb_scan_bus, addr = g_usb_scan_addr;
        int dev_idx = usb_free_dev_slot();

        if (++g_usb_scan_addr >= USB_ADDR_MAX) {
            g_usb_scan_addr = 1;
            if (++g_usb_scan_bus >= USB_BUS_MAX) {
                g_usb_scan_active = 0;
                g_usb_scan_next = now + USB_SCAN_US;
            }
        }
        if (dev_idx < 0) {
            g_usb_scan_active = 0;
            g_usb_scan_next = now + USB_SCAN_US;
            break;
        }
        if (usb_is_already_open(bus, addr)) continue;
        probes++;

        char path[24];
        int fd;
        usb_dev_desc_t dd;
        uint8_t cfg[1024];
        usb_gen_desc_t gd;
        usb_match_t m;

        snprintf(path, sizeof path, "/dev/ugen%d.%d", bus, addr);
        fd = got_open(path, 2);
        if (fd < 0) continue;

        memset(&dd, 0, sizeof dd);
        if (got_ioctl(fd, USB_IOCTL_GET_DEV_DESC, &dd) != 0) {
            got_close(fd);
            continue;
        }
        memset(&gd, 0, sizeof gd);
        gd.ugd_data = cfg;
        gd.ugd_maxlen = sizeof cfg;
        gd.ugd_config_index = 0xff;
        if (got_ioctl(fd, USB_IOCTL_GET_FULL_DESC, &gd) != 0 || gd.ugd_actlen < 9) {
            got_close(fd);
            continue;
        }
        if (!usb_match_device(&dd, cfg, (int)gd.ugd_actlen, &m)) {
            got_close(fd);
            continue;
        }
        if (!usb_dev_open(dev_idx, fd, bus, addr, &dd, &m)) {
            got_close(fd);
            continue;
        }
        break;
    }
}

static void usb_handle_in(usb_dev_t *d, int dev_idx, int sub_idx, const uint8_t *pkt, int len)
{
    usb_sub_t *s = &d->sub[sub_idx];
    int updated = 0;

    switch (d->proto) {
    case USB_PROTO_GIP: {
        uint8_t ack[13];
        if (len >= 4 && pkt[0] == 0x02) {
            s->init_step = 0;
            usb_sub_init_kick(d, sub_idx, now_us());
        }
        if (usb_gip_build_ack(pkt, len, ack) > 0)
            usb_send_out(d, s, ack, 13);
        updated = usb_parse_gip(pkt, len, &s->guide_down, &s->st);
        break;
    }
    case USB_PROTO_XINPUT:
        updated = usb_parse_xinput(pkt, len, &s->st);
        break;
    case USB_PROTO_X360W:
        if (len >= 2 && pkt[0] == 0x08) {
            if (pkt[1] & 0x80) {
                if (!s->active) {
                    uint8_t led[12];
                    usb_sub_register_vpad(d, dev_idx, sub_idx);
                    if (s->active && s->slot >= 0) {
                        memset(led, 0, sizeof led);
                        led[2] = 0x08;
                        led[3] = (uint8_t)(0x46 + (s->slot & 3));
                        usb_send_out(d, s, led, 12);
                    }
                }
            } else if (s->active && s->slot >= 0) {
                int slot = s->slot;
                s->active = 0;
                s->slot = -1;
                usb_free_slot(slot);
                log_line("usb-pad: Xbox 360 2.4G ch%d powered off (slot %d)", sub_idx, slot + 1);
            }
        } else if (len >= 24 && pkt[0] == 0x00 && (pkt[1] & 0x01)) {
            if (!s->active) usb_sub_register_vpad(d, dev_idx, sub_idx);
            updated = usb_parse_xinput(pkt + 4, len - 4, &s->st);
        }
        break;
    case USB_PROTO_XBOX_OG:
        updated = usb_parse_xbox_og(pkt, len, &s->st);
        break;
    case USB_PROTO_DS3:
        updated = usb_parse_ds3(pkt, len, &s->st);
        break;
    case USB_PROTO_DS4:
        updated = usb_parse_ds4(pkt, len, &s->st);
        break;
    case USB_PROTO_SWITCH:
        updated = usb_parse_switch(pkt, len, &s->st);
        break;
    case USB_PROTO_SWITCH_HORI:
        updated = usb_parse_switch_hori(pkt, len, &s->st);
        break;
    case USB_PROTO_GAMECUBE:
        if (len >= 37 && pkt[0] == 0x21) {
            for (int p = 0; p < 4; p++) {
                const uint8_t *g = pkt + 1 + p * 9;
                usb_sub_t *ps = &d->sub[p];
                if (g[0] & 0x30) {
                    if (!ps->active) usb_sub_register_vpad(d, dev_idx, p);
                    if (ps->active && ps->slot >= 0 && usb_parse_gamecube_port(g, &ps->st))
                        fx_on_state(0, ps->slot, &ps->st);
                } else if (ps->active && ps->slot >= 0) {
                    int slot = ps->slot;
                    ps->active = 0;
                    ps->slot = -1;
                    usb_free_slot(slot);
                    log_line("usb-pad: GameCube port %d unplugged (slot %d)", p + 1, slot + 1);
                }
            }
        }
        return;
    case USB_PROTO_STADIA:
        updated = usb_parse_stadia(pkt, len, &s->st);
        break;
    case USB_PROTO_STEAM:
        updated = usb_parse_steam(pkt, len, &s->st);
        break;
    case USB_PROTO_HID:
        updated = (fx_generic_parse(s->hid_ctx, pkt, len, &s->st) == PARSE_OK);
        break;
    }

    if (updated && s->active && s->slot >= 0) {
        fx_on_state(0, s->slot, &s->st);
    }
}

void usb_poll(long now, int allow_scan)
{
    int i, k;

    for (i = 0; i < USB_MAX_DEVS; i++) {
        usb_dev_t *d = &g_usb_dev[i];
        int dead = 0, n_hw_sub;

        if (!d->used || d->fd < 0) continue;
        n_hw_sub = (d->proto == USB_PROTO_GAMECUBE) ? 1 : d->n_sub;

        for (int iter = 0; iter < 16; iter++) {
            uint8_t ep = 0;
            int r = got_ioctl(d->fd, USB_IOCTL_FS_COMPLETE, &ep);
            if (r != 0) {
                int e = *got___error();
                if (e == 6 || e == 19 || e == 5 || e == 9) dead = 1;
                break;
            }
            if (ep >= d->n_ep) continue;

            for (k = 0; k < n_hw_sub; k++) {
                usb_sub_t *s = &d->sub[k];
                if (s->in_idx == ep) {
                    s->in_armed = 0;
                    if (d->eps[ep].status == 0) {
                        int n = (int)d->buf_lens[ep];
                        s->err_cnt = 0;
                        if (n > 0 && n <= USB_BUF_SIZE)
                            usb_handle_in(d, i, k, d->bufs[ep], n);
                    } else {
                        if (++s->err_cnt > 12) dead = 1;
                    }
                    if (!dead) {
                        if (usb_xfer_start(d, ep, USB_BUF_SIZE)) s->in_armed = 1;
                        else {
                            int e = *got___error();
                            if (e == 6 || e == 19 || e == 5 || e == 9) dead = 1;
                        }
                    }
                    break;
                } else if (s->out_idx == ep) {
                    s->out_busy = 0;
                    break;
                }
            }
            if (dead) break;
        }

        if (dead) {
            usb_dev_close(i);
            continue;
        }

        for (k = 0; k < n_hw_sub; k++) {
            usb_sub_t *s = &d->sub[k];
            if (!s->in_armed && s->in_idx != 0xff) {
                if (usb_xfer_start(d, s->in_idx, USB_BUF_SIZE)) s->in_armed = 1;
            }
            if (s->init_step < 4) usb_sub_init_kick(d, k, now);
        }
    }

    if (allow_scan) usb_scan_step(now);
}

void usb_close_all(void)
{
    int i;
    for (i = 0; i < USB_MAX_DEVS; i++) usb_dev_close(i);
}

int usb_active_count(void)
{
    int i, n = 0;
    for (i = 0; i < USB_MAX_DEVS; i++)
        if (g_usb_dev[i].used) n++;
    return n;
}

int usb_set_rumble(int slot, int strong, int weak)
{
    uint8_t dev1, sub_idx;
    usb_dev_t *d;
    usb_sub_t *s;
    uint8_t pkt[32];
    int len;

    if (slot < 0 || slot >= PREC_SLOTS) return 0;
    dev1 = g_usb_slot_dev[slot];
    if (!dev1 || dev1 > USB_MAX_DEVS) return 0;
    sub_idx = g_usb_slot_sub[slot];
    d = &g_usb_dev[dev1 - 1];
    if (!d->used || sub_idx >= d->n_sub) return 0;
    s = &d->sub[sub_idx];
    if (!s->active) return 1;

    if (d->proto == USB_PROTO_DS3) {
        (void)usb_ds3_send_output(d, slot, strong, weak);
        return 1;
    }
    if (d->proto == USB_PROTO_GAMECUBE) {
        s->rumble_on = (strong > 0 || weak > 0) ? 1 : 0;
        pkt[0] = 0x11;
        for (int p = 0; p < 4; p++) pkt[1 + p] = d->sub[p].rumble_on;
        usb_send_out(d, &d->sub[0], pkt, 5);
        return 1;
    }
    if (s->out_idx == 0xff) return 1;
    len = usb_build_rumble(d->proto, &s->seq, strong, weak, pkt, (int)sizeof pkt);
    if (len > 0) usb_send_out(d, s, pkt, len);
    return 1;
}

/* ---- Hooks in .fx2 --------------------------------------------------------- */

static int usb_scan_bt_hci(int flags, int allow_internal)
{
    int bus, addr;

    for (bus = 0; bus < USB_BUS_MAX; bus++) {
        for (addr = 1; addr < USB_ADDR_MAX; addr++) {
            char devp[24];
            int fd;
            usb_dev_desc_t dd;
            uint8_t cfg[512];
            usb_gen_desc_t gd;

            if (!allow_internal && bus == 0 && addr == 2) continue;
            snprintf(devp, sizeof devp, "/dev/ugen%d.%d", bus, addr);
            fd = got_open(devp, flags);
            if (fd < 0) continue;

            memset(&dd, 0, sizeof dd);
            if (got_ioctl(fd, USB_IOCTL_GET_DEV_DESC, &dd) != 0) {
                got_close(fd);
                continue;
            }
            memset(&gd, 0, sizeof gd);
            gd.ugd_data = cfg;
            gd.ugd_maxlen = sizeof cfg;
            gd.ugd_config_index = 0xff;
            if (got_ioctl(fd, USB_IOCTL_GET_FULL_DESC, &gd) != 0)
                gd.ugd_actlen = 0;

            if (allow_internal ? usb_desc_has_bt_hci_any(&dd, cfg, (int)gd.ugd_actlen)
                               : usb_desc_is_bt_hci(&dd, cfg, (int)gd.ugd_actlen)) {
                g_usb_bt_ext  = allow_internal ? 0 : 1;
                g_usb_bt_bus  = bus;
                g_usb_bt_addr = addr;
                g_usb_bt_vid  = dd.idVendor;
                g_usb_bt_pid  = dd.idProduct;
                log_line("usb-bt: using %s Bluetooth /dev/ugen%d.%d (%04x:%04x)",
                         allow_internal ? "internal" : "external dongle",
                         bus, addr, dd.idVendor, dd.idProduct);
                return fd;
            }
            got_close(fd);
        }
    }
    return -1;
}

/* Replaces hci_usb_open's open("/dev/ugen0.2", O_RDWR):
 * 1) Prefer external USB BT HCI dongle (dedicated radio, zero DualSense contention)
 * 2) Fall back to /dev/ugen0.2 (PS5 Fat/Slim default)
 * 3) If /dev/ugen0.2 is absent (Slim/Pro/alternate USB bus), auto-discover ANY internal BT HCI chip! */
int fx_bt_open(const char *path, int flags)
{
    int fd;

    if (!path || strcmp(path, "/dev/ugen0.2") != 0)
        return got_open(path, flags);

    if (!g_usb_bt_mode_known) {
        g_usb_bt_mode = read_num(BTDONGLE_FILE, 1);
        g_usb_bt_mode_known = 1;
    }
    g_usb_bt_try++;

    if (g_usb_bt_mode == 0 && !(g_usb_bt_ext && !g_fn_good && (g_usb_bt_try & 1) == 0)) {
        fd = usb_scan_bt_hci(flags, 0);
        if (fd >= 0) return fd;
    }

    g_usb_bt_ext = 0;
    fd = got_open(path, flags);
    if (fd >= 0) return fd;

    /* Alternate PS5 hardware board revision where internal BT is not at /dev/ugen0.2 */
    return usb_scan_bt_hci(flags, 1);
}

int fx_host_pad_get(void *h, int slot, void *info_out, void *st_out)
{
    if (slot >= 0 && slot < PREC_SLOTS && g_usb_slot_dev[slot] > 0) {
        int dev_idx = g_usb_slot_dev[slot] - 1;
        int sub_idx = g_usb_slot_sub[slot];
        if (dev_idx < USB_MAX_DEVS && g_usb_dev[dev_idx].used && sub_idx < g_usb_dev[dev_idx].n_sub) {
            usb_dev_t *d = &g_usb_dev[dev_idx];
            usb_sub_t *s = &d->sub[sub_idx];
            if (s->active) {
                usb_pad_info_t *pi = (usb_pad_info_t *)info_out;
                memset(pi, 0, sizeof *pi);
                pi->vid  = d->vid;
                pi->pid  = d->pid;
                pi->name = usb_proto_name(d->proto, d->vid, d->pid);
                pi->addr[0] = (uint8_t)sub_idx;
                pi->addr[1] = d->addr;
                pi->addr[2] = d->bus;
                pi->addr[3] = 0x55;
                pi->addr[4] = 0x53;
                pi->addr[5] = 0x42;
                got_memcpy(st_out, &s->st, 0x2c);
                return 1;
            }
        }
    }
    if (!h) return 0;
    return fx6_host_pad_get(h, slot, info_out, st_out);
}

/* Extends Fix23's profile_find(vid, pid) across Xbox, DS4/Licensed PS4, and Switch families */
const void *fx_profile_find(unsigned vid, unsigned pid)
{
    const void *p = fx6_profile_find(vid, pid);
    if (p) return p;
    if (vid == 0x045e) {
        switch (pid) {
        case 0x02d1: case 0x02dd: case 0x02e3: case 0x02ea:
        case 0x0b12: case 0x0b23: case 0x0b24:
            return fx6_k_profiles + 2 * 0x40; /* Xbox profile */
        default:
            break;
        }
    }
    if (usb_is_ds4_id((uint16_t)vid, (uint16_t)pid))
        return fx6_k_profiles + 0 * 0x40; /* DS4 profile */
    if (vid == 0x057e) {
        switch (pid) {
        case 0x2006: case 0x2007: case 0x2009: case 0x200e:
        case 0x2017: case 0x2019: case 0x201e:
            return fx6_k_profiles + 3 * 0x40; /* Switch profile */
        default:
            break;
        }
    }
    return 0;
}

/* Replaces Fix23's strict profile_class_is_gamepad(cod) at 0xa613:
 * Accepts Peripheral (0x0500) Gamepad (0x08), Joystick (0x04), Remote/Gamepad (0x0C),
 * Combo+Gamepad (0x48/0x88/0xC8), AND Uncategorized Peripheral (0x00 — used by many
 * generic BT pads like ShanWan, Terios, iPega, Betop, Mocute, PS3/Switch clones),
 * while still rejecting pure BT Keyboards (0x40), pure BT Mice (0x80), and Audio. */
int fx_cod_is_gamepad(uint32_t cod)
{
    uint32_t minor, combo;

    if ((cod & 0x1f00u) != 0x0500u) return 0;
    minor = (cod >> 2) & 0x0fu;
    combo = cod & 0xc0u;
    if (minor == 1u || minor == 2u || minor == 3u) return 1;
    if (minor == 0u && combo == 0u) return 1;
    return 0;
}

/* ---- PS5 FW 14.00 - 14.42 support in Fix23's __kernel_init -----------------
 * Fix23's __kernel_init (0x19360) handles all 67 firmwares 1.00 .. 13.60 natively.
 * At 0x19545 (after `cmp r14d, 0x13600000`), `jne 0x1a0cb` is retargeted here for
 * any firmware > 13.60. If r14d matches 14.00..14.42 (from ps5-payload-sdk master),
 * populate the exact 14.xx kernel addresses and jump to Fix23's common post-switch
 * tail at 0x19ef1 (which stores BUS_DATA_DEVICES from %rax, sets VMSPACE_P_ROOT=0x1d0
 * and VMSPACE_VM_PMAP=0x2e8, and initializes TARGETID, QA_FLAGS, UTOKEN_FLAGS,
 * PRISON0, DMAP_BASE, IOMMU_SOFTC, and __error). */
int usb_fw_14xx_supported(uint32_t fw)
{
    uint32_t fam = fw & 0xffff0000u;
    return fam == 0x14000000u || fam == 0x14100000u || fam == 0x14200000u ||
           fam == 0x14220000u || fam == 0x14230000u || fam == 0x14400000u ||
           fam == 0x14420000u;
}

#if defined(__x86_64__)
__asm__(".pushsection .text.fx_kernel_init_14xx,\"ax\",@progbits\n"
        ".globl fx_kernel_init_14xx\n"
        ".hidden fx_kernel_init_14xx\n"
        "fx_kernel_init_14xx:\n"
        "    cmp $0x14000000, %r14d\n"
        "    je  .Lfx_14xx_ok\n"
        "    cmp $0x14100000, %r14d\n"
        "    je  .Lfx_14xx_ok\n"
        "    cmp $0x14200000, %r14d\n"
        "    je  .Lfx_14xx_ok\n"
        "    cmp $0x14220000, %r14d\n"
        "    je  .Lfx_14xx_ok\n"
        "    cmp $0x14230000, %r14d\n"
        "    je  .Lfx_14xx_ok\n"
        "    cmp $0x14400000, %r14d\n"
        "    je  .Lfx_14xx_ok\n"
        "    cmp $0x14420000, %r14d\n"
        "    je  .Lfx_14xx_ok\n"
        "    jmp fx6_kinit_fail\n"
        ".Lfx_14xx_ok:\n"
        "    mov fx6_kdata_base(%rip), %rax\n"
        "    lea -0x00ce0000(%rax), %rcx\n"
        "    mov %rcx, fx6_ktext_base(%rip)\n"
        "    lea 0x028d9ea0(%rax), %rcx\n"
        "    mov %rcx, fx6_kallproc(%rip)\n"
        "    lea 0x00da4064(%rax), %rcx\n"
        "    mov %rcx, fx6_ksec_flags(%rip)\n"
        "    lea 0x0315b510(%rax), %rcx\n"
        "    mov %rcx, fx6_krootvnode(%rip)\n"
        "    add $0x020a8878, %rax\n"
        "    jmp fx6_kinit_tail\n"
        ".popsection\n");
#endif

#endif /* USB_PADS_C_INCLUDED */
