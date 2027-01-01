/*
 * Teste no PC da entrada (base/remote_call.cpp e base/calma.h): a chamada dentro da interface tem
 * prazo. Na v2 o programa esperava para sempre, com a interface do PS5 parada por ele.
 * As chamadas do sistema sao de mentira; o tempo anda so quando o codigo dorme.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "calma.h"
#include "remote_call.hpp"

#include <functional>
#include <machine/reg.h>
#include <setjmp.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/ptrace.h>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>

extern "C" {
#include "pt.h"
}

static int g_ok, g_bad;
#define CHECK(c) ((c) ? (void)++g_ok : (void)(++g_bad, printf("FALHOU linha %d: %s\n", __LINE__, #c)))

/* a interface de mentira: uma thread com registradores, e uma lista do que ela conta a quem espera */
struct Conta { long em_us; int sinal; int thread; };
static std::vector<Conta> g_contas;
static long g_agora;
static reg g_regs;
static int g_paradas, g_continuou, g_repassados;
static bool g_parada = true;
static jmp_buf g_eterno;

extern "C" {
lwpid_t pt_get_lwp(pid_t) { return 700; }
int pt_getregs(pid_t, struct reg* r) { *r = g_regs; return 0; }
int pt_setregs(pid_t, const struct reg* r) { if (!g_parada) return -1; g_regs = *r; return 0; }
int pt_getfpregs(pid_t, struct fpreg* r) { memset(r, 7, sizeof *r); return 0; }
int pt_setfpregs(pid_t, const struct fpreg*) { return g_parada ? 0 : -1; }
int pt_continue(pid_t, int sinal) { g_parada = false; ++g_continuou; g_repassados += sinal != 0; return 0; }
int pt_lwpinfo(pid_t, void* info, size_t) {
    ptrace_lwpinfo i{};
    i.pl_lwpid = g_contas.empty() ? 700 : g_contas.front().thread;
    memcpy(info, &i, sizeof i);
    return 0;
}
int __wrap_kill(pid_t, int s) { if (s == SIGSTOP) { ++g_paradas; g_contas.insert(g_contas.begin(), {g_agora, SIGSTOP, 700}); } return 0; }
int __wrap_usleep(useconds_t us) { g_agora += (long)us; return 0; }
pid_t __wrap_waitpid(pid_t pid, int* status, int flags) {
    static int entregue;
    if (entregue) { g_contas.erase(g_contas.begin()); entregue = 0; }
    if (!g_contas.empty() && (g_contas.front().em_us <= g_agora || !(flags & WNOHANG))) {
        *status = W_STOPCODE(g_contas.front().sinal);
        g_parada = true;
        entregue = 1;
        return pid;
    }
    if (flags & WNOHANG) return 0;
    longjmp(g_eterno, 1);                            /* no console: parado aqui para sempre */
}
}

static long chama(std::vector<Conta> contas, bool* pegou, int* sinal, bool* estourou) {
    int s;
    while (__wrap_waitpid(1, &s, WNOHANG)) {}         /* o que sobrou do caso anterior */
    g_contas = std::move(contas);
    for (Conta& c : g_contas) c.em_us += g_agora;
    g_paradas = g_continuou = g_repassados = 0; g_parada = true;
    memset(&g_regs, 0, sizeof g_regs);
    g_regs.r_rip = 0x1234; g_regs.r_rsp = 0x7000; g_regs.r_rax = 77;
    *pegou = *estourou = false;
    if (setjmp(g_eterno)) { printf("   (ficou esperando para sempre)\n"); return -99; }
    return common_fps::ps5::call_until_breakpoint_on_target_stack(57, 0x9000, 0x5000, 0, 0, 0, 0, 0, 0x20000, nullptr, pegou, sinal, estourou);
}
static bool devolvidos() { return g_regs.r_rip == 0x1234 && g_regs.r_rsp == 0x7000 && g_regs.r_rax == 77; }

int main() {
    bool pegou, estourou;
    int sinal = 0;
    /* tudo certo: a chamada volta em 30 ms */
    CHECK(chama({{30000, SIGTRAP, 700}}, &pegou, &sinal, &estourou) != -1 && pegou && !estourou && devolvidos());
    /* antes dela chegam sinais de outras threads: passam adiante */
    CHECK(chama({{1000, SIGUSR1, 701}, {2000, SIGXCPU, 700}, {9000, SIGTRAP, 700}}, &pegou, &sinal, &estourou) != -1);
    CHECK(pegou && g_repassados == 2 && devolvidos());
    /* a chamada cai: devolve tudo e diz qual sinal */
    CHECK(chama({{1000, SIGSEGV, 700}}, &pegou, &sinal, &estourou) == -1);
    CHECK(!pegou && !estourou && sinal == SIGSEGV && devolvidos());

    /* a chamada nunca volta: no maximo uns segundos, para a interface, devolve a thread e sai */
    long antes = g_agora;
    CHECK(chama({}, &pegou, &sinal, &estourou) == -1);
    CHECK(!pegou && estourou && g_paradas == 1 && devolvidos());
    CHECK(g_agora - antes >= 2000000 && g_agora - antes <= 6000000);
    /* nunca volta, mas os sinais das outras nao param de chegar: o prazo e do todo, nao de cada um */
    std::vector<Conta> muitos;
    for (int i = 0; i < 60; ++i) muitos.push_back({i * 500000L, SIGUSR1, 701});
    antes = g_agora;
    CHECK(chama(muitos, &pegou, &sinal, &estourou) == -1);
    CHECK(!pegou && estourou && g_agora - antes <= 6000000);

    /* a hora calma: espera ate meio segundo por ela, e diz quando ela nao veio */
    static int perguntas, calma_em;
    auto calma = [](pid_t pid) -> int { CHECK(pid == 57); return ++perguntas >= calma_em; };
    antes = g_agora; perguntas = 0; calma_em = 1;
    CHECK(wait_calm(calma, 57) && g_agora == antes);
    perguntas = 0; calma_em = 40;
    CHECK(wait_calm(calma, 57) && perguntas == 40 && g_agora - antes < 200000);
    antes = g_agora; perguntas = 0; calma_em = 1 << 30;
    CHECK(!wait_calm(calma, 57) && g_agora - antes >= 300000 && g_agora - antes <= 1000000);
    CHECK(wait_calm(nullptr, 57));                   /* sem quem responda, vale como na v2 */

    printf("espera: %d ok, %d falhas\n", g_ok, g_bad);
    return g_bad != 0;
}
