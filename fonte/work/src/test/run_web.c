/* The ELF's own web server on this PC: fix6's web_start and web_poll with the routes injected here,
 * reached over real HTTP, so that a browser can open the page the way the PS5's browser does.
 * No controller and no Bluetooth: the page shows that state. Every import of the ELF is this PC's
 * libc function, but for the few that differ on the PS5 (FreeBSD numbers) and the files, which go
 * to the scratch dir. An import with no counterpart here stops the program and says its name.
 * usage: run_web AnyPad.elf dir   (x86-64 Linux, port 8095 as on the PS5) */
#define _GNU_SOURCE
#include <arpa/inet.h>
#include <dlfcn.h>
#include <elf.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define BASE ((uint8_t *)0x200000000ULL)
#define SPAN 0x200000

static const char *g_dir;
static int bsd_errno;

static int *my_error(void)
{
    bsd_errno = errno == EAGAIN ? 35 : errno;
    return &bsd_errno;
}
static int my_fcntl(int fd, int cmd, ...)
{
    va_list ap;
    int v;
    va_start(ap, cmd); v = va_arg(ap, int); va_end(ap);
    if (cmd == 3) { v = fcntl(fd, F_GETFL); return v < 0 ? v : (v & O_NONBLOCK ? 4 : 0) | 2; }
    if (cmd == 4) return fcntl(fd, F_SETFL, v & 4 ? O_NONBLOCK : 0);
    return -1;
}
static int my_setsockopt(int fd, int level, int opt, const void *v, socklen_t n)
{
    if (level != 0xffff) return -1;
    return opt == 4 ? setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, v, n) : 0;      /* 0x800: SO_NOSIGPIPE */
}
static int my_bind(int fd, const uint8_t *a, socklen_t n)
{
    struct sockaddr_in s = { .sin_family = a[1] };       /* the PS5's has the length first */
    memcpy(&s.sin_port, a + 2, 2); memcpy(&s.sin_addr, a + 4, 4);
    (void)n;
    return bind(fd, (struct sockaddr *)&s, sizeof s);
}
static ssize_t my_send(int fd, const void *b, size_t n, int flags) { (void)flags; return send(fd, b, n, MSG_NOSIGNAL); }
static const char *path(const char *p, char *b, size_t n)
{
    if (strncmp(p, "/data/anypad/", 13)) return "/nonexistent/anypad-file";
    snprintf(b, n, "%s/%s", g_dir, p + 13);
    return b;
}
static FILE *my_fopen(const char *p, const char *m) { char b[600]; return fopen(path(p, b, sizeof b), m); }
static int my_remove(const char *p) { char b[600]; return remove(path(p, b, sizeof b)); }
static int my_rename(const char *p, const char *q) { char b[600], c[600]; return rename(path(p, b, sizeof b), path(q, c, sizeof c)); }
static int my_open(const char *p, int f, ...)
{
    char b[600];
    return open(path(p, b, sizeof b), (f & 3) | (f & 8 ? O_APPEND : 0) | (f & 0x200 ? O_CREAT : 0) | (f & 0x400 ? O_TRUNC : 0) | (f & 4 ? O_NONBLOCK : 0), 0644);
}

static const char *g_missing[128];
static int g_nmissing;
#define T1(n) static void miss##n(void) { fprintf(stderr, "import not here: %s\n", g_missing[n]); _exit(3); }
#define T8(n) T1(n##0) T1(n##1) T1(n##2) T1(n##3) T1(n##4) T1(n##5) T1(n##6) T1(n##7) T1(n##8) T1(n##9)
T1(0) T1(1) T1(2) T1(3) T1(4) T1(5) T1(6) T1(7) T1(8) T1(9)
T8(1) T8(2) T8(3) T8(4) T8(5) T8(6)
#define N8(n) miss##n##0, miss##n##1, miss##n##2, miss##n##3, miss##n##4, miss##n##5, miss##n##6, miss##n##7, miss##n##8, miss##n##9
static void (*const misses[])(void) = { miss0, miss1, miss2, miss3, miss4, miss5, miss6, miss7, miss8, miss9, N8(1), N8(2), N8(3), N8(4), N8(5), N8(6) };

