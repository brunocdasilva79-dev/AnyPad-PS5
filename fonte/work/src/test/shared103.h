/* 1.0.3, in the built ELF: the places changed for the end of the program. The wait for the
 * chip is in fix17's part, the whole program from start to end (a crash too) in run_all.c. */
static int fix103(const uint8_t *elf)
{
    int fail = 0;
    uint64_t wp = target(0x16317, 0);
    const uint8_t *im = elf + 0x4000;
#define CALL67(va) (im[va] == 0x67 && im[(va) + 1] == 0xE8)
#define LOADS(va, what) (im[va] == 0x48 && im[(va) + 1] == 0x8b && im[(va) + 2] == 0x3d && \
                         (int64_t)(va) + 7 + *(const int32_t *)(im + (va) + 3) == (what))

    printf(" 1.0.3: the end of the program:\n");
    CHECK(LOADS(0x161da, 0x99038) && CALL67(0x161e1) && in_new(target(0x161e1, 1)), "main ends Bluetooth first (fx_close, g_host)");
    CHECK(LOADS(0x161e7, 0x99118) && CALL67(0x161ee) && target(0x161ee, 1) == 0xfcf0, "...and the page's server after it (fix6's web_stop, g_web): fix6 freed it first");
    CHECK(im[0x16317] == 0xE9 && CALL67(0x15db7) && in_new(wp) && target(0x15db7, 1) == wp, "both looks at the page's requests go through fx_web_poll");
    CHECK(CALL67(0x255) && in_new(target(0x255, 1)), "log_line's fflush goes through fx_log_flush");
    CHECK(g_sig[11] && g_sig[11] == g_sig[10] && g_sig[11] == g_sig[8] && g_sig[11] == g_sig[6] && g_sig[11] == g_sig[4] && g_sig[11] == g_sig[12] &&
          in_new((uint64_t)((uint8_t *)g_sig[11] - BASE)) && !g_sig[2] && !g_sig[9] && !g_sig[15], "opening the chip sets the crash handler, for a crash's signals only");
    CHECK(g_rtset == (2 << 16 | 500), "and asks for priority 500 when it has 767");
    return fail;
}
