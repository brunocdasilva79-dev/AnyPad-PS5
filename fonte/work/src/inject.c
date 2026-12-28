/* AnyPad PS5 fix7: code added to the 0.5.7-controles-fix6 payload.
 *
 * Linked at a fixed address in the gap after fix6's .text (inside its first,
 * executable segment) and reached through jumps patched into fix6:
 *
 *   generic_setup / generic_parse  -> fx_generic_setup / fx_generic_parse
 *       a new generic HID reader: application collections, array inputs
 *       (button arrays, consumer keys), D-pad usages, empty logical ranges,
 *       4-way hats, Menu / System Main Menu keys, truncated reports.
 *   host_poll's call to le_poll   -> fx_le_poll
 *   le_poll's LE Set Scan Enable  -> fx_scan_enable
 *       the LE scan used to run all the time at 100% of the radio (60 ms
 *       every 60 ms, active) whenever a saved LE pad was off: the radio the
 *       DualSense (and any Bluetooth headset) shares. Now a light passive
 *       scan (30 ms every 320 ms) waits for saved pads, and the full active
 *       scan (30 ms every 60 ms) runs only while pairing.
 *
 * No absolute addresses: everything is reached RIP-relative, so the PIE
 * base relocation of the payload needs no new entries.
 */
#include <stddef.h>
#include <stdint.h>

#define HIDDEN __attribute__((visibility("hidden")))
#pragma GCC visibility push(hidden)

/* ---- what fix6 provides (addresses given to the linker) -------------------- */

typedef struct FILE FILE;
extern void *(*const got_memset)(void *, int, size_t) HIDDEN;
extern int (*const got_snprintf)(char *, size_t, const char *, ...) HIDDEN;
extern FILE *(*const got_fopen)(const char *, const char *) HIDDEN;
extern int (*const got_fclose)(FILE *) HIDDEN;
extern char *(*const got_fgets)(char *, int, FILE *) HIDDEN;
extern char *(*const got_strchr)(const char *, int) HIDDEN;
extern size_t (*const got_strlen)(const char *) HIDDEN;
extern int (*const got_strncmp)(const char *, const char *, size_t) HIDDEN;
extern int (*const got_sscanf)(const char *, const char *, ...) HIDDEN;
extern int (*const got_strcmp)(const char *, const char *) HIDDEN;
struct fx_timespec { long tv_sec; long tv_nsec; };
extern int (*const got_clock_gettime)(int, struct fx_timespec *) HIDDEN;

#define memset   got_memset
#define snprintf got_snprintf
#define fopen    got_fopen
#define fclose   got_fclose
#define fgets    got_fgets
#define strchr   got_strchr
#define strlen   got_strlen
#define strncmp  got_strncmp
#define sscanf   got_sscanf
#define strcmp   got_strcmp

extern long fx6_now_ms(void) HIDDEN;
extern void fx6_log_line(const char *fmt, ...) HIDDEN;
extern int fx6_send_cmd(void *h, unsigned op, const void *p, int len) HIDDEN;
extern int fx6_host_pairing_classic(void *h) HIDDEN;
extern void fx6_le_poll(void *h, long now) HIDDEN;

#define now_ms   fx6_now_ms
#define log_line fx6_log_line

/* ---- pad.h / profiles.h, as fix6 has them ----------------------------------- */

enum {
    PAD_CREATE   = 0x00000001u, PAD_L3 = 0x00000002u, PAD_R3 = 0x00000004u,
    PAD_OPTIONS  = 0x00000008u, PAD_UP = 0x00000010u, PAD_RIGHT = 0x00000020u,
    PAD_DOWN     = 0x00000040u, PAD_LEFT = 0x00000080u, PAD_L2 = 0x00000100u,
    PAD_R2       = 0x00000200u, PAD_L1 = 0x00000400u, PAD_R1 = 0x00000800u,
    PAD_TRIANGLE = 0x00001000u, PAD_CIRCLE = 0x00002000u, PAD_CROSS = 0x00004000u,
    PAD_SQUARE   = 0x00008000u, PAD_PS = 0x00010000u, PAD_TOUCHPAD = 0x00100000u,
};

typedef struct {
    uint32_t buttons;
    uint8_t  lx, ly, rx, ry;
    uint8_t  l2, r2;
    uint8_t  has_motion;
    int16_t  gyro[3], accel[3];
    uint8_t  has_touch;
    struct { uint8_t down; uint16_t x, y; } touch[2];
    uint8_t  has_battery;
    uint8_t  battery_pct, charging;
} pad_state;

#define PROFILE_CTX_MAX 2048
#define PARSE_NONE 0
#define PARSE_OK   1

/* ---- the generic profile ------------------------------------------------------- */

enum { AX_X, AX_Y, AX_Z, AX_RX, AX_RY, AX_RZ, AX_SLIDER, AX_DIAL,
       AX_BRAKE, AX_ACCEL, AX_HAT, AX_N, AX_NONE = 0xFF };
enum { ROLE_LX, ROLE_LY, ROLE_RX, ROLE_RY, ROLE_L2, ROLE_R2, ROLE_N };

#define MAX_BUTTONS 32
#define MAX_ARRAYS  6
#define MAX_REPORT_BITS (512 * 8)

typedef struct {
    uint8_t present, rid;
    uint16_t off, size;
    int32_t min, max;
} field;

typedef struct {
    uint8_t present, rid;
    uint16_t off, size, count;
    uint16_t page;
    int32_t lmin;
    uint32_t umin, umax;
} array_field;

typedef struct {
    int has_ids;
    field axis[AX_N];
    field button[MAX_BUTTONS];
    field home, back, menu;
    field dpad[4];
    int narrays;
    array_field arr[MAX_ARRAYS];
    uint16_t report_bytes[256];
    int nbuttons;
    uint8_t role[ROLE_N];
    uint8_t invert[ROLE_N];
    uint32_t button_map[MAX_BUTTONS];
    uint8_t trig_live[2];               /* 1.0.2: the L2, R2 axis was seen moving */
    uint8_t trig_base[2], trig_seen[2]; /* resting baseline for dummy 0x7f/0x80/0xff axes */
} generic_ctx;

_Static_assert(sizeof(generic_ctx) <= PROFILE_CTX_MAX, "generic context too large");

typedef struct {
    uint16_t page;
    int32_t lmin, lmax;
    uint32_t size, count;
    uint8_t rid;
} hid_globals;

static int32_t item_value(const uint8_t *p, int size, int is_signed)
{
    uint32_t v = 0;
    int i;

    for (i = 0; i < size; i++) v |= (uint32_t)p[i] << (8 * i);
    if (is_signed && size && size < 4 && (v & (1u << (8 * size - 1))))
        v |= ~0u << (8 * size);
    return (int32_t)v;
}

static void field_range(const hid_globals *gl, int32_t *min, int32_t *max)
{
    *min = gl->lmin;
    *max = gl->lmax;
    if (*max <= *min) {             /* empty or reversed: the field's full width */
        *min = 0;
        *max = gl->size >= 31 ? 0x7FFFFFFF : (int32_t)((1u << gl->size) - 1);
    }
}

static void put_field(generic_ctx *g, uint32_t usage, uint16_t page, const hid_globals *gl,
                      uint16_t off, int app)
{
    field f;
    uint16_t pg = usage >> 16 ? (uint16_t)(usage >> 16) : page;
    uint16_t u = (uint16_t)usage;
    field *slot = 0;

    if (app == 2 && pg != 0x0C) return;     /* not the pad's collection */

    f.present = 1;
    f.rid = gl->rid;
    f.off = off;
    f.size = (uint16_t)gl->size;
    field_range(gl, &f.min, &f.max);

    if (pg == 0x01 && u >= 0x30 && u <= 0x37) slot = &g->axis[AX_X + (u - 0x30)];
    else if (pg == 0x01 && u == 0x39) slot = &g->axis[AX_HAT];
    else if (pg == 0x01 && u >= 0x90 && u <= 0x93) slot = &g->dpad[u - 0x90];
    else if (pg == 0x01 && u == 0x85) slot = &g->home;
    else if (pg == 0x02 && u == 0xC5) slot = &g->axis[AX_BRAKE];
    else if (pg == 0x02 && u == 0xC4) slot = &g->axis[AX_ACCEL];
    else if (pg == 0x09 && u >= 1 && u <= MAX_BUTTONS) {
        slot = &g->button[u - 1];
        if (u > g->nbuttons) g->nbuttons = u;
    }
    else if (pg == 0x0C && u == 0x223) slot = &g->home;
    else if (pg == 0x0C && (u == 0x224 || u == 0xB2)) slot = &g->back;
    else if (pg == 0x0C && u == 0x40) slot = &g->menu;

    if (slot && !slot->present) *slot = f;
}

static void put_array(generic_ctx *g, const hid_globals *gl, uint16_t off,
                      uint32_t umin, uint32_t umax, int app)
{
    uint16_t pg = umin >> 16 ? (uint16_t)(umin >> 16) : gl->page;
    array_field *a;

    umax &= 0xFFFF;
    umin &= 0xFFFF;
    if (pg != 0x09 && pg != 0x0C) return;
    if (app == 2 && pg != 0x0C) return;
    if (umax < umin || g->narrays >= MAX_ARRAYS || gl->size == 0 || gl->size > 16) return;
    a = &g->arr[g->narrays++];
    a->present = 1;
    a->rid = gl->rid;
    a->off = off;
    a->size = (uint16_t)gl->size;
    a->count = (uint16_t)gl->count;
    a->page = pg;
    a->lmin = gl->lmin;
    a->umin = umin;
    a->umax = umax;
    if (pg == 0x09) {
        uint32_t top = umax > MAX_BUTTONS ? MAX_BUTTONS : umax;
        if ((int)top > g->nbuttons) g->nbuttons = (int)top;
    }
}

static int parse_descriptor(generic_ctx *g, const uint8_t *d, int n)
{
    hid_globals gl, stack[4];
    int depth = 0, i = 0;
    uint32_t usages[64], umin = 0, umax = 0;
    int nusages = 0, has_range = 0;
    uint16_t offset[256];
    int app = 0, coll[16], ncoll = 0, seen_pad_app = 0;
    uint16_t pg = 0;
    int k;

    memset(&gl, 0, sizeof gl);
    memset(offset, 0, sizeof offset);
    if (!d || n <= 0) return 0;

    /* Is there a game pad / joystick / multi-axis application collection?
     * If there is none, nothing is filtered out. */
    for (k = 0; k + 1 < n; ) {
        uint8_t p = d[k];
        int sz;
        if (p == 0xFE) { if (k + 2 >= n) break; k += 3 + d[k + 1]; continue; }
        sz = (p & 3) == 3 ? 4 : (p & 3);
        if (p == 0x05) pg = d[k + 1];
        else if (p == 0x06 && k + 2 < n) pg = (uint16_t)(d[k + 1] | d[k + 2] << 8);
        else if (p == 0x09 && pg == 0x01 &&
                 (d[k + 1] == 0x04 || d[k + 1] == 0x05 || d[k + 1] == 0x08)) {
            int j = k + 2;
            if (j + 1 < n && d[j] == 0xA1 && d[j + 1] == 0x01) seen_pad_app = 1;
        }
        k += 1 + sz;
    }

    while (i < n) {
        uint8_t p = d[i];
        int size, type, tag;
        const uint8_t *v;
        int32_t val;

        if (p == 0xFE) {
            if (i + 2 >= n || n - 3 - i < d[i + 1]) return 0;
            i += 3 + d[i + 1];
            continue;
        }
        size = (p & 3) == 3 ? 4 : (p & 3);
        type = (p >> 2) & 3;
        tag = p >> 4;
        if (i + 1 + size > n) return 0;
        v = d + i + 1;
        val = item_value(v, size, type == 1 && (tag == 1 || tag == 3));
        i += 1 + size;

        if (type == 1) {
            switch (tag) {
            case 0: gl.page = (uint16_t)val; break;
            case 1: gl.lmin = val; break;
            case 2: gl.lmax = gl.lmin >= 0 ? (int32_t)item_value(v, size, 0) : val; break;
            case 7: gl.size = (uint32_t)val; break;
            case 8:
                if (val <= 0 || val > 255) return 0;
                gl.rid = (uint8_t)val; g->has_ids = 1;
                break;
            case 9: gl.count = (uint32_t)val; break;
            case 10: if (depth < 4) stack[depth++] = gl; break;
            case 11: if (depth > 0) gl = stack[--depth]; break;
            default: break;
            }
        } else if (type == 2) {
            uint32_t u = size == 4 ? (uint32_t)val : (uint32_t)val & 0xFFFF;
            if (tag == 0 && nusages < 64) usages[nusages++] = u;
            else if (tag == 1) { umin = u; has_range = 1; }
            else if (tag == 2) { umax = u; has_range = 1; }
        } else if (type == 0) {
            if (tag == 10) {
                if (ncoll < 16) coll[ncoll++] = app;
                if (val == 1) {
                    uint32_t u = nusages ? usages[0] : umin;
                    int pad;
                    if (!(u >> 16)) u |= (uint32_t)gl.page << 16;
                    pad = (u == 0x10004 || u == 0x10005 || u == 0x10008);
                    app = !seen_pad_app ? 1 : pad ? 1 : 2;
                }
            } else if (tag == 12) {
                if (ncoll > 0) app = coll[--ncoll];
            } else if (tag == 8) {
                uint32_t kk, bits;
                uint16_t *off = &offset[gl.rid];
                if (gl.size == 0 || gl.size > 32 || gl.count > MAX_REPORT_BITS) return 0;
                bits = gl.count * gl.size;
                if (*off + bits > MAX_REPORT_BITS) return 0;
                if (!(val & 1)) {
                    int eff = app == 0 ? 1 : app;
                    if (val & 2) {
                        for (kk = 0; kk < gl.count; kk++) {
                            uint32_t u;
                            if (nusages) u = usages[kk < (uint32_t)nusages ? kk : (uint32_t)nusages - 1];
                            else if (has_range) u = umin + kk > umax ? umax : umin + kk;
                            else break;
                            put_field(g, u, gl.page, &gl, (uint16_t)(*off + kk * gl.size), eff);
                        }
                    } else if (has_range) {
                        put_array(g, &gl, *off, umin, umax, eff);
                    } else if (nusages) {
                        put_array(g, &gl, *off, usages[0], usages[nusages - 1], eff);
                    }
                }
                *off = (uint16_t)(*off + bits);
            }
            nusages = 0;
            has_range = 0;
            umin = umax = 0;
        }
    }
    for (k = 0; k < 256; k++) g->report_bytes[k] = (uint16_t)((offset[k] + 7) / 8);
    return 1;
}

/* ---- the mapping ------------------------------------------------------------------ */

static const struct { char name[10]; uint32_t bit; } k_buttons[] = {
    { "cross", PAD_CROSS }, { "circle", PAD_CIRCLE }, { "square", PAD_SQUARE },
    { "triangle", PAD_TRIANGLE }, { "l1", PAD_L1 }, { "r1", PAD_R1 },
    { "l2", PAD_L2 }, { "r2", PAD_R2 }, { "l3", PAD_L3 }, { "r3", PAD_R3 },
    { "create", PAD_CREATE }, { "share", PAD_CREATE }, { "select", PAD_CREATE },
    { "options", PAD_OPTIONS }, { "start", PAD_OPTIONS }, { "ps", PAD_PS },
    { "home", PAD_PS }, { "touchpad", PAD_TOUCHPAD }, { "up", PAD_UP },
    { "down", PAD_DOWN }, { "left", PAD_LEFT }, { "right", PAD_RIGHT },
    { "none", 0 },
};

static const char k_axes[AX_N][8] = {
    "x", "y", "z", "rx", "ry", "rz", "slider", "dial", "brake", "accel", "hat",
};

static const char k_roles[ROLE_N][4] = { "lx", "ly", "rx", "ry", "l2", "r2" };

static void default_mapping(generic_ctx *g)
{
    static const uint32_t android[15] = {
        PAD_CROSS, PAD_CIRCLE, 0, PAD_SQUARE, PAD_TRIANGLE, 0, PAD_L1, PAD_R1,
        PAD_L2, PAD_R2, PAD_CREATE, PAD_OPTIONS, PAD_PS, PAD_L3, PAD_R3,
    };
    static const uint32_t dinput[14] = {
        PAD_SQUARE, PAD_CROSS, PAD_CIRCLE, PAD_TRIANGLE, PAD_L1, PAD_R1,
        PAD_L2, PAD_R2, PAD_CREATE, PAD_OPTIONS, PAD_L3, PAD_R3, PAD_PS, PAD_TOUCHPAD,
    };
    const field *a = g->axis;
    int i;

    memset(g->button_map, 0, sizeof g->button_map);
    if (g->nbuttons >= 15) for (i = 0; i < 15; i++) g->button_map[i] = android[i];
    else for (i = 0; i < 14; i++) g->button_map[i] = dinput[i];

    memset(g->role, AX_NONE, sizeof g->role);
    memset(g->invert, 0, sizeof g->invert);
    if (a[AX_X].present) g->role[ROLE_LX] = AX_X;
    if (a[AX_Y].present) g->role[ROLE_LY] = AX_Y;

    if (a[AX_Z].present && a[AX_RZ].present) {
        g->role[ROLE_RX] = AX_Z;
        g->role[ROLE_RY] = AX_RZ;
        if (a[AX_RX].present && a[AX_RY].present && !a[AX_BRAKE].present) {
            g->role[ROLE_L2] = AX_RX;
            g->role[ROLE_R2] = AX_RY;
        }
    } else if (a[AX_RX].present && a[AX_RY].present) {
        g->role[ROLE_RX] = AX_RX;
        g->role[ROLE_RY] = AX_RY;
        if (a[AX_Z].present && !a[AX_BRAKE].present) g->role[ROLE_L2] = AX_Z;
        if (a[AX_RZ].present && !a[AX_ACCEL].present) g->role[ROLE_R2] = AX_RZ;
    } else if (a[AX_Z].present && a[AX_RX].present) {
        g->role[ROLE_RX] = AX_Z;
        g->role[ROLE_RY] = AX_RX;
    } else if (a[AX_RX].present && a[AX_RZ].present) {
        g->role[ROLE_RX] = AX_RX;
        g->role[ROLE_RY] = AX_RZ;
    }
    if (g->role[ROLE_L2] == AX_NONE && g->role[ROLE_R2] == AX_NONE &&
        a[AX_SLIDER].present && a[AX_DIAL].present) {
        g->role[ROLE_L2] = AX_SLIDER;
        g->role[ROLE_R2] = AX_DIAL;
    }
    if (a[AX_BRAKE].present) g->role[ROLE_L2] = AX_BRAKE;
    if (a[AX_ACCEL].present) g->role[ROLE_R2] = AX_ACCEL;
}

static char *trim(char *s)
{
    char *e;

    while (*s == ' ' || *s == '\t') s++;
    e = s + strlen(s);
    while (e > s && (e[-1] == ' ' || e[-1] == '\t' || e[-1] == '\n' || e[-1] == '\r')) *--e = '\0';
    return s;
}

static int map_line(generic_ctx *g, char *line)
{
    char *eq, *key, *val;
    unsigned n;
    size_t i;

    line = trim(line);
    if (!*line || *line == '#') return 1;
    if (strncmp(line, "invert ", 7) == 0) {
        val = trim(line + 7);
        for (i = 0; i < ROLE_N; i++)
            if (strcmp(val, k_roles[i]) == 0) { g->invert[i] = 1; return 1; }
        return 0;
    }
    eq = strchr(line, '=');
    if (!eq) return 0;
    *eq = '\0';
    key = trim(line);
    val = trim(eq + 1);

    if (sscanf(key, "button%u", &n) == 1 && n >= 1 && n <= MAX_BUTTONS) {
        for (i = 0; i < sizeof k_buttons / sizeof k_buttons[0]; i++)
            if (strcmp(val, k_buttons[i].name) == 0) {
                g->button_map[n - 1] = k_buttons[i].bit;
                return 1;
            }
        return 0;
    }
    for (i = 0; i < ROLE_N; i++) {
        size_t a;
        if (strcmp(key, k_roles[i]) != 0) continue;
        if (strcmp(val, "none") == 0) { g->role[i] = AX_NONE; return 1; }
        for (a = 0; a < AX_N; a++)
            if (strcmp(val, k_axes[a]) == 0) { g->role[i] = (uint8_t)a; return 1; }
        return 0;
    }
    return 0;
}

/* Built-in mappings (the same pads as fix6), stored without pointers. */
#define ANDROID_ORDER \
    "button1=cross\nbutton2=circle\nbutton3=none\nbutton4=square\nbutton5=triangle\n" \
    "button6=none\nbutton7=l1\nbutton8=r1\nbutton9=l2\nbutton10=r2\nbutton11=create\n" \
    "button12=options\nbutton13=ps\nbutton14=l3\nbutton15=r3\n"
#define E_IPEGA  "button3=l3\nbutton6=r3\nbutton13=none\n"
#define E_STEEL  "button11=none\nbutton12=options\nbutton13=create\n"
#define E_SHIELD "button1=cross\nbutton2=circle\nbutton3=square\nbutton4=triangle\n" \
                 "button5=l1\nbutton6=r1\nbutton7=l3\nbutton8=r3\nbutton9=options\n"
#define E_SERVAL "button1=cross\nbutton2=circle\nbutton3=square\nbutton4=triangle\n" \
                 "button5=l1\nbutton6=r1\nbutton7=create\nbutton8=options\nbutton9=l3\n" \
                 "button10=r3\nbutton11=none\nbutton12=ps\nbutton13=create\n"
#define E_MOGA   "button1=cross\nbutton2=circle\nbutton3=square\nbutton4=triangle\n" \
                 "button5=l1\nbutton6=r1\nbutton7=create\nbutton8=options\nbutton9=l3\nbutton10=r3\n"
#define E_ATARI  "button1=cross\nbutton2=circle\nbutton3=square\nbutton4=triangle\n" \
                 "button5=l1\nbutton6=r1\nbutton7=l3\nbutton8=r3\nbutton9=create\n" \
                 "button10=options\nbutton11=ps\n"
#define E_SCOUT  "button1=cross\nbutton2=circle\nbutton3=square\nbutton4=triangle\n" \
                 "button5=l1\nbutton6=r1\nbutton9=create\nbutton10=options\n"
#define E_MOCUTE "button1=cross\nbutton2=circle\nbutton3=square\nbutton4=triangle\n" \
                 "button5=l1\nbutton6=r1\nbutton7=create\nbutton8=options\nbutton9=l3\n" \
                 "button10=r3\nbutton11=l2\nbutton12=r2\n"

typedef struct {
    char none[1], android[sizeof ANDROID_ORDER], ipega[sizeof E_IPEGA], steel[sizeof E_STEEL],
         shield[sizeof E_SHIELD], serval[sizeof E_SERVAL], moga[sizeof E_MOGA],
         atari[sizeof E_ATARI], scout[sizeof E_SCOUT], mocute[sizeof E_MOCUTE];
} map_texts;

static const map_texts k_texts = {
    "", ANDROID_ORDER, E_IPEGA, E_STEEL, E_SHIELD, E_SERVAL, E_MOGA, E_ATARI, E_SCOUT, E_MOCUTE,
};

#define T(x) ((uint16_t)offsetof(map_texts, x))

static const struct { uint16_t vid, pid, base, extra; } k_builtin[] = {
    { 0xFFFF, 0x046E, T(android), T(none) },    /* GameSir G3s */
    { 0x05AC, 0x022D, T(android), T(none) },    /* GameSir G3s, alternate mode */
    { 0xFFFF, 0x046F, T(android), T(none) },    /* GameSir G4s */
    { 0x3537, 0x1022, T(android), T(none) },    /* GameSir G7 Pro */
    { 0xFFFF, 0x0450, T(android), T(none) },    /* GameSir T1s */
    { 0x05AC, 0x056B, T(android), T(none) },    /* GameSir T2a */
    { 0x20BC, 0x5501, T(android), T(none) },    /* Betop 2585N2 */
    { 0x2E2C, 0x0002, T(android), T(none) },    /* Bionik Vulkan */
    { 0x0079, 0x181C, T(android), T(none) },    /* LanShen X1Pro */
    { 0x2717, 0x3144, T(android), T(none) },    /* Xiaomi Mi Controller */
    { 0x1949, 0x0402, T(android), T(none) },    /* Amazon Fire / iPega */
    { 0x2DC8, 0x2100, T(android), T(none) },    /* 8BitDo SN30 Pro for Xbox Cloud */
    { 0x2DC8, 0x2101, T(android), T(none) },
    { 0x2DC8, 0x3012, T(android), T(none) },    /* 8BitDo Ultimate 2.4g */
    { 0x1949, 0x0403, T(android), T(ipega) },   /* iPega 9-series */
    { 0x05AC, 0x022C, T(android), T(ipega) },
    { 0x1038, 0x1412, T(android), T(steel) },   /* SteelSeries */
    { 0x0111, 0x1420, T(android), T(steel) },
    { 0x0111, 0x1431, T(android), T(steel) },
    { 0x0111, 0x1419, T(android), T(steel) },
    { 0x0955, 0x7214, T(none), T(shield) },     /* NVIDIA Shield (2017) */
    { 0x1532, 0x0900, T(none), T(serval) },     /* Razer Serval */
    { 0x20D6, 0x89E5, T(none), T(moga) },       /* PowerA MOGA Hero, Pro, Pro 2 */
    { 0x20D6, 0x0DAD, T(none), T(moga) },
    { 0x20D6, 0x6271, T(none), T(moga) },
    { 0x3250, 0x1002, T(none), T(atari) },      /* Atari VCS Modern */
    { 0x2E24, 0x200A, T(none), T(scout) },      /* Hyperkin Scout */
    { 0x04E8, 0x046E, T(none), T(mocute) },     /* Mocute 050 */
};

static void apply_text(generic_ctx *g, uint16_t off)
{
    char buf[700], *line, *next;
    const char *src = (const char *)&k_texts + off;

    snprintf(buf, sizeof buf, "%s", src);
    for (line = buf; line && *line; line = next) {
        next = strchr(line, '\n');
        if (next) *next++ = '\0';
        map_line(g, line);
    }
}

static void builtin_map(generic_ctx *g, uint16_t vid, uint16_t pid)
{
    size_t i;

    for (i = 0; i < sizeof k_builtin / sizeof k_builtin[0]; i++) {
        if (k_builtin[i].vid != vid || k_builtin[i].pid != pid) continue;
        apply_text(g, k_builtin[i].base);
        apply_text(g, k_builtin[i].extra);
        return;
    }
}

static void load_map(generic_ctx *g, uint16_t vid, uint16_t pid, const char *dir)
{
    char path[300], line[160];
    FILE *f;
    int no = 0;

    if (!dir) return;
    snprintf(path, sizeof path, "%s/%04X_%04X.map", dir, vid, pid);
    f = fopen(path, "r");
    if (!f) {
        snprintf(path, sizeof path, "%s/%04x_%04x.map", dir, vid, pid);
        f = fopen(path, "r");
    }
    if (!f) return;
    while (fgets(line, sizeof line, f)) {
        no++;
        if (!map_line(g, line)) log_line("map %s:%d: not understood", path, no);
    }
    fclose(f);
    log_line("map %s loaded", path);
}

static void usb_apply_extra_map(generic_ctx *g, uint16_t vid, uint16_t pid);

int fx_generic_setup(void *ctx, const uint8_t *desc, int len,
                     uint16_t vid, uint16_t pid, const char *map_dir)
{
    generic_ctx *g = ctx;
    int i, dpad = 0, arr_buttons = 0;

    memset(g, 0, sizeof *g);
    if (!parse_descriptor(g, desc, len)) {
        log_line("generic %04x:%04x: malformed HID descriptor", vid, pid);
        return 0;
    }
    for (i = 0; i < 4; i++) if (g->dpad[i].present) dpad = 1;
    for (i = 0; i < g->narrays; i++) if (g->arr[i].page == 0x09) arr_buttons = 1;
    if (!g->axis[AX_X].present && !g->axis[AX_HAT].present && !dpad &&
        g->nbuttons < 4 && !arr_buttons) {
        log_line("generic %04x:%04x: no gamepad controls in the descriptor", vid, pid);
        return 0;
    }
    default_mapping(g);
    builtin_map(g, vid, pid);
    usb_apply_extra_map(g, vid, pid);
    load_map(g, vid, pid, map_dir);
    log_line("generic %04x:%04x: %d buttons, axes%s%s%s%s%s%s%s%s, hat %s%s%s (fix7 reader)",
             vid, pid, g->nbuttons,
             g->axis[AX_X].present ? " x" : "", g->axis[AX_Y].present ? " y" : "",
             g->axis[AX_Z].present ? " z" : "", g->axis[AX_RX].present ? " rx" : "",
             g->axis[AX_RY].present ? " ry" : "", g->axis[AX_RZ].present ? " rz" : "",
             g->axis[AX_BRAKE].present ? " brake" : "", g->axis[AX_ACCEL].present ? " accel" : "",
             g->axis[AX_HAT].present ? "yes" : "no", dpad ? ", d-pad buttons" : "",
             g->narrays ? ", array input" : "");
    return 1;
}