static void *import(const char *n)
{
    static const struct { const char *n; void *f; } own[] = {
        { "__error", my_error }, { "fcntl", my_fcntl }, { "setsockopt", my_setsockopt }, { "bind", my_bind },
        { "send", my_send }, { "fopen", my_fopen }, { "remove", my_remove }, { "unlink", my_remove }, { "rename", my_rename }, { "open", my_open },
    };
    size_t i;
    void *f;
    for (i = 0; i < sizeof own / sizeof *own; i++) if (!strcmp(own[i].n, n)) return own[i].f;
    if (strncmp(n, "sce", 3) && (f = dlsym(RTLD_DEFAULT, n))) return f;
    if (g_nmissing == (int)(sizeof misses / sizeof *misses)) { fprintf(stderr, "too many imports\n"); exit(2); }
    g_missing[g_nmissing] = n;
    return (void *)misses[g_nmissing++];
}
static long my_now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000 + t.tv_nsec / 1000000; }
static FILE *g_log;
static void my_log(const char *f, ...)
{
    va_list ap;
    va_start(ap, f); vfprintf(g_log, f, ap); va_end(ap);
    fputc('\n', g_log); fflush(g_log);
}
static void jump(uint32_t va, void *to) { uint8_t c[12] = { 0x48, 0xb8 }; memcpy(c + 2, &to, 8); c[10] = 0xff; c[11] = 0xe0; memcpy(BASE + va, c, 12); }

int main(int argc, char **argv)
{
    static uint8_t e[SPAN];
    char logname[600];
    const Elf64_Ehdr *h = (void *)e;
    const Elf64_Phdr *p;
    const Elf64_Dyn *d = NULL;
    const Elf64_Rela *r = NULL;
    const Elf64_Sym *sym = NULL;
    const char *str = NULL;
    size_t n, nr = 0, i;
    uintptr_t a[10] = { 0 };
    void *web;
    FILE *f;

    if (argc < 3 || !(f = fopen(argv[1], "rb"))) { fprintf(stderr, "usage: run_web AnyPad.elf dir\n"); return 2; }
    n = fread(e, 1, sizeof e, f); fclose(f);
    g_dir = argv[2]; mkdir(g_dir, 0755);
    snprintf(logname, sizeof logname, "%s/anypad.log", g_dir);
    if (!(g_log = fopen(logname, "w"))) { perror(logname); return 2; }
    signal(SIGPIPE, SIG_IGN);
    if (mmap(BASE, SPAN, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != BASE) { perror("mmap"); return 2; }
    p = (void *)(e + h->e_phoff);
    for (i = 0; i < h->e_phnum; i++) {
        if (p[i].p_offset + p[i].p_filesz > n || p[i].p_vaddr + p[i].p_memsz > SPAN) { fprintf(stderr, "bad segment\n"); return 2; }
        if (p[i].p_type == PT_LOAD) memcpy(BASE + p[i].p_vaddr, e + p[i].p_offset, p[i].p_filesz);
        if (p[i].p_type == PT_DYNAMIC) d = (void *)(BASE + p[i].p_vaddr);
    }
    for (; d && d->d_tag; d++) {
        if (d->d_tag == DT_RELA) r = (void *)(BASE + d->d_un.d_ptr);
        if (d->d_tag == DT_RELASZ) nr = d->d_un.d_val / sizeof *r;
        if (d->d_tag == DT_SYMTAB) sym = (void *)(BASE + d->d_un.d_ptr);
        if (d->d_tag == DT_STRTAB) str = (void *)(BASE + d->d_un.d_ptr);
    }
    if (!r || !sym || !str) { fprintf(stderr, "no imports\n"); return 2; }
    for (i = 0; i < nr; i++) {
        uintptr_t v = (uintptr_t)BASE + r[i].r_addend;
        if (ELF64_R_TYPE(r[i].r_info) != R_X86_64_RELATIVE) v = (uintptr_t)import(str + sym[ELF64_R_SYM(r[i].r_info)].st_name);
        memcpy(BASE + r[i].r_offset, &v, 8);
    }
    jump(0x0, (void *)my_now);
    jump(0xf0, (void *)my_log);
    /* what fix6's main gives web_start (0x15b01) */
    a[0] = (uintptr_t)BASE + 0x99038; a[1] = (uintptr_t)BASE + 0x99040; a[2] = (uintptr_t)BASE + 0x99044;
    a[3] = (uintptr_t)BASE + 0x99048; a[4] = (uintptr_t)BASE + 0x99050; a[5] = (uintptr_t)BASE + 0x2d402;
    a[6] = (uintptr_t)BASE + 0x2f7a5; a[9] = (uintptr_t)BASE + 0x16260;
    web = ((void *(*)(void *, int))(BASE + 0xf090))(a, 8095);
    if (!web) { fprintf(stderr, "web_start failed (port 8095 in use?)\n"); return 1; }
    printf("http://127.0.0.1:8095/\n"); fflush(stdout);
    for (;;) { ((void (*)(void *))(BASE + 0xf260))(web); usleep(2000); }
}
