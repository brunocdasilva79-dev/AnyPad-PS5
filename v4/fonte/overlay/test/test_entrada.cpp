/*
 * Teste no PC da parte que mora dentro da interface (entrada.cpp e gancho.cpp de verdade): ela so
 * desenha chamada pela propria interface. Se nao conseguir isso, avisa e nao encosta em mais nada.
 * Ate a v2 havia um modo reserva: uma segunda thread desenhava ao mesmo tempo que a interface, com
 * o vigia da Sony ("so a thread principal mexe na tela") desligado.
 * A interface e o programa do overlay sao de mentira; as mensagens passam pelas portas de verdade.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "desenho.hpp"
#include "falso_pui.hpp"
#include "hook_protocol.hpp"
#include "pui.hpp"

#include <arpa/inet.h>
#include <functional>
#include <netinet/in.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <string>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>

using namespace common_fps;

extern "C" void* elf_main(void*);

static int g_ok, g_bad;
#define CHECK(c) ((c) ? (void)++g_ok : (void)(++g_bad, printf("FALHOU linha %d: %s\n", __LINE__, #c)))

/* o Application.Update da interface, como o etaHEN o deixa: um salto para a funcao de verdade */
static uint8_t g_metodo[32], g_vigia[32];
static int g_atualizou;
static void atualiza(void*) { ++g_atualizou; }

static int g_ctl;
static pthread_t g_principal;
static int g_de_outra_thread;                /* chamadas a interface feitas por quem nao e a principal */
static bool g_enganchado;
static void (*g_gancho)(void*);
static int g_pedidos_do_vigia, g_prontos, g_saudes, g_stats;
static std::string g_etapas, g_linhas;
static HealthMsg g_saude;
static StatMsg g_stat;

/* o que o programa responde quando o desenho pede para trocar os bytes do metodo */
enum { Aceita, RecusaTroca, SemResposta };
static int g_programa;

static sockaddr_in aqui(int porta) {
    sockaddr_in a{};
    a.sin_family = AF_INET; a.sin_port = htons((uint16_t)porta); a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    return a;
}
template <class T> static void ao_desenho(const T& m) {
    const sockaddr_in a = aqui(OV_DRAW_PORT);
    sendto(g_ctl, &m, sizeof m, 0, (const sockaddr*)&a, sizeof a);
}

static void ouve() {
    unsigned char b[512];
    for (ssize_t n; (n = recv(g_ctl, b, sizeof b, MSG_DONTWAIT)) > 0;) {
        uint32_t w; memcpy(&w, b, 4);
        if (n == sizeof(ShellUiHookRequest)) {
            ShellUiHookRequest r; memcpy(&r, b, sizeof r);
            ShellUiHookAck a{};
            a.pid = r.pid; a.nonce = r.nonce; a.read_rc = a.write_rc = 0;
            a.verified = a.detached = a.auth_restored = 1;
            uint8_t* onde = (uint8_t*)r.method_address;
            if (shellui_hook_request_is_probe(r)) {
                a.phase = (uint8_t)ShellUiHookAckPhase::Probe; a.status = 0;
                memcpy(a.observed, onde, sizeof a.observed);
            } else if (shellui_hook_request_is_main_thread_guard(r)) {
                ++g_pedidos_do_vigia;
                a.phase = (uint8_t)ShellUiHookAckPhase::MainThreadGuard; a.status = 0;
                memcpy(onde, r.desired, 32);
            } else {
                a.phase = (uint8_t)ShellUiHookAckPhase::Patch;
                a.status = g_programa == Aceita ? 0 : (int)ShellUiHookStatus::WriteFailure;
                if (g_programa == Aceita) { g_gancho = (void (*)(void*))r.hook_address; g_enganchado = true; }
                CHECK(shellui_hook_request_is_valid(r, getpid()));
            }
            if (g_programa == SemResposta) continue;
            a.checksum = shellui_hook_ack_checksum(a);
            ao_desenho(a);
        } else if (w == OV_STAGE_MAGIC && n == sizeof(StageMsg)) {
            StageMsg s; memcpy(&s, b, sizeof s); g_etapas += std::string(s.stage) + " ";
        } else if (w == OV_LOG_MAGIC && n == sizeof(LogMsg)) {
            LogMsg l; memcpy(&l, b, sizeof l); g_linhas += std::string(l.line) + "\n";
        } else if (w == OV_READY_MAGIC && n == sizeof(ReadyMsg)) {
            ReadyMsg r; memcpy(&r, b, sizeof r); CHECK(r.pid == getpid()); ++g_prontos;
        } else if (w == OV_HEALTH_MAGIC && n == sizeof(HealthMsg)) {
            memcpy(&g_saude, b, sizeof g_saude); CHECK(g_saude.pid == getpid()); ++g_saudes;
        } else if (w == OV_STAT_MAGIC && n == sizeof(StatMsg)) {
            memcpy(&g_stat, b, sizeof g_stat); CHECK(g_stat.pid == getpid()); ++g_stats;
        } else
            CHECK(!"mensagem desconhecida");
    }
}