static int field_in(const field *f, int len)
{
    return f->size && f->size <= 32 && (f->off + f->size + 7) / 8 <= len;
}

static uint32_t get_raw(const uint8_t *d, uint32_t off, uint32_t size)
{
    uint32_t v = 0, i;

    for (i = 0; i < size; i++) {
        uint32_t bit = off + i;
        if (d[bit >> 3] & (1 << (bit & 7))) v |= 1u << i;
    }
    return v;
}

static int32_t get_bits(const uint8_t *d, const field *f)
{
    uint32_t v = get_raw(d, f->off, f->size);

    if (f->min < 0 && f->size < 32 && (v & (1u << (f->size - 1))))
        v |= ~0u << f->size;
    return (int32_t)v;
}

static uint8_t to_byte(const field *f, int32_t v)
{
    int64_t span = (int64_t)f->max - f->min;
    int64_t s;

    if (span <= 0) return 128;
    s = ((int64_t)v - f->min) * 255 / span;
    return (uint8_t)(s < 0 ? 0 : s > 255 ? 255 : s);
}

static const uint32_t k_dirs[8] = {
    PAD_UP, PAD_UP | PAD_RIGHT, PAD_RIGHT, PAD_DOWN | PAD_RIGHT,
    PAD_DOWN, PAD_DOWN | PAD_LEFT, PAD_LEFT, PAD_UP | PAD_LEFT,
};
static const uint32_t k_dirs4[4] = { PAD_UP, PAD_RIGHT, PAD_DOWN, PAD_LEFT };
static const uint32_t k_dpad_bits[4] = { PAD_UP, PAD_DOWN, PAD_RIGHT, PAD_LEFT };

static int pressed(const uint8_t *d, const field *f)
{
    return get_bits(d, f) > (f->min > 0 ? f->min : 0);
}

/* 1.0.2: cheap pads announce analog L2/R2 but have only a button there, or leave a dummy
 * axis resting at 0x80/0xff or with tiny ADC noise. Ignore resting baseline/noise until the
 * axis moves meaningfully; once live, report what the axis sends (keeping 0x80/0xff baselines). */
static uint8_t trigger(uint8_t *live, uint8_t *base, uint8_t *seen, uint8_t v, uint32_t button, int idle)
{
    if (!*seen) {
        *seen = 1;
        if (idle && !button && (v == 0x7f || v == 0x80 || v == 0xff)) *base = v;
    }
    if (!*live) {
        if (*base == 0xff) { if (v < 0xff - 12) *live = 1; }
        else if (*base >= 0x7f) { if (v > *base + 12) *live = 1; }
        else if (v > 12) *live = 1;
    }
    if (!*live) return button ? 255 : 0;
    if (*base == 0xff) return (uint8_t)(255 - v);
    if (*base >= 0x7f) return v <= *base ? 0 : (uint8_t)(((unsigned)(v - *base) * 255u) / (unsigned)(255 - *base));
    return v;
}

int fx_generic_parse(void *ctx, const uint8_t *rep, int len, pad_state *st)
{
    generic_ctx *g = ctx;
    const uint8_t *d = rep;
    uint8_t rid = 0, v;
    uint32_t b = 0, mask = 0;
    int i, used = 0, trig0 = 0, trig1 = 0;

    if (!rep || len <= 0) return PARSE_NONE;
    if (g->has_ids) {
        if (len < 2) return PARSE_NONE;
        rid = rep[0];
        d = rep + 1;
        len--;
    }
    if (!g->report_bytes[rid]) return PARSE_NONE;

    for (i = 0; i < ROLE_N; i++) {
        const field *f;
        if (g->role[i] == AX_NONE || g->role[i] >= AX_N) continue;
        f = &g->axis[g->role[i]];
        if (!f->present || f->rid != rid || !field_in(f, len)) continue;
        v = to_byte(f, get_bits(d, f));
        if (g->invert[i]) v = (uint8_t)(255 - v);
        switch (i) {
        case ROLE_LX: st->lx = v; break;
        case ROLE_LY: st->ly = v; break;
        case ROLE_RX: st->rx = v; break;
        case ROLE_RY: st->ry = v; break;
        case ROLE_L2: st->l2 = v; trig0 = 1; break;
        default:      st->r2 = v; trig1 = 1; break;
        }
        used = 1;
    }
    for (i = 0; i < g->nbuttons && i < MAX_BUTTONS; i++) {
        const field *f = &g->button[i];
        if (!f->present || f->rid != rid || !field_in(f, len)) continue;
        mask |= g->button_map[i];
        if (pressed(d, f)) b |= g->button_map[i];
        used = 1;
    }
    if (g->axis[AX_HAT].present && g->axis[AX_HAT].rid == rid && field_in(&g->axis[AX_HAT], len)) {
        const field *f = &g->axis[AX_HAT];
        int32_t raw = get_bits(d, f), span = f->max - f->min, h = raw - f->min;
        mask |= PAD_UP | PAD_DOWN | PAD_LEFT | PAD_RIGHT;
        if (f->min == 0 && (span == 8 || span == 4)) h = raw - 1;
        if (span == 3 || (f->min == 0 && span == 4)) { if (h >= 0 && h < 4) b |= k_dirs4[h]; }
        else if (h >= 0 && h < 8) b |= k_dirs[h];
        used = 1;
    }
    for (i = 0; i < 4; i++) {
        const field *f = &g->dpad[i];
        if (!f->present || f->rid != rid || !field_in(f, len)) continue;
        mask |= k_dpad_bits[i];
        if (pressed(d, f)) b |= k_dpad_bits[i];
        used = 1;
    }
    if (g->home.present && g->home.rid == rid && field_in(&g->home, len)) {
        mask |= PAD_PS;
        if (pressed(d, &g->home)) b |= PAD_PS;
        used = 1;
    }
    if (g->back.present && g->back.rid == rid && field_in(&g->back, len)) {
        mask |= PAD_CREATE;
        if (pressed(d, &g->back)) b |= PAD_CREATE;
        used = 1;
    }
    if (g->menu.present && g->menu.rid == rid && field_in(&g->menu, len)) {
        mask |= PAD_OPTIONS;
        if (pressed(d, &g->menu)) b |= PAD_OPTIONS;
        used = 1;
    }
    for (i = 0; i < g->narrays; i++) {
        const array_field *a = &g->arr[i];
        uint32_t k, u;
        if (!a->present || a->rid != rid) continue;
        if ((a->off + (uint32_t)a->count * a->size + 7) / 8 > (uint32_t)len) continue;
        if (a->page == 0x09) {
            for (u = a->umin; u <= a->umax && u <= MAX_BUTTONS; u++)
                if (u >= 1) mask |= g->button_map[u - 1];
        } else {
            if (a->umin <= 0x223 && a->umax >= 0x223) mask |= PAD_PS;
            if (a->umin <= 0x224 && a->umax >= 0x224) mask |= PAD_CREATE;
            if (a->umin <= 0x40 && a->umax >= 0x40) mask |= PAD_OPTIONS;
        }
        for (k = 0; k < a->count && k < 64; k++) {
            int32_t idx = (int32_t)get_raw(d, a->off + k * a->size, a->size) - a->lmin;
            if (idx < 0) continue;
            u = a->umin + (uint32_t)idx;
            if (u > a->umax) continue;
            if (a->page == 0x09) { if (u >= 1 && u <= MAX_BUTTONS) b |= g->button_map[u - 1]; }
            else if (u == 0x223) b |= PAD_PS;
            else if (u == 0x224) b |= PAD_CREATE;
            else if (u == 0x40) b |= PAD_OPTIONS;
        }
        used = 1;
    }
    if (!used) return PARSE_NONE;

    if (trig0) { mask |= PAD_L2; st->l2 = trigger(&g->trig_live[0], &g->trig_base[0], &g->trig_seen[0], st->l2, b & PAD_L2, b == 0); if (st->l2 > 0x20) b |= PAD_L2; }
    if (trig1) { mask |= PAD_R2; st->r2 = trigger(&g->trig_live[1], &g->trig_base[1], &g->trig_seen[1], st->r2, b & PAD_R2, b == 0); if (st->r2 > 0x20) b |= PAD_R2; }
    st->buttons = (st->buttons & ~mask) | b;
    if (g->role[ROLE_L2] == AX_NONE && (mask & PAD_L2)) st->l2 = b & PAD_L2 ? 255 : 0;
    if (g->role[ROLE_R2] == AX_NONE && (mask & PAD_R2)) st->r2 = b & PAD_R2 ? 255 : 0;
    return PARSE_OK;
}

/* ---- the LE scan: light while waiting, full only while pairing --------------- */

/* fix6's host_t, the fields used here */
#define H_PAIR_UNTIL(h)  (*(long *)((char *)(h) + 0x73f8))
#define H_LE_SCANNING(h) (*(int *)((char *)(h) + 0x725c))
#define H_T_SCAN(h)      (*(long *)((char *)(h) + 0x7268))

#define OP_LE_SET_SCAN_PARAMS 0x200B
#define OP_LE_SET_SCAN_ENABLE 0x200C

enum { SCAN_UNKNOWN, SCAN_LIGHT, SCAN_PAIRING };

static int g_scan_mode = SCAN_UNKNOWN;          /* parameters last given to the chip */
static void *g_scan_host;
enum { GUARD_OFF, GUARD_DS4, GUARD_IDLE, GUARD_FULL };
static int g_guard;
static int g_shared;                /* Marvell 1286:2059, HCI 0 shared with PS5 */
static uint8_t g_le_0c;             /* last LE Create Connection returned 0x0c */
static long g_listen_end;           /* saved pads can request a connection until then */
static long g_last_command;
#define LISTEN_MS 20000L
#define RESUME_GRACE_MS 1200L

static int wanted_mode(void *h)
{
    return now_ms() < H_PAIR_UNTIL(h) && !fx6_host_pairing_classic(h) ? SCAN_PAIRING : SCAN_LIGHT;
}

/* Called by fix6's le_poll in place of send_cmd(LE Set Scan Enable). */
int fx_scan_enable(void *h, unsigned op, const uint8_t *p, int len)
{
    /* light: passive, 30 ms every 320 ms (~9% of the radio);
     * pairing: active (names come in scan responses), 30 ms every 60 ms */
    static const uint8_t light[7] = { 0x00, 0x00, 0x02, 0x30, 0x00, 0x00, 0x00 };
    static const uint8_t full[7]  = { 0x01, 0x60, 0x00, 0x30, 0x00, 0x00, 0x00 };
    static const uint8_t off[2] = { 0, 0 };

    if (op == OP_LE_SET_SCAN_ENABLE && len >= 1 && p[0]) {
        int mode = wanted_mode(h);
        if (h != g_scan_host) {                 /* Bluetooth opened again: unknown */
            g_scan_host = h;
            g_scan_mode = SCAN_UNKNOWN;
        }
        if (mode != g_scan_mode || !H_LE_SCANNING(h)) {
            /* parameters change only while the scan is off */
            fx6_send_cmd(h, OP_LE_SET_SCAN_ENABLE, off, 2);
            fx6_send_cmd(h, OP_LE_SET_SCAN_PARAMS, mode == SCAN_PAIRING ? full : light, 7);
            if (mode != g_scan_mode)
                log_line("le: scan %s", mode == SCAN_PAIRING ? "for pairing (active, 50%)"
                                                             : "waiting for saved pads (passive, 9%)");
            g_scan_mode = mode;
        }
    }
    return fx6_send_cmd(h, op, p, len);
}

/* Called by host_poll in place of le_poll: a change of mode while the scan
 * runs makes le_poll send the enable again, which brings the new parameters.
 * Also keep Classic Inquiry off while a BLE link is connecting/pairing so the
 * shared Marvell radio does not return 0x0c or starve SMP/GATT discovery. */
void fx_le_poll(void *h, long now)
{
    uint8_t *hb = h;
    if (g_guard) return;
    if (hb) {
        for (int s = 0; s < 4; s++) {
            uint8_t *L = hb + 0x5e0 + (long)s * 0x18e8;
            if (*(int *)L && *(int *)(L + 0x11f0) && !*(int *)(L + 0x17d0)) {
                if (*(int *)(hb + 0x7420)) {
                    uint8_t z = 0;
                    fx6_send_cmd(h, 0x0402, &z, 0);
                    *(int *)(hb + 0x7420) = 0;
                    *(long *)(hb + 0x7408) = 0;
                }
                if (*(long *)(hb + 0x7410) < now + 2500)
                    *(long *)(hb + 0x7410) = now + 2500;
                break;
            }
        }
    }
    if (h == g_scan_host && H_LE_SCANNING(h) && g_scan_mode != SCAN_UNKNOWN &&
        wanted_mode(h) != g_scan_mode)
        H_T_SCAN(h) = 0;
    fx6_le_poll(h, now);
}

/* ---- precision: every decoded report, as the controller sent it -------------
 *
 * fix6's on_state (host -> virtual pad, once per input report) comes here
 * first. Each report's sticks and triggers go into a ring per slot, with the
 * report rate and the spread of the time between reports; GET /api/precision
 * hands them to the page. The optional dead zone (/data/anypad/deadzone, 0-30 %)
 * is applied on the way to the virtual pad only: the page sees the raw values. */

#define PREC_SLOTS 4
#define PREC_N     512
#ifndef DZ_FILE
#define DZ_FILE    "/data/anypad/deadzone"
#endif

extern void fx6_vpad_update(int slot, const void *st) HIDDEN;

typedef struct {
    uint32_t seq;                       /* reports so far */
    uint32_t btn;                       /* buttons of the last report */
    uint32_t bseen;                     /* every button pressed since the page last asked */
    uint8_t  s[PREC_N][6];              /* lx ly rx ry l2 r2 */
    long     t_last, t_win;             /* us */
    uint32_t c_win;
    long     isum, imin, imax;          /* intervals in the current window, us */
    int      hz, iavg, rmin, rmax;      /* the last full window */
    int      same;                      /* 1.0.2: reports equal to the one before (up to SAME_N) */
} prec_slot;

#define SAME_N   100                    /* so many: the pad sends all the time, not only changes */
#define QUIET_US 1000000L

static prec_slot g_prec[PREC_SLOTS];
/* fix18: each stick has its own dead zone, anti-dead zone and reach (see fx_stick).
 * /data/anypad/sticks holds "dzL adzL reachL dzR adzR reachR" in %; without it the
 * old single dead zone (/data/anypad/deadzone, fix8-fix17) counts for both sticks. */
#ifndef ST_FILE
#define ST_FILE    "/data/anypad/sticks"
#endif
#define ST_N 6
extern int (*const got_remove)(const char *) HIDDEN;
extern size_t (*const got_fwrite)(const void *, size_t, size_t, FILE *) HIDDEN;
static int g_st[ST_N], g_st_known;      /* known: loaded (zero-initialised) */
static char g_json[12288];

static long now_us(void)
{
    struct fx_timespec ts;
    if (got_clock_gettime(4 /* CLOCK_MONOTONIC */, &ts) != 0) return now_ms() * 1000;
    return ts.tv_sec * 1000000L + ts.tv_nsec / 1000;
}

/* A small number kept in a file under /data/anypad: 0 when missing, clamped to 0..max. */
static int read_num(const char *path, int max)
{
    char buf[16];
    int v = 0;
    FILE *f = fopen(path, "r");
    if (f) {
        if (fgets(buf, sizeof buf, f) && sscanf(buf, "%d", &v) != 1) v = 0;
        fclose(f);
    }
    return v < 0 ? 0 : v > max ? max : v;
}

static unsigned isqrt(unsigned long v)
{
    unsigned long r = 0, b = 1UL << 30;
    while (b > v) b >>= 2;
    while (b) {
        if (v >= r + b) { v -= r + b; r = (r >> 1) + b; }
        else r >>= 1;
        b >>= 2;
    }
    return (unsigned)r;
}

/* One stick, radial, in % of the travel from the centre:
 *  - dead zone: inside it the stick rests at the centre;
 *  - anti-dead zone: just past the dead zone the output already starts this far out,
 *    so a light touch gets past the game's own dead zone (as DS4Windows does);
 *  - reach: this far out already counts as the edge, for sticks that never get there.
 * Past the dead zone the output grows in a straight line from the anti-dead zone to
 * the edge at the reach; each axis is then kept in 0..255. 0, 0, 100: untouched. */
void fx_stick(uint8_t *x, uint8_t *y, int dz, int adz, int reach)
{
    long dx = (long)*x - 128, dy = (long)*y - 128, r, d, a, m, num, den, nx, ny;

    if (dz <= 0 && adz <= 0 && reach >= 100) return;
    if (adz > 0 && dz < 2) dz = 2;              /* a stick let go must still rest */
    d = dz * 128 / 100;
    a = adz * 128 / 100;
    m = reach * 128 / 100;
    r = (long)isqrt((unsigned long)(dx * dx + dy * dy));
    if (r <= d) { *x = *y = 128; return; }
    num = a * (m - d) + (r - d) * (128 - a);    /* output radius = num / (m - d) */
    den = (m - d) * r;
    nx = 128 + dx * num / den;
    ny = 128 + dy * num / den;
    *x = (uint8_t)(nx < 0 ? 0 : nx > 255 ? 255 : nx);
    *y = (uint8_t)(ny < 0 ? 0 : ny > 255 ? 255 : ny);
}

static int st_ok(const int *v)
{
    int i;
    for (i = 0; i < ST_N; i += 3)
        if (v[i] < 0 || v[i] > 30 || v[i + 1] < 0 || v[i + 1] > 30 || v[i + 2] < 50 || v[i + 2] > 100) return 0;
    return 1;
}

static void st_load(void)
{
    char buf[64];
    int v[ST_N], i, ok = 0;
    FILE *f;

    if (g_st_known) return;
    g_st_known = 1;
    if ((f = fopen(ST_FILE, "r"))) {
        ok = fgets(buf, sizeof buf, f) && sscanf(buf, "%d %d %d %d %d %d", v, v + 1, v + 2, v + 3, v + 4, v + 5) == ST_N &&
             st_ok(v);
        fclose(f);
    }
    if (!ok) {
        v[0] = v[3] = read_num(DZ_FILE, 30);
        v[1] = v[4] = 0;
        v[2] = v[5] = 100;
    }
    for (i = 0; i < ST_N; i++) g_st[i] = v[i];
}

/* Keeps v (already checked): no file when all is off; the old file goes either way. */
static void st_save(const int *v)
{
    char buf[64];
    int i, n, off = 1;
    FILE *f;

    for (i = 0; i < ST_N; i++) {
        g_st[i] = v[i];
        if (v[i] != (i % 3 == 2 ? 100 : 0)) off = 0;
    }
    g_st_known = 1;
    got_remove(DZ_FILE);
    if (off) got_remove(ST_FILE);
    else if ((f = fopen(ST_FILE, "w"))) {
        n = snprintf(buf, sizeof buf, "%d %d %d %d %d %d\n", v[0], v[1], v[2], v[3], v[4], v[5]);
        got_fwrite(buf, 1, (size_t)n, f);
        fclose(f);
    }
    log_line("web: sticks L %d/%d/%d R %d/%d/%d", v[0], v[1], v[2], v[3], v[4], v[5]);
}

void fx_prec_record(int slot, const pad_state *st, long t)
{
    prec_slot *p;
    uint8_t *e;

    if (slot < 0 || slot >= PREC_SLOTS) return;
    p = &g_prec[slot];
    e = p->s[p->seq % PREC_N];
    e[0] = st->lx; e[1] = st->ly; e[2] = st->rx; e[3] = st->ry; e[4] = st->l2; e[5] = st->r2;
    if (p->same < SAME_N && p->t_last && p->btn == st->buttons) {
        const uint8_t *o = p->s[(p->seq - 1) % PREC_N];
        int i;
        for (i = 0; i < 6 && o[i] == e[i]; i++) {}
        if (i == 6) p->same++;
    }
    p->btn = st->buttons;
    p->bseen |= st->buttons;
    p->seq++;
    if (p->t_last && t - p->t_last < 2000000) {
        long d = t - p->t_last;
        p->isum += d;
        if (!p->imin || d < p->imin) p->imin = d;
        if (d > p->imax) p->imax = d;
    } else {                            /* first report, or after a pause: new window */
        p->t_win = t;
        p->c_win = p->seq;
        p->isum = p->imin = p->imax = 0;
    }
    p->t_last = t;
    if (t - p->t_win >= 1000000) {
        uint32_t n = p->seq - p->c_win;
        p->hz = (int)((long)n * 1000000L / (t - p->t_win));
        p->iavg = n ? (int)(p->isum / n) : 0;
        p->rmin = (int)p->imin;
        p->rmax = (int)p->imax;
        p->t_win = t;
        p->c_win = p->seq;
        p->isum = p->imin = p->imax = 0;
    }
}

/* ---- test mode: the pad being tested stops driving the PS5 -------------------
 *
 * In the PS5's browser the pad under test is also the browser's pad: the left
 * stick moves the cursor, the right one scrolls the page, L3/R3 zoom, triangle
 * reloads, circle goes back. While the page holds test mode for a slot, every
 * report is still recorded (and /api/state still shows it), but the PS5 gets
 * an idle pad. The page renews test mode about once a second; it ends 4 s after
 * the last renewal (page closed, reloaded or in the background), when the page
 * ends it, or when PS (or L3+R3) is held 1.5 s on the pad. Then the PS5 keeps
 * getting an idle pad until every button is up, so a held PS is not a Home press. */

#define TEST_HOLD_US 4000000L
#define TEST_EXIT_US 1500000L
enum { TEST_NONE, TEST_TIMEOUT, TEST_PAD, TEST_PAGE, TEST_GONE = 5 };    /* 4 is the page's own: 2 minutes */

static long g_test_until[PREC_SLOTS], g_test_exit[PREC_SLOTS];
static int  g_test_drain[PREC_SLOTS], g_test_why[PREC_SLOTS];

static void test_end(int slot, int why)
{
    g_test_until[slot] = 0;
    g_test_exit[slot] = 0;
    g_test_drain[slot] = 1;
    g_test_why[slot] = why;
    log_line("test mode J%d off (%s)", slot + 1,
             why == TEST_PAD ? "pad" : why == TEST_PAGE ? "page" : why == TEST_GONE ? "disconnected" : "timeout");
}

/* 1: the PS5 must not see this report */
static int test_mute(int slot, uint32_t b, long t)
{
    if (g_test_until[slot]) {
        if (t > g_test_until[slot]) {
            test_end(slot, TEST_TIMEOUT);
        } else {
            if (!((b & PAD_PS) || (b & (PAD_L3 | PAD_R3)) == (PAD_L3 | PAD_R3))) g_test_exit[slot] = 0;
            else if (!g_test_exit[slot]) g_test_exit[slot] = t;
            else if (t - g_test_exit[slot] >= TEST_EXIT_US) test_end(slot, TEST_PAD);
            if (g_test_until[slot]) return 1;
        }
    }
    if (g_test_drain[slot]) {
        if (b) return 1;
        g_test_drain[slot] = 0;
    }
    return 0;
}

/* POST /api/testmode?slot=N&on=K: K = 2 start, 1 renew (only while on), 0 end */
static int api_testmode(const char *q, char *out, int size)
{
    int slot = -1, on = -1;
    long t = now_us();

    if (sscanf(q, "slot=%d&on=%d", &slot, &on) != 2 || slot < 0 || slot >= PREC_SLOTS || on < 0 || on > 2)
        return -1;
    if (g_test_until[slot] && t > g_test_until[slot]) test_end(slot, TEST_TIMEOUT);
    if (on == 2) {
        if (!g_test_until[slot]) log_line("test mode J%d on", slot + 1);
        g_test_until[slot] = t + TEST_HOLD_US;
        g_test_why[slot] = TEST_NONE;
    } else if (on == 1) {
        if (g_test_until[slot]) g_test_until[slot] = t + TEST_HOLD_US;
    } else if (g_test_until[slot]) {
        test_end(slot, TEST_PAGE);
    }
    return snprintf(out, (size_t)size, "{\"slot\":%d,\"on\":%d,\"why\":%d}",
                    slot, g_test_until[slot] != 0, g_test_why[slot]);
}

/* ---- a touchpad button for pads without one: /data/anypad/touchpad -------------
 *
 * Many games open the map or skip a cutscene with a touchpad click, and pads
 * such as the KNUP KP-GM045 have a screen where the touchpad would be. The mode
 * (one for every AnyPad controller) turns buttons into PAD_TOUCHPAD on the way
 * to the virtual pad; the page still sees the real buttons.
 *   0  off (no file)
 *   1  Create is the touchpad (Create itself is gone)
 *   2  Create + Options together are the touchpad; each alone stays itself.
 *      A lone Create/Options waits TP_WAIT_US for the other one. 1.0.2: it then stays
 *      as long as it was held, so a tap shorter than the wait is not lost any more
 *      (up to 1.0.1 it was, and one of 60 ms reached the PS5 as 10 ms); and what
 *      waits goes out on time without a new report (tp_tick), so a pad that only
 *      reports changes works the same way. */

#ifndef TP_FILE
#define TP_FILE    "/data/anypad/touchpad"
#endif
#define TP_WAIT_US 50000L

static int  g_tp, g_tp_known;
static long g_tp_down[PREC_SLOTS][2];   /* us: Create, Options down alone since (0: not) */
static long g_tp_up[PREC_SLOTS][2];     /* us: let go already, shown until then (0: not) */
static char g_tp_combo[PREC_SLOTS];     /* the combo is held: touchpad until both are up */

static void tp_clear(int slot)
{
    g_tp_down[slot][0] = g_tp_down[slot][1] = g_tp_up[slot][0] = g_tp_up[slot][1] = 0;
    g_tp_combo[slot] = 0;
}

static uint32_t tp_map(int slot, uint32_t b, long t)
{
    const uint32_t CO = PAD_CREATE | PAD_OPTIONS;
    uint32_t out = b & ~CO;
    int k;

    if (g_tp == 1) return (b & PAD_CREATE) ? (b & ~PAD_CREATE) | PAD_TOUCHPAD : b;
    if (g_tp != 2) return b;
    if ((b & CO) == CO || (g_tp_combo[slot] && (b & CO))) {
        tp_clear(slot);
        g_tp_combo[slot] = 1;
        return out | PAD_TOUCHPAD;
    }
    g_tp_combo[slot] = 0;
    for (k = 0; k < 2; k++) {
        uint32_t bit = k ? PAD_OPTIONS : PAD_CREATE;
        long *down = &g_tp_down[slot][k], *up = &g_tp_up[slot][k];
        long held = *down ? t - *down : 0;

        if (b & bit) {
            if (!*down) *down = t;
            if (held >= TP_WAIT_US) out |= bit;
        } else if (*down) {             /* let go: it stays for the time it is behind */
            *up = t + (held < TP_WAIT_US ? held : TP_WAIT_US);
            *down = 0;
        }
        if (t < *up) out |= bit;
        else *up = 0;
    }
    return out;
}

/* ---- vibration test: POST /api/rumble?slot=N&s=S&w=W ------------------------------
 *
 * fix6 can send rumble and lights to a pad (host_set_output, 0x9290) but nothing calls
 * it: the game's rumble does not reach AnyPad pads, and still does not. The page uses it
 * to test the motors: S strong, W weak (0..255; both 0 stops). It stops by itself after
 * RUMBLE_US even if the page goes away (see rumble_tick). The light
 * bar and player LEDs the pad has are kept: the pad's current output (link + 0xf9c,
 * 6 bytes: strong weak r g b player) is copied and only the motors change. */

