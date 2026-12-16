/* 1.0.1 host tests: the QoS asked for a pad's classic link (tune_tick) and qos_relax,
 * which undoes a guaranteed QoS when a DualSense window opens. inject.c is included so
 * its static parts can be reached; built with test/shim.c only (not inject.c again). */
#include "../inject.c"

__attribute__((visibility("default"))) int printf(const char *, ...);
extern int g_ncmd, g_cmds[64][2];
extern unsigned char g_cmdp[64][8];
extern int g_nopcmd, g_opcmd_len[64];
extern unsigned g_opcmd[64];
extern uint8_t g_opcmd_p[64][8];
extern char g_all_log[];

static int g_fail, g_checks;
#define CHECK(c) do { g_checks++; if (!(c)) { printf("  FAIL %s:%d  %s\n", __FILE__, __LINE__, #c); g_fail++; } } while (0)

static uint8_t g_h[LINK_BASE + PREC_SLOTS * LINK_SIZE];
static uint8_t g_c[64];
static long g_t = 1000000;

static void link_up(int s, int handle)
{
    uint8_t *L = link_at(g_h, s);
    *(int *)L = 1;
    *(int *)(L + 0xc) = 1;
    *(int *)(L + 0x10) = handle;
    *(int *)(L + 0x11f0) = 0;
}

/* tune_tick every 50 ms until slot s sent its QoS Setup: its service type (-1: none) */
static int tune_to_qos(int s)
{
    int i, n0 = g_ncmd;

    for (i = 0; i < 20 && !(g_tune[s].step == 5 && g_ncmd > n0); i++) {
        tune_tick(g_h, g_t);
        g_t += 50000;
    }
    if (g_ncmd == n0 || g_cmds[g_ncmd - 1][0] != OP_QOS_SETUP || g_cmds[g_ncmd - 1][1] != 20) return -1;
    return g_cmdp[g_ncmd - 1][3];
}

/* the chip's QoS Setup Complete for a handle */
static void qos_done(int status, int handle, int service)
{
    uint8_t ev[23] = { 0x0d, 21, (uint8_t)status, (uint8_t)handle, (uint8_t)(handle >> 8), 0, (uint8_t)service,
                       0x00, 0x7d, 0, 0, 0, 0, 0, 0, 0xc4, 0x09, 0, 0, 0xff, 0xff, 0xff, 0xff };
    fx_hci_event(ev, sizeof ev, g_h);
}

int main(void)
{
    int k;

    /* the saved choice: 2 survives a restart (1.0.1's first build cut it to 1) */
    {
        FILE *f = got_fopen(BTL_FILE, "w");
        if (f) { got_fwrite("2\n", 1, 2, f); got_fclose(f); }
        g_btl_known = 0;
        tune_tick(g_h, g_t);
        CHECK(g_btl_known && g_btl == 2);
        got_remove(BTL_FILE);
        g_btl_known = 0;
        tune_tick(g_h, g_t);
        CHECK(g_btl == 0);                              /* no file: 0, best effort */
    }

    /* 0 (default): best effort from the start, and a refusal is not asked again */
    link_up(0, 0x041);
    CHECK(tune_to_qos(0) == 1);
    CHECK(g_cmdp[g_ncmd - 1][0] == 0x41 && g_cmdp[g_ncmd - 1][1] == 0);
    qos_done(0x2a, 0x041, 1);
    k = g_ncmd;
    for (int i = 0; i < 6; i++) { tune_tick(g_h, g_t); g_t += 50000; }
    CHECK(g_ncmd == k);
    qos_relax(g_c);
    CHECK(g_nopcmd == 0);                               /* nothing reserved: nothing to undo */
    *(int *)link_at(g_h, 0) = 0;
    tune_tick(g_h, g_t);
    CHECK(g_tune[0].handle == 0);
    g_coexist = 0;

    /* 1: no tuning at all */
    g_btl = 1;
    link_up(0, 0x042);
    k = g_ncmd;
    for (int i = 0; i < 20; i++) { tune_tick(g_h, g_t); g_t += 50000; }
    CHECK(g_ncmd == k);
    *(int *)link_at(g_h, 0) = 0;
    tune_tick(g_h, g_t);

    /* 2 (Máximo): guaranteed, as fix19..1.0; a refusal: once more as best effort */
    g_btl = 2;
    link_up(0, 0x043);
    CHECK(tune_to_qos(0) == 2);
    qos_done(0x2a, 0x043, 2);
    CHECK(tune_to_qos(0) == 1);
    qos_done(0, 0x043, 1);
    qos_relax(g_c);
    CHECK(g_nopcmd == 0);                               /* refused, then best effort: nothing to undo */
    g_coexist = 0;

    /* 2: granted (answer seen) on slot 1, and one whose answer went to the PS5 on slot 2 */
    link_up(1, 0x002);
    CHECK(tune_to_qos(1) == 2);
    qos_done(0, 0x002, 2);
    CHECK(g_tune[1].qos == 0 && g_tune[1].qos_lat == 2500);
    link_up(2, 0x004);
    CHECK(tune_to_qos(2) == 2);
    CHECK(g_tune[2].qos == -1);
    link_up(3, 0x005);                                  /* a link not tuned yet */
    tune_tick(g_h, g_t);
    CHECK(g_tune[3].step == 1);
    qos_relax(g_c);
    CHECK(g_coexist == 1 && g_nopcmd == 2);
    CHECK(g_opcmd[0] == OP_QOS_SETUP && g_opcmd_len[0] == 20 && g_opcmd_p[0][0] == 0x02 && g_opcmd_p[0][1] == 0 &&
          g_opcmd_p[0][2] == 0 && g_opcmd_p[0][3] == 1);
    CHECK(g_opcmd[1] == OP_QOS_SETUP && g_opcmd_p[1][0] == 0x04 && g_opcmd_p[1][3] == 1);
    CHECK(got_strstr(g_all_log, "bt: 1.0.1 handle 0x002: QoS back to best effort for the DualSense (1)") != NULL);
    CHECK(got_strstr(g_all_log, "bt: 1.0.1 handle 0x004: QoS back to best effort for the DualSense (1)") != NULL);
    qos_relax(g_c);
    CHECK(g_nopcmd == 2);                               /* once */
    CHECK(tune_to_qos(3) == 1 && g_cmdp[g_ncmd - 1][0] == 0x05);   /* after a window, 2 asks best effort too */
    k = g_ncmd;
    for (int i = 0; i < 10; i++) { tune_tick(g_h, g_t); g_t += 50000; }
    CHECK(g_ncmd == k);                                 /* the links undone are not asked again */

    printf("test_qos: %d checks, %d failed\n", g_checks, g_fail);
    return g_fail ? 1 : 0;
}
