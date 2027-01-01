/*
 * AnyPad overlay: a caixa-preta que olha de fora. O programa do overlay não fica dentro da interface
 * do PS5; duas vezes por segundo ele já lê a lista de processos do sistema, e nela vem a memória, o
 * tempo de processador e onde a thread principal de cada um está esperando. Aqui isso vira resposta:
 * a memória da interface está subindo? o jogo parou? Nada é mexido no jogo nem na interface.
 * Sem chamadas do PS5: os testes no PC usam este mesmo arquivo.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include "formato.h"

#include <initializer_list>
#include <stdio.h>
#include <string.h>

/* um processo, como o sistema conta (struct kinfo_proc do FreeBSD 11, conferida no SDK aberto) */
struct Proc {
    int pid = -1;
    uint64_t pages = 0;      /* memória em uso, em páginas de 16 KB */
    uint64_t cpu_us = 0;     /* tempo de processador somado */
    uint8_t state = 0;       /* 2 rodando, 3 dormindo, 4 parado */
    uint8_t blocked = 0;     /* quantos sinais a thread principal não aceita agora */
    char wait[9] = "";       /* o que ela espera */

    int megabytes() const { return (int)(pages / 64); }
};

inline Proc proc_from(const uint8_t* r, int pid) {
    Proc p;
    p.pid = pid;
    int64_t pages = 0;
    memcpy(&pages, r + 264, sizeof pages);
    p.pages = pages > 0 ? (uint64_t)pages : 0;
    memcpy(&p.cpu_us, r + 328, sizeof p.cpu_us);
    p.state = r[388];
    for (int i = 0; i < 16; ++i)
        p.blocked = (uint8_t)(p.blocked + __builtin_popcount(r[120 + i]));
    memcpy(p.wait, r + 411, 8);
    for (char& c : p.wait)
        if (c && (c < 32 || c > 126))
            c = '?';
    return p;
}

/*
 * A entrada pega emprestada a thread principal da interface por um instante. Se for no momento em
 * que ela segura uma trava, a interface pode nunca mais andar. Então só serve com ela dormindo à
 * espera do próximo quadro: nem rodando, nem esperando trava, nem parada pelo coletor de memória
 * (que deixa quase todos os sinais bloqueados). Se o sistema não contar nada, vale como na v2.
 */
inline bool calm(const Proc& p) {
    if (!p.state && !p.wait[0])
        return true;
    if (p.state != 3 || !p.wait[0] || p.blocked > 16)
        return false;
    for (const char* held : {"umtx", "uwrlck", "urdlck", "urwlck", "pause", "sigsus", "ptrace", "suspend"})
        if (!strncmp(p.wait, held, strlen(held)))
            return false;
    return true;
}

class Box {
public:
    /*
     * O jogo está sem usar o processador há 5 segundos? Um jogo aberto usa sempre. Só vale depois de
     * este contador ter andado neste mesmo jogo, e não vale na volta do modo repouso.
     */
    bool stopped() const { return stopped_; }

    /* quanto a memória da interface mudou desde que o overlay entrou nela, em MB */
    int grew() const { return base_mb_ ? ui_.megabytes() - base_mb_ : 0; }
    int interface_mb() const { return ui_.megabytes(); }

    /* cada mensagem conta uma vez só: os tempos dela são "desde a última" */
    void beat(const HealthMsg& h) {
        spent_us_ += h.spent_us;
        if (h.worst_us > worst_us_) {
            worst_us_ = h.worst_us;
            worst_step_ = h.worst_step;
        }
        if (h.frames < reported_frames_)
            reported_frames_ = 0;
        health_ = h;
    }