extern int fx6_host_set_output(void *h, int slot, const void *out) HIDDEN;
extern uint8_t *fx6_g_host HIDDEN;      /* fix6's g_host (host_t *), NULL without Bluetooth */
#define RUMBLE_US  1500000L
#define LINK_SIZE  0x18e8               /* sizeof(link_t) in fix6 */
#define LINK_OUT   0xf9c                /* host_t + slot * LINK_SIZE + LINK_OUT = links[slot].out */

static long g_rumble_until[PREC_SLOTS];

void usb_poll(long now, int allow_scan) HIDDEN;
void usb_close_all(void) HIDDEN;
int  usb_active_count(void) HIDDEN;
int  usb_set_rumble(int slot, int strong, int weak) HIDDEN;

static int rumble(int slot, int s, int w)
{
    uint8_t out[6], *h = fx6_g_host;
    int i;

    if (usb_set_rumble(slot, s, w)) return 1;
    if (!h) return 0;
    for (i = 0; i < 6; i++) out[i] = h[(long)slot * LINK_SIZE + LINK_OUT + i];
    out[0] = (uint8_t)s;
    out[1] = (uint8_t)w;
    return fx6_host_set_output(h, slot, out);
}

/* Stops every test rumble whose time is up. Called on each pad report and on each
 * request the page makes, so a pad that only reports on change still stops. */
static void rumble_tick(long t)
{
    int i;

    for (i = 0; i < PREC_SLOTS; i++)
        if (g_rumble_until[i] && t - g_rumble_until[i] >= 0) {
            g_rumble_until[i] = 0;
            rumble(i, 0, 0);
        }
}

static int api_rumble(const char *q, char *out, int size)
{
    int slot = -1, s = -1, w = -1, ok;

    if (sscanf(q, "slot=%d&s=%d&w=%d", &slot, &s, &w) != 3 || slot < 0 || slot >= PREC_SLOTS ||
        s < 0 || s > 255 || w < 0 || w > 255)
        return -1;
    ok = rumble(slot, s, w) != 0;
    g_rumble_until[slot] = ok && (s || w) ? now_us() + RUMBLE_US : 0;
    return snprintf(out, (size_t)size, "{\"slot\":%d,\"ok\":%d}", slot, ok);
}

static int api_link(int slot, char *out, int size);

static int api_precision(const char *q)
{
    int slot = 0, n, len, k, first = 1;
    unsigned since = 0;
    uint32_t from;
    prec_slot *p;

    if (sscanf(q, "slot=%d&since=%u", &slot, &since) < 1 || slot < 0 || slot >= PREC_SLOTS) return -1;
    p = &g_prec[slot];
    st_load();
    from = since;
    if (p->seq - from > 400 || from > p->seq) from = p->seq > 400 ? p->seq - 400 : 0;
    if (p->seq - from > PREC_N) from = p->seq - PREC_N;
    len = snprintf(g_json, sizeof g_json,
                   "{\"slot\":%d,\"seq\":%u,\"from\":%u,\"hz\":%d,\"iavg\":%d,\"imin\":%d,\"imax\":%d,"
                   "\"live\":%d,\"dz\":%d,\"b\":%u,\"bs\":%u,\"test\":%d,\"s\":[",
                   slot, p->seq, from, p->hz, p->iavg, p->rmin, p->rmax,
                   p->t_last && now_us() - p->t_last < 1500000, g_st[0], p->btn, p->bseen,
                   g_test_until[slot] != 0);
    p->bseen = 0;                       /* a tap between two requests is never lost */
    for (; from < p->seq && len < (int)sizeof g_json - 600; from++) {
        const uint8_t *e = p->s[from % PREC_N];
        for (k = 0; k < 6; k++) {
            n = snprintf(g_json + len, sizeof g_json - len, first ? "%u" : ",%u", e[k]);
            first = 0;
            len += n;
        }
    }
    len += snprintf(g_json + len, sizeof g_json - len, "],\"st\":[%d,%d,%d,%d,%d,%d]",
                    g_st[0], g_st[1], g_st[2], g_st[3], g_st[4], g_st[5]);
    len += api_link(slot, g_json + len, (int)sizeof g_json - len - 2);
    if (len > (int)sizeof g_json - 2) len = (int)sizeof g_json - 2;    /* never past the buffer */
    g_json[len++] = '}';
    g_json[len] = 0;
    return len;
}

/* In place of fix6's on_state(ud, slot, st). */
/* ---- fix17: less delay between the pad and the PS5 ------------------------------
 * 1. DualShock 4. Byte 1 of its Bluetooth output report 0x11 is 0xC0 | the interval of
 *    its input reports in ms (Linux hid-playstation: 4 ms by default). fix6 asked for 8 ms, so
 *    a DS4 sent 125 reports a second. Now 4 ms (250 Hz) unless DS4_FILE holds 1..8 ms.
 *    Both places fix6 builds that report (ds4_output, ds4_init) call fx_ds4_seal in
 *    place of crc32_seal_output, which then seals the changed report as before. */
#ifndef DS4_FILE
#define DS4_FILE "/data/anypad/ds4_ms"
#endif
#define DS4_MS_DEFAULT 4
extern void fx6_crc32_seal_output(uint8_t *report, int len) HIDDEN;
static int g_ds4, g_ds4_known;

static int ds4_ms(void)
{
    if (!g_ds4_known) { g_ds4 = read_num(DS4_FILE, 8); g_ds4_known = 1; }
    return g_ds4 ? g_ds4 : DS4_MS_DEFAULT;
}

void fx_ds4_seal(uint8_t *report, int len)
{
    report[1] = (uint8_t)(0xC0 | ds4_ms());
    fx6_crc32_seal_output(report, len);
}

/* A new interval reaches a DS4 with its next output report: send every linked pad its
 * current output again (same motors and light bar), so the change is felt at once. */
static void ds4_resend(void)
{
    uint8_t *h = fx6_g_host;
    int s;

    if (!h) return;
    for (s = 0; s < PREC_SLOTS; s++)
        fx6_host_set_output(h, s, h + s * LINK_SIZE + LINK_OUT);
}

/* 2. Bluetooth LE pads (Xbox and others). A pad asks for a range of connection
 *    intervals and the chip may use any of them; fix6 passed the range on as it came.
 *    le_on_frame's OP_LE_CONN_UPDATE goes through here: the fastest of the range. */
#define OP_LE_CONN_UPDATE 0x2013

static unsigned le16v(const uint8_t *p) { return p[0] | (unsigned)p[1] << 8; }

int fx_le_send_cmd(void *h, unsigned op, uint8_t *p, int len)
{
    if (op == OP_LE_CONN_UPDATE && len == 14) {
        unsigned mn = le16v(p + 2), mx = le16v(p + 4);
        if (mn >= 6 && mx > mn) { p[4] = p[2]; p[5] = p[3]; }
        log_line("le %#05x: pad asks for %u.%02u..%u.%02u ms between packets, using %u.%02u ms",
                 le16v(p) & 0xfff, mn * 125 / 100, mn * 125 % 100, mx * 125 / 100, mx * 125 % 100,
                 le16v(p + 4) * 125 / 100, le16v(p + 4) * 125 % 100);
    }
    return fx6_send_cmd(h, op, p, len);
}

/* ...and the interval the link really got goes to the log (host's LE meta events:
 * Connection Complete 0x01, Enhanced 0x0A, Connection Update Complete 0x03). */
extern void fx6_le_on_meta(void *h, const unsigned char *ev, int len) HIDDEN;

void fx_le_meta(void *h, const unsigned char *ev, int len)
{
    unsigned iv = 0;

    if (len >= 2 && ev[1] == 0) {
        if (ev[0] == 0x01 && len >= 14) iv = le16v(ev + 12);
        else if (ev[0] == 0x0A && len >= 26) iv = le16v(ev + 24);
        else if (ev[0] == 0x03 && len >= 6) iv = le16v(ev + 4);
    }
    if (iv)
        log_line("le %#05x: %s, %u.%02u ms between packets", le16v(ev + 2) & 0xfff,
                 ev[0] == 0x03 ? "interval changed" : "connected", iv * 125 / 100, iv * 125 % 100);
    fx6_le_on_meta(h, ev, len);
}

/* 3. The USB pump. With nothing to read, fix6's op_pump slept 1 ms before looking
 *    again, so a report could wait up to 1 ms in the chip's buffer; fix17 made it 0.25 ms
 *    while pads are sending. 1.0.3: the chip itself ends the wait (see fx_pump_sleep). */
extern int (*const got_usleep)(unsigned) HIDDEN;
#define PUMP_FAST_US  250
#define PUMP_SLOW_US  1000
#define SENDING_US    1000000L          /* a pad is sending: a report within the last second */
static long g_rep_t;                    /* us: the last report handed to the PS5 (0: none yet) */

/* 1.0.3: one loop does everything, and a report that came while it was busy with something
 * slow (the PS5's log, the page, AnyPad's own log file: 0.5 to 2 ms each) had to wait. A
 * pad that plays sends every 4 or 5 ms, so slow work has its turn right after a report was
 * handed over, when the next one is still far. late: it has waited long enough. */
static int calm(long t, int late)
{
    long d = t - g_rep_t;
    return late || d < 1500 || d > 30000;
}

/* ---- fix19: the aim kept going for 50-70 ms after the stick was let go ---------
 * fix6..fix18 handed the PS5 every report the moment it was read, stamped with the
 * PS5's own clock. Two things can make that late on the PS5:
 *  - reports reach AnyPad in bunches (on classic Bluetooth the pad may only speak
 *    when the PS5's chip polls it, or the link dozes in sniff mode), and then several
 *    go in at once;
 *  - the pad (a DS4: its own crystal, 250/s since fix17) can send a little faster than
 *    the PS5 takes them; if the PS5 queues what it gets, the queue only grows.
 * Now:
 * 1. Sending (/data/anypad/send, /api/send): at most one state every 4 ms (0, the
 *    default), 8 ms (1) or 16 ms (2) by the PS5's clock. A state that comes sooner
 *    waits, and a newer one takes its place: only the newest goes. A change of buttons
 *    always goes at once, so no press is lost. 3: every report as it comes (fix18).
 * 2. The classic Bluetooth link of each pad (not LE): 200 ms after it is up, one HCI
 *    command every 50 ms: Write Link Policy (role switch only: no sniff, hold or park),
 *    Role Discovery, Exit Sniff (if it dozes), QoS Setup (2.5 ms latency). If the link
 *    dozes again later, Exit Sniff again (at most every 0.5 s). /data/anypad/btlink:
 *    0 (default) QoS best effort, 1 no tuning at all, 2 QoS guaranteed (fix19..1.0).
 *    1.0.1: up to 1.0 the QoS was always "guaranteed": the chip reserves a poll of the
 *    pad every 2.5 ms, about half of the radio's time, for AnyPad's link. The PS5's own
 *    DualSense shares that radio (page scan to be found, its own link), and while that
 *    reservation stood it did not come back. Best effort keeps the 2.5 ms request as a
 *    hint and reserves nothing. With 2 the reservation stays until the first DualSense
 *    window of the session; from then on every link is set to best effort.
 * 3. What happened goes to /api/precision: reports that came in bunches, replaced,
 *    the time a report spends inside AnyPad and in scePadVirtualDeviceInsertData, and
 *    the link's mode, role and QoS as the chip answered (HCI events 0x0D 0x0E 0x0F
 *    0x12 0x14, seen through fix6's event table, see fx_hci_stub). */
#ifndef SEND_FILE
#define SEND_FILE "/data/anypad/send"
#endif
#ifndef BTL_FILE
#define BTL_FILE  "/data/anypad/btlink"
#endif
#define BURST_US  1000L                 /* reports closer than this came together */
#define LINK_BASE 0x5e0                 /* host_t + LINK_BASE + slot * LINK_SIZE = links[slot] */
#define TUNE_WAIT_US  200000L
#define TUNE_STEP_US  50000L
#define TUNE_SNIFF_US 500000L
#define OP_EXIT_SNIFF 0x0804
#define OP_QOS_SETUP  0x0807
#define OP_ROLE_DISC  0x0809
#define OP_WRITE_LP   0x080D

/* 4: low delay. 5: low delay + a memoryless response curve for the right stick.
 * The default (no /data/anypad/send) stays 0, one state every 4 ms; read_num's limit
 * is FINE so that a saved 4 or 5 is kept when the payload starts again. */
enum { QUICK = 4, FINE = 5 };
static const int k_send_gap[] = { 4000, 8000, 16000, 0, 2000, 2000 };
static int g_send, g_send_known, g_btl, g_btl_known;
static int g_coexist;                   /* 1.0.1: a DualSense window was opened: no QoS reservation */

typedef struct {
    union { pad_state ps; uint8_t raw[0x40]; } c;   /* the state waiting to go */
    int      has;
    int      moving;                     /* right stick in the last delivered report */
    uint32_t b_sent;                    /* buttons of the last state sent */
    long     t_arr, t_sent;             /* us: when the waiting state came; the last send */
    long     t_next;                    /* 1.0.3: us: the next state may go from here on */
    long     t_due;                     /* us: the waiting state goes at this time at the latest */
} out_slot;

typedef struct {
    long     t_prev, t_win;
    uint32_t n, nb, nr, ns;             /* reports, in a bunch, replaced, sent */
    int      run, rmax;                 /* reports in this bunch; most in one, this window */
    long     dsum, dmax, csum, cmax;    /* us: inside AnyPad; the InsertData call */
    int      w_bp, w_bm, w_rp, w_ns, w_da, w_dm, w_ca, w_cm;   /* the last full window */
} diag_slot;

typedef struct {
    int      handle;                    /* the link this is about (0: none) */
    int      step;
    long     next, t_exit;              /* us: next command; the last Exit Sniff */
    int      mode, ivl, sniffs;         /* Mode Change: 0 active, 1 hold, 2 sniff (-1 not seen) */
    int      role;                      /* 0: the PS5 polls the pad (central), 1: peripheral */
    int      lp, es, qos, qos_try;      /* the chip's answers (status, -1 none yet) */
    int      exits;                     /* Exit Sniff sent on this link (at most 20) */
    unsigned qos_lat;                   /* us, as granted */
} tune_slot;

/* 1.0.3: what makes a report late, counted for a minute (one line in the log) */
static struct {
    unsigned waits, sig;                /* waits for the chip; ended by its signal */
    unsigned held, over;                /* states held back; times the loop was away for over 1 ms */
    unsigned gaps;                      /* reports that came after twice the usual time: one was lost */
    long away, late, gap;               /* us, the longest: away from the chip; a wait that ended late; between reports */
} g_mn;

static out_slot  g_out[PREC_SLOTS];
static diag_slot g_diag[PREC_SLOTS];
static tune_slot g_tune[PREC_SLOTS];
static int g_es_slot, g_qos_slot;      /* slot + 1 (0: none): Command Status names no link */

static int send_gap(void)
{
    if (!g_send_known) { g_send = read_num(SEND_FILE, FINE); g_send_known = 1; }
    return k_send_gap[g_send];
}

static void diag_arrive(diag_slot *d, long t)
{
    long w = t - d->t_win;

    if (!d->t_win || w > 3000000L || w >= 1000000L) {
        if (d->t_win && w <= 3000000L && d->n) {      /* a full window: keep it */
            d->w_bp = (int)(d->nb * 100 / d->n);
            d->w_bm = d->rmax;
            d->w_rp = (int)(d->nr * 100 / d->n);
            d->w_ns = (int)(((long)d->ns * 1000000L + w / 2) / w);
            d->w_da = d->ns ? (int)(d->dsum / d->ns) : 0;
            d->w_dm = (int)d->dmax;
            d->w_ca = d->ns ? (int)(d->csum / d->ns) : 0;
            d->w_cm = (int)d->cmax;
        }
        d->t_win = t;
        d->n = d->nb = d->nr = d->ns = 0;
        d->rmax = 0;
        d->dsum = d->dmax = d->csum = d->cmax = 0;
    }
    if (d->t_prev && t - d->t_prev < BURST_US) {
        d->nb += d->run ? 1 : 2;        /* the first of the bunch counts too */
        d->run = d->run ? d->run + 1 : 2;
        if (d->run > d->rmax) d->rmax = d->run;
    } else {
        d->run = 0;
    }
    d->t_prev = t;
    d->n++;
}

/* 1.0.3: the limit counts on average. Up to 1.0.2 a report that came a little early (the
 * radio: 3 ms after one, 5 ms after the next) waited until the 4 ms were full.
 * What the pad sends, in % of what the limit lets through:
 *  - up to 110: one state in advance, so an early report goes at once. A pad of the same
 *    rate as the limit is a little too fast now and then; that report is left out (the next
 *    is 4 ms away and goes at once) instead of making all that follow it wait;
 *  - above: the newest state, each time the limit lets one through, so nothing piles up. */
static long out_rate(int slot, long gap) { return g_prec[slot].hz * gap / 10000; }

static void out_send(int slot, out_slot *o, long t)
{
    diag_slot *d = &g_diag[slot];
    long t1, v, gap = send_gap();

    o->has = 0;
    o->b_sent = o->c.ps.buttons;
    o->moving = o->c.ps.rx != 128 || o->c.ps.ry != 128;
    o->t_sent = t;
    v = out_rate(slot, gap) < 110 ? t - gap : t;    /* one state in advance (see out_rate) */
    if (o->t_next > v) v = o->t_next;
    v += gap;
    o->t_next = v < t + gap ? v : t + gap;
    fx6_vpad_update(slot, &o->c.ps);
    t1 = now_us();
    d->ns++;
    v = t1 - o->t_arr;
    d->dsum += v;
    if (v > d->dmax) d->dmax = v;
    v = t1 - t;
    d->csum += v;
    if (v > d->cmax) d->cmax = v;
}

/* Apply the same gain to both axes, after calibration. 80% at the centre,
 * 100% at the edge. Integer rounding is symmetric for either direction.
 * No history, averaging or extra buffering. 127 is the positive travel. */
static __attribute__((noinline)) void fine_curve(pad_state *p)
{
    int x = p->rx - 128, y = p->ry - 128;
    int r2 = x*x + y*y;
    if (r2 < 16129) {
        int q = 4 * 16129 + r2, den = 5 * 16129;
        p->rx = 128 + (x*q + (x < 0 ? -den/2 : den/2)) / den;
        p->ry = 128 + (y*q + (y < 0 ? -den/2 : den/2)) / den;
    }
}

static void out_put(int slot, const pad_state *ps, long t)
{
    out_slot *o = &g_out[slot];
    int i;

    if (o->has) g_diag[slot].nr++;      /* the one waiting is replaced: never sent */
    for (i = 0; i < 0x2c; i++) o->c.raw[i] = ((const uint8_t *)ps)[i];
    o->has = 1;
    o->t_arr = t;
    if (g_send == FINE) fine_curve(&o->c.ps);
    /* Prioritize one release, not every centred reading. A later flush must
     * never replay a superseded off-centre value. */
    if (ps->buttons != o->b_sent || t >= o->t_next ||
        (g_send >= QUICK && o->moving && ps->rx == 128 && ps->ry == 128)) {
        out_send(slot, o, t);
    } else {
        long gap = send_gap(), r = out_rate(slot, gap);

        o->t_due = r >= 90 && r < 110 ? t + gap + gap / 4 : o->t_next;
        g_mn.held++;
    }
}

/* 1.0.2: a lone Create/Options whose time comes between two reports: the pad's last
 * state again, with the buttons as they are now */
static void tp_tick(int s, long t)
{
    out_slot *o = &g_out[s];
    uint32_t b;

    if (!(g_tp_down[s][0] | g_tp_down[s][1] | g_tp_up[s][0] | g_tp_up[s][1])) return;
    b = tp_map(s, g_prec[s].btn, t);
    if (b == o->c.ps.buttons) return;
    o->c.ps.buttons = b;
    o->t_arr = t;
    out_send(s, o, t);
}

/* Sends every held state whose time has come; returns the us until the next one's. */
static long out_flush(long t)
{
    long next = PUMP_SLOW_US, d;
    int s;

    for (s = 0; s < PREC_SLOTS; s++) {
        tp_tick(s, t);
        if (!g_out[s].has) continue;
        d = g_out[s].t_due - t;
        if (d <= 0) out_send(s, &g_out[s], t);
        else if (d < next) next = d;
    }
    return next;
}

/* ---- 1.0.3: the wait ends when the chip has something ------------------------------
 *
 * The kernel wakes whoever waits with select() on the chip's USB device the moment one of
 * its transfers ends (FreeBSD's usb_poll for USB-FS). So a report is read as soon as it is
 * there, not at the next look. How a PS5 does it is written nowhere, so select() has to
 * prove itself: until then a wait is as short as before, and if the signal comes with
 * nothing to read, does not come, or select() is refused, AnyPad looks every 0.25 ms. */
extern long fx6_syscall(long number, long a, long b, long c, long d, long e) HIDDEN;
extern uint8_t fx6_g_ctx[] HIDDEN;      /* usb_ctx; its first field is the device's descriptor */
#define SYS_SELECT 93
#define SEL_PROVEN 20
#define SEL_BAD    50
static int g_sel;                       /* -1: not usable; else waits the chip ended (up to SEL_PROVEN) */
static int g_sel_idle;                  /* signals in a row with nothing to read */
static int g_sel_miss;                  /* arrivals the wait slept through, less those it caught */
static int g_sel_last;                  /* the last wait: 1 ended by the chip, 2 ran out, 0 counted */
static long g_look_t;                   /* us: the last look at the chip (0: none) */

static void sel_off(const char *why, long v)
{
    g_sel = -1;
    log_line("usb: v2 no wait for the chip's signal (%s, %ld): looking every %d us", why, v, PUMP_FAST_US);
}

/* 1: it waited; 0: the caller has to */
static int chip_wait(long us)
{
    int fd = *(int *)fx6_g_ctx, i, n;
    uint64_t set[4] = { 0, 0, 0, 0 }, bit;      /* to read, to write: 128 descriptors each */
    long tv[2], r;

    if (g_sel < 0 || fd < 0 || fd > 127) return 0;
    i = fd >> 6;
    set[i] = set[i + 2] = bit = 1ull << (fd & 63);
    tv[0] = 0;
    tv[1] = us;
    r = fx6_syscall(SYS_SELECT, fd + 1, (long)set, (long)(set + 2), 0, (long)tv);
    n = !!(set[i] & bit) + !!(set[i + 2] & bit);
    if (r == 0) {
        g_sel_last = 2;
        g_sel_idle = 0;
    } else if (r == n && r < 3) {       /* an error is an errno, with both sets as they were */
        g_sel_last = 1;
        g_mn.sig++;
        if (++g_sel_idle > 200) sel_off("always on", r);
    } else if (r != 4) {                /* EINTR: AnyPad was asked to stop */
        sel_off("errno", r);
        return 0;
    }
    return 1;
}

/* something was read: did the wait end because of it? */
static void arrived(void)
{
    if (g_sel_last == 1) {
        g_sel_idle = 0;
        if (g_sel_miss) g_sel_miss--;
        if (g_sel >= 0 && g_sel < SEL_PROVEN && ++g_sel == SEL_PROVEN)
            log_line("usb: v2 the chip's signal ends the wait");
    } else if (g_sel_last == 2 && g_sel >= 0 && ++g_sel_miss > SEL_BAD) {
        sel_off("missed", g_sel_miss);
    }
    g_sel_last = 0;
}

/* the chip is looked at now: how long was the loop away? */
static void look(long t)
{
    long d = t - g_look_t;

    if (g_look_t && t - g_rep_t < SENDING_US) {
        if (d > g_mn.away) g_mn.away = d;
        if (d > 1000) g_mn.over++;
    }
    g_look_t = t;
}

/* in place of op_pump's usleep(1000) */
void fx_pump_sleep(void)
{
    long t = now_us(), us, next = out_flush(t), end;    /* a held state goes out when its time comes */

    look(t);
    usb_poll(t, 0);
    us = t - g_rep_t < SENDING_US && g_sel < SEL_PROVEN ? PUMP_FAST_US : PUMP_SLOW_US;
    if (usb_active_count() > 0 && us > 1000) us = 1000;
    if (next < us) us = next;
    if (!chip_wait(us)) got_usleep((unsigned)us);
    end = now_us();
    g_mn.waits++;
    if (end - t - us > g_mn.late) g_mn.late = end - t - us;
    g_look_t = end;
}

static uint8_t *link_at(uint8_t *h, int s) { return h + LINK_BASE + (long)s * LINK_SIZE; }

/* the slot of a classic link by handle or address (-1: none) */
static int link_slot(uint8_t *h, int handle, const uint8_t *addr)
{
    int s, i;

    if (!h) return -1;
    for (s = 0; s < PREC_SLOTS; s++) {
        uint8_t *L = link_at(h, s);
        if (!*(int *)L) continue;
        if (!addr) {
            if (*(int *)(L + 0xc) && (*(int *)(L + 0x10) & 0xfff) == handle) return s;
        } else {
            for (i = 0; i < 6 && L[4 + i] == addr[i]; i++) {}
            if (i == 6) return s;
        }
    }
    return -1;
}

static void memcpy_small(void *d, const void *s, size_t n);

/* QoS Setup's parameters after the handle (p[0], p[1]): flags, service type,
 * token rate 32000 B/s, no peak, latency 2500 us, any delay variation */
static void qos_params(uint8_t *p, int guaranteed)
{
    static const uint8_t q[16] = { 0x00, 0x7d, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
                                   0xc4, 0x09, 0x00, 0x00, 0xff, 0xff, 0xff, 0xff };
    p[2] = 0;
    p[3] = guaranteed ? 0x02 : 0x01;
    memcpy_small(p + 4, q, 16);
}

static void tune_cmd(uint8_t *h, int s, unsigned op, const uint8_t *p, int len, long t)
{
    fx6_send_cmd(h, op, p, len);
    g_tune[s].next = t + TUNE_STEP_US;
}

static void tune_tick(uint8_t *h, long t)
{
    int s;

    if (!g_btl_known) { g_btl = read_num(BTL_FILE, 2); g_btl_known = 1; }
    for (s = 0; s < PREC_SLOTS; s++) {
        tune_slot *u = &g_tune[s];
        uint8_t *L = link_at(h, s), p[20];
        int hd = *(int *)(L + 0x10) & 0xfff;

        if (!*(int *)L || !*(int *)(L + 0xc) || *(int *)(L + 0x11f0)) {   /* no classic link */
            u->handle = 0;
            continue;
        }
        if (u->handle != hd || !u->step) {          /* a new link: start over */
            memset(u, 0, sizeof *u);
            u->handle = hd;
            u->step = 1;
            u->next = t + TUNE_WAIT_US;
            u->mode = u->role = u->lp = u->es = u->qos = -1;
            continue;
        }
        if (g_btl == 1 || t - u->next < 0) continue;
        p[0] = (uint8_t)hd;
        p[1] = (uint8_t)(hd >> 8);
        switch (u->step) {
        case 1:                                     /* role switch only */
            p[2] = 0x01; p[3] = 0x00;
            tune_cmd(h, s, OP_WRITE_LP, p, 4, t);
            u->step = 2;
            break;
        case 2:
            tune_cmd(h, s, OP_ROLE_DISC, p, 2, t);
            u->step = 3;
            break;
        case 3:
            u->step = 4;
            if (u->mode == 2) {
                u->exits++;
                g_es_slot = s + 1;
                u->t_exit = t;
                tune_cmd(h, s, OP_EXIT_SNIFF, p, 2, t);
            }
            break;
        case 4:                                     /* QoS Setup: 20 bytes */
            if (g_btl != 2 || g_coexist) u->qos_try = 1;   /* best effort (1.0.1 default) */
            qos_params(p, !u->qos_try);
            g_qos_slot = s + 1;
            u->qos = -1;
            tune_cmd(h, s, OP_QOS_SETUP, p, 20, t);
            u->step = 5;
            break;
        default:
            if (u->qos > 0 && !u->qos_try) {        /* refused: once more, best effort */
                u->qos_try = 1;
                u->step = 4;
            } else if (u->mode == 2 && u->exits < 20 && t - u->t_exit >= TUNE_SNIFF_US) {
                u->exits++;
                g_es_slot = s + 1;
                u->t_exit = t;
                tune_cmd(h, s, OP_EXIT_SNIFF, p, 2, t);
            }
        }
    }
}

static unsigned le32v(const uint8_t *p) { return le16v(p) | le16v(p + 2) << 16; }

