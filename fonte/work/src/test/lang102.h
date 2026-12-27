/* 1.0.2, in the built ELF: the language files, the language setting, and fix6's own notify()
 * with the text of every notice in every language. */
#include "lang.h"
#include "visual.h"

static struct { int icon, target; char pad[0x25]; char text[0xc03]; } g_sent_note;     /* what the PS5 gets: text at 0x2d */
static int g_nsent_note, g_note_align;
static int stub_send_note(int dev, void *req, size_t n, int block)
{
    (void)dev; (void)block;
    memcpy(&g_sent_note, req, n < sizeof g_sent_note ? n : sizeof g_sent_note);
    g_nsent_note++;
    return 0;
}
static void *stub_memset(void *p, int c, size_t n)       /* a call made with the stack as the ABI wants it */
{
    g_note_align = ((uintptr_t)__builtin_frame_address(0) & 15) == 0;
    return memset(p, c, n);
}
typedef void (*notify_t)(const char *, ...);
/* f(text) with values in the two registers notify uses and has to give back */
int keeps_regs(notify_t f, const char *text);
__asm__(".text\nkeeps_regs:\n"
        "push %rbx\n push %r14\n sub $8, %rsp\n mov %rdi, %r11\n mov %rsi, %rdi\n"
        "mov $0x1111, %ebx\n mov $0x2222, %r14d\n xor %eax, %eax\n call *%r11\n"
        "xor %eax, %eax\n cmp $0x1111, %rbx\n jne 1f\n cmp $0x2222, %r14\n jne 1f\n inc %eax\n"
        "1: add $8, %rsp\n pop %r14\n pop %rbx\n ret\n");
static size_t want5(const char *t)                      /* where the 6th notice starts */
{
    const char *p = t;
    int i;
    for (i = 0; i < 5; i++) p += strlen(p) + 1;
    return (size_t)(p - t);
}

static char *slurp(const char *path, long *n)
{
    FILE *f = fopen(path, "rb");
    char *b;

    *n = 0;
    if (!f) return NULL;
    b = malloc(1 << 20);
    *n = (long)fread(b, 1, 1 << 20, f);
    fclose(f);
    return b;
}

static void lang_file(const char *dir, char *out, size_t n)
{
    char p[600];
    FILE *f;

    snprintf(p, sizeof p, "%s/lang", dir);
    out[0] = 0;
    if ((f = fopen(p, "r"))) { if (!fgets(out, (int)n, f)) out[0] = 0; fclose(f); }
}

