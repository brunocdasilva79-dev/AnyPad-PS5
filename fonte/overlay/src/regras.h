/*
 * AnyPad overlay: when to enter the interface, when to give up, and what to tell the page. No PS5
 * calls here, so the PC tests use this very file.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include "formato.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

class Rules {
public:
    enum Result { kIn, kLater, kRestarted, kTooLong, kNo, kBusy };
    /* what the page shows. kNoGame: já está na interface, é só abrir um jogo. kWaitClose: ainda não
       entrou, e só entra quando o jogo que está aberto fechar */
    enum State { kOff = 0, kNoGame = 1, kEntering = 2, kShown = 3, kHidden = 4, kFailed = 5, kWaitClose = 6 };
    enum Why { kFine = 0, kUiRestarted = 1, kSlow = 2, kCouldNot = 3, kCrashed = 4, kFroze = 5, kHeavy = 6, kRefused = 7,
               kOldDrawing = 8, kNeverQuiet = 9 };  /* o 9 não é falha: continua tentando */
    /* a interface está chamando o nosso desenho? Parou dentro dele, ou por conta dela? */
    enum Halt { kMoving, kInside, kOutside };

    CfgMsg cfg{};
    int interface = -1, game = -1;

    void start(uint32_t now) {
        started_ = game_since_ = now;
        cfg.on = 1;
        cfg.pos = OV_BR;
        cfg.size = 1;
        cfg.opacity = 100;
    }

    /* "on=1 pos=7 size=1 op=100 t=12": true when something changed. t changes on every save, so
       turning it on again after a failure is a new permission to try. */
    bool settings(const char* text, uint32_t now = 0) {
        if (!text)
            return false;
        CfgMsg c = cfg;
        c.on = number(text, "on=", cfg.on) != 0;
        c.pos = (uint8_t)limited(number(text, "pos=", cfg.pos), 0, OV_POSITIONS - 1, OV_BR);
        c.size = (uint8_t)limited(number(text, "size=", cfg.size), 0, 2, 1);
        c.opacity = (uint8_t)limited(number(text, "op=", cfg.opacity), 20, 100, 100);
        c.stamp = (uint32_t)number(text, "t=", (long)cfg.stamp);
        if (!memcmp(&c, &cfg, sizeof c))
            return false;
        if (c.stamp != cfg.stamp && c.on) {
            why_ = kFine;
            tries_ = 0;
            busy_ = 0;
            allowed_ = now;
        }
        cfg = c;
        return true;
    }

    const char* text(char* out, unsigned size) const {
        snprintf(out, size, "on=%d pos=%d size=%d op=%d t=%u\n", cfg.on, cfg.pos, cfg.size, cfg.opacity, cfg.stamp);
        return out;
    }

    void crashed_last_time() { fail(kCrashed); }

    void heard(const StatMsg& s, uint32_t now) {
        stat_ = s;
        stat_at_ = now;
        /* o desenho saiu da tela sozinho. Logo depois de a pessoa ligar de novo, a notícia pode ser velha */
        if (cfg.on && s.pid == interface && now - allowed_ > 3000) {
            if (s.state == OV_ST_HEAVY)
                fail(kHeavy);
            else if (s.state == OV_ST_REFUSED)
                fail(kRefused);
        }
    }

    /* a caixa-preta, uma vez por segundo. Quem manda é a thread que recebe: ela responde mesmo com a
       da interface parada, e é assim que se vê que parou */
    void beat(const HealthMsg& h, uint32_t now) {
        if (h.pid != interface)
            return;
        if (!beat_at_ || h.frames != health_.frames || h.step != health_.step)
            moved_at_ = now;
        health_ = h;
        beat_at_ = now;
    }

    const HealthMsg& last_beat() const { return health_; }

    Halt halted(uint32_t now) const {
        if (!beat_at_ || now - beat_at_ > 4000 || now - moved_at_ < 3000)
            return kMoving;
        return health_.step ? kInside : kOutside;
    }

    /*
     * Quem responde lá dentro é o desenho de uma versão antiga, de antes de o AnyPad ser trocado? Ele
     * não manda a caixa-preta, e só sai da interface reiniciando o PS5.
     */
    bool old_drawing(uint32_t now) {
        if (!alive(now) || beat_at_ || !cfg.on) {
            alone_since_ = 0;
            return false;
        }
        if (!alone_since_)
            alone_since_ = now;
        if (now - alone_since_ < 5000)
            return false;
        fail(kOldDrawing);
        return true;
    }

    /* parou dentro do nosso desenho: fica desligado, também depois de o PS5 reiniciar */
    void froze() { fail(kFroze); }

    /* o jogo parou de andar: o controle sai da tela até ele voltar. A escolha da pessoa fica */
    void hold(bool on) { hold_ = on; }

    CfgMsg to_draw() const {
        CfgMsg c = cfg;
        c.magic = OV_CFG_MAGIC;
        if (hold_)
            c.on = 0;
        return c;
    }

    /* memória da interface do PS5 em MB, e quanto mudou desde que o overlay entrou */
    void memory(int mb, int up) {
        mb_ = mb;
        up_ = up;
    }

    /* the drawing part answers, and it is the one inside the present interface */
    bool alive(uint32_t now) const { return stat_at_ && now - stat_at_ < 4000 && stat_.pid == interface; }

    /*
     * True when the interface went down because of us: within a minute of the entry, or, the
     * second time, within ten minutes of it. Without the second rule a fault that takes a few
     * minutes to show would bring the interface down over and over.
     */
    bool running(int ui, int g, uint32_t now) {
        bool down = false;
        if (ui != interface) {
            /* for a moment there is no interface at all (-1): it is judged when the new one is up */
            if (ui > 0 && ui != entered_pid_) {
                const uint32_t lived = now - entered_;
                if (entered_ && lived >= 600000)
                    short_lives_ = 0;
                else if (entered_ && (++short_lives_ >= 2 || lived < 60000)) {
                    short_lives_ = 0;
                    fail(kUiRestarted);
                    down = true;
                }
                entered_ = 0;
            }
            interface = ui;
            interface_since_ = now;
            beat_at_ = 0;
        }
        if (g != game) {
            game = g;
            game_since_ = now;
        }
        return down;
    }

    /*
     * Só com nenhum jogo aberto: entrar mexe na interface do PS5, e se der errado nessa hora não há
     * jogo para perder. Espera a interface assentar e nunca entra duas vezes na mesma. The first
     * seconds are for a drawing part that is already in place (an older start of this program) to
     * say so.
     */
    bool should_enter(uint32_t now) const {
        return cfg.on && !why_ && interface > 0 && game <= 0 && !alive(now) &&
            interface != entered_pid_ && now - started_ > 4000 && now - interface_since_ > 5000 &&
            now - game_since_ > 4000 && (!later_ || now - later_ > 10000);
    }

    void entered(Result r, uint32_t now) {
        later_ = 0;
        settled_ = false;
        busy_ = r == kBusy ? busy_ + 1 : 0;
        if (r == kBusy) {              /* a interface não parou quieta: não conta como tentativa */
            later_ = now;
            settled_ = true;
            return;
        }
        if (r == kLater) {             /* nothing was put there: it may be tried again */
            later_ = now;
            settled_ = true;
            if (++tries_ >= 3)
                fail(kCouldNot);
            return;
        }
        entered_pid_ = interface;
        if (r == kIn) {
            entered_ = now;
            return;
        }
        settled_ = r != kRestarted;
        fail(r == kRestarted ? kUiRestarted : r == kTooLong ? kSlow : kCouldNot);
    }

    /* the file that says "an entry is going on" may go away */
    bool settled(uint32_t now) {
        if (!settled_ && ((entered_ && now - entered_ > 15000) || why_))
            settled_ = true;
        return settled_;
    }

    bool switched_off_by_failure() {
        const bool r = write_off_;
        write_off_ = false;
        return r;
    }

    const char* status(char* out, unsigned size, int pid, uint32_t now) const {
        State s = kOff;
        int source = 255;
        if (why_)
            s = kFailed;
        else if (!cfg.on)
            s = kOff;
        else if (alive(now)) {
            s = stat_.state == OV_ST_SHOWN ? kShown : stat_.state == OV_ST_HIDDEN ? kHidden
                : stat_.state == OV_ST_LOADING ? kEntering : kNoGame;
            source = stat_.source;
        } else
            s = game > 0 && interface != entered_pid_ ? kWaitClose : kEntering;
        const int why = s == kEntering && busy_ > 2 ? (int)kNeverQuiet : why_;
        /* o AnyPad lê só as primeiras 95 letras */
        const int n = snprintf(out, size, "{\"pid\":%d,\"st\":%d,\"why\":%d,\"src\":%d", pid, s, why, source);
        if (n > 0 && (unsigned)n < size)
            snprintf(out + n, size - (unsigned)n, mb_ > 0 ? ",\"mb\":%d,\"up\":%d}" : "}", mb_, up_);
        return out;
    }

private:
    static long number(const char* text, const char* name, long def) {
        for (const char* p = text; (p = strstr(p, name)); ++p)
            if (p == text || p[-1] == ' ' || p[-1] == '\n')
                return strtol(p + strlen(name), nullptr, 10);
        return def;
    }

    static long limited(long v, long lo, long hi, long def) { return v < lo || v > hi ? def : v; }

    void fail(Why w) {
        why_ = w;
        cfg.on = 0;
        write_off_ = true;
    }

    StatMsg stat_{};
    HealthMsg health_{};
    uint32_t stat_at_ = 0, beat_at_ = 0, moved_at_ = 0, allowed_ = 0, alone_since_ = 0;
    int mb_ = 0, up_ = 0, busy_ = 0;
    bool hold_ = false;
    uint32_t started_ = 0, interface_since_ = 0, game_since_ = 0;
    uint32_t entered_ = 0, later_ = 0;
    int entered_pid_ = -1, tries_ = 0, short_lives_ = 0;
    int why_ = kFine;
    bool settled_ = false, write_off_ = false;
};