/* every HCI event fix6 reads, before fix6's own handler (ev: code, length, parameters) */
void fx_hci_event(const uint8_t *ev, int n, uint8_t *h)
{
    const uint8_t *p = ev + 2;
    int len = ev[1], s;
    unsigned op;

    if (n < 2 || len + 2 > n) return;
    switch (ev[0]) {
    case 0x14:                                  /* Mode Change: st handle mode interval */
        if (len < 6 || (s = link_slot(h, (int)(le16v(p + 1) & 0xfff), 0)) < 0) return;
        if (!p[0]) {
            g_tune[s].mode = p[3];
            g_tune[s].ivl = (int)le16v(p + 4);
            if (p[3] == 2) g_tune[s].sniffs++;
        }
        log_line("bt %#05x: mode %s, %u.%03u ms (status %#x)", le16v(p + 1) & 0xfff,
                 p[3] == 0 ? "active" : p[3] == 1 ? "hold" : p[3] == 2 ? "sniff" : "?",
                 le16v(p + 4) * 625 / 1000, le16v(p + 4) * 625 % 1000, p[0]);
        return;
    case 0x0D:                                  /* QoS Setup Complete */
        if (len < 21 || (s = link_slot(h, (int)(le16v(p + 1) & 0xfff), 0)) < 0) return;
        g_tune[s].qos = p[0];
        if (!p[0]) g_tune[s].qos_lat = le32v(p + 13);
        log_line("bt %#05x: qos status %#x, service %u, latency %u us", le16v(p + 1) & 0xfff, p[0], p[4],
                 le32v(p + 13));
        return;
    case 0x0E:                                  /* Command Complete: n opcode status handle ... */
        if (len < 6) return;
        op = le16v(p + 1);
        if (op != OP_WRITE_LP && op != OP_ROLE_DISC) return;
        if ((s = link_slot(h, (int)(le16v(p + 4) & 0xfff), 0)) < 0) return;
        if (op == OP_WRITE_LP) g_tune[s].lp = p[3];
        else if (!p[3] && len >= 7) g_tune[s].role = p[6];
        log_line("bt %#05x: %s status %#x%s", le16v(p + 4) & 0xfff, op == OP_WRITE_LP ? "link policy" : "role",
                 p[3], op == OP_ROLE_DISC && len >= 7 && !p[3] ? (p[6] ? ", PS5 peripheral" : ", PS5 central") : "");
        return;
    case 0x0F:                                  /* Command Status: status n opcode */
        if (len < 4) return;
        op = le16v(p + 2);
        if (op == OP_QOS_SETUP && g_qos_slot) {
            if (p[0]) g_tune[g_qos_slot - 1].qos = p[0];
        } else if (op == OP_EXIT_SNIFF && g_es_slot) {
            g_tune[g_es_slot - 1].es = p[0];
        } else {
            return;
        }
        if (p[0]) log_line("bt: command %#06x refused (%#x)", op, p[0]);
        return;
    case 0x12:                                  /* Role Change: status address role */
        if (len < 8 || p[0] || (s = link_slot(h, 0, p + 1)) < 0) return;
        g_tune[s].role = p[7];
        log_line("bt: pad %u: PS5 now %s", s, p[7] ? "peripheral" : "central");
        return;
    }
}

/* fix6's pump reads each HCI event at rbp-0x520 (r14d bytes, host in rbx) and jumps
 * through its table; these entries come here first, keep every register fix6 uses,
 * and go on to fix6's own handler (0x7000: none; 0x7886; 0x7b14). */
#if defined(__x86_64__)
__asm__(".pushsection .text.fx_hci_stub,\"ax\",@progbits\n"
        ".globl fx_hci_none\n.hidden fx_hci_none\n"
        ".globl fx_hci_cc\n.hidden fx_hci_cc\n"
        ".globl fx_hci_cs\n.hidden fx_hci_cs\n"
        "fx_hci_none:\n"
        "    lea fx6_ev_none(%rip), %rax\n"
        "    jmp 1f\n"
        "fx_hci_cc:\n"
        "    lea fx6_ev_cc(%rip), %rax\n"
        "    jmp 1f\n"
        "fx_hci_cs:\n"
        "    lea fx6_ev_cs(%rip), %rax\n"
        "1:  push %rax\n"
        "    push %rcx\n"
        "    push %rdx\n"
        "    push %rsi\n"
        "    push %rdi\n"
        "    push %r8\n"
        "    push %r9\n"
        "    push %r10\n"
        "    push %r11\n"
        "    sub $8, %rsp\n"                    /* pump's rsp is 16-aligned: 9 pushes + 8 */
        "    lea -0x520(%rbp), %rdi\n"
        "    mov %r14d, %esi\n"
        "    mov %rbx, %rdx\n"
        "    call fx_hci_event\n"
        "    add $8, %rsp\n"
        "    pop %r11\n"
        "    pop %r10\n"
        "    pop %r9\n"
        "    pop %r8\n"
        "    pop %rdi\n"
        "    pop %rsi\n"
        "    pop %rdx\n"
        "    pop %rcx\n"
        "    pop %rax\n"
        "    jmp *%rax\n"
        ".popsection\n");
#endif

/* ---- fix22: the system's traffic on AnyPad's half of the chip -------------------
 *
 * The PS5's Bluetooth chip (USB 1286:2059) has two HCI functions; AnyPad reads the
 * first one with 40 event reads and 20 ACL reads kept pending, because the system's
 * driver reads the same endpoints and a packet goes to whichever read is first in
 * line (fix6's hci_usb: "reads kept pending to win packets from the system's
 * driver"). Whatever the system waits for on that function therefore mostly reaches
 * AnyPad, which drops it. If the DualSense's connection steps come that way, a
 * DualSense turned off and on again finds nobody answering: it keeps its white light
 * and only a restart of the PS5 (AnyPad gone) lets it back in.
 *
 * 1. Every HCI event and ACL packet AnyPad reads is looked at (through fix6's USB
 *    ops table: cmd, next_event and next_acl). One that belongs to none of AnyPad's
 *    pads is the system's: a connection request AnyPad does not take, a connection,
 *    disconnection, authentication, encryption or pairing step of an address or
 *    handle AnyPad does not have, a reply to a command AnyPad did not send in the
 *    last 10 s, completed packets or ACL data of another handle. The connection
 *    steps are logged one by one ("bt system: ...", at most 30 lines a minute), the
 *    rest is counted and summed up once a minute when something new came.
 * 2. A connection step of the system (or a reply to a link-control command AnyPad
 *    did not send) starts a pause: for 30 s AnyPad cancels its pending event reads
 *    (USB_FS_STOP) and starts none, so the system gets every event of that function,
 *    the DualSense's next try included (it tries again for a long while). The ACL
 *    reads stay while a pad of AnyPad's is connected (its input keeps flowing; its
 *    rumble and light lose their acknowledgements, which fix6 lets expire); with no
 *    pad they are cancelled too. The pause ends early when AnyPad needs the chip: a
 *    pairing search, a pad of its own not ready, a command of its own other than the
 *    periodic LE scan refresh (fix19's link tuning waits). During the pause fix6's
 *    "controller silent" probe (20 s without a packet) is kept quiet.
 * 3. At the end of a pause every link of AnyPad's that is up is asked about (Read
 *    RSSI): a pad that left during the pause had its Disconnection Complete taken by
 *    the system, and fix6 would keep its link, and the virtual pad with its last
 *    state, until the pad came back. A reply "unknown connection" (0x02) is handed to
 *    fix6 as that link's Disconnection Complete (reason 0x08), which ends it as usual.
 *    /data/anypad/btyield = 1 (the page: "Liberar o Bluetooth para o DualSense")
 *    turns the pauses off; the log stays. */
#ifndef YIELD_FILE
#define YIELD_FILE "/data/anypad/btyield"
#endif
#define YIELD_MS    30000L              /* one pause */
#define SENT_N      16
#define SENT_MS     10000L              /* a reply later than this is not taken as AnyPad's */
#define CTX_BUSY    0x11708             /* usb_ctx: busy[transfer], u8 */
#define CTX_NEV     0x11748             /* usb_ctx: event reads op_pump keeps pending */
#define CTX_NACL    0x1174c             /* usb_ctx: ACL reads (transfers N_EVENT_RD..) */
#define CTX_DEAD    0x11750             /* usb_ctx: the transport is lost */
#define CTX_EVLEN   0x33f78             /* usb_ctx: length of an event read */
#define ACL_RD_LEN  0x44c
#define N_EVENT_RD  40
#define H_CTX       0x8                 /* host_t: hci.ctx (hci.ops at 0) */
#define H_LAST_RX   0x7438              /* host_t: ms of the last packet that came in */
#define L_READY     0x580               /* link_t: ready */
#define FS_STOP     0x800155c1UL        /* USB_FS_STOP: _IOW('U', 193, uint8_t) */

extern int fx6_op_cmd(void *ctx, unsigned op, const void *p, int len) HIDDEN;
extern int fx6_op_next_event(void *ctx, uint8_t *out, int max) HIDDEN;
extern int fx6_op_next_acl(void *ctx, uint8_t *out, int max) HIDDEN;
extern int fx6_xfer_start(void *ctx, int index, int length) HIDDEN;
extern const uint8_t *fx6_db_find(void *h, const uint8_t *addr) HIDDEN;
extern const char *fx6_addr_str(const uint8_t *addr) HIDDEN;
extern int (*const got_ioctl)(int, unsigned long, ...) HIDDEN;
extern int *(*const got___error)(void) HIDDEN;

typedef struct { long t; unsigned op; } sent_cmd;

static sent_cmd g_sent[SENT_N];
static int g_sent_i;
static int g_yld, g_yld_known;          /* btyield: 0 pauses (default), 1 never */
static long g_y_until;                  /* ms: the pause ends then (0: no pause) */
static long g_stop_check;               /* verify USB_FS_STOP after the next reap */
static int g_stop_retries;
static long g_resume_until;
static int g_wait_report;              /* log the first decoded input after a window */
static long g_auto_after;               /* 1.0.2: no automatic connection window before this */
static long g_recheck;                  /* next link check after a silent DS4 */
static int g_checks_left;
static int g_y_nev, g_y_nacl;           /* reads to give back (0: none taken) */
static unsigned g_y_n;                  /* pauses so far */
static unsigned g_sys_ev, g_sys_acl, g_oth_ev, g_oth_acl;
static unsigned g_sys_kind[6];          /* connection, request, disconnection, security, reply, completed */
static unsigned g_sys_op[4], g_sys_opn[4];     /* replies to commands AnyPad did not send */
static unsigned g_sys_hd[3], g_sys_hdn[3];     /* ACL handles that are not AnyPad's */
static unsigned g_sum_seen;
static long g_sum_t, g_lines_t;
static int g_lines;
static uint8_t g_gone[4 * 6];           /* Disconnection Complete events made for links found gone */
static int g_gone_n;
static unsigned g_ask_hd[4];            /* links asked about at the end of a pause */
static long g_ask_t[4];
/* 1.0.2: the PS5's own log, watched all the time (see dw_tick) */
static int g_dw_on;                     /* 0 not yet, 1 on, -1 the log is not readable */
static uint64_t g_dw_dev;               /* the controller the PS5 added during the last window (0: none) */
static int g_ps_known, g_ps_n;          /* the PS5's own controllers that are on: known; how many */
static uint64_t g_ps_dev[4];
static void dw_tick(const uint8_t *c);
/* 1.0.2: windows (see window_open) and what goes with them */
enum { WINDOW_NONE, WINDOW_SETUP, WINDOW_CLOSE, WINDOW_PAGE, WINDOW_OFF, WINDOW_EVENTS, WINDOW_REQUEST, WINDOW_MENU,
       WINDOW_AGAIN };
static int g_ds_reason;                 /* of the window that is open, or was the last */
static int g_win_ds4;                   /* it came from the DS4 guard and goes back to it */
static long g_win_t;                    /* ms: when it opened */
static int g_win_miss;                  /* automatic connection windows in a row without a controller */
static long g_off_t, g_add_t;           /* ms: the PS5 turned a controller off / added one (0: not yet) */
static long g_setup_t, g_close_t, g_cut_t;
static int g_close_hd;                  /* the link whose closing answer AnyPad took, + 1 */
static int g_cut_hd;                    /* the link AnyPad closes once the PS5 gets the events, + 1 */
static uint8_t g_rej[6];                /* the connection request it refuses then (g_rej_on) */
static int g_rej_on;
static long g_rej_t;
static int g_kick;                      /* 1: a command of AnyPad's is due, for its answer; 2: scan enable */
static unsigned g_cuts;
static uint32_t g_ec_last;              /* the chip's bus: interrupt transfers done (see events_tick) */
static int g_ec_state;                  /* 0 first look, 1 counting, -1 off */
static int g_ec_own, g_ec_false;
static long g_ec_at[2], g_ec_busy, g_ec_own_t;
static int window_open(int reason);
static int lost_step(int hd, int reason, long t);
/* 1.0.3: the PS5 no longer reads its controllers' data (see ps_stopped) */
static int g_ps_dead;
static long g_acl_t;                    /* ms: AnyPad's data reads began (0: looked at already) */
static int g_acl_n;                     /* packets of the PS5's that were waiting for them */

#define OP_READ_RSSI 0x1405
int fx_op_cmd(void *ctx, unsigned op, const void *p, int len);

/* ---- fix23: AnyPad on the other half of the chip ---------------------------------
 *
 * fix22's log showed why the DualSense could not come back: on this PS5 (chip USB
 * 1286:2059) the system runs the DualSense on the chip's FIRST HCI function, the one
 * AnyPad always read (on the chip fix6 was written for, 0e8d:3603, the system uses
 * the second one). AnyPad's 40 event reads took most of what the system waited for
 * there: replies to its own commands (Write Scan Enable) and the DualSense's
 * Disconnection Complete (handle 0x001, AnyPad's DS4 had 0x002). The system's
 * Bluetooth then waits for ever: the DualSense keeps its white light and nothing
 * connects until the PS5 restarts. fix22's pauses came too late: the event that
 * mattered was already taken.
 *
 * 1. hci_usb_open's choice (fix6 takes f[0], the first function) comes to
 *    fx_pick_fn, which swaps the function it picks into f[0]. /data/anypad/btfunc:
 *    1 = the first function (as up to fix22), 2 = the second; 0 or none = automatic:
 *    on a 1286 (Marvell) chip with two functions the second one, and on the next try
 *    the first again if the second gave no answer (tries alternate); once Bluetooth
 *    was up, its function stays for later openings. Other chips: the first, as before.
 * 2. fix6 sends a command as a class request to the device with wIndex = the
 *    interface. Whether this chip sends such a request to the second function is not
 *    known, so for the second function a command first goes as a request to the
 *    interface (bmRequestType 0x21). If the chip refuses that form, the command goes
 *    again at once as a request to the device (0x20), and so do the next ones ("usb:
 *    ... refuses ..."). If a command gets no reply and is sent again, it goes in the
 *    other form, until a reply shows which one reaches the function ("usb: ...
 *    answers ..."); then that one stays. fix6's host_open sends its first commands
 *    before g_host is set, so a reply to one of AnyPad's commands is recognized
 *    without g_host (sys_event); the first one is Read Buffer Size (0x1005).
 * 3. Once Bluetooth is up, fix6's diag describes the chip once (every interface and
 *    endpoint, and which driver holds each); the first Read Scan Enable reply is
 *    logged ("scan enable at start": 0 = this function was idle). */
#ifndef FUNC_FILE
#define FUNC_FILE "/data/anypad/btfunc"
#endif
#define HF_SIZE     0x1c                /* fix6's hci_function: iface, ep events, ACL in, ACL out, ... */
#define CTX_DD_VID  0x340b0             /* usb_ctx: idVendor of the device descriptor */
#define CTX_DD_OK   0x340bc             /* usb_ctx: the device descriptor was read */
#define UCR_RT      13                  /* usb_ctl_request: ucr_request.bmRequestType */

extern void fx6_op_diag(void *ctx) HIDDEN;

static int g_fn_set, g_fn_known;        /* btfunc: 0 automatic, 1 the first function, 2 the second */
static int g_fn_pick, g_fn_good;        /* function of this opening / Bluetooth came up on, + 1 */
static int g_fn_tries, g_fn_n;          /* openings so far; functions in the chip */
static int g_rt, g_rt_ok, g_rt_sent;    /* second function: request type, it was answered, commands sent */
static int g_rt_no21;                  /* the chip refused 0x21: 0x20 only */
static int g_scan_seen;
static uint8_t g_rep_last[PREC_SLOTS];  /* full DS4 report counter + 1 (0: no previous counter) */

/* USB can be reopened after a failed attempt or resume. The new instance has
 * its own transfers, clock window and command replies. Never restart old reads. */
static void reset_transport(void)
{
    memset(g_rep_last, 0, sizeof g_rep_last);
    g_y_until = g_last_command = g_stop_check = g_recheck = 0;
    g_acl_t = g_look_t = 0;
    g_wait_report = 0;
    g_resume_until = g_auto_after = 0;
    g_off_t = g_add_t = g_setup_t = 0;
    g_close_hd = g_cut_hd = g_rej_on = g_kick = g_win_miss = 0;
    if (g_ec_state > 0) g_ec_state = 0;
    g_dw_on = 0;                        /* the log watch starts over with the new instance */
    g_checks_left = 0;
    g_guard = g_y_nev = g_y_nacl = 0;
    g_listen_end = -1;
    g_sent_i = g_gone_n = 0;
    g_scan_host = 0;
    memset(g_sent, 0, sizeof g_sent);
    memset(g_ask_t, 0, sizeof g_ask_t);
    memset(g_tune, 0, sizeof g_tune);
    memset(g_out, 0, sizeof g_out);
    for (int s = 0; s < PREC_SLOTS; ++s) {
        g_prec[s].t_last = 0;
        tp_clear(s);
    }
}

static void first_open(void);

void fx_pick_fn(uint8_t *f, int n)
{
    const char *why = "automatic";
    int k = 0, i;
    uint8_t t;

    first_open();
    reset_transport();
    if (!g_fn_known) { g_fn_set = read_num(FUNC_FILE, 2); g_fn_known = 1; }
    g_fn_n = n;
    g_fn_tries++;
    /* The Fix23 capture shows DualSense input on interface 2 and a timeout
     * there for Read Buffer Size. An old btfunc=2 must not reopen that pipe. */
    g_shared = *(int *)(fx6_g_ctx + CTX_DD_OK) &&
               le32v(fx6_g_ctx + CTX_DD_VID) == 0x20591286u;
    if (g_shared) {
        if (n > 1 && f[0] && !f[HF_SIZE]) k = 1;
        why = "1.0: 1286:2059 shared HCI, DualSense data on interface 2";
    } else if (n > 1) {
        if (g_fn_set) {
            k = g_fn_set - 1;
            why = "chosen on the page";
        } else if (g_fn_good) {
            k = g_fn_good - 1;
            why = "Bluetooth worked on it";
        } else if (*(int *)(fx6_g_ctx + CTX_DD_OK) && le16v(fx6_g_ctx + CTX_DD_VID) == 0x1286) {
            k = g_fn_tries & 1;
            why = k ? "automatic: on this chip the system uses the first" : "automatic: the second gave no answer";
        }
    }
    for (i = 0; k && i < HF_SIZE; i++) {
        t = f[i];
        f[i] = f[k * HF_SIZE + i];
        f[k * HF_SIZE + i] = t;
    }
    g_fn_pick = k + 1;
    g_rt = 0x21;
    g_rt_ok = g_rt_sent = g_scan_seen = g_rt_no21 = 0;
    log_line("usb: AnyPad uses HCI function %d of %d, interface %d (%s)", k, n, f[0], why);
}

/* hci_usb_open calls this where it read f[0]: it needs f[0]'s interface in eax, its
 * ACL in and out endpoints in cx and its event endpoint in dl */
#if defined(__x86_64__)
__asm__(".pushsection .text.fx_use_fn,\"ax\",@progbits\n"
        ".globl fx_use_fn\n"
        ".hidden fx_use_fn\n"
        "fx_use_fn:\n"
        "    push %rbx\n"
        "    mov %rdi, %rbx\n"
        "    call fx_pick_fn\n"
        "    mov (%rbx), %eax\n"
        "    movzwl 5(%rbx), %ecx\n"
        "    movzbl 4(%rbx), %edx\n"
        "    pop %rbx\n"
        "    ret\n"
        ".popsection\n");
#endif

/* op_cmd's USB_DO_REQUEST: a command for the second function goes in the form of 2. */
int fx_cmd_ioctl(int fd, unsigned long rq, uint8_t *req)
{
    int r;

    if (g_shared || g_fn_pick < 2) return got_ioctl(fd, rq, req);
    req[UCR_RT] = (uint8_t)g_rt;
    r = got_ioctl(fd, rq, req);
    if (r && !g_rt_ok && !g_rt_no21) {  /* refused: the other form */
        g_rt ^= 1;
        req[UCR_RT] = (uint8_t)g_rt;
        r = got_ioctl(fd, rq, req);
        if (!r && g_rt == 0x20) {       /* the chip takes no request to the interface */
            g_rt_no21 = 1;
            log_line("usb: HCI function %d: the chip refuses commands sent to its interface (0x21); "
                     "they go to the device (0x20)", g_fn_pick - 1);
        }
    }
    return r;
}

/* a reply to one of AnyPad's commands (p: n op(2) st value, for a Command Complete):
 * the form that reached the second function stays; the first Read Scan Enable reply
 * of this opening is logged */
static void own_answer(unsigned op, const uint8_t *p)
{
    if (!g_shared && g_fn_pick > 1 && !g_rt_ok) {
        g_rt_ok = 1;
        log_line("usb: HCI function %d answers commands sent to the %s (%#x)", g_fn_pick - 1,
                 g_rt & 1 ? "interface" : "device", g_rt);
    }
    if (op == 0x0c19 && p && !g_scan_seen) {
        g_scan_seen = 1;
        log_line("controller: scan enable at start %#x (status %#x)", p[4], p[3]);
    }
}

static void yld_known(void)
{
    if (!g_yld_known) { g_yld = read_num(YIELD_FILE, 1); g_yld_known = 1; }
}

static int sys_line_ok(long t)          /* at most 30 lines a minute */
{
    if (t - g_lines_t >= 60000 || t - g_lines_t < 0) { g_lines_t = t; g_lines = 0; }
    return g_lines++ < 30;
}

static void note(unsigned *key, unsigned *cnt, int n, unsigned v)
{
    int i;
    for (i = 0; i < n; i++) {
        if (cnt[i] && key[i] == v) { cnt[i]++; return; }
        if (!cnt[i]) { key[i] = v; cnt[i] = 1; return; }
    }
}

/* fix6 takes a connection request only for an ACL link of a saved classic pad that is
 * not a DualSense (or DualSense Edge), or of an address it has a link with */
static int own_request(uint8_t *h, const uint8_t *p)
{
    const uint8_t *r;
    unsigned vid, pid;

    if (p[9] != 1) return 0;
    if (link_slot(h, 0, p) >= 0) return 1;
    if (!(r = fx6_db_find(h, p)) || r[0x1c]) return 0;
    vid = le16v(r + 0x18);
    pid = le16v(r + 0x1a);
    return !(vid == 0x054c && (pid == 0x0ce6 || pid == 0x0df2));
}

static int own_reply(unsigned op, long t)
{
    int i;
    for (i = 0; i < SENT_N; i++)
        if (g_sent[i].t && g_sent[i].op == op && t - g_sent[i].t <= SENT_MS && t - g_sent[i].t >= 0) {
            g_sent[i].t = 0;
            return 1;
        }
    return 0;
}

/* 2: AnyPad needs the chip now (a pairing search, a link of its own not ready);
 * 1: a link of its own is up; 0: none */
static int own_state(uint8_t *h)
{
    int s, st = 0;

    if (now_ms() < H_PAIR_UNTIL(h)) return 2;
    for (s = 0; s < PREC_SLOTS; s++) {
        uint8_t *L = link_at(h, s);
        if (!*(int *)L) continue;
        if (!*(int *)(L + L_READY)) return 2;
        st = 1;
    }
    return st;
}

static int pending_reads(const uint8_t *c, int n)
{
    int pending = 0;
    for (int i = 0; i < n; i++) pending += c[CTX_BUSY + i] != 0;
    return pending;
}

static void stop_reads(uint8_t *c, int first, int n)
{
    int i, failures = 0;
    uint8_t ix;

    for (i = 0; i < n; i++) {
        ix = (uint8_t)(first + i);
        if (c[CTX_BUSY + ix] && got_ioctl(*(int *)c, FS_STOP, &ix)) failures++;
    }
    if (failures) log_line("bt: USB_FS_STOP failed for %d of %d reads (first %d)", failures, n, first);
}

/* the reads given back start at once (what op_pump would start at its next call), so
 * the reply to a command AnyPad sends right after finds them waiting */
static void give_back(uint8_t *c, int ctx_n, int n, int first, int len)
{
    int i;

    *(int *)(c + ctx_n) = n;
    if (ctx_n == CTX_NACL) {
        g_acl_t = now_ms();
        g_acl_n = 0;
    }
    if (*(int *)(c + CTX_DEAD)) return;
    for (i = 0; i < n; i++)
        if (!c[CTX_BUSY + first + i]) fx6_xfer_start(c, first + i, len);
}

/* every link of AnyPad's that is up: Read RSSI (its reply is looked at in sys_event) */
static int check_links(uint8_t *c)
{
    uint8_t *h = fx6_g_host, *L, p[2];
    unsigned hd;
    int s, n = 0;
    long t = now_ms();

    if (!h || !c || *(int *)(c + CTX_DEAD)) return 0;
    for (s = 0; s < PREC_SLOTS; s++) {
        L = link_at(h, s);
        if (!*(int *)L || !*(int *)(L + 0xc)) continue;
        hd = *(unsigned *)(L + 0x10) & 0xfff;
        g_ask_hd[s] = hd;
        g_ask_t[s] = t ? t : 1;
        p[0] = (uint8_t)hd;
        p[1] = (uint8_t)(hd >> 8);
        fx_op_cmd(c, OP_READ_RSSI, p, 2);
        n++;
    }
    return n;
}

/* a reply "unknown connection" for a link AnyPad asked about and fix6 still has: its
 * Disconnection Complete is made here and handed to fix6 by the next fx_op_next_event */
static void link_gone(uint8_t *h, unsigned hd, unsigned st, long t)
{
    int s, i;
    uint8_t *e;

    for (s = 0; s < PREC_SLOTS; s++)
        if (g_ask_t[s] && g_ask_hd[s] == hd && t - g_ask_t[s] <= SENT_MS && t - g_ask_t[s] >= 0) break;
    if (s == PREC_SLOTS) return;
    g_ask_t[s] = 0;
    if (st != 0x02 || (s = link_slot(h, (int)hd, 0)) < 0 || g_gone_n >= 4) return;
    for (i = 0; i < g_gone_n; i++)
        if ((g_gone[i * 6 + 3] | (unsigned)g_gone[i * 6 + 4] << 8) == hd) return;
    e = g_gone + g_gone_n++ * 6;
    e[0] = 0x05;
    e[1] = 4;
    e[2] = 0;
    e[3] = (uint8_t)hd;
    e[4] = (uint8_t)(hd >> 8);
    e[5] = 0x08;                        /* connection timeout */
    log_line("bt: pad link %#05x (slot %d) is gone; its disconnection went to the system during the pause", hd, s);
}

/* 1.0.2: what a window that ends leaves behind. Two connection windows in a row that
 * brought no controller: something else is calling, so for a minute a window by itself is
 * short and rare (see lost_step). Only the PS5's log tells whether one came. */
static void window_over(long t)
{
    int r = g_ds_reason;

    if (g_listen_end > g_win_t) g_listen_end += t - g_win_t;    /* the search for a saved pad goes on */
    if (g_dw_dev) {
        g_win_miss = g_ec_false = 0;
        g_auto_after = 0;
        return;
    }
    if (g_dw_on < 0 || (r != WINDOW_SETUP && r != WINDOW_REQUEST && r != WINDOW_EVENTS)) return;
    if (r == WINDOW_EVENTS && ++g_ec_false >= 3) {
        g_ec_state = -1;
        log_line("bt: 1.0.2 three windows by the event counter brought no controller: counter off");
    }
    if (++g_win_miss >= 2) {
        g_win_miss = 0;
        g_auto_after = t + 60000;
    }
}