    void look(const Proc& ui, const Proc& game, bool in_place, uint32_t now) {
        const uint32_t gap = seen_at_ ? now - seen_at_ : 0;
        seen_at_ = now;
        if (ui.pid != ui_.pid)
            base_mb_ = told_step_ = 0;
        ui_ = ui;
        if (in_place && !base_mb_ && ui.megabytes() > 0)
            base_mb_ = ui.megabytes();
        if (game.pid != game_.pid || game.cpu_us < mark_us_ || gap > 3000) {
            if (game.pid != game_.pid)
                works_ = false;
            restart(game, now);
            report_at_ = 0;
        }
        game_ = game;
        if (game.pid > 0 && now - mark_at_ >= 1000) {
            const uint64_t used = game.cpu_us - mark_us_, passed = (uint64_t)(now - mark_at_) * 1000;
            if (used * 20 > passed) {       /* mais de 5% de um núcleo */
                busy_ += busy_ < 10;
                works_ |= busy_ >= 10;
                quiet_ = 0;
                if (stopped_) {
                    stopped_ = false;
                    say_ |= kBack;
                }
            } else if (used * 200 < passed) {     /* menos de meio por cento */
                if (works_ && !stopped_ && ++quiet_ >= 5) {
                    stopped_ = true;
                    stopped_at_ = now - 5000;
                    say_ |= kStopped;
                }
            } else {
                quiet_ = 0;
            }
            mark_us_ = game.cpu_us;
            mark_at_ = now;
        }
        if (in_place && game.pid > 0) {
            if (!report_at_)
                report_at_ = now - 50000;         /* o primeiro, 10 s depois de o jogo abrir */
            else if (now - report_at_ >= 60000) {
                report_at_ = now;
                say_ |= kReport;
            }
        }
        if (base_mb_ && grew() >= (told_step_ + 1) * 64) {
            told_step_ = grew() / 64;
            say_ |= kGrew;
        }
        now_ = now;
    }

    /* a próxima linha para o registro, ou nulo */
    const char* next(char* out, unsigned size) {
        static const char* const kStep[OV_STEPS] = {"outside", "scene", "controller", "pictures", "moving"};
        const unsigned drawn = health_.frames - reported_frames_;
        if (say_ & kStopped) {
            say_ &= ~kStopped;
            snprintf(out, size, "the game stopped: no processor time for 5 s, its main thread waits in '%s'; "
                     "interface in '%s'; the controller leaves the screen until the game moves again",
                     game_.wait, ui_.wait);
        } else if (say_ & kBack) {
            say_ &= ~kBack;
            snprintf(out, size, "the game is moving again, after %u s", (now_ - stopped_at_) / 1000);
        } else if (say_ & kGrew) {
            say_ &= ~kGrew;
            snprintf(out, size, "the memory of the interface grew %d MB since the overlay came in (now %d MB)",
                     grew(), ui_.megabytes());
        } else if (say_ & kReport) {
            say_ &= ~kReport;
            snprintf(out, size, "memory: interface %d MB (%+d since the overlay came in), game %d MB; drawing %u us each, "
                     "worst %u us (%s), %u drawings; pictures put %u time(s), refused %u",
                     ui_.megabytes(), grew(), game_.megabytes(), drawn ? (unsigned)(spent_us_ / drawn) : 0, worst_us_,
                     kStep[worst_step_ < OV_STEPS ? worst_step_ : 0], drawn, health_.builds, health_.refused);
            spent_us_ = 0;
            worst_us_ = 0;
            worst_step_ = 0;
            reported_frames_ = health_.frames;
        } else {
            return nullptr;
        }
        return out;
    }

private:
    enum : unsigned { kStopped = 1, kBack = 2, kGrew = 4, kReport = 8 };

    void restart(const Proc& game, uint32_t now) {
        mark_us_ = game.cpu_us;
        mark_at_ = now;
        busy_ = quiet_ = 0;
        if (stopped_ && game.pid == game_.pid)
            say_ |= kBack;
        stopped_ = false;
    }

    Proc ui_, game_;
    HealthMsg health_{};
    uint64_t mark_us_ = 0, spent_us_ = 0;
    uint32_t mark_at_ = 0, seen_at_ = 0, report_at_ = 0, stopped_at_ = 0, now_ = 0, worst_us_ = 0, reported_frames_ = 0;
    unsigned say_ = 0;
    int base_mb_ = 0, told_step_ = 0, busy_ = 0, quiet_ = 0;
    uint8_t worst_step_ = 0;
    bool works_ = false, stopped_ = false;
};
