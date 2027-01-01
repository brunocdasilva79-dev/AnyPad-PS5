/*
 * PC test of the whole overlay over a pretend console: the program (programa.cpp, as it is) sees a
 * list of processes, enters the pretend interface and finds there the real drawing part
 * (desenho.cpp, pui.cpp). They talk through the real ports of 127.0.0.1. Time is simulated: every
 * wait of the program moves it on, and what happens in the console is a list of moments.
 * A partir da v4 a entrada so acontece sem jogo aberto (ate a v2 era o contrario). Por isso os casos
 * antigos abrem o jogo depois da entrada, e a interface de mentira confere que nao ha jogo nela.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "arte.h"
#include "desenho.hpp"
#include "falso_pui.hpp"
#include "hook_controller.hpp"
#include "injector.hpp"
#include "pui.hpp"

#include <arpa/inet.h>
#include <fcntl.h>
#include <functional>
#include <netinet/in.h>
#include <setjmp.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <string>
#include <sys/socket.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include <vector>

int overlay_main();

static FILE* g_out;                    /* the program sends stdout to /dev/null */
static int g_ok, g_bad;
static const char* g_case = "";
#define CHECK(c) ((c) ? (void)++g_ok : (void)(++g_bad, fprintf(g_out, "FAILED line %d (%s, %.1f s): %s\n", __LINE__, g_case, (double)(g_ms - g_t0) / 1000, #c)))

/* ---- the pretend console */

static uint64_t g_ms, g_t0;
static int g_ui, g_game;               /* the processes: 0 is not running */
static std::string g_title;
static int g_draw_fd = -1;             /* the drawing part is in the interface: its port */
static uint64_t g_marker_at, g_told, g_drew;
static int g_entries;
static enum { EnterWell, NoAttach, LoadsButNoThread, NeverReady, InterfaceDies, ConsoleDies,
              GivesUp, CallNeverReturns, BusyAtTheEnd } g_entry;
static std::function<void()> g_when_looked;   /* a cada vez que o programa olha a lista de processos */
static jmp_buf g_power;
/* o que o sistema conta de cada um, e o que pode dar errado com eles */
static uint64_t g_ui_mb = 600, g_cpu_us;
static double g_cores = 3;             /* quanto do processador o jogo usa */
static const char* g_ui_waits = "kqread";
static enum { Draws, StuckInside, StuckOutside } g_ui_is;
static bool g_old_drawing;             /* um desenho da v2, que nao manda a caixa-preta */
struct Moment { uint64_t at; std::function<void()> what; };
static std::vector<Moment> g_plan;

static sockaddr_in here(int port) {
    sockaddr_in a{};
    a.sin_family = AF_INET; a.sin_port = htons((uint16_t)port); a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    return a;
}

namespace anypad {
void log_line(const char* fmt, ...) {
    if (FILE* f = fopen(OV_DRAW_LOG, "a")) {
        va_list ap;
        va_start(ap, fmt); vfprintf(f, fmt, ap); va_end(ap);
        fputc('\n', f); fclose(f);
    }
}
void record_stage(const char* s) { if (FILE* f = fopen(OV_STAGE_FILE, "w")) { fprintf(f, "%d %s\n", g_ui, s); fclose(f); } }
uint32_t now_ms() { return (uint32_t)g_ms ? (uint32_t)g_ms : 1; }
uint64_t now_us() { return g_ms * 1000; }
}

static void interface_goes() {
    if (g_game) { falso::close_game_softly(); g_game = 0; }
    if (g_draw_fd >= 0) { anypad::desenho::frame(); close(g_draw_fd); }
    g_draw_fd = -1; g_marker_at = 0; g_ui = 0;
}
static void game(int pid, const char* title) {
    if (g_game) falso::close_game_softly();
    if (pid) falso::open_game(1920, 1080);
    g_game = pid; g_title = title;
}