static void yield_end(uint8_t *c, const char *why)
{
    int n, was_guard = g_guard;

    if (!g_y_until) return;
    if (was_guard == GUARD_FULL) window_over(now_ms());
    g_wait_report = 0;
    g_y_until = g_stop_check = g_resume_until = 0;
    g_guard = GUARD_OFF;
    if (c && g_y_nev) give_back(c, CTX_NEV, g_y_nev, 0, *(int *)(c + CTX_EVLEN));
    if (c && g_y_nacl) give_back(c, CTX_NACL, g_y_nacl, N_EVENT_RD, ACL_RD_LEN);
    g_y_nev = g_y_nacl = 0;
    n = was_guard && was_guard != GUARD_FULL ? 0 : check_links(c);
    log_line("bt: pause %u over (%s): AnyPad reads the chip again%s", g_y_n, why,
             n ? "; asking the chip about its pads' links" : "");
}

static void yield_start(uint8_t *h, unsigned code, int guard)
{
    uint8_t *c = *(uint8_t **)(h + H_CTX);
    int st, n;

    yld_known();
    if (g_yld || g_y_until || !c || (g_ps_dead && !guard) || (st = own_state(h)) == 2) return;
    n = *(int *)(c + CTX_NEV);
    if (n <= 0 || n > N_EVENT_RD) return;
    g_guard = guard;
    g_y_until = guard ? -1 : now_ms() + YIELD_MS;
    if (!g_y_until) g_y_until = 1;
    g_y_n++;
    g_y_nev = n;
    g_kick = 1;
    *(int *)(c + CTX_NEV) = 0;
    stop_reads(c, 0, n);
    n = *(int *)(c + CTX_NACL);
    if (!st && n > 0 && n <= 20) {
        g_y_nacl = n;
        *(int *)(c + CTX_NACL) = 0;
        stop_reads(c, N_EVENT_RD, n);
    }
    if (guard) {
        g_stop_retries = 2;
        g_stop_check = now_ms() + 250;
        log_line("bt: 1.0 %s: releasing %d event reads to PS5, %d ACL reads active",
                 guard == GUARD_DS4 ? "DS4" : "idle", g_y_nev, *(int *)(c + CTX_NACL));
        return;
    }
    log_line("bt: pause %u (system's %s %#06x): for 30 s AnyPad leaves the chip's events%s to the system",
             g_y_n, code >> 8 ? "reply" : "event", code, g_y_nacl ? " and data" : "");
}

static void note_sent(unsigned op)
{
    long t = now_ms();
    g_sent[g_sent_i].t = t ? t : 1;
    g_sent[g_sent_i].op = op & 0xffff;
    g_sent_i = (g_sent_i + 1) % SENT_N;
}

/* fix6's USB ops table (k_usb_ops, R_X86_64_RELATIVE entries) points here */
static void note_sent(unsigned op);
int fx_op_cmd(void *ctx, unsigned op, const void *p, int len)
{
    uint8_t *h = fx6_g_host, cp[25];
    int ok;

    if (!g_shared && g_fn_pick > 1 && !g_rt_ok && !g_rt_no21 && g_rt_sent++) g_rt ^= 1;
    if (g_y_until && (g_guard || (op != 0x200c && op != 0x200b && op != 0x1005)))
        yield_end(ctx, "AnyPad sends a command");
    /* Marvell 1286:2059 rejects LE Create Connection (0x200d) and Classic auth/connect
     * with 0x0c while Classic Inquiry (0x0401) or a stale LE scan/connect is active. */
    if (op == 0x200d || op == 0x0405 || op == 0x0411) {
        if (h && *(int *)(h + 0x7420)) {
            fx6_op_cmd(ctx, 0x0402, 0, 0);
            note_sent(0x0402);
            *(int *)(h + 0x7420) = 0;
            *(long *)(h + 0x7408) = 0;
            *(long *)(h + 0x7410) = now_ms() + 3000;
        }
        if (op == 0x200d) {
            g_scan_mode = SCAN_UNKNOWN;
            if (g_le_0c) {
                static const uint8_t off2[2] = { 0, 0 };
                fx6_op_cmd(ctx, 0x200e, 0, 0);
                note_sent(0x200e);
                fx6_op_cmd(ctx, 0x200c, off2, 2);
                note_sent(0x200c);
                g_le_0c = 0;
            }
            if (p && len == 25) {
                memcpy_small(cp, p, 25);
                if (le16v(cp + 13) == 6 && le16v(cp + 15) == 6) {
                    cp[15] = 12; cp[16] = 0;   /* 7.5..15.0 ms */
                    cp[19] = 0x2c; cp[20] = 1; /* 3.0 s supervision timeout */
                    p = cp;
                }
            }
        }
    }
    ok = fx6_op_cmd(ctx, op, p, len);
    if (!ok) return ok;
    g_last_command = now_ms();
    note_sent(op);
    return ok;
}

/* 1.0.2: AnyPad's own packets to its pads (rumble, lights): the chip answers each with an
 * event, which is not one of the PS5's (events_tick) */
extern int fx6_op_acl_send(void *ctx, const uint8_t *pkt, int len) HIDDEN;

int fx_op_acl_send(void *ctx, const uint8_t *pkt, int len)
{
    g_ec_own++;
    g_ec_own_t = now_ms();
    return fx6_op_acl_send(ctx, pkt, len);
}

static void sys_event(const uint8_t *ev, int n)
{
    uint8_t *h = fx6_g_host;
    const uint8_t *p = ev + 2, *a;
    int len = ev[1], kind = -1, strong = 0, i;
    unsigned op = 0, code = ev[0];
    long t;

    if (len + 2 > n) return;
    t = now_ms();
    if (code == 0x0E || code == 0x0F) {         /* a reply: n op(2) st... (Complete), st n op(2) (Status) */
        if (len < (code == 0x0E ? 3 : 4)) return;
        op = le16v(code == 0x0E ? p + 1 : p + 2);
        if (h && code == 0x0E && op == OP_READ_RSSI && len >= 6)    /* n op(2) st hd(2) rssi */
            link_gone(h, le16v(p + 4) & 0xfff, p[3], t);
        if (op == 0x200d) {
            unsigned st = code == 0x0E ? (len > 3 ? p[3] : 0) : p[0];
            g_le_0c = st == 0x0c;
        }
        if (op && own_reply(op, t)) {           /* AnyPad's own, also while fix6's host_open runs (fix23) */
            own_answer(op, code == 0x0E && len >= 5 ? p : 0);
            if (h) g_oth_ev++;
            return;
        }
    }
    if (!h) return;
    switch (code) {
    case 0x03:                                  /* Connection Complete: st hd(2) addr type enc */
        if (len < 11 || link_slot(h, 0, p + 3) >= 0) break;
        kind = 0; strong = 1;
        if (sys_line_ok(t))
            log_line("bt system: connection %s, handle %#05x, status %#x, type %u", fx6_addr_str(p + 3),
                     le16v(p + 1) & 0xfff, p[0], p[9]);
        if (!p[0] && p[9] == 1 && lost_step((int)(le16v(p + 1) & 0xfff), WINDOW_REQUEST, t)) strong = 0;
        break;
    case 0x04:                                  /* Connection Request: addr class(3) type */
        if (len < 10 || own_request(h, p)) break;
        kind = 1; strong = 1;
        if (sys_line_ok(t))
            log_line("bt system: connection request from %s, class %06x, type %u", fx6_addr_str(p),
                     p[6] | p[7] << 8 | p[8] << 16, p[9]);
        /* a controller (a peripheral) for the PS5, which does not know that it called: refused
         * at once instead of left hanging for 36 s (fix23 2571891..2607748) */
        if (g_shared && p[9] == 1 && (p[7] & 0x1f) == 5) {
            memcpy_small(g_rej, p, 6);
            g_rej_on = 1;
            g_rej_t = t;
            if (lost_step(-1, WINDOW_REQUEST, t)) strong = 0;
        }
        break;
    case 0x05:                                  /* Disconnection Complete: st hd(2) reason */
        if (len < 4 || link_slot(h, (int)(le16v(p + 1) & 0xfff), 0) >= 0) break;
        kind = 2; strong = 1;
        if (sys_line_ok(t))
            log_line("bt system: disconnection, handle %#05x, reason %#x, status %#x", le16v(p + 1) & 0xfff,
                     p[3], p[0]);
        break;
    case 0x06: case 0x08: case 0x30:            /* authentication, encryption: st hd(2) */
        if (len < 3 || link_slot(h, (int)(le16v(p + 1) & 0xfff), 0) >= 0) break;
        kind = 3; strong = 1;
        break;
    case 0x16: case 0x17: case 0x18: case 0x31: case 0x32: case 0x33: case 0x36:   /* pairing: addr */
        a = code == 0x36 ? p + 1 : p;
        if (len < (int)(a - p) + 6 || link_slot(h, 0, a) >= 0) break;
        kind = 3; strong = 1;
        if (sys_line_ok(t)) log_line("bt system: security event %#04x for %s", code, fx6_addr_str(a));
        break;
    case 0x0E: case 0x0F:                       /* a reply to a command AnyPad did not send */
        if (!op) break;
        kind = 4;
        note(g_sys_op, g_sys_opn, 4, op);
        if ((op >> 10) != 1) break;             /* link control (OGF 1): connections, pairing */
        code = op; strong = 1;
        if (sys_line_ok(t))
            log_line("bt system: reply to a command AnyPad did not send: %#06x, status %#x", op,
                     ev[0] == 0x0E ? (len > 3 ? p[3] : 0) : p[0]);
        break;
    case 0x13:                                  /* Number Of Completed Packets: n (hd(2) count(2))... */
        for (i = 0; 1 + 4 * i + 4 <= len && i < p[0]; i++)
            if (link_slot(h, (int)(le16v(p + 1 + 4 * i) & 0xfff), 0) < 0) kind = 5;
        break;
    }
    if (kind < 0) { g_oth_ev++; return; }
    g_sys_ev++;
    g_sys_kind[kind]++;
    if (strong) yield_start(h, code, GUARD_OFF);
}

int fx_op_next_event(void *ctx, uint8_t *out, int max)
{
    int n, i;

    if (g_gone_n && max >= 6) {                 /* a link found gone: its Disconnection Complete */
        for (i = 0; i < 6; i++) out[i] = g_gone[i];
        for (i = 0; i < (g_gone_n - 1) * 6; i++) g_gone[i] = g_gone[i + 6];
        g_gone_n--;
        return 6;
    }
    n = fx6_op_next_event(ctx, out, max);
    if (n > 0) arrived();
    if (n >= 2) sys_event(out, n);
    return n;
}

static unsigned g_ds_n;
static long g_ds_ms;                    /* length of the current window */
static unsigned g_rep_basic, g_rep_full, g_rep_gap;

static int is_ds4(const uint8_t *id)
{
    unsigned pid = le16v(id + 2);
    return le16v(id) == 0x054c && (pid == 0x05c4 || pid == 0x09cc);
}

/* On this DS4 the basic 0x01 field stays constant. Treat it as unsequenced.
 * For 0x11 only, count forward skips modulo 64, ignoring duplicate values. */
static void rep_count(int s, const uint8_t *p, int n)
{
    if (n <= 9 || p[8] != 0xa1 || s >= PREC_SLOTS || !is_ds4(link_at(fx6_g_host, s) + 0x64)) return;
    if (p[9] == 0x01 && n > 16) {
        g_rep_basic++;
        g_rep_last[s] = 0;
    } else if (p[9] == 0x11 && n > 18) {
        unsigned next = (p[18] >> 2u) + 1;
        unsigned delta = (next - g_rep_last[s]) & 63u;
        if (g_rep_last[s] && delta) g_rep_gap += delta - 1;
        g_rep_last[s] = (uint8_t)next;
        g_rep_full++;
    }
}

/* Require a complete, point-to-point signalling frame and check the first
 * command's declared length before using its fields. Ignore continuations. */
static int window_signal(const uint8_t *p, int n)
{
    if (n < 14 || (p[1] & 0xd0) || le16v(p + 2) != (unsigned)n - 4 ||
        le16v(p + 4) != (unsigned)n - 8 || !p[9]) return 0;
    unsigned len = le16v(p + 10);
    if (len > (unsigned)n - 12) return 0;
    switch (p[8]) {
    case 0x07:  /* Disconnection Response, both endpoints are dynamic CIDs */
        return len == 4 && le16v(p + 12) >= 0x40 && le16v(p + 14) >= 0x40 ? WINDOW_CLOSE : WINDOW_NONE;
    case 0x02: return len == 4 ? WINDOW_SETUP : WINDOW_NONE;
    case 0x03: return len == 8 ? WINDOW_SETUP : WINDOW_NONE;
    case 0x04: return len >= 4 ? WINDOW_SETUP : WINDOW_NONE;
    case 0x05: return len >= 6 ? WINDOW_SETUP : WINDOW_NONE;
    case 0x0a: return len == 2 ? WINDOW_SETUP : WINDOW_NONE;
    case 0x0b: return len >= 4 ? WINDOW_SETUP : WINDOW_NONE;
    default: return WINDOW_NONE;
    }
}

static void channel_closed(unsigned hd, long t);
static void ps_stopped(void);

static void sys_acl(const uint8_t *p, int n, unsigned hd)
{
    unsigned long v = 0;
    unsigned cid = 0;
    long t = now_ms();
    int i;

    if (n >= 8 && (p[1] & 0x30) != 0x10) cid = le16v(p + 6);
    for (i = 8; i < 16; i++) v = v << 8 | (i < n ? p[i] : 0);
    if (sys_line_ok(t))
        log_line("bt system ACL: handle %#05x pb %u, %d bytes, channel %#06x: %016lx", hd, p[1] >> 4 & 3u, n, cid, v);
    if (g_acl_t) {                      /* was it waiting? (see ps_stopped) */
        if (t - g_acl_t > 5 || (!g_acl_n && cid != 1)) g_acl_t = 0;
        else if (++g_acl_n > 1) ps_stopped();
    }
    if (cid != 1 || !(i = window_signal(p, n))) return;
    if (i == WINDOW_CLOSE) {
        channel_closed(hd, t);
    } else {
        g_setup_t = t;
        /* the first packet of all (0x02) is never repeated; a lost configuration request is
         * (fix25 2093323: the DualSense went on by itself) */
        lost_step(p[8] == 0x02 ? (int)hd : -1, WINDOW_SETUP, t);
    }
}

int fx_op_next_acl(void *ctx, uint8_t *out, int max)
{
    int n = fx6_op_next_acl(ctx, out, max), s;
    unsigned hd;

    if (n > 0) arrived();
    if (n >= 4 && fx6_g_host) {
        hd = le16v(out) & 0xfff;
        s = link_slot(fx6_g_host, (int)hd, 0);
        if (s >= 0) {
            g_oth_acl++;
            rep_count(s, out, n);
        } else {
            g_sys_acl++;
            note(g_sys_hd, g_sys_hdn, 3, hd);
            sys_acl(out, n, hd);
        }
    }
    return n;
}

/* Leave automatic discovery intact when waiting for a different kind of pad.
 * A DS4 streams reports even when no one is pressing a button. A gap in those
 * reports lets us detect power-off without competing for disconnect events. */
static int ds4_only(uint8_t *h)
{
    int count = *(int *)(h + 0x5d8);
    if (count < 0 || count > 16) return 0;
    for (int i = 0; i < count; i++) {
        const uint8_t *pad = h + 0x238 + i * 0x3a;
        if (pad[0x1c] || !is_ds4(pad + 0x18)) return 0;
    }
    return 1;
}

/* Never let a missed disconnection keep the last button/stick state held. */
static void neutralize(int slot)
{
    union { pad_state state; uint8_t raw[0x40]; } center;
    memset(&center, 0, sizeof center);
    center.state.lx = center.state.ly = center.state.rx = center.state.ry = 128;
    memset(&g_out[slot], 0, sizeof g_out[slot]);
    tp_clear(slot);
    fx6_vpad_update(slot, &center.state);
}

/* 1.0.2: a DS4 sends all the time, so a second without a report means out of range or a
 * flat battery. fix6 keeps a pad's last state until the chip gives the link up, about
 * 20 s: a stick held forward went on alone. With the DS4 guard on desired_guard centres
 * it; this does it everywhere else (another chip, btyield = 1, another kind of pad
 * connected too). Only a DS4 that showed it sends all the time (same): one that reports
 * only changes is just being held still. */
static void quiet_ds4(uint8_t *h, long t)
{
    for (int s = 0; s < PREC_SLOTS; s++) {
        uint8_t *L = link_at(h, s);
        if (!g_out[s].t_sent || t - g_prec[s].t_last < QUIET_US || g_prec[s].same < SAME_N ||
            !*(int *)L || !*(int *)(L + 0xc) || !is_ds4(L + 0x64)) continue;
        log_line("bt: pad %d sent nothing for 1 s: centred until it is back", s + 1);
        neutralize(s);
    }
}

/* 1.0.1: before the DualSense's window, no link of AnyPad's keeps a reserved share of
 * the radio (only btlink = 2 reserves it). A guaranteed request that was sent and not
 * refused is undone, also when its answer went to the PS5 (the DS4 guard was already
 * on). The command goes straight to the USB op: through fx_op_cmd it would end the
 * DS4 guard; its reply goes to the PS5. */
static void qos_relax(uint8_t *c)
{
    g_coexist = 1;
    for (int s = 0; s < PREC_SLOTS; s++) {
        tune_slot *u = &g_tune[s];
        uint8_t p[20];
        if (!u->handle || u->qos_try || u->step < 5 || u->qos > 0) continue;   /* none asked, or refused */
        p[0] = (uint8_t)u->handle;
        p[1] = (uint8_t)(u->handle >> 8);
        qos_params(p, 0);
        u->qos_try = 1;
        u->qos = -1;
        log_line("bt: 1.0.1 handle %#05x: QoS back to best effort for the DualSense (%d)", u->handle,
                 fx6_op_cmd(c, OP_QOS_SETUP, p, 20));
    }
}

/* ---- 1.0.2: languages ---------------------------------------------------------------
 *
 * The web page is written in Portuguese. For any other language it reads one small file
 * before it draws, /idiomas/xx.js. The lines AnyPad puts on the PS5's screen come in the
 * same languages: the page says which one the PS5's browser has, or the one picked there
 * (POST /api/lang), and /data/anypad/lang keeps it. Both are made from src/lang/xx.txt by
 * lang.py; Portuguese until a page said otherwise. */
#ifndef LANG_FILE
#define LANG_FILE "/data/anypad/lang"
#endif
#include "lang.h"                       /* k_lang: code, where its file is, where its notices are */

__asm__(".pushsection .rodata.lang,\"a\",@progbits\n"
        ".hidden k_lang_js, k_notices\n"
        ".globl k_lang_js, k_notices\n"
        "k_lang_js: .incbin \"lang.bin\"\n"
        "k_notices: .incbin \"notes.bin\"\n"
        ".popsection\n");
extern const char k_lang_js[] HIDDEN, k_notices[] HIDDEN;
extern const char fx6_text[] HIDDEN;    /* the first of fix6's own notices */
extern void fx6_notify(const char *fmt, ...) HIDDEN;

/* fix6's notices, in the order of notes.bin (from fx6_text on); the last two are AnyPad's own. */
static const uint16_t k_notice_at[NOTES_N - 2] = {
    0x0000, 0x04a9, 0x04eb, 0x0708, 0x0f35, 0x0f6b, 0x1520, 0x1aba,
    0x2272, 0x22a3, 0x293f, 0x2eef, 0x3284, 0x32d7, 0x32f9
};
/* "press the DualSense's PS button again"; "the PS5's Bluetooth stopped, restart the PS5" */
enum { NOTICE_AGAIN = NOTES_N - 2, NOTICE_STOPPED };

static int g_lang, g_lang_known;        /* row of k_lang */

/* 1.0.3: the page's letters and backgrounds, /visual/<file>, packed by src/visual/visual.py. */
#include "visual.h"
__asm__(".pushsection .rodata.visual,\"a\",@progbits\n"
        ".hidden k_visual_bin\n"
        ".globl k_visual_bin\n"
        "k_visual_bin: .incbin \"visual.bin\"\n"
        ".popsection\n");
extern const char k_visual_bin[] HIDDEN;

/* The row of the code that s holds before `end`, -1: none. */
static int lang_row(const char *s, const char *end)
{
    int i;

    for (i = 0; i < LANG_N; i++) {
        size_t n = strlen(k_lang[i].code);
        if (strncmp(s, k_lang[i].code, n) == 0 && strcmp(s + n, end) == 0) return i;
    }
    return -1;
}

static int lang_now(void)
{
    char buf[16], *p = buf;
    FILE *f;
    int i;

    if (g_lang_known) return g_lang;
    g_lang_known = 1;
    if ((f = fopen(LANG_FILE, "r"))) {
        if (!fgets(buf, sizeof buf, f)) buf[0] = 0;
        fclose(f);
        while (*p > ' ') p++;
        *p = 0;
        if ((i = lang_row(buf, "")) > 0) g_lang = i;
    }
    return g_lang;
}

static const char *notice(int i)
{
    const char *p = k_notices + k_lang[lang_now()].notes;

    while (i--) p += strlen(p) + 1;
    return p;
}

/* fix6's notify(fmt, ...) gets its text here, already in the language: same values, same order. */
const char *fx_notice(const char *fmt)
{
    int i;

    for (i = 0; i < NOTES_N - 2; i++)
        if (fmt == fx6_text + k_notice_at[i]) return notice(i);
    return fmt;
}

/* In place of notify's memset(message): its fmt is in r14 and is used only afterwards. */
#if defined(__x86_64__)
__asm__(".pushsection .text.fx_notice_stub,\"ax\",@progbits\n"
        ".globl fx_notice_stub\n"
        ".hidden fx_notice_stub\n"
        "fx_notice_stub:\n"
        "    sub $8, %rsp\n"
        "    call *got_memset(%rip)\n"
        "    mov %r14, %rdi\n"
        "    call fx_notice\n"
        "    mov %rax, %r14\n"
        "    add $8, %rsp\n"
        "    ret\n"
        ".popsection\n");
#endif

/* ---- 1.0.2: out of the PS5's way in time ---------------------------------------------
 *
 * What the logs of fix22..1.0 say about the DualSense that goes off and never comes back
 * (AnyPad reads the endpoints the PS5's own Bluetooth reads; who asked first gets the
 * packet, and what AnyPad gets the PS5 never sees):
 *  1. The PS5 turns a controller off by closing its two channels, then the link. The
 *     controller's answer to the first step (L2CAP 0x07) went to AnyPad every time it was
 *     looked at (fix25 2015520, 2127445; fix26 1077660, 1117331, 1134107). The PS5 waits
 *     for it for ever: the DualSense stays lit, and for the PS5 it never left, so it
 *     cannot come back. 1.0.1's window opened after that packet: too late.
 *  2. The first packet of a DualSense that connects went to AnyPad as well (fix25 2019716,
 *     2063308): that attempt is dead for 30 s and more.
 *  3. The chip takes one command at a time. A PS5 whose answer AnyPad took cannot send
 *     its next command until another answer reaches it (fix23 2501482..2531492).
 *
 * So now:
 *  - The PS5 says in its log that it turns a controller off before the controller hears of
 *    it. dw_tick watches the log and opens a window at once: AnyPad stops reading, 1.5 s.
 *  - An answer 0x07 taken all the same: AnyPad closes that link itself. The PS5 gets the
 *    chip's "disconnected" and is through with it (1).
 *  - A first step of a connection taken: a window, that link closed (or the call refused)
 *    so that the DualSense can start again at once, and a line on the screen that asks
 *    for its PS button (2).
 *  - While no controller of the PS5's is on, a burst of events the PS5 reads can only be
 *    one that calls: the window opens before its first packet (events_tick).
 *  - Every time AnyPad lets go of the events it sends one harmless command, whose answer
 *    gets the PS5's commands going again (3).
 * A window leaves everything to the PS5, from any state; AnyPad's pads rest, centred. */
static const uint16_t k_win_ms[9] = { 0, 30000, 3000, 30000, 1500, 2500, 30000, 200, 10000 };
static const char k_win_name[9][12] = { "", "retry", "early", "page", "turned off", "events", "request", "menu", "again" };

/* 1.0.3: the user's second run of 1.0.2 (4011816): AnyPad had crashed while it closed (see
 * fx_close), and since then the PS5 read the chip's events but no longer its data. Every
 * controller that called the PS5 got no answer; two windows of 30 s each gave the chip to a
 * PS5 that did not use it, and AnyPad's own pads waited all that time.
 * How it shows: the PS5's read is always there first, so when AnyPad begins to read, a
 * packet that was already waiting in the chip goes to the PS5. If AnyPad gets it (the first
 * of a connection, and one more), nobody was reading. Only a restart of the PS5 helps:
 * the user is told so once, and AnyPad stops handing the chip over and keeps listening.
 * A controller that the PS5 adds after all takes it back. */
static void ps_stopped(void)
{
    g_acl_t = 0;
    if (g_ps_dead) return;
    g_ps_dead = 1;
    if (g_guard == GUARD_FULL) g_y_until = now_ms();        /* a window is of no use to it */
    log_line("bt: v2 data for the PS5 was waiting in the chip: the PS5 no longer reads it and has to be restarted");
    fx6_notify(notice(NOTICE_STOPPED));
}

static int window_open(int reason)
{
    uint8_t *h = fx6_g_host, *c;
    long t = now_ms(), end = t + k_win_ms[reason];
    int n;

    yld_known();
    if (!g_shared || g_yld || !h || (g_ps_dead && reason != WINDOW_PAGE) || !(c = *(uint8_t **)(h + H_CTX)) || *(int *)(c + CTX_DEAD) ||
        g_guard == GUARD_IDLE || own_state(h) == 2) return 0;
    if (g_guard != GUARD_FULL) {
        n = *(int *)(c + CTX_NACL);     /* the data first: what the PS5 waits for comes there */
        if (n > 0 && n <= 20) {
            g_y_nacl = n;
            *(int *)(c + CTX_NACL) = 0;
            stop_reads(c, N_EVENT_RD, n);
        }
        n = *(int *)(c + CTX_NEV);
        if (n > 0 && n <= N_EVENT_RD) {
            g_y_nev = n;
            *(int *)(c + CTX_NEV) = 0;
            stop_reads(c, 0, n);
            g_kick = 1;
        }
        g_win_ds4 = g_guard == GUARD_DS4;
        g_win_t = g_y_until = t;
        g_guard = GUARD_FULL;
        g_ds_reason = WINDOW_MENU;
        g_wait_report = 0;
        g_stop_retries = 2;
        g_stop_check = t + 250;
        memset(g_rep_last, 0, sizeof g_rep_last);   /* the reports of the window go to the system */
    }
    if (end > g_y_until) {
        g_y_until = end;
        g_ds_ms = end - g_win_t;
    }
    if (reason == WINDOW_PAGE) g_kick = 2;
    if (reason == WINDOW_MENU || (g_ds_reason != WINDOW_MENU && reason != WINDOW_PAGE)) return 1;
    g_ds_reason = reason;               /* more than a look: the pads rest */
    g_dw_dev = 0;
    g_ds_n++;
    for (int s = 0; s < PREC_SLOTS; s++)
        if (*(int *)link_at(h, s)) neutralize(s);
    qos_relax(c);
    log_line("bt: 1.0 DualSense window %u (%s): data and events released for %ld ms", g_ds_n,
             k_win_name[reason], g_ds_ms);
    return 1;
}

static int lately(long since, long t, long ms) { return since && t - since < ms; }

/* AnyPad took the answer the PS5 waits for on its way to turn the controller off. Not a
 * controller that is just being connected: there the PS5 closes a channel it asked
 * something on (turned_off still closes the link if the PS5's line comes after all). */
static void channel_closed(unsigned hd, long t)
{
    if (!g_shared || g_yld) return;
    if (lately(g_off_t, t, 3000) || !(lately(g_setup_t, t, 15000) || lately(g_add_t, t, 15000))) {
        g_cut_hd = (int)hd + 1;
        g_cut_t = t;
    } else {
        g_close_hd = (int)hd + 1;
        g_close_t = t;
    }
    window_open(WINDOW_CLOSE);
}