static int lang102(const uint8_t *elf, const char *dir)
{
    /* fix6's notices as its calls give them: address, then d: a number, s: a name, 2: two names */
    static const struct { uint32_t at; char v; } k[NOTES_N - 2] = {
        { 0x2befa, 0 }, { 0x2c3a3, 'd' }, { 0x2c3e5, 'd' }, { 0x2c602, 'd' }, { 0x2ce2f, 'd' }, { 0x2ce65, 0 },
        { 0x2d41a, 0 }, { 0x2d9b4, 'd' }, { 0x2e16c, 's' }, { 0x2e19d, 's' }, { 0x2e839, 's' }, { 0x2ede9, '2' },
        { 0x2f17e, 0 }, { 0x2f1d1, 'd' }, { 0x2f1f3, 0 } };
    notify_t notify = (notify_t)(BASE + 0x13fe0);
    char path[64], want[1024], buf[64], file[700];
    long nz, nn, m;
    char *z = slurp("build/lang/lang.bin", &nz), *notes = slurp("build/lang/notes.bin", &nn);
    int fail = 0, i, j, bad;

    puts(" 1.0.2: languages");
    CHECK(z && notes, "the files made by lang.py are there");
    snprintf(file, sizeof file, "%s/lang", dir);
    remove(file);
    req("GET", "/api/lang");
    CHECK(g_status == 200 && !strcmp(g_body, "{\"lang\":\"pt-BR\"}"), "no choice yet: Portuguese");

    for (i = bad = 0; i < LANG_N; i++) {
        snprintf(path, sizeof path, "/idiomas/%.7s.js", k_lang[i].code);
        g_len = -1;
        req("GET", path);
        if (!k_lang[i].len) { if (g_status != 404 || i) bad++; continue; }
        m = k_lang[i].len;
        if (g_status != 200 || g_len != m || m > (long)sizeof g_raw || memcmp(g_raw, z + k_lang[i].off, (size_t)m) ||
            memcmp(g_raw, "\x1f\x8b", 2) || strcmp(g_ctype, "text/javascript; charset=utf-8\r\nContent-Encoding: gzip")) {
            printf("   %s: status %d, %ld bytes, %s\n", k_lang[i].code, g_status, g_len, g_ctype);
            bad++;
        }
    }
    CHECK(!bad && LANG_N == 29, "28 language files, each with its own gzip bytes and type; none for the page's own language");
    bad = 0;
    req("GET", "/idiomas/en"); bad += g_status != 404;
    req("GET", "/idiomas/en.js?x"); bad += g_status != 404;
    req("GET", "/idiomas/xx.js"); bad += g_status != 404;
    req("GET", "/idiomas/.js"); bad += g_status != 404;
    req("GET", "/idiomas/"); bad += g_status != 404;
    req("GET", "/idiomas/../../data/anypad/keys.js"); bad += g_status != 404;
    req("POST", "/idiomas/en.js"); bad += g_status != 404;
    CHECK(!bad, "anything else under /idiomas/ is still not found");

    /* 1.0.3: the page's letters and backgrounds (v2: and the controller's pictures), packed by visual.py */
    char *v = slurp("build/lang/visual.bin", &nz);
    for (i = bad = 0; v && i < VISUAL_N; i++) {
        snprintf(path, sizeof path, "/visual/%.19s", k_visual[i].name);
        g_len = -1;
        req("GET", path);
        m = k_visual[i].len;
        if (g_status != 200 || g_len != m || m > (long)sizeof g_raw || memcmp(g_raw, v + k_visual[i].off, (size_t)m) ||
            strcmp(g_ctype, strstr(path, ".jpg") ? "image/jpeg" : strstr(path, ".webp") ? "image/webp" : "font/woff")) {
            printf("   %s: status %d, %ld bytes, %s\n", path, g_status, g_len, g_ctype);
            bad++;
        }
    }
    CHECK(v && !bad && VISUAL_N == 14 && k_visual[13].off + k_visual[13].len == nz, "14 letters, backgrounds and pictures of the controller, each with its own bytes and type");
    bad = 0;
    req("GET", "/visual/"); bad += g_status != 404;
    req("GET", "/visual/inter-400"); bad += g_status != 404;
    req("GET", "/visual/inter-400.woff?x"); bad += g_status != 404;
    req("GET", "/visual/../../data/anypad/keys"); bad += g_status != 404;
    req("POST", "/visual/inter-400.woff"); bad += g_status != 404;
    CHECK(!bad, "anything else under /visual/ is not found");
    CHECK(BASE[0xf1d9] == 0xbe && BASE[0xf1da] == 16 && !BASE[0xf1db], "the web server's queue has room for 16 connections");

    /* the setting: kept, written only when it changes, a bad code changes nothing */
    req("POST", "/api/lang?v=ja"); lang_file(dir, buf, sizeof buf);
    CHECK(g_status == 200 && !strcmp(g_body, "{\"lang\":\"ja\"}") && !strcmp(buf, "ja\n") && !strcmp(g_log, "web: lang ja"), "POST /api/lang?v=ja: kept in the file");
    remove(file); g_log[0] = 0;
    req("POST", "/api/lang?v=ja"); lang_file(dir, buf, sizeof buf);
    CHECK(g_status == 200 && !buf[0] && !g_log[0], "the same again (every visit tells it): nothing written, no log line");
    req("POST", "/api/lang?v=es-419"); lang_file(dir, buf, sizeof buf);
    CHECK(!strcmp(g_body, "{\"lang\":\"es-419\"}") && !strcmp(buf, "es-419\n"), "es-419 is not es");
    req("POST", "/api/lang?v="); j = g_status;
    req("POST", "/api/lang?v=xx"); i = g_status;
    req("POST", "/api/lang?v=es-4190"); bad = g_status;
    req("GET", "/api/lang");
    CHECK(j == 400 && i == 400 && bad == 400 && !strcmp(g_body, "{\"lang\":\"es-419\"}"), "a code that is not there: 400, nothing changes");
    req("GET", "/api/langs"); i = g_status; req("GET", "/api/lang?v=en"); j = g_status;
    CHECK(i == 404 && j == 404, "only GET /api/lang and POST /api/lang?v=");

    /* fix6's notify() itself, back in its place for this */
    memcpy(BASE + 0x13fe0, elf + 0x4000 + 0x13fe0, 16);
    CHECK(BASE[0x1405a] == 0x67 && BASE[0x1405b] == 0xe8 && in_new(target(0x1405a, 1)), "notify's memset goes through the new code");
    GOT(0x2bb50, stub_memset); GOT(0x2bd28, vsnprintf); GOT(0x2bd30, stub_send_note);
    for (i = bad = 0; i < LANG_N; i++) {
        const char *t = notes + k_lang[i].notes;
        snprintf(path, sizeof path, "/api/lang?v=%.7s", k_lang[i].code);
        req("POST", path);
        for (j = 0; j < NOTES_N - 2; j++, t += strlen(t) + 1) {           /* the last two are AnyPad's own */
            const char *fmt = (const char *)BASE + k[j].at;
            memset(&g_sent_note, 0x55, sizeof g_sent_note); g_nsent_note = 0; g_note_align = 0;
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wformat-nonliteral"
#pragma GCC diagnostic ignored "-Wformat-security"
            if (k[j].v == 'd') { notify(fmt, 1234); snprintf(want, sizeof want, t, 1234); }
            else if (k[j].v == 's') { notify(fmt, "Pad %n 100%"); snprintf(want, sizeof want, t, "Pad %n 100%"); }
            else if (k[j].v == '2') { notify(fmt, "v2", "http://192.168.0.9:7777"); snprintf(want, sizeof want, t, "v2", "http://192.168.0.9:7777"); }
            else { notify(fmt); snprintf(want, sizeof want, t, 0); }
#pragma GCC diagnostic pop
            if (g_nsent_note != 1 || !g_note_align) bad++;
            if (strcmp(g_sent_note.text, want) || strncmp(want, "AnyPad", 6)) {
                if (bad++ < 5) printf("   %s n%d: %s | %s\n", k_lang[i].code, j + 1, g_sent_note.text, want);
            }
            if (j == 11 && (!strcmp(k_lang[i].code, "pt-BR") || !strcmp(k_lang[i].code, "ja") || !strcmp(k_lang[i].code, "ar"))) printf("   screen: %s\n", g_sent_note.text);
        }
    }
    bad += !keeps_regs(notify, (const char *)BASE + 0x2ce65) || strcmp(g_sent_note.text, notes + k_lang[LANG_N - 1].notes + (want5(notes + k_lang[LANG_N - 1].notes)));
    CHECK(!bad, "fix6's 15 notices reach the PS5 in all 29 languages, with their values, registers kept");
    notify("%s!", "other"); CHECK(!strcmp(g_sent_note.text, "other!"), "any other text goes through as it is");

    /* the PS5 starts AnyPad again: the language comes from the file (its memory is new) */
    CHECK(g_status == 200, "last language set");
    lang_file(dir, buf, sizeof buf);
    CHECK(!strcmp(buf, "id\n"), "the last one is in the file");
    req("POST", "/api/lang?v=pt-BR"); lang_file(dir, buf, sizeof buf);
    CHECK(!strcmp(buf, "pt-BR\n") && !strcmp(g_body, "{\"lang\":\"pt-BR\"}"), "back to Portuguese");
    remove(file);
    GOT(0x2bb50, memset);
    jmp_to(BASE + 0x13fe0, (void *)stub_notify);
    free(z); free(notes);
    return fail;
}