static void pass(uint64_t ms) {
    static bool inside;
    for (uint64_t end = g_ms + ms; g_ms < end;) {
        const uint64_t d = end - g_ms > 8 ? 8 : end - g_ms;
        g_ms += d;
        if (g_game) g_cpu_us += (uint64_t)(g_cores * (double)d * 1000);
        for (size_t i = 0; !inside && i < g_plan.size(); ++i)
            if (g_plan[i].what && g_ms - g_t0 >= g_plan[i].at) {
                auto what = std::move(g_plan[i].what);
                g_plan[i].what = nullptr;
                inside = true; what(); inside = false;
            }
        if (g_draw_fd < 0) continue;
        char m[64];
        for (long n; (n = recv(g_draw_fd, m, sizeof m, 0)) > 0;) anypad::desenho::heard(m, n);
        if (g_ms - g_drew >= 16 && g_ui_is == Draws) { g_drew = g_ms; anypad::desenho::frame(); }
        if (g_marker_at && g_ms >= g_marker_at) {
            g_marker_at = 0;
            anypad::record_stage("ready");
            if (FILE* f = fopen(OV_MARKER_FILE, "w")) { fprintf(f, "%d\n", g_ui); fclose(f); }
        }
        if (g_ms - g_told >= 1000) {
            g_told = g_ms;
            StatMsg s{};
            s.magic = OV_STAT_MAGIC; s.pid = g_ui; s.direct = 1;
            anypad::desenho::status(s);
            const sockaddr_in to = here(OV_CTL_PORT);
            sendto(g_draw_fd, &s, sizeof s, 0, (const sockaddr*)&to, sizeof to);
            HealthMsg h{};
            h.magic = OV_HEALTH_MAGIC; h.pid = g_ui;
            anypad::desenho::health(h);
            if (g_ui_is == StuckInside) h.step = OV_STEP_PICTURES;
            if (!g_old_drawing) sendto(g_draw_fd, &h, sizeof h, 0, (const sockaddr*)&to, sizeof to);
        }
    }
}

extern "C" {
extern const unsigned char k_drawing_elf[] = "the drawing part";
extern const size_t k_drawing_elf_size = sizeof k_drawing_elf;

int fake_clock(clockid_t, timespec* t) noexcept { t->tv_sec = (time_t)(g_ms / 1000); t->tv_nsec = (long)(g_ms % 1000) * 1000000; return 0; }
int fake_usleep(useconds_t us) { pass((us + 999) / 1000); return 0; }

/* the PS5's list of processes: records of 1096 bytes, the length first, pid at 72, name at 447 */
long fake_syscall(long number, ...) noexcept {
    if (number != 202) return 0;
    if (g_when_looked) g_when_looked();
    va_list ap;
    va_start(ap, number);
    const int* mib = va_arg(ap, int*);
    const int n = va_arg(ap, int);
    char* out = va_arg(ap, char*);
    size_t* size = va_arg(ap, size_t*);
    va_end(ap);
    CHECK(n == 4 && mib[0] == 1 && mib[1] == 14 && mib[2] == 8);
    struct { int pid; const char* name; } list[] = {{1, "mini-syscore.elf"}, {g_ui, "SceShellUI"}, {60, "SceShellCore"},
        {61, "eboot.bin"}, {g_game, "eboot.bin"}, {70, "AnyPad-Overlay.elf"}};
    size_t need = 0;
    for (auto& p : list) if (p.pid) {
        if (out) {
            char* r = out + need;
            const int len = 1096;
            memset(r, 0, 1096); memcpy(r, &len, 4); memcpy(r + 72, &p.pid, 4); strcpy(r + 447, p.name);
            const bool ui = p.pid == g_ui, played = p.pid == g_game;
            const uint64_t pages = (ui ? g_ui_mb : played ? 9000 : 10) * 64, cpu = played ? g_cpu_us : 5;
            memcpy(r + 264, &pages, 8); memcpy(r + 328, &cpu, 8);
            r[388] = 3; strcpy(r + 411, ui ? g_ui_waits : "ucond");
        }
        need += 1096;
    }
    if (out && *size < need) return -1;
    *size = need;
    return 0;
}
struct app_info_t { uint32_t app_id; uint64_t unknown1; char title_id[14]; char unknown2[0x3c]; };
int sceKernelGetAppInfo(pid_t pid, app_info_t* info) {
    memset(info, 0, sizeof *info);
    strcpy(info->title_id, pid == 61 ? "NPXS40140" : g_title.c_str());   /* 61: an app of the system */
    return 0;
}
}