/* The PS5 turns a controller off (its log said so) */
static void turned_off(uint64_t dev, long t)
{
    if (!lately(g_off_t, t, 1000))              /* two lines each time */
        log_line("bt: 1.0.2 the PS5 turns off controller %#llx: AnyPad steps aside%s", (unsigned long long)dev,
                 g_guard == GUARD_IDLE ? " (it already had)" : "");
    g_off_t = t ? t : 1;
    if (g_close_hd && t - g_close_t < 3000) {
        g_cut_hd = g_close_hd;
        g_cut_t = t;
        g_close_hd = 0;
    }
    window_open(WINDOW_OFF);
}

/* The PS5 has a controller: an open window ends 4 s later (it still asks it a few things) */
static void controller_added(uint64_t dev, long t)
{
    long end = t + 4000;

    g_dw_dev = dev;
    g_add_t = t ? t : 1;
    g_ps_dead = 0;
    if (g_guard != GUARD_FULL || g_ds_reason == WINDOW_MENU) return;
    if (g_y_until > end || g_ds_reason == WINDOW_EVENTS) {
        g_y_until = end;
        g_ds_ms = end - g_win_t;
    }
    log_line("bt: 1.0.1 the PS5 added controller %#llx during DualSense window %u", (unsigned long long)dev, g_ds_n);
}

/* A step of a controller's connection to the PS5 that went to AnyPad: this attempt is
 * lost. Room for the next one; the link (hd, -1: none or left alone) is closed so that it
 * can come at once. */
static int lost_step(int hd, int reason, long t)
{
    static long told, again;

    if (reason == WINDOW_SETUP && lately(g_add_t, t, 15000))        /* it is through: only what it still asks */
        return window_open(WINDOW_CLOSE);
    if (t < g_auto_after) {                     /* the last two windows brought nobody: 10 s of every 30 at most */
        if (g_guard != GUARD_FULL && lately(again, t, 30000)) {
            if (sys_line_ok(t)) log_line("bt: 1.0.2 something calls the PS5 again and again: left alone for now");
            return 0;
        }
        again = t;
        reason = WINDOW_AGAIN;
    }
    if (!window_open(reason)) return 0;
    if (hd >= 0) {
        g_cut_hd = hd + 1;
        g_cut_t = t;
    }
    if ((hd >= 0 || reason == WINDOW_REQUEST) && !lately(told, t, 8000)) {
        told = t;
        fx6_notify(notice(NOTICE_AGAIN));
    }
    return 1;
}

/* What had to wait until AnyPad's event reads were gone, so that the PS5 gets the chip's
 * answer; one command at a time. Straight to the USB op: through fx_op_cmd it would end
 * the window. */
static void free_tick(uint8_t *h, uint8_t *c, long t)
{
    uint8_t p[8];
    unsigned op;
    int hd, len = 1;

    if (!(g_kick | g_cut_hd | g_rej_on) || *(int *)(c + CTX_NEV) || pending_reads(c, N_EVENT_RD)) return;
    if ((hd = g_cut_hd) != 0) {
        g_cut_hd = 0;
        hd--;
        if (t - g_cut_t > 10000 || link_slot(h, hd, 0) >= 0) return;     /* too old, or a pad of AnyPad's */
        op = 0x0406;                            /* Disconnect: handle, "by the user" */
        p[2] = 0x13;
        len = 3;
        g_cuts++;
        log_line("bt: 1.0.2 the PS5 lost a packet of link %#05x: closed, so that both start over", (unsigned)hd);
    } else if (g_rej_on) {
        g_rej_on = 0;
        if (t - g_rej_t > 5000) return;         /* the caller gave up long ago */
        op = 0x040A;                            /* Reject Connection Request: address, "no resources" */
        memcpy_small(p, g_rej, 6);
        p[6] = 0x0D;
        len = 7;
        log_line("bt: 1.0.2 the PS5 did not get that call: refused, so that the controller calls again");
    } else if (g_kick == 2) {
        op = 0x0C1A;                            /* Write Scan Enable: controllers may call (as the PS5 has it) */
        p[0] = 2;
    } else {
        op = 0x1009;                            /* Read BD_ADDR */
        len = 0;
        for (int s = 0; s < PREC_SLOTS; s++) {
            uint8_t *L = link_at(h, s);
            if (*(int *)L && *(int *)(L + 0xc)) {
                op = OP_READ_RSSI;
                hd = *(int *)(L + 0x10) & 0xfff;
                len = 2;
                break;
            }
        }
    }
    if (op == 0x0406 || op == OP_READ_RSSI) {
        p[0] = (uint8_t)hd;
        p[1] = (uint8_t)(hd >> 8);
    }
    g_kick = 0;                                 /* any answer will do */
    g_ec_busy = t;
    note_sent(op);
    fx6_op_cmd(c, op, p, len);
}

/* In the DS4 guard AnyPad reads no events and cannot see a controller that calls the PS5,
 * but the kernel counts the transfers done on the chip's bus (USB_DEVICESTATS). With no
 * controller of the PS5's on, that count stands still; three or more within half a second
 * are a connection being made. Off if the kernel does not answer, or after three windows
 * that brought nothing. */
#define DEVICESTATS 0x40205505UL        /* _IOR('U', 5, uint32_t ok[4], fail[4]); [3]: interrupt */

static void events_tick(uint8_t *c, long t)
{
    uint32_t st[8];
    int d, own, burst = 0;

    if (g_ec_state < 0) return;
    if (got_ioctl(*(int *)c, DEVICESTATS, st)) {
        g_ec_state = -1;
        log_line("bt: 1.0.2 no event counter (errno %d)", *got___error());
        return;
    }
    d = (int)(st[3] - g_ec_last);
    g_ec_last = st[3];
    if (!g_ec_state) {
        g_ec_state = 1;
        g_ec_busy = t;
        g_ec_own = 0;
        g_ec_at[0] = g_ec_at[1] = 0;
        return;
    }
    if (t - g_ec_own_t > 500) g_ec_own = 0;     /* those of AnyPad's own packets do not count */
    own = d < g_ec_own ? d : g_ec_own;
    g_ec_own -= own;
    d -= own;
    if (d <= 0) return;
    for (; d > 0 && !burst; d--) {              /* the third within half a second? */
        burst = lately(g_ec_at[0], t, 500);
        g_ec_at[0] = g_ec_at[1];
        g_ec_at[1] = t;
    }
    if (g_guard == GUARD_FULL) {                /* still at it */
        if (g_ds_reason == WINDOW_EVENTS && !g_dw_dev) {
            long end = t + 2000 < g_win_t + 12000 ? t + 2000 : g_win_t + 12000;
            if (end > g_y_until) { g_y_until = end; g_ds_ms = end - g_win_t; }
        }
    } else if (burst) {
        if (t - g_ec_busy > 3000 && g_ps_known && !g_ps_n && t >= g_auto_after && g_dw_on > 0)
            window_open(WINDOW_EVENTS);
        g_ec_busy = t;
    }
}

static void verify_stopped(uint8_t *c, long t)
{
    if (!g_stop_check || t < g_stop_check) return;
    int ev = pending_reads(c, g_y_nev);
    int acl = pending_reads(c + N_EVENT_RD, g_y_nacl);
    log_line("bt: 1.0 event reads pending: %d, ACL reads enabled: %d, ACL stops pending: %d",
             ev, *(int *)(c + CTX_NACL), acl);
    g_stop_check = 0;
    if ((ev || acl) && g_stop_retries > 0) {
        --g_stop_retries;
        stop_reads(c, 0, g_y_nev);
        stop_reads(c, N_EVENT_RD, g_y_nacl);
        g_stop_check = t + 500;
    }
}

static int desired_guard(uint8_t *h, int st, long t, long us)
{
    if (st == 2 || H_LE_SCANNING(h) || *(int *)(h + 0x7420)) return GUARD_OFF;
    if (!st) {
        if (t < g_listen_end || g_ps_dead || !ds4_only(h)) return GUARD_OFF;
        return GUARD_IDLE;
    }
    int quiet = 0;
    for (int s = 0; s < PREC_SLOTS; ++s) {
        uint8_t *link = link_at(h, s);
        if (!*(int *)link) continue;
        if (!*(int *)(link + 0xc) || *(int *)(link + 0x11f0) ||
            *(int *)(link + 0x584) || !is_ds4(link + 0x64)) return GUARD_OFF;
        long last = g_prec[s].t_last;
        if (t >= g_resume_until && (!last || us < last || us - last >= 1000000)) {
            if (g_guard == GUARD_DS4) neutralize(s);
            quiet = 1;
        }
    }
    if (quiet) return GUARD_OFF;
    g_listen_end = 0;
    return GUARD_DS4;
}

/* On this Marvell device interface 0 returns the DS4's input and also sees
 * system control events. Stop only its interrupt reads during DS4 gameplay.
 * Do not periodically reclaim those events while reports are arriving. */
static void shared_tick(uint8_t *h, uint8_t *c, long t, long us)
{
    int st = own_state(h);
    free_tick(h, c, t);
    if (g_guard == GUARD_DS4 || g_guard == GUARD_FULL) events_tick(c, t);
    else if (g_ec_state > 0) g_ec_state = 0;
    if (g_guard == GUARD_FULL && st != 2) {
        if (t < g_y_until) {
            verify_stopped(c, t);
            return;
        }
        if (g_win_ds4 && st) {
            window_over(t);
            if (g_y_nacl) give_back(c, CTX_NACL, g_y_nacl, N_EVENT_RD, ACL_RD_LEN);
            g_y_nacl = 0;
            g_guard = GUARD_DS4;
            g_y_until = -1;
            g_stop_check = 0;
            g_ec_busy = t;
            g_resume_until = t + RESUME_GRACE_MS;
            if (g_ds_reason != WINDOW_MENU) {
                g_wait_report = 1;
                log_line("bt: 1.0 DualSense window %u over, DS4 data resumed", g_ds_n);
            }
        } else {
            yield_end(c, "window over");
        }
    }
    if (g_listen_end < 0)
        g_listen_end = *(int *)(h + 0x5d8) && ds4_only(h) ? t + LISTEN_MS : 0;
    int want = desired_guard(h, st, t, us);
    if (g_guard && want != g_guard) {
        int check = g_guard == GUARD_DS4 && st == 1 && !want;
        yield_end(c, check ? "DS4 stream quiet" : "connection state changed");
        if (check) {
            g_checks_left = 3;
            g_recheck = t;
            g_listen_end = t + LISTEN_MS;
        }
    }
    if (want || st != 1) {
        g_checks_left = 0;
        g_recheck = 0;
    }
    if (!g_y_until && g_checks_left && t >= g_recheck) {
        --g_checks_left;
        g_recheck = t + 1500;
        log_line("bt: 1.0 checking %d link(s) after missing DS4 input", check_links(c));
    }
    if (want && !g_guard) {
        /* A reactive pause already owns these stopped reads. Promote it to
         * a sustained guard without rearming the event queue for one cycle. */
        if (g_y_until && (want == GUARD_IDLE) == (g_y_nacl != 0)) {
            g_guard = want;
            g_y_until = -1;
            g_stop_retries = 2;
            g_stop_check = t + 250;
            log_line("bt: 1.0 keeping the event queue released");
        } else if (!g_y_until && t - g_last_command >= 100) {
            yield_start(h, 0, want);
        }
    }
    if (g_guard) verify_stopped(c, t);
}

#define CTX_ACL_IN  0x3418c             /* usb_ctx: ACL packets read so far */
#define CTX_FIRST   0x34310             /* usb_ctx: the first transfer that ended */
#define CTX_FIRST_B 0x3431c             /* usb_ctx: ... and its first bytes */

/* after each pump: the pause's end, and once a minute a sum of what came */
static void sys_tick(uint8_t *h, long us)
{
    uint8_t *c = *(uint8_t **)(h + H_CTX);
    long t = now_ms();
    int st;

    if (!g_fn_good && g_fn_pick) {      /* fix23: Bluetooth is up on the function picked: it stays */
        g_fn_good = g_fn_pick;
        if (c) {
            fx6_op_diag(c);
            /* data on the signalling channel before the answer to AnyPad's first command */
            if (g_shared && *(int *)(c + CTX_FIRST) >= N_EVENT_RD && *(int *)(c + CTX_ACL_IN) > 1 &&
                le16v(c + CTX_FIRST_B + 6) == 1) ps_stopped();
        }
    }
    if (g_shared && c && !*(int *)(c + CTX_DEAD)) {
        yld_known();
        if (!g_yld) {
            dw_tick(c);
            shared_tick(h, c, now_ms(), us);
        }
    }
    if (g_guard) {
        *(long *)(h + H_LAST_RX) = t;
    } else if (g_y_until) {
        st = own_state(h);
        if (st == 2) {
            yield_end(c, "AnyPad needs it");
        } else if (t - g_y_until >= 0) {
            yield_end(c, "30 s");
        } else {
            if (g_y_nacl && st && c) {          /* a pad of AnyPad's came: its data back */
                give_back(c, CTX_NACL, g_y_nacl, N_EVENT_RD, ACL_RD_LEN);
                g_y_nacl = 0;
            }
            *(long *)(h + H_LAST_RX) = t;       /* fix6's silent-controller probe stays quiet */
        }
    }
    if (t - g_sum_t >= 60000 || t - g_sum_t < 0) {
        g_sum_t = t;
        if (g_rep_basic || g_rep_full) {
            log_line("bt: 1.0 DS4 reports in a minute: basic %u, full %u, full counter gaps %u",
                     g_rep_basic, g_rep_full, g_rep_gap);
            g_rep_basic = g_rep_full = g_rep_gap = 0;
        }
        if (us - g_rep_t < SENDING_US)
            log_line("bt: v2 a minute: %u waits, %u ended by the chip, the longest %ld us late; away from the chip "
                     "%ld us at most, %u times over 1 ms; %u states held back; %u reports lost on the way, the longest "
                     "gap %ld us", g_mn.waits, g_mn.sig, g_mn.late, g_mn.away, g_mn.over, g_mn.held, g_mn.gaps, g_mn.gap);
        memset(&g_mn, 0, sizeof g_mn);
        if (g_sys_ev + g_sys_acl != g_sum_seen) {
            g_sum_seen = g_sys_ev + g_sys_acl;
            log_line("bt system, a minute's sum: %u events (connection %u, request %u, disconnection %u, "
                     "security %u, replies %u, completed %u), %u ACL (handle:count %03x:%u %03x:%u %03x:%u); replies "
                     "to op:count %04x:%u %04x:%u %04x:%u %04x:%u; AnyPad's or other: %u events, %u ACL; %u pauses",
                     g_sys_ev, g_sys_kind[0], g_sys_kind[1], g_sys_kind[2], g_sys_kind[3], g_sys_kind[4],
                     g_sys_kind[5], g_sys_acl, g_sys_hd[0], g_sys_hdn[0], g_sys_hd[1], g_sys_hdn[1], g_sys_hd[2],
                     g_sys_hdn[2], g_sys_op[0], g_sys_opn[0], g_sys_op[1], g_sys_opn[1], g_sys_op[2],
                     g_sys_opn[2], g_sys_op[3], g_sys_opn[3], g_oth_ev, g_oth_acl, g_y_n);
        }
    }
}

/* host_poll's call to pump comes here: after it, what waited goes out, and the links
 * get their commands (not during a pause). */
extern void fx6_pump(void *h, int wait_ms) HIDDEN;

/* 1.0.3: AnyPad's log file. log_line wrote every line to the disk at once, 0.5 to 1 ms each,
 * thirty in a row when a controller connects. While a pad is sending the lines are kept
 * and written together at a calm moment, 20 ms later at most. */
extern int (*const got_fflush)(FILE *) HIDDEN;
extern FILE *fx6_g_log HIDDEN;          /* log_line's file; it changes when the log starts over */
static long g_log_due;                  /* us: lines are waiting since then (0: none) */

int fx_log_flush(FILE *f)
{
    long t = now_us();

    if (t - g_rep_t < 30000) {
        if (!g_log_due) g_log_due = t;
        return 0;
    }
    g_log_due = 0;
    return got_fflush(f);
}

/* v2: is it GET /api/x (g_arg 0) or POST /api/x?v=... (g_arg: what comes after the =)?
 * name is the whole "/api/x?v=". */
static const char *g_arg;

static __attribute__((noinline)) int route(const char *path, int post, const char *name)
{
    size_t n = post ? strlen(name) : (size_t)(strchr(name, '?') - name);

    g_arg = post ? path + n : 0;
    return strncmp(path, name, n) == 0 && (post || !path[n]);
}

extern void fx6_respond(void *client, int status, const char *ctype, const char *body, long len) HIDDEN;

/* ---- v2: the controller on the screen, over the game --------------------------------
 *
 * AnyPad-Overlay.elf (its source is in overlay/) is a program of its own that draws the controller
 * inside the PS5's interface. It travels inside AnyPad: turned on in the page (or left on the last
 * time), AnyPad hands it to the payload loader the console already has, 16 KiB at each calm
 * moment, so no report waits for it, and from then on says what each pad is doing, always
 * after the report has gone to the PS5. The settings are in OV_CFG_FILE, which the program reads
 * too; what the program is doing comes back in OV_ST_FILE. While it lives it holds OV_CTL_PORT. */
extern int (*const got_open)(const char *, int, ...) HIDDEN;
extern int (*const got_close)(int) HIDDEN;
extern int (*const got_socket)(int, int, int) HIDDEN;
extern int (*const got_connect)(int, const void *, unsigned) HIDDEN;
extern int (*const got_bind)(int, const void *, unsigned) HIDDEN;
extern long (*const got_send)(int, const void *, size_t, int) HIDDEN;
extern int (*const got_fcntl)(int, int, ...) HIDDEN;
extern int *(*const got___error)(void) HIDDEN;
extern uint8_t fx6_g_slot[] HIDDEN;     /* 4 x 0x68: st +0, dev +0x10, +0x54 is a DualShock 4 */
#define FX_EAGAIN      35
#define FX_EINPROGRESS 36
#define FX_EADDRINUSE  48
#define FX_ENOTCONN    57
#define FX_NOSIGNAL    0x20000

#ifndef OV_CFG_FILE
#define OV_CFG_FILE "/data/anypad/overlay.cfg"
#endif
#ifndef OV_ST_FILE
#define OV_ST_FILE  "/data/anypad/overlay.st"
#endif
#define OV_DRAW_PORT 39140
#define OV_CTL_PORT  39141
#define OV_PAD_MAGIC  0x31645041u       /* "APd1" */
#define OV_BYE_MAGIC  0x31625041u       /* "APb1": AnyPad closes, and the overlay with it */
#define OV_STAY_MAGIC 0x31735942u       /* "BYs1": another AnyPad started: never mind the goodbye */
#define OV_EVERY  8000                  /* us between two readings that change no button */
#define OV_REPEAT 1000000L              /* us: a pad that changes nothing is said again */
#define OV_PIECE  16384

typedef struct {                        /* PadMsg of overlay/src/formato.h; test_v2.c compares them */
    uint32_t magic;
    uint8_t  slot, on, touch, home;     /* home: L3 + R3 goes to the start screen, so it hides nothing */
    uint32_t buttons;
    uint8_t  lx, ly, rx, ry, l2, r2, zero[2];
    uint16_t x[2], y[2];
} ov_msg;

enum { OVC_ON, OVC_POS, OVC_SIZE, OVC_OP, OVC_N };
/* the way to the loader, as the page shows it: nothing going on, being handed over (3 steps), no
 * loader answered, the loader took it but it never came alive */
enum { OVL_IDLE, OVL_WANT, OVL_SEND, OVL_WAIT, OVL_NONE, OVL_DEAD };

__asm__(".pushsection .rodata.k_ov_elf,\"a\",@progbits\n"
        ".balign 16\n"
        ".hidden k_ov_elf\n.globl k_ov_elf\nk_ov_elf: .incbin \"AnyPad-Overlay.elf\"\n"
        ".hidden k_ov_elf_end\n.globl k_ov_elf_end\nk_ov_elf_end:\n"
        ".popsection\n");
extern const char k_ov_elf[] HIDDEN, k_ov_elf_end[] HIDDEN;

static ov_msg g_ov[PREC_SLOTS];         /* what each pad is doing; on 0: nobody there */
static long g_ov_t[PREC_SLOTS];         /* us: when it was last said */
static uint8_t g_ov_due[PREC_SLOTS];    /* it changed since */
static int g_ov_fd;                     /* the socket to the drawing + 1 */
static int g_ovc[OVC_N], g_ov_known;    /* the settings */
static int g_ovl, g_ovl_fd, g_ovl_try;  /* OVL_*, the loader's connection + 1, how many loaders were tried */
static long g_ovl_t, g_ovl_look, g_ovl_off;

/* a socket to 127.0.0.1 (type 1 TCP, 2 UDP), or, with mine, the port itself; else -errno - 1 */
static __attribute__((noinline)) int lo_open(int type, int port, int mine)
{
    uint8_t sin[16];
    int fd = got_socket(2 /* AF_INET */, type, 0), e;

    if (fd < 0) return -*got___error() - 1;
    memset(sin, 0, sizeof sin);
    sin[1] = 2;                                         /* sin_family (sin_len left 0, as fix6) */
    sin[2] = (uint8_t)(port >> 8);
    sin[3] = (uint8_t)port;
    sin[4] = 127; sin[7] = 1;                           /* 127.0.0.1 */
    got_fcntl(fd, 4 /* F_SETFL */, got_fcntl(fd, 3 /* F_GETFL */) | 4 /* O_NONBLOCK */);
    if ((mine ? got_bind : got_connect)(fd, sin, sizeof sin) == 0) return fd;
    e = *got___error();
    if (e == FX_EINPROGRESS) return fd;                 /* on its way; a refusal shows later */
    got_close(fd);
    return -e - 1;
}

static __attribute__((noinline)) int ov_alive(void)
{
    int fd = lo_open(2, OV_CTL_PORT, 1);

    if (fd >= 0) got_close(fd);
    return fd == -FX_EADDRINUSE - 1;
}

/* one word to the overlay program */
static __attribute__((noinline)) void ov_note(uint32_t word)
{
    int fd = lo_open(2, OV_CTL_PORT, 0);

    if (fd < 0) return;
    got_send(fd, &word, sizeof word, FX_NOSIGNAL);
    got_close(fd);
}

static int ov_ok(const int *v)
{
    return v[OVC_ON] >> 1 == 0 && v[OVC_POS] >> 3 == 0 && v[OVC_SIZE] >= 0 && v[OVC_SIZE] <= 2 &&
           v[OVC_OP] >= 20 && v[OVC_OP] <= 100;
}

/* off until somebody turns it on; the program itself turns it off when it went wrong */
static __attribute__((noinline)) void ov_load(void)
{
    char buf[80];
    int v[OVC_N], i;
    FILE *f = fopen(OV_CFG_FILE, "r");

    g_ov_known = 1;
    g_ovc[OVC_ON] = 0;
    if (!g_ovc[OVC_OP]) { g_ovc[OVC_POS] = 7; g_ovc[OVC_SIZE] = 1; g_ovc[OVC_OP] = 100; }
    if (!f) return;
    if (fgets(buf, sizeof buf, f) && sscanf(buf, "on=%d pos=%d size=%d op=%d", v, v + 1, v + 2, v + 3) == OVC_N && ov_ok(v))
        for (i = 0; i < OVC_N; i++) g_ovc[i] = v[i];
    fclose(f);
}

static __attribute__((noinline)) void ov_say(int s, long t)
{
    int fd;

    g_ov_due[s] = 0;
    g_ov_t[s] = t;
    if (!g_ov_fd) {
        if ((fd = lo_open(2, OV_DRAW_PORT, 0)) < 0) return;
        g_ov_fd = fd + 1;
    }
    got_send(g_ov_fd - 1, &g_ov[s], sizeof g_ov[s], FX_NOSIGNAL);
}

/* a report has gone to the PS5: the drawing hears of it when something changed */
static __attribute__((noinline)) void ov_feed(int s, const pad_state *ps, long t)
{
    union { ov_msg m; uint32_t w[sizeof(ov_msg) / 4]; } n;
    const uint32_t *was = (const uint32_t *)&g_ov[s];
    int ds4 = *(const int *)(fx6_g_slot + s * 0x68 + 0x54), i, press;

    if (!g_ovc[OVC_ON]) return;
    memset(&n, 0, sizeof n);
    n.m.magic = OV_PAD_MAGIC;
    n.m.slot = (uint8_t)s;
    n.m.on = 1;
    n.m.home = !ds4;
    n.m.buttons = ps->buttons;
    n.m.lx = ps->lx; n.m.ly = ps->ly; n.m.rx = ps->rx; n.m.ry = ps->ry;
    n.m.l2 = ps->l2; n.m.r2 = ps->r2;
    for (i = 0; ps->has_touch && i < 2; i++)
        if (ps->touch[i].down) {
            n.m.touch |= (uint8_t)(1 << i);
            n.m.x[i] = ps->touch[i].x;
            n.m.y[i] = ds4 ? (uint16_t)(ps->touch[i].y * 1080u / 942) : ps->touch[i].y;
        }
    press = n.m.buttons != g_ov[s].buttons;
    for (i = 0; i < (int)(sizeof n / 4) && n.w[i] == was[i]; i++) ;
    if (i == (int)(sizeof n / 4)) return;
    g_ov[s] = n.m;
    if (press || t - g_ov_t[s] >= OV_EVERY) ov_say(s, t);
    else g_ov_due[s] = 1;                               /* ov_tick says it if no other report does */
}

static void ov_gone(int s)
{
    if (!g_ov[s].on) return;
    g_ov[s].on = 0;
    ov_say(s, now_us());
}

/* one step of handing the program to a loader: elfldr's port, then OnionHEN's own */
static __attribute__((noinline)) void ov_launch(long t)
{
    static const uint16_t k_port[2] = { 9021, 9020 };
    static int err[2];
    long n;
    int up, fd = g_ovl_fd - 1;

    if (g_ovl == OVL_WANT) {
        if (t < g_ovl_t) return;
        if (ov_alive()) {
            ov_note(OV_STAY_MAGIC);
            g_ovl = OVL_IDLE;
            return;
        }
        if (g_ovl_try == 2) {
            g_ovl = OVL_NONE;
            log_line("overlay: no payload loader took it (9021: %d, 9020: %d)", err[0], err[1]);
            return;
        }
        fd = lo_open(1, k_port[g_ovl_try], 0);
        err[g_ovl_try++] = fd < 0 ? -fd - 1 : 0;
        if (fd < 0) return;                             /* refused at once: the next one at the next look */
        g_ovl_fd = fd + 1;
        g_ovl_off = 0;
        g_ovl_t = t;
        g_ovl = OVL_SEND;
        return;
    }
    if (g_ovl == OVL_SEND) {
        n = k_ov_elf_end - k_ov_elf - g_ovl_off;
        n = got_send(fd, k_ov_elf + g_ovl_off, n > OV_PIECE ? OV_PIECE : (size_t)n, FX_NOSIGNAL);
        if (n > 0) {
            g_ovl_t = t;
            g_ovl_off += n;
            if (k_ov_elf + g_ovl_off < k_ov_elf_end) return;
            fx6_syscall(134 /* shutdown */, fd, 1 /* SHUT_WR */, 0, 0, 0);
            log_line("overlay: handed to the payload loader (%d), %ld bytes", k_port[g_ovl_try - 1], g_ovl_off);
            g_ovl = OVL_WAIT;
            return;
        }
        err[g_ovl_try - 1] = *got___error();
        if ((err[g_ovl_try - 1] == FX_EAGAIN || err[g_ovl_try - 1] == FX_ENOTCONN) && t - g_ovl_t < 5000000) return;
        up = 0;
    } else {
        if (t - g_ovl_look < 200000) return;
        g_ovl_look = t;
        up = ov_alive();
        if (!up && t - g_ovl_t < 10000000) return;
    }
    got_close(fd);
    g_ovl_fd = 0;
    if (up) {
        g_ovl = OVL_IDLE;
    } else if (g_ovl == OVL_WAIT && g_ovl_try == 2) {
        g_ovl = OVL_DEAD;
        log_line("overlay: the loader took it, but it did not start");
    } else {
        g_ovl = OVL_WANT;                               /* the other loader */
    }
}

