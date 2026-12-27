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
    enum Result { kIn, kLater, kRestarted, kTooLong, kNo };
    /* what the page shows */
    enum State { kOff = 0, kNoGame = 1, kEntering = 2, kShown = 3, kHidden = 4, kFailed = 5 };
    enum Why { kFine = 0, kUiRestarted = 1, kSlow = 2, kCouldNot = 3, kCrashed = 4 };

    CfgMsg cfg{};
    int interface = -1, game = -1;

    void start(uint32_t now) {
        started_ = now;
        cfg.on = 1;
        cfg.pos = OV_BR;
        cfg.size = 1;
        cfg.opacity = 100;
    }

    /* "on=1 pos=7 size=1 op=100 t=12": true when something changed. t changes on every save, so
       turning it on again after a failure is a new permission to try. */
    bool settings(const char* text) {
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
        }
        if (g != game) {
            game = g;
            game_since_ = now;
        }
        return down;
    }

    /*
     * Only over a real game that has been there for a while, with the interface settled, and never
     * twice into the same interface. The first seconds are for a drawing part that is already in
     * place (an older start of this program) to say so.
     */
    bool should_enter(uint32_t now) const {
        return cfg.on && !why_ && interface > 0 && game > 0 && !alive(now) &&
            interface != entered_pid_ && now - started_ > 4000 && now - interface_since_ > 5000 &&
            now - game_since_ > 4000 && (!later_ || now - later_ > 10000);
    }

    void entered(Result r, uint32_t now) {
        later_ = 0;
        settled_ = false;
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
            s = game > 0 ? kEntering : kNoGame;
        snprintf(out, size, "{\"pid\":%d,\"st\":%d,\"why\":%d,\"src\":%d}", pid, s, why_, source);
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
    uint32_t stat_at_ = 0;
    uint32_t started_ = 0, interface_since_ = 0, game_since_ = 0;
    uint32_t entered_ = 0, later_ = 0;
    int entered_pid_ = -1, tries_ = 0, short_lives_ = 0;
    int why_ = kFine;
    bool settled_ = false, write_off_ = false;
};