namespace common_fps::ps5 {
void set_calm_probe(int (*calm)(pid_t)) noexcept { CHECK(calm != nullptr); }
void clear_shellui_hook_protocol_files() noexcept {}
ShellUiHookPollResult apply_shellui_hook_request(pid_t, const ShellUiHookRequest&, ShellUiHookPatchReport&, ShellUiHookAck*) noexcept {
    return ShellUiHookPollResult::NoRequest;
}
ShellUiHookPollResult poll_and_apply_shellui_hook(pid_t, ShellUiHookPatchReport&) noexcept { return ShellUiHookPollResult::NoRequest; }
StableInjectionResult inject_shellui_stable(pid_t pid, const uint8_t* elf, size_t size, StableInjectionMode) noexcept {
    StableInjectionResult r;
    ++g_entries;
    CHECK(pid == g_ui && g_game == 0 && elf == k_drawing_elf && size == k_drawing_elf_size);
    CHECK(!strcmp(g_ui_waits, "kqread"));              /* e so com ela quieta */
    CHECK(access(OV_TRY_FILE, F_OK) == 0);           /* before anything is touched */
    pass(900);
    r.auth_changed = r.auth_restored = true;
    if (g_entry == NoAttach) return r;
    if (g_entry == BusyAtTheEnd && g_entries < 6) { r.attached = r.detached = r.interface_busy = true; return r; }
    r.attached = r.elf_loaded = r.payload_args_ready = r.detached = true;
    if (g_entry == LoadsButNoThread) return r;
    if (g_entry == CallNeverReturns) { pass(4000); r.call_timed_out = true; return r; }
    if (g_entry == ConsoleDies) longjmp(g_power, 1);
    r.pthread_create_ok = true; r.pthread_create_rc = 0;
    if (g_entry == InterfaceDies) {
        g_plan.push_back({g_ms - g_t0 + 700, [] { interface_goes(); }});
        g_plan.push_back({g_ms - g_t0 + 9000, [] { g_ui = 600; }});
        return r;
    }
    if (g_entry == NeverReady) return r;
    if (g_entry == GivesUp) {
        StageMsg s{};
        s.magic = OV_STAGE_MAGIC; s.pid = g_ui; strcpy(s.stage, "parked");
        const int fd = socket(AF_INET, SOCK_DGRAM, 0);
        const sockaddr_in to = here(OV_CTL_PORT);
        sendto(fd, &s, sizeof s, 0, (const sockaddr*)&to, sizeof to);
        close(fd);
        return r;
    }
    g_draw_fd = socket(AF_INET, SOCK_DGRAM | SOCK_NONBLOCK, 0);
    const sockaddr_in a = here(OV_DRAW_PORT);
    CHECK(bind(g_draw_fd, (const sockaddr*)&a, sizeof a) == 0);
    g_marker_at = g_ms + 2500;
    return r;
}
}

/* ---- what the tests look at */

static std::string text(const char* path) {
    std::string s;
    if (FILE* f = fopen(path, "r")) { for (int c; (c = fgetc(f)) != EOF;) s += (char)c; fclose(f); }
    return s;
}
static void save(const char* t) { FILE* f = fopen(OV_CFG_FILE, "w"); fputs(t, f); fclose(f); }
static int st() { const std::string s = text(OV_STATUS_FILE); return s.empty() ? -1 : atoi(s.c_str() + s.find("\"st\":") + 5); }
static int why() { const std::string s = text(OV_STATUS_FILE); return s.empty() ? -1 : atoi(s.c_str() + s.find("\"why\":") + 6); }
static bool there(const char* path) { return access(path, F_OK) == 0; }
static falso::Look body() { char id[24]; snprintf(id, sizeof id, "anypad_%d", (int)ARTE_CORPO); return falso::look(id); }
static void word(uint32_t w) {
    const int fd = socket(AF_INET, SOCK_DGRAM, 0);
    const sockaddr_in to = here(OV_CTL_PORT);
    sendto(fd, &w, sizeof w, 0, (const sockaddr*)&to, sizeof to);
    close(fd);
}
static void at(double s, std::function<void()> what) { g_plan.push_back({(uint64_t)(s * 1000), std::move(what)}); }

/* a program that ends lets go of its ports; here it is only a function */
static void let_go() {
    for (int fd = 3; fd < 64; ++fd) {
        sockaddr_in a{};
        socklen_t n = sizeof a;
        if (fd != g_draw_fd && getsockname(fd, (sockaddr*)&a, &n) == 0 && a.sin_family == AF_INET) close(fd);
    }
}