static __attribute__((noinline)) void ov_tick(long t)
{
    int s;

    if (!g_ov_known) {
        ov_load();
        if (g_ovc[OVC_ON]) {                            /* left on: after the pads had their time to come */
            g_ovl = OVL_WANT;
            g_ovl_t = t + 5000000;
        }
    }
    if (g_ovl >= OVL_WANT && g_ovl <= OVL_WAIT) ov_launch(t);
    if (!g_ovc[OVC_ON]) return;
    for (s = 0; s < PREC_SLOTS; s++)
        if (g_ov[s].on && t - g_ov_t[s] >= (g_ov_due[s] ? OV_EVERY : OV_REPEAT)) ov_say(s, t);
}

static void ov_close(void)
{
    if (!g_ovc[OVC_ON]) return;
    g_ovc[OVC_ON] = 0;                                  /* only here: the file keeps it for the next time */
    g_ovl = OVL_IDLE;
    ov_note(OV_BYE_MAGIC);
}

/* GET /api/overlay; POST /api/overlay?on=1&pos=7&size=1&op=100 */
static void api_overlay(void *client, const char *ctype)
{
    char buf[256], st[96];
    int v[OVC_N], i, n = 0;
    FILE *f;

    ov_load();
    if (g_arg) {
        if (sscanf(g_arg, "on=%d&pos=%d&size=%d&op=%d%n", v, v + 1, v + 2, v + 3, &n) != OVC_N || g_arg[n] || !ov_ok(v)) {
            fx6_respond(client, 400, ctype, "{\"error\":\"v\"}", 13);
            return;
        }
        if (v[OVC_ON] != g_ovc[OVC_ON]) log_line("web: overlay %s", v[OVC_ON] ? "on" : "off");
        for (i = 0; i < OVC_N; i++) g_ovc[i] = v[i];
        n = snprintf(buf, sizeof buf, "on=%d pos=%d size=%d op=%d t=%ld\n", v[0], v[1], v[2], v[3], now_ms());
        if ((f = fopen(OV_CFG_FILE, "w"))) {
            got_fwrite(buf, 1, (size_t)n, f);
            fclose(f);
        }
        if (v[OVC_ON] && (g_ovl < OVL_WANT || g_ovl > OVL_WAIT)) {
            g_ovl = OVL_WANT;
            g_ovl_try = 0;
            g_ovl_t = 0;
        }
    }
    st[0] = 0;
    if ((f = fopen(OV_ST_FILE, "r"))) {
        if (!fgets(st, sizeof st, f)) st[0] = 0;
        fclose(f);
    }
    n = snprintf(buf, sizeof buf, "{\"on\":%d,\"pos\":%d,\"size\":%d,\"op\":%d,\"run\":%d,\"ov\":%s}", g_ovc[0], g_ovc[1],
                 g_ovc[2], g_ovc[3], g_ovl ? g_ovl : ov_alive() ? 9 : 0, st[0] == '{' ? st : "null");
    fx6_respond(client, 200, ctype, buf, n);
}

/* web_poll, from main's loop and from the end of every pump: the page's requests as well. */
extern void fx6_web_poll(void *w) HIDDEN;

void fx_web_poll(void *w)
{
    static long last;
    long t = now_us();

    usb_poll(t, 0);
    if (!calm(t, t - last > 10000)) return;
    last = t;
    usb_poll(t, 1);
    ov_tick(t);
    fx6_web_poll(w);
}

void fx_pump(void *h, int wait_ms)
{
    long t = now_us();

    look(t);
    g_sel_last = 0;                     /* what the first look finds came while the loop was away */
    fx6_pump(h, wait_ms);
    t = now_us();
    out_flush(t);
    if (!h) return;
    sys_tick((uint8_t *)h, t);
    quiet_ds4((uint8_t *)h, t);
    if (!g_y_until && (!g_recheck || g_yld)) tune_tick((uint8_t *)h, t);
    if (g_log_due && calm(t, t - g_log_due > 20000)) {
        g_log_due = 0;
        if (fx6_g_log) got_fflush(fx6_g_log);
    }
}

static int api_link(int slot, char *out, int size)
{
    const diag_slot *d = &g_diag[slot];
    const tune_slot *u = &g_tune[slot];

    send_gap();
    if (!g_btl_known) { g_btl = read_num(BTL_FILE, 2); g_btl_known = 1; }
    return snprintf(out, (size_t)size,
                    ",\"sm\":%d,\"btl\":%d,\"bp\":%d,\"bm\":%d,\"rp\":%d,\"ns\":%d,\"da\":%d,\"dm\":%d,\"ca\":%d,"
                    "\"cm\":%d,\"lk\":%d,\"lm\":%d,\"li\":%d,\"sn\":%d,\"ro\":%d,\"lp\":%d,\"qs\":%d,\"ql\":%u,\"ts\":%d",
                    g_send, g_btl, d->w_bp, d->w_bm, d->w_rp, d->w_ns, d->w_da, d->w_dm, d->w_ca, d->w_cm,
                    u->handle ? 1 : 0, u->handle ? u->mode : -1, u->ivl, u->sniffs, u->handle ? u->role : -1,
                    u->handle ? u->lp : -1, u->handle ? u->qos : -1, u->qos_lat, u->step);
}

void fx_on_state(void *ud, int slot, const pad_state *st)
{
    union { pad_state ps; uint8_t raw[0x40]; } c;
    long t = now_us();
    int i;

    (void)ud;
    if (!st) return;
    if (g_guard == GUARD_FULL) return;
    if (g_wait_report) {
        g_wait_report = 0;
        log_line("bt: 1.0 DS4 input after window %u, slot %d, delay %ld ms",
                 g_ds_n, slot, now_ms() - (g_resume_until - RESUME_GRACE_MS));
    }
    if (slot >= 0 && slot < PREC_SLOTS && g_prec[slot].t_last) {
        long d = t - g_prec[slot].t_last, usual = g_prec[slot].iavg;

        if (d < SENDING_US && d > g_mn.gap) g_mn.gap = d;
        if (usual > 0 && d * 5 > usual * 8 && d * 5 < usual * 13) g_mn.gaps++;    /* 1.6 to 2.6 times */
    }
    g_rep_t = t;
    fx_prec_record(slot, st, t);
    rumble_tick(t);
    st_load();
    for (i = 0; i < 0x2c; i++) c.raw[i] = ((const uint8_t *)st)[i];   /* what vpad_update reads */
    if (slot >= 0 && slot < PREC_SLOTS && test_mute(slot, st->buttons, t)) {
        /* an idle pad: no buttons, sticks centred, triggers up, no motion or touch;
         * the battery fields stay */
        c.ps.buttons = 0;
        c.ps.lx = c.ps.ly = c.ps.rx = c.ps.ry = 128;
        c.ps.l2 = c.ps.r2 = 0;
        c.ps.has_motion = 0;
        c.ps.has_touch = 0;
        tp_clear(slot);
    } else if (slot >= 0 && slot < PREC_SLOTS) {
        if (!g_tp_known) { g_tp = read_num(TP_FILE, 2); g_tp_known = 1; }
        c.ps.buttons = tp_map(slot, st->buttons, t);
        fx_stick(&c.ps.lx, &c.ps.ly, g_st[0], g_st[1], g_st[2]);
        fx_stick(&c.ps.rx, &c.ps.ry, g_st[3], g_st[4], g_st[5]);
    }
    if (slot >= 0 && slot < PREC_SLOTS) {
        diag_arrive(&g_diag[slot], t);
        out_put(slot, &c.ps, t);
        ov_feed(slot, &c.ps, t);
    } else {
        fx6_vpad_update(slot, &c.ps);
    }
}

/* fix6's on_disconnect calls this in place of vpad_remove(slot). 1.0.2: the next pad in
 * this slot starts clean. (fix19 did this in fx_on_state for a NULL state, but fix6
 * never sends one: the clean-up never ran on a PS5.) */
extern void fx6_vpad_remove(int slot) HIDDEN;

void fx_vpad_remove(int slot)
{
    if (slot >= 0 && slot < PREC_SLOTS) {
        prec_slot *p = &g_prec[slot];

        if (g_test_until[slot]) test_end(slot, TEST_GONE);
        g_test_drain[slot] = 0;
        memset(&g_out[slot], 0, sizeof g_out[slot]);
        memset(&g_diag[slot], 0, sizeof g_diag[slot]);
        ov_gone(slot);
        tp_clear(slot);
        g_rumble_until[slot] = 0;
        g_rep_last[slot] = 0;
        p->t_last = 0;                  /* seq goes on: the page counts with it */
        p->btn = p->bseen = 0;
        p->hz = p->iavg = p->rmin = p->rmax = p->same = 0;
    }
    fx6_vpad_remove(slot);
}

/* ---- 1.0.3: AnyPad ends without harm -------------------------------------------------
 *
 * The logs of fix22..1.0.2 all begin with "stale lock, taking it over": AnyPad never came to
 * its end. main frees the web page's server first and closes Bluetooth after it; with a pad
 * connected host_close waits for the chip to say that the link is gone, and while it waits
 * it serves the page: memory that is no longer there. AnyPad crashed every time it was
 * closed with a pad connected (from the page, by rest mode or by a signal).
 *  - A dead process leaves its 60 reads to the kernel, which takes them back one by one from
 *    the endpoints the PS5 reads too. After that the PS5 no longer read its controllers' data
 *    (see ps_stopped): neither the DualSense nor AnyPad's pads came back until a restart.
 *  - The virtual pads, the lock and the PS5's credentials stayed as they were.
 * Now main closes Bluetooth first (assemble.py swaps the two calls), the reads are taken
 * back in one go as a window does it (which never harmed the PS5) before the device is
 * closed, and if AnyPad crashes for any other reason, the chip is given back all the same. */
extern void fx6_host_close(void *h) HIDDEN;
extern void fx6_op_close(void *ctx) HIDDEN;
extern int fx6_reap(void *ctx) HIDDEN;
extern void (*(*const got_signal)(int, void (*)(int)))(int) HIDDEN;
extern int (*const got_open)(const char *, int, ...) HIDDEN;
#define N_XFER 62                       /* 40 for events, 20 for data, 2 to send */

/* main's call to host_close, in web_stop's old place; g_web is still served meanwhile */
void fx_close(uint8_t *h)
{
    int s;

    ov_close();
    usb_close_all();
    g_yld = g_yld_known = 1;            /* no window and no guard from here on */
    fx6_host_close(h);
    fx6_g_host = 0;
    for (s = 0; s < PREC_SLOTS; s++) fx_vpad_remove(s);     /* a pad whose goodbye never came */
}

/* the ops table's close: AnyPad ends, or opens the chip again */
void fx_op_close(uint8_t *c)
{
    int i, n = 0;

    if (*(int *)c >= 0 && !*(int *)(c + CTX_DEAD)) {
        *(int *)(c + CTX_NEV) = *(int *)(c + CTX_NACL) = 0;
        stop_reads(c, N_EVENT_RD, 20);
        stop_reads(c, 0, N_EVENT_RD);
        for (i = 0; (n = pending_reads(c, N_XFER)) != 0 && i < 30; i++) {
            got_usleep(5000);
            fx6_reap(c);
        }
        if (g_shared && g_fn_good) fx6_op_cmd(c, 0x1009, 0, 0);     /* Read BD_ADDR: as after g_kick */
        log_line("usb: v2 the chip goes back to the PS5, %d of AnyPad's reads left", n);
    }
    fx6_op_close(c);
}

/* A crash: first the chip, then what is known about it. Nothing here may wait for a lock
 * that the crash left closed: whatever happens, the process is gone after half a second. */
#ifndef LOG_FILE
#define LOG_FILE "/data/anypad/anypad.log"
#endif
void fx_crash(int sig)
{
    static int again;
    static const long timer[4] = { 0, 0, 0, 500000 };
    uint8_t *c = fx6_g_ctx, i;
    uintptr_t base = (uintptr_t)fx6_now_ms, v;      /* it stands at the image's first byte */
    char m[200];
    const uintptr_t *sp = __builtin_frame_address(0);
    int n, k, j;

    if (again++) fx6_syscall(1 /* exit */, 1, 0, 0, 0, 0);
    fx6_syscall(83 /* setitimer */, 0, (long)timer, 0, 0, 0);
    if (*(int *)c > 0 && !*(int *)(c + CTX_DEAD)) {
        for (i = N_XFER; i-- > 0;)
            if (c[CTX_BUSY + i]) got_ioctl(*(int *)c, FS_STOP, &i);
        got_usleep(60000);
        fx6_op_close(c);
    }
    if (fx6_g_log) got_fflush(fx6_g_log);
    k = got_open(LOG_FILE, 9 /* O_WRONLY | O_APPEND */);
    n = snprintf(m, sizeof m, "[%8ld] v2 crashed: signal %d, code on the stack:", now_ms(), sig);
    fx6_syscall(4 /* write */, k, (long)m, n, 0, 0);
    /* the registers the signal saved and the callers' return addresses lie above this frame */
    for (n = 0, j = 2; j < 700 && n < (int)sizeof m - 8; j++) {
        v = sp[j] - base;
        if (v - 1 < 0x23fff) n += snprintf(m + n, 8, " %x", (unsigned)v);
    }
    m[n++] = '\n';
    fx6_syscall(4, k, (long)m, n, 0, 0);
    usb_close_all();
    for (k = 0; k < PREC_SLOTS; k++) fx6_vpad_remove(k);
    fx6_syscall(1, 1, 0, 0, 0, 0);
}

/* once, before the chip is opened: the crash handler, and AnyPad's place in the line for the
 * processor. A thread of the class most of the PS5's threads have (FIFO, 700 unless it says
 * otherwise; smaller is more urgent) waits for one that is busy; AnyPad needs it for some
 * 20 us per report and moves up. Any other class is only written down. */
static void first_open(void)
{
    static const uint8_t k_sig[] = { 4, 6, 8, 10, 11, 12 };     /* ILL ABRT FPE BUS SEGV SYS */
    static int done;
    uint16_t rp[2] = { 0xffff, 0xffff }, up[2];
    long r, s = -1;
    unsigned i;

    if (done) return;
    done = 1;
    for (i = 0; i < sizeof k_sig; i++) got_signal(k_sig[i], fx_crash);
    r = fx6_syscall(466 /* rtprio_thread */, 0 /* look */, 0, (long)rp, 0, 0);
    if (!r && (rp[0] == 2 || rp[0] == 10) && rp[1] > 500) {
        up[0] = rp[0];
        up[1] = 500;
        s = fx6_syscall(466, 1 /* set */, 0, (long)up, 0, 0);
    }
    log_line("cpu: v2 class %u, priority %u (%ld)%s", rp[0], rp[1], r, s < 0 ? "" : s ? ", not raised" : ", now 500");
}

/* ---- who uses the pad: /data/anypad/bind_user -------------------------------
 *
 * fix6 binds every new virtual pad to the console's main user right after the
 * PS5 sees it (sceMbusBindDeviceWithUserId), and DELETES the virtual pad when
 * that bind fails. On the screen the PS5's "who is using this controller?"
 * appears and vanishes, and the pad is gone. Now:
 *   auto  (no file)  bind to the main user as before; if that fails the pad is
 *                    kept and the PS5's own question decides;
 *   ask              never bind: the PS5 asks, pick any profile with the pad;
 *   other            bind to a signed-in user who is not the main one.
 * The mode is read at every connection, so a change needs no restart. */

extern int32_t (*fx6_g_bind)(uint64_t dev, int32_t user) HIDDEN;   /* fix6's g_bind */
extern int32_t fx6_main_user(void) HIDDEN;
extern void fx6_respond(void *client, int status, const char *ctype, const char *body, long len) HIDDEN;

#ifndef BIND_FILE
#define BIND_FILE "/data/anypad/bind_user"
#endif
enum { BIND_AUTO, BIND_ASK, BIND_OTHER };
static const char k_bind_names[3][6] = { "auto", "ask", "other" };

static int bind_mode(void)
{
    char want[40];
    FILE *f = fopen(BIND_FILE, "r");
    int i, m = BIND_AUTO;

    if (!f) return BIND_AUTO;
    if (fgets(want, sizeof want, f)) {
        for (i = 0; want[i]; i++)
            if (want[i] == '\n' || want[i] == '\r' || want[i] == ' ') want[i] = 0;
        if (strcmp(want, "ask") == 0) m = BIND_ASK;
        else if (strcmp(want, "other") == 0) m = BIND_OTHER;
    }
    fclose(f);
    return m;
}

/* Called by fix6's vpad_poll in place of g_bind(dev, user); 0 keeps the pad. */
int32_t fx_bind(uint64_t dev, int32_t user)
{
    int m = bind_mode();
    int32_t u, r;

    if (m == BIND_ASK) {
        log_line("vpad %#llx: not bound (bind_user=ask): the PS5 asks who uses it", (unsigned long long)dev);
        return 0;
    }
    u = fx6_main_user();                /* reads bind_user again: "other" applies now */
    if (u == -1) u = user;
    r = fx6_g_bind(dev, u);
    if (r != 0)
        log_line("vpad %#llx: bind to user %#x failed (%#x): pad kept, choose the user on the PS5",
                 (unsigned long long)dev, (unsigned)u, (unsigned)r);
    else if (u != user)
        log_line("vpad %#llx: bound to user %#x (bind_user=other)", (unsigned long long)dev, (unsigned)u);
    return 0;
}

static void respond_mode(void *client, const char *ctype)
{
    char body[32];
    int n = snprintf(body, sizeof body, "{\"mode\":\"%s\"}", k_bind_names[bind_mode()]);
    fx6_respond(client, 200, ctype, body, n);
}

/* GET (g_arg 0): {"key":N}. POST (g_arg = the number): check 0..max, keep it in the
 * file (0 removes the file), use it at once, answer {"key":N}; a bad number is 400. */
static void set_num(void *client, const char *ctype, int max,
                    const char *file, const char *key, int *val, int *known)
{
    const char *arg = g_arg;
    char buf[48];
    int v = -1, n;
    FILE *f;

    if (!*known) { *val = read_num(file, max); *known = 1; }
    if (arg) {
        if (sscanf(arg, "%d", &v) != 1 || v < 0 || v > max) {
            fx6_respond(client, 400, ctype, "{\"error\":\"v\"}", 13);
            return;
        }
        if (v == 0) got_remove(file);
        else if ((f = fopen(file, "w"))) {
            n = snprintf(buf, sizeof buf, "%d\n", v);
            got_fwrite(buf, 1, (size_t)n, f);
            fclose(f);
        }
        *val = v;
        log_line("web: %s %d", key, v);
    }
    n = snprintf(buf, sizeof buf, "{\"%s\":%d}", key, *val);
    fx6_respond(client, 200, ctype, buf, n);
}

/* GET /api/lang (code 0), POST /api/lang?v=code: the language of the on-screen notices. */
static void api_lang(void *client, const char *ctype, const char *code)
{
    char buf[32];
    int now = lang_now(), i, n;
    FILE *f;

    if (code) {
        if ((i = lang_row(code, "")) < 0) {
            fx6_respond(client, 400, ctype, "{\"error\":\"v\"}", 13);
            return;
        }
        if (i != now) {                         /* the page tells it at every visit: written once */
            g_lang = i;
            n = snprintf(buf, sizeof buf, "%s\n", k_lang[i].code);
            if ((f = fopen(LANG_FILE, "w"))) {
                got_fwrite(buf, 1, (size_t)n, f);
                fclose(f);
            }
            log_line("web: lang %s", k_lang[i].code);
        }
    }
    n = snprintf(buf, sizeof buf, "{\"lang\":\"%s\"}", k_lang[g_lang].code);
    fx6_respond(client, 200, ctype, buf, n);
}

/* POST /api/note?<percent-encoded text>: the page writes its own errors into the
 * log, so a phone can read them at /api/log even when the PS5 browser can't show
 * anything. At most 20 lines a minute; control bytes become spaces. */
static long g_note_t0;
static int g_note_n;

static int hexv(int c)
{
    if (c >= '0' && c <= '9') return c - '0';
    c |= 0x20;
    return c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
}

static void api_note(void *client, const char *ctype, const char *q)
{
    char t[200];
    int i = 0, c, h, l;
    long now = now_us();

    if (!g_note_t0 || now - g_note_t0 > 60000000L) { g_note_t0 = now; g_note_n = 0; }
    if (++g_note_n > 20) {
        fx6_respond(client, 200, ctype, "{\"ok\":0}", 8);
        return;
    }
    while (*q && i < (int)sizeof t - 1) {
        c = (unsigned char)*q++;
        if (c == '%' && (h = hexv(q[0])) >= 0 && (l = hexv(q[1])) >= 0) { c = h * 16 + l; q += 2; }
        else if (c == '+') c = ' ';
        t[i++] = (char)(c < 0x20 || c == 0x7f ? ' ' : c);
    }
    t[i] = 0;
    log_line("page: %s", t);
    fx6_respond(client, 200, ctype, "{\"ok\":1}", 8);
}

static __attribute__((noinline)) int web_visual(void *client, const char *name)
{
    int i = 0;

    while (i < VISUAL_N && strcmp(name, k_visual[i].name)) i++;
    if (i == VISUAL_N) return 0;
    fx6_respond(client, 200, i < VISUAL_JPG ? "image/jpeg" : i < VISUAL_PICTURES ? "image/webp" : "font/woff",
                k_visual_bin + k_visual[i].off, k_visual[i].len);
    return 1;
}

/* web_poll's "not found" answer goes through here first (a POST already passed the X-AnyPad
 * check). `frame` is web_poll's frame: path at -0x1d0, method at -0x48. */
void fx_route(void *client, int status, const char *ctype, const char *body, long len, char *frame)
{
    const char *path = frame - 0x1d0, *method = frame - 0x48;
    int get = strcmp(method, "GET") == 0, post = strcmp(method, "POST") == 0;

    rumble_tick(now_us());
    if (get && strncmp(path, "/idiomas/", 9) == 0) {
        int i = lang_row(path + 9, ".js");
        if (i > 0) {                            /* 0 is the page itself */
            fx6_respond(client, 200, "text/javascript; charset=utf-8\r\nContent-Encoding: gzip",
                        k_lang_js + k_lang[i].off, k_lang[i].len);
            return;
        }
    }
    if (get && strncmp(path, "/visual/", 8) == 0 && web_visual(client, path + 8)) return;
    if (!get && !post) goto none;
    if (route(path, post, "/api/lang?v=")) {
        api_lang(client, ctype, g_arg);
        return;
    }
    if (route(path, post, "/api/overlay?")) {
        api_overlay(client, ctype);
        return;
    }
    if (get && strcmp(path, "/api/bind") == 0) {
        respond_mode(client, ctype);
        return;
    }
    if (post && strncmp(path, "/api/bind?mode=", 15) == 0) {
        const char *m = path + 15;
        int i;
        for (i = 0; i < 3; i++)
            if (strcmp(m, k_bind_names[i]) == 0) break;
        if (i == 3) {
            fx6_respond(client, 400, ctype, "{\"error\":\"mode\"}", 16);
            return;
        }
        if (i == BIND_AUTO) {
            got_remove(BIND_FILE);
        } else {
            FILE *f = fopen(BIND_FILE, "w");
            if (f) {
                got_fwrite(m, 1, strlen(m), f);
                got_fwrite("\n", 1, 1, f);
                fclose(f);
            }
        }
        log_line("web: who uses new pads: %s", k_bind_names[bind_mode()]);
        respond_mode(client, ctype);
        return;
    }
    if (get && strncmp(path, "/api/precision?", 15) == 0) {
        int n = api_precision(path + 15);
        if (n < 0) fx6_respond(client, 400, ctype, "{\"error\":\"slot\"}", 16);
        else fx6_respond(client, 200, ctype, g_json, n);
        return;
    }
    if (post && strncmp(path, "/api/rumble?", 12) == 0) {
        char buf[48];
        int n = api_rumble(path + 12, buf, sizeof buf);
        if (n < 0) fx6_respond(client, 400, ctype, "{\"error\":\"rumble\"}", 18);
        else fx6_respond(client, 200, ctype, buf, n);
        return;
    }
    if (post && strncmp(path, "/api/testmode?", 14) == 0) {
        char buf[64];
        int n = api_testmode(path + 14, buf, sizeof buf);
        if (n < 0) fx6_respond(client, 400, ctype, "{\"error\":\"testmode\"}", 20);
        else fx6_respond(client, 200, ctype, buf, n);
        return;
    }
    if (post && strncmp(path, "/api/deadzone?v=", 16) == 0) {    /* fix8-fix17 pages: both sticks */
        char buf[24];
        int v[ST_N], k, n;
        st_load();
        for (k = 0; k < ST_N; k++) v[k] = g_st[k];
        if (sscanf(path + 16, "%d%n", &v[0], &n) != 1 || path[16 + n] || v[0] < 0 || v[0] > 30) {
            fx6_respond(client, 400, ctype, "{\"error\":\"v\"}", 13);
            return;
        }
        v[3] = v[0];
        st_save(v);
        n = snprintf(buf, sizeof buf, "{\"dz\":%d}", v[0]);
        fx6_respond(client, 200, ctype, buf, n);
        return;
    }
    if (route(path, post, "/api/sticks?v=")) {
        char buf[64];
        int v[ST_N], n = 0;
        st_load();
        if (g_arg) {
            if (sscanf(g_arg, "%d,%d,%d,%d,%d,%d%n", v, v + 1, v + 2, v + 3, v + 4, v + 5, &n) != ST_N ||
                g_arg[n] || !st_ok(v)) {
                fx6_respond(client, 400, ctype, "{\"error\":\"v\"}", 13);
                return;
            }
            st_save(v);
        }
        n = snprintf(buf, sizeof buf, "{\"st\":[%d,%d,%d,%d,%d,%d]}", g_st[0], g_st[1], g_st[2], g_st[3], g_st[4], g_st[5]);
        fx6_respond(client, 200, ctype, buf, n);
        return;
    }
    if (route(path, post, "/api/touchpad?mode=")) {
        set_num(client, ctype, 2, TP_FILE, "tp", &g_tp, &g_tp_known);
        if (post) for (int s = 0; s < PREC_SLOTS; s++) tp_clear(s);
        return;
    }
    if (route(path, post, "/api/ds4rate?v=")) {
        set_num(client, ctype, 8, DS4_FILE, "ds4", &g_ds4, &g_ds4_known);
        if (post) ds4_resend();
        return;
    }
    if (route(path, post, "/api/send?v=")) {
        set_num(client, ctype, FINE, SEND_FILE, "send", &g_send, &g_send_known);
        return;
    }
    if (route(path, post, "/api/btlink?v=")) {
        set_num(client, ctype, 2, BTL_FILE, "btlink", &g_btl, &g_btl_known);
        return;
    }
    if (route(path, post, "/api/btyield?v=")) {
        set_num(client, ctype, 1, YIELD_FILE, "btyield", &g_yld, &g_yld_known);
        if (g_yld && g_y_until && fx6_g_host) yield_end(*(uint8_t **)(fx6_g_host + H_CTX), "turned off");
        return;
    }
    if (route(path, post, "/api/btfunc?v=")) {
        set_num(client, ctype, 2, FUNC_FILE, "btfunc", &g_fn_set, &g_fn_known);
        return;
    }
    if (post && strncmp(path, "/api/resume?id=", 15) == 0) {
        char expected[16];
        snprintf(expected, sizeof expected, "%u", g_ds_n);
        long now = now_ms();
        int ok = g_guard == GUARD_FULL && g_y_until > now && !strcmp(path + 15, expected);
        if (ok) {
            /* Use the normal expiry path after the USB pump reaps completions. */
            g_y_until = now;
            log_line("bt: 1.0 resume requested for window %u", g_ds_n);
        }
        fx6_respond(client, ok ? 200 : 409, ctype, ok ? "{\"ok\":1}" : "{\"ok\":0}", 8);
        return;
    }
    if (post && strcmp(path, "/api/dualsense") == 0) {
        int ok = !(g_guard == GUARD_FULL && g_ds_reason == WINDOW_PAGE) && window_open(WINDOW_PAGE);
        fx6_respond(client, ok ? 200 : 409, ctype, ok ? "{\"ok\":1}" : "{\"ok\":0}", 8);
        return;
    }
    if (post && strcmp(path, "/api/listen") == 0) {
        uint8_t *h = fx6_g_host;
        yld_known();
        if (!g_shared || !h || g_yld || own_state(h)) {
            fx6_respond(client, 409, ctype, "{\"ok\":0}", 8);
            return;
        }
        g_listen_end = now_ms() + LISTEN_MS;
        yield_end(*(uint8_t **)(h + H_CTX), "listen for a saved pad");
        log_line("bt: 1.0 listening for a saved pad for 20 s");
        fx6_respond(client, 200, ctype, "{\"ok\":1}", 8);
        return;
    }
    if (get && strcmp(path, "/api/btsys") == 0) {     /* fix22: what the watch saw */
        char buf[448], extra[224];
        long t = now_ms();
        long left = g_y_until > 0 ? g_y_until - t : 0;
        int n;

        yld_known();
        extra[0] = 0;
        if (g_shared) {
            uint8_t *c = fx6_g_host ? *(uint8_t **)(fx6_g_host + H_CTX) : 0;
            long listen = !g_yld && t < g_listen_end ? (g_listen_end - t + 999) / 1000 : 0;
            snprintf(extra, sizeof extra,
                     ",\"shared\":1,\"guard\":%d,\"listen\":%ld,\"pending\":%d,\"stopping\":%d,\"auto\":%d,\"windows\":%u,\"why\":%d,"
                     "\"total\":%ld,\"seen\":%d,\"cuts\":%u,\"log\":%d,\"ec\":%d,\"on\":%d",
                     g_guard, listen, c ? pending_reads(c, N_EVENT_RD) : -1,
                     c ? pending_reads(c + N_EVENT_RD, g_y_nacl) : -1, g_guard == GUARD_FULL && g_ds_reason != WINDOW_PAGE,
                     g_ds_n, g_guard == GUARD_FULL ? g_ds_reason : 0, (g_ds_ms + 999) / 1000, g_dw_dev != 0,
                     g_cuts, g_dw_on, g_ec_state, g_ps_known ? g_ps_n : -1);
        }
        n = snprintf(buf, sizeof buf, "{\"btyield\":%d,\"pauses\":%u,\"left\":%ld,\"sys_ev\":%u,\"sys_acl\":%u,"
                     "\"own_ev\":%u,\"own_acl\":%u,\"func\":%d,\"nfunc\":%d%s}", g_yld, g_y_n,
                     left > 0 ? (left + 999) / 1000 : 0, g_sys_ev, g_sys_acl, g_oth_ev, g_oth_acl,
                     g_fn_pick - 1, g_fn_n, extra);
        fx6_respond(client, 200, ctype, buf, n);
        return;
    }
    if (post && strncmp(path, "/api/note?", 10) == 0) {
        api_note(client, ctype, path + 10);
        return;
    }
none:
    fx6_respond(client, status, ctype, body, len);
}