/* a vida da interface: um quadro a cada 5 ms (no console sao 16), e o programa mandando os ajustes */
static void vive(double segundos) {
    for (int i = 0; i < segundos * 200; ++i) {
        ouve();
        if (i % 100 == 0) { CfgMsg c{OV_CFG_MAGIC, 1, OV_BR, 1, 100, 5}; ao_desenho(c); }
        if (i % 50 == 0) { PadMsg p{}; p.magic = OV_PAD_MAGIC; p.on = 1; p.lx = p.ly = p.rx = p.ry = 128; ao_desenho(p); }
        if (g_enganchado) g_gancho(nullptr); else atualiza(nullptr);
        usleep(5000);
    }
}
static bool tem(const std::string& onde, const char* o) { return onde.find(o) != std::string::npos; }

static void comeca() {
    g_principal = pthread_self();
    g_ctl = socket(AF_INET, SOCK_DGRAM, 0);
    const sockaddr_in a = aqui(OV_CTL_PORT);
    if (bind(g_ctl, (const sockaddr*)&a, sizeof a)) { printf("FALHOU: a porta %d esta ocupada\n", OV_CTL_PORT); _exit(9); }
    falso::g_on_invoke = [] { if (!pthread_equal(pthread_self(), g_principal)) ++g_de_outra_thread; };
    falso::g_update = g_metodo; falso::g_guard = g_vigia;
    memcpy(g_metodo, kShellUiAbsoluteJumpPrefix, 6);
    void (*f)(void*) = atualiza; memcpy(g_metodo + 6, &f, 8);
    memset(g_vigia, 0x55, sizeof g_vigia);
    falso::open_game(1920, 1080);
}
static void entra() { pthread_t t; pthread_create(&t, nullptr, elf_main, nullptr); }

/* cada caso num processo so dele, com a memoria limpa */
static void caso(const char* nome, void (*f)()) {
    fflush(stdout);
    int p[2]; if (pipe(p)) _exit(9);
    const pid_t filho = fork();
    if (!filho) { g_ok = g_bad = 0; comeca(); f(); const int r[2] = {g_ok, g_bad}; (void)!write(p[1], r, sizeof r); fflush(stdout); _exit(0); }
    close(p[1]);
    int r[2] = {0, 1}, st = 0;
    if (read(p[0], r, sizeof r) != sizeof r) { r[0] = 0; r[1] = 1; }
    close(p[0]);
    waitpid(filho, &st, 0);
    if (r[1] || st) printf("caso \"%s\": %d falhas, saida %d\n", nome, r[1], st);
    g_ok += r[0]; g_bad += r[1] + (st != 0);
}

int main() {
    caso("tudo certo", [] {
        entra(); vive(4);
        CHECK(g_enganchado && g_prontos >= 1 && g_prontos <= 4 && tem(g_etapas, "ready "));
        CHECK(!tem(g_etapas, "parked") && g_pedidos_do_vigia == 0);
        CHECK(g_stat.state == OV_ST_SHOWN && g_stat.direct == 1 && g_stat.frames > 300);
        CHECK(falso::look("anypad_0").there && falso::look("anypad_0").vis);
        /* a caixa-preta: uma por segundo, com o que custou */
        CHECK(g_saudes >= 3 && g_saudes <= 6 && g_saude.frames > 300 && g_saude.builds == 1 && g_saude.refused == 0);
        CHECK(g_saude.step == OV_STEP_OUT && g_saude.spent_us > 0 && g_saude.worst_us > 0 && g_saude.worst_us < 100000);
        CHECK(g_de_outra_thread == 0);       /* quem desenha e sempre a thread da interface */
        const int antes = g_atualizou; const uint32_t quadros = g_stat.frames;
        vive(1.2);
        CHECK(g_atualizou - antes == 240);   /* e a interface continua fazendo o dela, uma vez por quadro */
        CHECK(g_stat.frames > quadros);
        CHECK(tem(g_linhas, "AnyPad overlay v4 in the interface") && falso::g_wrong == 0);
    });
    /* o comeco do metodo nao da para trocar: na v2 ela desligava o vigia e desenhava de outra thread */
    caso("metodo recusado", [] {
        const uint8_t chamada[] = {0xe8, 1, 2, 3, 4, 0xe9, 5, 6, 7, 8};
        memcpy(g_metodo, chamada, sizeof chamada);
        entra(); vive(3);
        CHECK(g_pedidos_do_vigia == 0 && g_vigia[0] == 0x55);
        CHECK(!g_enganchado && g_prontos == 0 && g_de_outra_thread == 0 && falso::pictures() == 0);
        CHECK(tem(g_etapas, "parked ") && tem(g_linhas, "stopped: "));
        CHECK(tem(g_linhas, "native prologue rejected") && tem(g_linhas, "e801020304e9"));
    });
    caso("troca recusada", [] {
        g_programa = RecusaTroca;
        entra(); vive(3);
        CHECK(g_pedidos_do_vigia == 0 && g_prontos == 0 && g_de_outra_thread == 0 && falso::pictures() == 0);
        CHECK(tem(g_etapas, "parked "));
    });
    /* outra copia do desenho ja esta la: esta nao encosta em nada e nao diz nada */
    caso("ja tem um", [] {
        const int outro = socket(AF_INET, SOCK_DGRAM, 0);
        const sockaddr_in a = aqui(OV_DRAW_PORT);
        CHECK(!bind(outro, (const sockaddr*)&a, sizeof a));
        entra(); vive(2);
        CHECK(g_etapas.empty() && g_linhas.empty() && !g_prontos && !g_saudes && !g_enganchado && falso::g_calls == 0);
    });
    printf("entrada: %d ok, %d falhas\n", g_ok, g_bad);
    return g_bad != 0;
}