/* a turn of the program from its start; true when it ended by itself */
static bool turn(const char* name) {
    g_case = name;
    g_t0 = g_ms;
    const bool ended = !setjmp(g_power) && (overlay_main(), true);
    g_plan.clear();
    let_go();
    return ended;
}

static void clean(uint64_t start) {
    interface_goes();
    if (system("rm -f " OV_DATA_DIR "/* " OV_TMP_DIR "/anypad_overlay.*")) abort();
    g_ms = start; g_told = g_drew = 0; g_entries = 0; g_entry = EnterWell; g_ui = 57;
    g_ui_mb = 600; g_cores = 3; g_ui_waits = "kqread"; g_ui_is = Draws; g_old_drawing = false;
}

int main() {
    g_out = fdopen(dup(1), "w");
    setvbuf(g_out, nullptr, _IONBF, 0);
    CHECK(anypad::desenho::write_pictures());
    CHECK(anypad::pui::attach());

    for (uint64_t start : {uint64_t(5000), (uint64_t(1) << 32) - 40000, (uint64_t(1) << 31) - 40000}) {
        /* a whole evening: no game, a game, settings, another game, rest mode, AnyPad closes */
        clean(start);
        save("on=1 pos=7 size=1 op=100 t=1\n");
        at(3, [] { CHECK(st() == 2 && g_entries == 0); });
        at(6.5, [] { CHECK(g_entries == 1 && there(OV_TRY_FILE)); });
        at(12, [] { CHECK(st() == 1 && why() == 0); });      /* pronto: e so abrir um jogo */
        at(13, [] { game(300, "PPSA01234"); });
        at(20, [] { CHECK(st() == 3 && why() == 0); CHECK(body().vis && body().op > .99f && body().x > 1500 && body().y > 700); });
        at(22, [] { CHECK(there(OV_TRY_FILE)); });
        at(33, [] { CHECK(!there(OV_TRY_FILE)); });
        at(40, [] { save("on=1 pos=0 size=2 op=50 t=2\n"); });
        at(41, [] { CHECK(body().vis && body().x < 100 && body().y < 100 && body().op > .49f && body().op < .51f); });
        at(50, [] { save("on=0 pos=0 size=2 op=50 t=3\n"); });
        at(51, [] { CHECK(!body().vis); });
        at(52, [] { CHECK(st() == 0); });
        at(60, [] { save("on=1 pos=7 size=1 op=100 t=4\n"); });
        at(62, [] { CHECK(body().vis && st() == 3); });
        at(70, [] { game(0, ""); });
        at(73, [] { CHECK(st() == 1); });
        at(80, [] { game(310, "CUSA00001"); });
        at(86, [] { CHECK(st() == 3 && g_entries == 1 && body().vis); });
        at(1300, [] { interface_goes(); });          /* rest mode: another interface afterwards */
        at(1312, [] { g_ui = 900; });
        at(1324, [] { CHECK(st() == 1 && why() == 0 && g_entries == 2); game(320, "PPSA01234"); });
        at(1340, [] { CHECK(st() == 3 && g_entries == 2 && body().vis); });
        at(1400, [] { word(OV_BYE_MAGIC); });
        CHECK(turn("evening"));
        CHECK(g_ms - g_t0 < 1400600 && !there(OV_STATUS_FILE) && !there(OV_TRY_FILE));
        CHECK(text(OV_CFG_FILE) == "on=1 pos=7 size=1 op=100 t=4\n");    /* on again the next time */
        pass(1000);
        CHECK(!body().vis);
        const std::string log = text(OV_LOG_FILE);
        CHECK(log.find("overlay: version v4") != log.npos && log.find("game PPSA01234, pid 300") != log.npos);
        CHECK(log.find("the drawing is in place") != log.npos && log.find("(interface) overlay ready") != log.npos);
        CHECK(log.find("NPXS") == log.npos);

        /* AnyPad opens again: the drawing is still in the interface, no second entry */
        at(8, [] { CHECK(st() == 3 && g_entries == 2 && body().vis); });
        at(9, [] { word(OV_BYE_MAGIC); });
        CHECK(turn("again"));
    }

    /* no settings file (sent by hand, without the page): on, at the bottom right */
    clean(5000);
    at(12, [] { game(300, "PPSA01234"); });
    at(20, [] { CHECK(st() == 3 && body().vis && body().x > 1500); });
    at(21, [] { word(OV_BYE_MAGIC); });
    at(22, [] { CHECK(st() == 3); });                /* the entry is still being judged: the goodbye waits */
    CHECK(turn("by hand"));
    CHECK(g_ms - g_t0 > 21100 && g_ms - g_t0 < 35000 && !there(OV_TRY_FILE));
    /* the same, but another AnyPad comes in time */
    clean(5000);
    at(12, [] { game(300, "PPSA01234"); });
    at(13, [] { word(OV_BYE_MAGIC); });
    at(14, [] { word(OV_STAY_MAGIC); });
    at(60, [] { CHECK(st() == 3); word(OV_BYE_MAGIC); });
    CHECK(turn("stay"));
    CHECK(g_ms - g_t0 >= 60000);

    /* off: it never enters */
    clean(5000);
    save("on=0 pos=7 size=1 op=100 t=1\n");
    at(60, [] { CHECK(st() == 0 && g_entries == 0); word(OV_BYE_MAGIC); });
    CHECK(turn("off"));

    /* the interface goes down at the entry: off, told, and only the person can turn it on again */
    clean(5000);
    save("on=1 pos=2 size=0 op=80 t=1\n");
    g_entry = InterfaceDies;
    at(30, [] { CHECK(st() == 5 && why() == 1 && !there(OV_TRY_FILE)); CHECK(text(OV_CFG_FILE) == "on=0 pos=2 size=0 op=80 t=1\n"); });
    at(90, [] { CHECK(g_entries == 1 && st() == 5); g_entry = EnterWell; save("on=1 pos=2 size=0 op=80 t=2\n"); });
    at(105, [] { CHECK(g_entries == 2 && st() == 1 && why() == 0); game(301, "PPSA01234"); });
    at(112, [] { CHECK(st() == 3 && body().vis); });
    at(120, [] { word(OV_BYE_MAGIC); });
    CHECK(turn("interface dies"));

    /* the whole console goes down at the entry: the next time it stays off and says so */
    clean(5000);
    save("on=1 pos=7 size=1 op=100 t=1\n");
    g_entry = ConsoleDies;
    CHECK(!turn("console dies"));
    CHECK(there(OV_TRY_FILE) && g_entries == 1);
    g_entry = EnterWell;
    at(40, [] { CHECK(st() == 5 && why() == 4 && g_entries == 1); CHECK(text(OV_CFG_FILE) == "on=0 pos=7 size=1 op=100 t=1\n"); });
    at(41, [] { save("on=1 pos=7 size=1 op=100 t=2\n"); });
    at(60, [] { CHECK(st() == 1 && g_entries == 2); word(OV_BYE_MAGIC); });
    CHECK(turn("after the console died"));
    CHECK(!there(OV_TRY_FILE));

    /* nothing gets in: three tries; it loads but does not start: one; never ready: one */
    clean(5000);
    g_entry = NoAttach;
    at(60, [] { CHECK(st() == 5 && why() == 3 && g_entries == 3 && !there(OV_TRY_FILE)); word(OV_BYE_MAGIC); });
    CHECK(turn("no attach"));
    clean(5000);
    g_entry = LoadsButNoThread;
    at(60, [] { CHECK(st() == 5 && why() == 3 && g_entries == 1); word(OV_BYE_MAGIC); });
    CHECK(turn("no thread"));
    clean(5000);
    g_entry = NeverReady;
    at(100, [] { CHECK(st() == 5 && why() == 2 && g_entries == 1 && !there(OV_TRY_FILE)); word(OV_BYE_MAGIC); });
    CHECK(turn("never ready"));

    /* ---- o que a v4 trouxe */

    /* ligado com um jogo aberto: nao encosta na interface ate ele fechar, dure o que durar */
    clean(5000);
    save("on=1 pos=7 size=1 op=100 t=1\n");
    game(300, "PPSA01234");
    for (int s : {6, 30, 600}) at(s, [] { CHECK(st() == 6 && why() == 0 && g_entries == 0); });
    at(601, [] { game(0, ""); });
    at(603, [] { CHECK(st() == 2 && g_entries == 0); });
    at(612, [] { CHECK(st() == 1 && g_entries == 1); game(301, "PPSA01234"); });
    at(620, [] { CHECK(st() == 3 && body().vis); word(OV_BYE_MAGIC); });
    CHECK(turn("game open"));

    /* a interface nao para quieta: espera, sem contar como erro. E se um jogo abre nessa hora, nada */
    clean(5000);
    save("on=1 pos=7 size=1 op=100 t=1\n");
    g_ui_waits = "umtxn";
    at(90, [] { CHECK(st() == 2 && why() == 9 && g_entries == 0); game(300, "PPSA01234"); g_ui_waits = "kqread"; });
    at(150, [] { CHECK(st() == 6 && g_entries == 0); game(0, ""); });
    at(175, [] { CHECK(st() == 1 && g_entries == 1); word(OV_BYE_MAGIC); });
    CHECK(turn("busy"));
    CHECK(text(OV_LOG_FILE).find("the interface is busy (state 3, waits in 'umtxn'") != std::string::npos);

    /* o jogo abre entre a decisao de entrar e a entrada, em cada uma das vezes em que o programa olha: nao entra */
    for (int look : {1, 2}) {
        static int seen;
        clean(5000);
        save("on=1 pos=7 size=1 op=100 t=1\n");
        seen = look;
        g_when_looked = [] { if (there(OV_TRY_FILE) && !g_game && --seen == 0) game(300, "PPSA01234"); };
        at(30, [] { g_when_looked = nullptr; CHECK(g_game && st() == 6 && g_entries == 0); word(OV_BYE_MAGIC); });
        CHECK(turn("game opens at the last moment"));
        CHECK(text(OV_LOG_FILE).find(", a game just opened)") != std::string::npos);
    }

    /* ela nunca fica quieta: a pagina diz o que se espera, e o registro nao enche */
    clean(5000);
    save("on=1 pos=7 size=1 op=100 t=1\n");
    g_ui_waits = "umtxn";
    at(60, [] { CHECK(st() == 2 && why() == 9 && g_entries == 0); });
    at(3600, [] { CHECK(st() == 2 && why() == 9 && g_entries == 0); g_ui_waits = "kqread"; });
    at(3620, [] { CHECK(st() == 1 && why() == 0 && g_entries == 1); word(OV_BYE_MAGIC); });
    CHECK(turn("never quiet"));
    CHECK(text(OV_LOG_FILE).size() < 8000);

    /* a hora boa passou bem na segunda parada: nada ficou la dentro, e isso nao conta como tentativa */
    clean(5000);
    save("on=1 pos=7 size=1 op=100 t=1\n");
    g_entry = BusyAtTheEnd;
    at(120, [] { CHECK(st() == 1 && why() == 0 && g_entries == 6); word(OV_BYE_MAGIC); });
    CHECK(turn("busy at the end"));

    /* a parte de dentro desiste sozinha: sabe-se na hora, e nao depois de um minuto */
    clean(5000);
    save("on=1 pos=7 size=1 op=100 t=1\n");
    g_entry = GivesUp;
    at(9, [] { CHECK(st() == 5 && why() == 3 && g_entries == 1); });
    at(60, [] { CHECK(g_entries == 1); word(OV_BYE_MAGIC); });
    CHECK(turn("gives up"));
    CHECK(text(OV_LOG_FILE).find("the drawing part gave up by itself") != std::string::npos);

    /* a chamada nao volta: o programa conta, solta a interface e nao insiste */
    clean(5000);
    save("on=1 pos=7 size=1 op=100 t=1\n");
    g_entry = CallNeverReturns;
    at(60, [] { CHECK(st() == 5 && why() == 3 && g_entries == 1); word(OV_BYE_MAGIC); });
    CHECK(turn("call never returns"));
    CHECK(text(OV_LOG_FILE).find("did not come back in time: its thread was given back") != std::string::npos);

    /* o jogo para de andar: o controle sai da tela, e volta quando ele anda. A pessoa nao mexeu em nada */
    clean(5000);
    save("on=1 pos=7 size=1 op=100 t=1\n");
    at(12, [] { game(300, "PPSA01234"); });
    at(60, [] { CHECK(st() == 3 && body().vis); g_cores = 0; });
    at(63, [] { CHECK(body().vis); });
    at(69, [] { CHECK(!body().vis && st() == 4); g_cores = 3; });
    at(73, [] { CHECK(body().vis && st() == 3); CHECK(text(OV_CFG_FILE) == "on=1 pos=7 size=1 op=100 t=1\n"); });
    at(120, [] { word(OV_BYE_MAGIC); });
    CHECK(turn("game stops"));
    {
        const std::string log = text(OV_LOG_FILE);
        CHECK(log.find("the game stopped: no processor time for 5 s, its main thread waits in 'ucond'; interface in 'kqread'") != log.npos);
        CHECK(log.find("the game is moving again, after") != log.npos);
        CHECK(log.find("memory: interface 600 MB (+0 since the overlay came in), game 9000 MB") != log.npos);
    }

    /* a interface trava dentro do nosso desenho: desligado, dito, e assim fica na proxima vez */
    clean(5000);
    save("on=1 pos=7 size=1 op=100 t=1\n");
    at(12, [] { game(300, "PPSA01234"); });
    at(40, [] { CHECK(st() == 3); g_ui_is = StuckInside; });
    at(42, [] { CHECK(st() == 3); });
    at(46, [] { CHECK(st() == 5 && why() == 5); CHECK(text(OV_CFG_FILE) == "on=0 pos=7 size=1 op=100 t=1\n"); word(OV_BYE_MAGIC); });
    CHECK(turn("stuck inside"));
    CHECK(text(OV_LOG_FILE).find("the interface stopped drawing 3 s ago, INSIDE our drawing (putting the pictures); its main thread waits in 'kqread', 600 MB in use") != std::string::npos);

    /* ela para por conta dela: fica no registro, e nao se culpa quem nao foi */
    clean(5000);
    save("on=1 pos=7 size=1 op=100 t=1\n");
    at(12, [] { game(300, "PPSA01234"); });
    at(40, [] { g_ui_is = StuckOutside; });
    at(50, [] { CHECK(st() == 3 && why() == 0); g_ui_is = Draws; });
    at(60, [] { CHECK(st() == 3 && body().vis); word(OV_BYE_MAGIC); });
    CHECK(turn("stuck outside"));
    {
        const std::string log = text(OV_LOG_FILE);
        CHECK(log.find("the interface stopped drawing 3 s ago, outside our drawing") != log.npos && log.find("INSIDE") == log.npos);
        CHECK(log.find("the interface is drawing again, after") != log.npos);
    }

    /* a memoria da interface sobe: a pagina ve o numero, e o registro tem a linha */
    clean(5000);
    save("on=1 pos=7 size=1 op=100 t=1\n");
    at(12, [] { game(300, "PPSA01234"); });
    at(40, [] { CHECK(text(OV_STATUS_FILE).find("\"mb\":600,\"up\":0}") != std::string::npos); g_ui_mb = 670; });
    at(60, [] { CHECK(text(OV_STATUS_FILE).find("\"mb\":670,\"up\":70}") != std::string::npos); word(OV_BYE_MAGIC); });
    CHECK(turn("memory"));
    CHECK(text(OV_LOG_FILE).find("the memory of the interface grew 70 MB since the overlay came in (now 670 MB)") != std::string::npos);

    /* trocaram o AnyPad sem reiniciar o PS5: quem desenha e o antigo. Desliga e diz */
    clean(5000);
    save("on=1 pos=7 size=1 op=100 t=1\n");
    g_old_drawing = true;
    at(40, [] { CHECK(st() == 5 && why() == 8 && g_entries == 1); word(OV_BYE_MAGIC); });
    CHECK(turn("old drawing"));

    /* one is running already: the second leaves at once and changes nothing */
    clean(5000);
    const int taken = socket(AF_INET, SOCK_DGRAM, 0);
    const sockaddr_in a = here(OV_CTL_PORT);
    CHECK(bind(taken, (const sockaddr*)&a, sizeof a) == 0);
    CHECK(turn("second"));
    CHECK(g_ms == g_t0 && !there(OV_STATUS_FILE) && !there(OV_LOG_FILE));

    CHECK(falso::g_wrong == 0);
    fprintf(g_out, "programa: %d ok, %d failed\n", g_ok, g_bad);
    return g_bad != 0;
}