/* web_poll calls respond(404) through this stub: hand fx_route web_poll's frame. */
#if defined(__x86_64__)
__asm__(".pushsection .text.fx_route_stub,\"ax\",@progbits\n"
        ".globl fx_route_stub\n"
        ".hidden fx_route_stub\n"
        "fx_route_stub:\n"
        "    mov %rbp, %r9\n"
        "    jmp fx_route\n"
        ".popsection\n");
#endif

/* fix21's code lives in the rest of fix6's dead generic_parse body, after
 * fx_generic_parse (.fxlo2; the gap after .text is full). */
#ifdef __clang__
#pragma clang section text=".text.fxkl"
#endif
/* ---- fix21: where the number of a new virtual pad comes from -------------------
 *
 * The PS5 tells which device a new virtual DualSense became only in a kernel log
 * line (SCE_MBUS_EVENT_DEVICE_ADDED [DeviceId:..][type:1][subType:22]
 * [capabilityBattery:0]). Without that number AnyPad can neither give the pad to
 * a user nor send it a single button: "virtual pad not identified (0 candidates),
 * left alone" and the pad does nothing on the PS5.
 *
 * fix6 took ONE source: a log server on 127.0.0.1:3232 when one answered, else
 * /dev/klog. Logs from a PS5 with etaHEN, kstuff, shadowmountplus and Payload
 * Manager showed whole sessions where that source gave nothing at all (0 lines
 * in 3 s, every pad of the session unusable) and others where /dev/klog gave
 * hundreds (every pad fine). Now every source is used at once:
 *   - /dev/klog (its lines are copied into AnyPad's log, as fix6 did);
 *   - log servers on 127.0.0.1:3232 and :9081 (etaHEN's klog port);
 *   - kern.msgbuf, the kernel's message buffer read like dmesg does: nothing is
 *     taken from anyone and no server is needed; read every 100 ms.
 * A number counts only if it was not already in the logs before AddDevice (a
 * source's backlog, the buffer as it was) and is not a pad AnyPad already has:
 * the same line seen by two sources is one candidate; two different numbers are
 * still "ambiguous" and nothing is bound, as in fix6. */

extern int (*const got_open)(const char *, int, ...) HIDDEN;
extern long (*const got_read)(int, void *, size_t) HIDDEN;
extern int (*const got_close)(int) HIDDEN;
extern int (*const got_socket)(int, int, int) HIDDEN;
extern int (*const got_connect)(int, const void *, unsigned) HIDDEN;
extern int (*const got_fcntl)(int, int, ...) HIDDEN;
extern int *(*const got___error)(void) HIDDEN;
extern int (*const got_sysctl)(const int *, unsigned, void *, size_t *, const void *, size_t) HIDDEN;
extern void *(*const got_malloc)(size_t) HIDDEN;
extern char *(*const got_strstr)(const char *, const char *) HIDDEN;

extern int fx6_g_log_fd HIDDEN;                 /* fix6's g_log_fd */
extern int fx6_g_pending HIDDEN;                /* slot being identified, -1: none */
extern int fx6_g_matches HIDDEN;
extern uint64_t fx6_g_match_dev HIDDEN;
extern long fx6_g_t_match HIDDEN;

#define KL_SRC      3                           /* streamed sources: klog, 3232, 9081 */
#define KL_LINE     1024
#define KL_ANCHOR   1024                        /* 1.0.2: was 128. The PS5 repeats itself word for word (the same
                                                 * controller turned off twice): what came between was skipped */
#define KL_DRAIN    512                         /* x 1 KiB read at open: the backlog */
#define KL_MSGBUF_MAX (4u << 20)
#define KL_MSGBUF_MS  100
#define KL_SENTINEL 0x7ffe                      /* what g_log_fd holds while sources are open */
#define VP_READY_ST 3

static int g_kl_fd[KL_SRC] = { 0 };             /* fd + 1: 0 is closed (zero-initialised) */
static char g_kl_line[KL_SRC][KL_LINE];
static size_t g_kl_len[KL_SRC];
static unsigned g_kl_lines[KL_SRC];
static int g_kl_err[KL_SRC];
static int g_kl_open;                           /* sources open for this identification */
static int g_kl_found;                          /* who saw the candidate in use + 1 (4: msgbuf); 0: none */
/* candidates per tier: 0 = /dev/klog and kern.msgbuf (only lines that are new),
 * 1 = the log servers (they may send old lines late); tier 1 counts only while
 * tier 0 has none */
static int g_kl_tm[2], g_kl_tsrc[2];
static uint64_t g_kl_tdev[2];
static long g_kl_tt[2];
static int g_kl_mib[24];
static size_t g_kl_miblen;                      /* 0: not looked up, (size_t)-1: none */
static char *g_kl_mb;
static size_t g_kl_mbcap;
static int g_kl_mb_on, g_kl_mb_err;
static unsigned g_kl_mb_reads, g_kl_mb_lines, g_kl_mb_lost;
static long g_kl_mb_t;
static char g_kl_anchor[KL_ANCHOR];             /* the buffer's last bytes, last time we looked */
static size_t g_kl_anchor_len;
static int g_kl_learn;                          /* 1.0.2: the next look is the watch's first: the old lines too */
static size_t g_kl_mb_len;                      /* what the buffer holds */

static const char g_kl_name[4][10] = { "/dev/klog", "3232", "9081", "msgbuf" };   /* no pointers in .fxro */
static void dw_line(char *line, size_t n, int old);

static void memcpy_small(void *d, const void *s, size_t n)
{
    uint8_t *a = d;
    const uint8_t *b = s;
    while (n--) *a++ = *b++;
}

static int kl_space(int c) { return c == ' ' || (c >= '\t' && c <= '\r'); }
static int kl_hexval(int c)
{
    if (c >= '0' && c <= '9') return c - '0';
    c |= 0x20;
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

/* fix6's log_number: KEY must start the line or follow '[' or a space, and be
 * followed by ':' or '='; spaces may follow; the number (base 16, or base 0 as
 * strtoull reads it) must end in ']', ',' or a space; a KEY found twice is no
 * answer. Returns 1 with *out set, else 0. */
int fx_kl_number(const char *line, const char *key, int base, uint64_t *out)
{
    size_t kl = strlen(key);
    const char *p = got_strstr(line, key);
    int found = 0;

    while (p) {
        if ((p == line || p[-1] == '[' || kl_space((unsigned char)p[-1])) && (p[kl] == ':' || p[kl] == '=')) {
            const char *q = p + kl + 1, *s;
            uint64_t v = 0;
            int b = base, d, n = 0;

            if (found) return 0;
            while (*q == ' ') q++;
            if (b == 16) {
                if (kl_hexval((unsigned char)*q) < 0) return 0;
                if (q[0] == '0' && (q[1] | 0x20) == 'x' && kl_hexval((unsigned char)q[2]) >= 0) q += 2;
            } else {
                if (*q < '0' || *q > '9') return 0;
                if (q[0] == '0' && (q[1] | 0x20) == 'x' && kl_hexval((unsigned char)q[2]) >= 0) { b = 16; q += 2; }
                else if (q[0] == '0') b = 8;
                else b = 10;
            }
            for (s = q; (d = kl_hexval((unsigned char)*s)) >= 0 && d < b; s++, n++) {
                if (v > (~(uint64_t)0 - (uint64_t)d) / (uint64_t)b) return 0;      /* ERANGE */
                v = v * (uint64_t)b + (uint64_t)d;
            }
            if (n == 0) return 0;
            if (*s != ']' && *s != ',' && !kl_space((unsigned char)*s)) return 0;
            *out = v;
            found = 1;
            p = got_strstr(s, key);
            continue;
        }
        p = got_strstr(p + kl, key);
    }
    return found;
}

/* The device number of a virtual DualSense appearing in LINE, or 0. */
uint64_t fx_kl_virtual_device(const char *line)
{
    uint64_t type, sub, bat, dev;

    if (!got_strstr(line, "SCE_MBUS_EVENT_DEVICE_ADDED")) return 0;
    if (!fx_kl_number(line, "type", 0, &type) || type != 1) return 0;
    if (!fx_kl_number(line, "subType", 0, &sub) || sub != 22) return 0;
    if (!fx_kl_number(line, "capabilityBattery", 0, &bat) || bat != 0) return 0;
    if (!fx_kl_number(line, "DeviceId", 16, &dev)) return 0;
    return dev;
}

/* A virtual pad number seen by source SRC. Before AddDevice (no slot pending)
 * it is old news. Numbers come back (the PS5 hands out a free one again), so
 * only a pad AnyPad holds right now is left out. Counted as fix6 did, per tier;
 * what fix6 reads is tier 0's count, or tier 1's while tier 0 has none and has
 * read nothing at all (a server's old line must not beat a working /dev/klog). */
void fx_kl_seen(uint64_t dev, int src)
{
    int t = (src == 1 || src == 2), i;

    if (!dev || fx6_g_pending < 0) return;
    for (i = 0; i < 4; i++) {
        const uint8_t *v = fx6_g_slot + i * 0x68;
        if (*(const int32_t *)v == VP_READY_ST && *(const uint64_t *)(v + 0x10) == dev) return;
    }
    if (g_kl_tm[t] == 0) {
        g_kl_tdev[t] = dev;
        g_kl_tt[t] = now_ms();
        g_kl_tsrc[t] = src;
    }
    if (g_kl_tm[t] == 0 || dev != g_kl_tdev[t]) g_kl_tm[t]++;
    t = g_kl_tm[0] ? 0 : 1;
    if (t && (g_kl_lines[0] || g_kl_mb_lines)) return;  /* /dev/klog or kern.msgbuf work: theirs decides */
    fx6_g_matches = g_kl_tm[t];
    fx6_g_match_dev = g_kl_tdev[t];
    fx6_g_t_match = g_kl_tt[t];
    g_kl_found = g_kl_tsrc[t] + 1;
}

/* Reads at most ROUNDS x 1 KiB from streamed source SRC. */
static void kl_read_src(int src, int rounds)
{
    char buf[1024];

    while (rounds-- > 0 && g_kl_fd[src]) {
        long n = got_read(g_kl_fd[src] - 1, buf, sizeof buf), i;
        if (n == 0 && src != 0) {                       /* the server hung up */
            got_close(g_kl_fd[src] - 1);
            g_kl_fd[src] = 0;
            return;
        }
        if (n <= 0) {
            int e = n < 0 ? *got___error() : 0;
            if (n < 0 && e != FX_EAGAIN && e != FX_EINPROGRESS && src != 0) {   /* refused, reset */
                g_kl_err[src] = e;
                got_close(g_kl_fd[src] - 1);
                g_kl_fd[src] = 0;
            }
            return;
        }
        for (i = 0; i < n; i++) {
            char c = buf[i];
            if (c != '\n' && g_kl_len[src] < KL_LINE - 1) {
                g_kl_line[src][g_kl_len[src]++] = c;
                continue;
            }
            g_kl_line[src][g_kl_len[src]] = '\0';
            g_kl_len[src] = 0;
            g_kl_lines[src]++;
            if (src == 0) log_line("klog: %s", g_kl_line[0]);      /* taken from /dev/klog: kept, not lost */
            fx_kl_seen(fx_kl_virtual_device(g_kl_line[src]), src);
            if (c != '\n') g_kl_line[src][g_kl_len[src]++] = c;     /* a long line goes on */
        }
    }
}

/* kern.msgbuf, read like dmesg: a copy of the kernel's buffer, nothing taken.
 * Only whole lines after the anchor (the bytes that ended the buffer last time)
 * are new; the first look only sets the anchor. */
static void kl_msgbuf_scan(void)
{
    size_t len, last, start, p, b, n;
    char line[KL_LINE];
    int old = g_kl_learn;

    if (!g_kl_mb_on) return;
    len = g_kl_mbcap - 1;
    if (got_sysctl(g_kl_mib, (unsigned)g_kl_miblen, g_kl_mb, &len, 0, 0) != 0) {
        g_kl_mb_err = *got___error();
        g_kl_mb_on = 0;
        return;
    }
    if (len >= g_kl_mbcap) len = g_kl_mbcap - 1;
    g_kl_mb_len = len;
    g_kl_mb_reads++;
    for (last = len; last > 0 && g_kl_mb[last - 1] != '\n'; last--) ;
    if (last == 0) return;                              /* no whole line yet */
    start = old ? 0 : last;
    if (g_kl_anchor_len && !old) {
        size_t al = g_kl_anchor_len, k;
        p = last >= al ? last - al + 1 : 0;             /* shorter than the anchor: not there */
        while (p-- > 0) {                               /* the newest place it fits */
            for (k = 0; k < al && g_kl_mb[p + k] == g_kl_anchor[k]; k++) ;
            if (k == al) break;
        }
        if (p != (size_t)-1) {
            start = p + al;
        } else {                                        /* overwritten: skip once, look again */
            g_kl_mb_lost++;
            if (g_dw_on > 0) { old = 1; start = 0; }    /* but who is on now? */
        }
    }
    for (p = start; p < last; p = b + 1) {
        for (b = p; b < last && g_kl_mb[b] != '\n' && g_kl_mb[b] != '\0'; b++) ;
        n = b - p;
        if (n == 0) continue;
        if (n > KL_LINE - 2) n = KL_LINE - 2;
        memcpy_small(line, g_kl_mb + p, n);
        line[n] = '\n';                                 /* a number at the very end still ends */
        line[n + 1] = '\0';
        if (g_dw_on > 0) dw_line(line, n, old);
        if (old) continue;
        g_kl_mb_lines++;
        fx_kl_seen(fx_kl_virtual_device(line), 3);
    }
    g_kl_learn = 0;
    n = last < KL_ANCHOR ? last : KL_ANCHOR;
    memcpy_small(g_kl_anchor, g_kl_mb + last - n, n);
    g_kl_anchor_len = n;
}

static int kl_msgbuf_open(void)
{
    static const int name2oid[2] = { 0, 3 };
    static const char name[] = "kern.msgbuf";
    size_t len;

    if (g_kl_miblen == 0) {
        size_t l = sizeof g_kl_mib;
        if (got_sysctl(name2oid, 2, g_kl_mib, &l, name, sizeof name - 1) != 0 || l < sizeof(int)) {
            g_kl_mb_err = *got___error();
            g_kl_miblen = (size_t)-1;
            return 0;
        }
        g_kl_miblen = l / sizeof(int);
    }
    if (g_kl_miblen == (size_t)-1) return 0;
    len = 0;
    if (got_sysctl(g_kl_mib, (unsigned)g_kl_miblen, 0, &len, 0, 0) != 0) {
        g_kl_mb_err = *got___error();
        return 0;
    }
    len = len * 2 + 65536;                              /* it fills up to its size while we look */
    if (len < (512u << 10)) len = 512u << 10;
    if (len > KL_MSGBUF_MAX) { g_kl_mb_err = -1; return 0; }
    if (len > g_kl_mbcap) {
        char *m = got_malloc(len);                      /* kept: one buffer for AnyPad's life */
        if (!m) { g_kl_mb_err = -2; return 0; }
        g_kl_mb = m;                                    /* the old one is small and leaks once */
        g_kl_mbcap = len;
    }
    return 1;
}

/* ---- 1.0.2: what the PS5 says about its own controllers ----------------------------
 *
 * 1.0.1 looked at the kernel's message buffer (as above: a copy, nothing is taken) only
 * during a DualSense window. But the PS5 says there that it turns a controller off, and
 * says so before the controller hears of it (see window_open). So on the shared chip the
 * buffer is looked at all the time: every 4 ms or as often as it costs 5 % of the time
 * (one look is measured) while a controller of the PS5's may be on and AnyPad reads the
 * chip; else every 250 ms. The first look goes through the old lines, to know which
 * controllers of the PS5's are on. Lines about devices (mbus, DUALSENSE, disconnect) go to
 * AnyPad's log as "ps5: ...", at most 20 a minute, 80 while a window is open.
 * AnyPad's own virtual pads end in 030d and do not count. */
#define DW_FAST_US   4000L
#define DW_CALM_US 250000L

static long g_dw_t, g_dw_cost;          /* us: the last look; what one takes */
static long g_dw_min;                   /* ms: the minute the lines are counted in */
static int g_dw_lines;

static void ps_pad(uint64_t dev, int on)
{
    int i;

    for (i = 0; i < g_ps_n && g_ps_dev[i] != dev; i++) ;
    if (!on) {
        if (i < g_ps_n) g_ps_dev[i] = g_ps_dev[--g_ps_n];
    } else if (i == g_ps_n && i < 4) {
        g_ps_dev[g_ps_n++] = dev;
    }
}

static void dw_tick(const uint8_t *c)
{
    long t = now_us(), every = DW_CALM_US;

    if (g_dw_on < 0) return;
    if (!g_dw_on) {
        if (g_kl_open) return;          /* a pad is being identified: its own look comes first */
        g_kl_mb_on = kl_msgbuf_open();
        g_ps_known = g_ps_n = 0;
        g_dw_cost = 0;
        g_kl_learn = g_dw_on = 1;
    } else {
        if ((g_guard == GUARD_FULL ? g_ds_reason == WINDOW_MENU : *(int *)(c + CTX_NEV) + *(int *)(c + CTX_NACL) > 0) &&
            (g_ps_n || !g_ps_known)) {
            every = g_dw_cost * 20;
            if (every < DW_FAST_US) every = DW_FAST_US;
            if (every > 100000) every = 100000;
        }
        /* 1.0.3: right after a report if one is near: up to a quarter early, 2.5 ms late (what
         * the PS5 does with its controller cannot wait longer). No pad sends during a window. */
        if (t - g_dw_t < every - (t - g_rep_t < 1500 ? every / 4 : 0)) return;
        if (g_guard != GUARD_FULL && !calm(t, t - g_dw_t > every + 2500)) return;
    }
    every = g_kl_learn;                 /* the first look? */
    kl_msgbuf_scan();
    g_dw_t = now_us();
    t = g_dw_t - t;
    if (!g_kl_mb_on) {
        g_dw_on = -1;
        g_kl_learn = 0;
        log_line("bt: 1.0.2 the PS5's log is not readable (%d): no watch", g_kl_mb_err);
    } else if (every) {
        log_line("bt: 1.0.2 watching the PS5's log: %u KiB, %ld us the first look, controllers of the PS5's on: %d%s",
                 (unsigned)(g_kl_mb_len >> 10), t, g_ps_n, g_ps_known ? "" : " (not known)");
    } else {
        g_dw_cost = g_dw_cost ? (g_dw_cost * 7 + t) / 8 : t;
    }
}

static void dw_line(char *line, size_t n, int old)
{
    const char *p;
    uint64_t dev = 0, v;
    long t = now_ms();
    int d;

    if ((p = got_strstr(line, "sceMbusDisconnectDevice(")) != NULL) {
        for (p += 24; *p == ' '; p++) ;
        if (*p == '0' && (p[1] | 0x20) == 'x') p += 2;
        for (; (d = kl_hexval((unsigned char)*p)) >= 0; p++) dev = dev << 4 | (unsigned)d;
        if (dev && (dev & 0xfff) != 0x30d && !old) turned_off(dev, t);
    } else if ((p = got_strstr(line, "SCE_MBUS_EVENT_DEVICE_")) != NULL &&
               fx_kl_number(line, "DeviceId", 16, &dev) && dev && (dev & 0xfff) != 0x30d) {
        if (p[22] == 'R') {                             /* REMOVED */
            if (fx_kl_number(line, "SubType", 0, &v) && v == 22) g_ps_known = 1;
            ps_pad(dev, 0);
        } else if (fx_kl_number(line, "type", 0, &v) && v == 1) {
            g_ps_known = 1;
            ps_pad(dev, 1);
            if (!old) controller_added(dev, t);
        }
    } else if (!old && got_strstr(line, "SCE_MBUS_EVENT_BT_UNKNOWN_DEVICE")) {
        if (g_guard == GUARD_FULL && g_ds_reason != WINDOW_PAGE && !g_dw_dev && g_y_until > t + 400) {
            g_y_until = t + 400;
            g_ds_ms = g_y_until - g_win_t;
            log_line("bt: unknown BT device rejected by PS5: ending window %u", g_ds_n);
        }
    } else if (!old && g_ps_n + !g_ps_known && got_strstr(line, "[ReactPopupMenu : PopupModalScene] ->")) {
        window_open(WINDOW_MENU);                       /* a menu of the PS5's closes: it may be "turn off" */
        return;
    }
    if (old) return;
    if (t - g_dw_min >= 60000 || t - g_dw_min < 0) {
        g_dw_min = t;
        g_dw_lines = 0;
    }
    if (g_dw_lines >= (g_guard == GUARD_FULL ? 80 : 20)) return;
    if (!got_strstr(line, "MBUS") && !got_strstr(line, "Mbus") && !got_strstr(line, "mbus") &&
        !got_strstr(line, "DUALSENSE") && !got_strstr(line, "isconnect")) return;
    g_dw_lines++;
    line[n] = '\0';
    log_line("ps5: %s", line);
    line[n] = '\n';
}

/* In place of fix6's choice of ONE source (socket/connect 3232, else /dev/klog):
 * opens them all, reads what each already has (old: not counted), and says
 * which work. Returns 0, or -1 with errno set when there is no source at all. */
int fx_log_open(void)
{
    static const int port[KL_SRC] = { 0, 3232, 9081 };
    char msg[200];
    int i, r, n = 0, e0 = 0, k;

    for (i = 0; i < KL_SRC; i++) {
        if (g_kl_fd[i]) got_close(g_kl_fd[i] - 1);
        g_kl_fd[i] = 0;
        g_kl_len[i] = 0;
        g_kl_lines[i] = 0;
        g_kl_err[i] = 0;
    }
    g_kl_tm[0] = g_kl_tm[1] = 0;
    g_kl_found = 0;
    g_kl_mb_reads = g_kl_mb_lines = g_kl_mb_lost = 0;   /* g_kl_mb_err kept: why it is off */
    if (g_dw_on <= 0) g_kl_anchor_len = 0;              /* the watch goes on where it was */
    r = got_open("/dev/klog", 4 /* O_RDONLY | O_NONBLOCK */);
    if (r >= 0) g_kl_fd[0] = r + 1; else g_kl_err[0] = e0 = *got___error();
    for (i = 1; i < KL_SRC; i++) {
        r = lo_open(1, port[i], 0);
        if (r >= 0) g_kl_fd[i] = r + 1; else g_kl_err[i] = -r - 1;
    }
    g_kl_mb_on = kl_msgbuf_open();
    for (i = 0; i < KL_SRC; i++) if (g_kl_fd[i]) n++;
    if (g_kl_mb_on) n++;
    k = snprintf(msg, sizeof msg, "vpad: kernel log sources:");
    for (i = 0; i < KL_SRC && k > 0 && k < (int)sizeof msg; i++)
        k += g_kl_fd[i] ? snprintf(msg + k, sizeof msg - k, " %s open,", g_kl_name[i])
                        : snprintf(msg + k, sizeof msg - k, " %s no (%d),", g_kl_name[i], g_kl_err[i]);
    if (k > 0 && k < (int)sizeof msg)
        snprintf(msg + k, sizeof msg - k, g_kl_mb_on ? " msgbuf %u KiB" : " msgbuf no (%d)",
                 g_kl_mb_on ? (unsigned)(g_kl_mbcap >> 10) : (unsigned)g_kl_mb_err);
    log_line("%s", msg);
    if (n == 0) {
        g_kl_open = 0;
        *got___error() = e0;
        return -1;
    }
    g_kl_open = 1;
    fx6_g_log_fd = KL_SENTINEL;
    for (i = 0; i < KL_SRC; i++) kl_read_src(i, KL_DRAIN);   /* backlog, up to "nothing more" */
    kl_msgbuf_scan();                                   /* sets the anchor */
    g_kl_mb_t = now_ms();
    return 0;
}

/* In place of fix6's log_source_read (both of its callers). */
void fx_log_read(void)
{
    int i;
    long now;

    if (!g_kl_open) return;
    for (i = 0; i < KL_SRC; i++) kl_read_src(i, 8);
    now = now_ms();
    if (g_kl_mb_on && (fx6_g_pending < 0 || now - g_kl_mb_t >= KL_MSGBUF_MS)) {
        g_kl_mb_t = now;
        kl_msgbuf_scan();
    }
}

/* In place of fix6's close(g_log_fd), where an identification ends. */
int fx_log_close(int fd_unused)
{
    int i, k;
    char msg[200];

    (void)fd_unused;
    if (!g_kl_open) return 0;
    /* one line per identification: what each source gave (g_pending is already -1) */
    k = snprintf(msg, sizeof msg, "vpad: kernel log read:");
    for (i = 0; i < KL_SRC && k > 0 && k < (int)sizeof msg; i++)
        if (g_kl_fd[i] || g_kl_lines[i])
            k += snprintf(msg + k, sizeof msg - k, " %s %u lines,", g_kl_name[i], g_kl_lines[i]);
    if (k > 0 && k < (int)sizeof msg)
        k += snprintf(msg + k, sizeof msg - k, " msgbuf %u reads %u lines %u lost",
                      g_kl_mb_reads, g_kl_mb_lines, g_kl_mb_lost);
    if (g_kl_found > 0 && k > 0 && k < (int)sizeof msg)
        snprintf(msg + k, sizeof msg - k, "; %#llx from %s (%d+%d)",
                 (unsigned long long)g_kl_tdev[g_kl_found == 2 || g_kl_found == 3],
                 g_kl_name[g_kl_found - 1], g_kl_tm[0], g_kl_tm[1]);
    log_line("%s", msg);
    for (i = 0; i < KL_SRC; i++) {
        if (g_kl_fd[i]) got_close(g_kl_fd[i] - 1);
        g_kl_fd[i] = 0;
        g_kl_len[i] = 0;
    }
    g_kl_open = 0;
    return 0;
}
#ifdef __clang__
#pragma clang section text=""
#endif

#include "usb_pads.c"
