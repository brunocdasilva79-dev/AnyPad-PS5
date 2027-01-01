/*
 * AnyPad overlay: which controller is shown, and what of it. No PS5 calls here, so the PC tests use
 * this very file.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include "formato.h"

#include <string.h>

struct PadView {
    uint32_t buttons;
    uint8_t lx, ly, rx, ry, l2, r2, touch;
    uint8_t home;          /* L3 + R3 already means something else on it */
    uint16_t x[2], y[2];
};

inline PadView pad_neutral() {
    PadView p{};
    p.lx = p.ly = p.rx = p.ry = 128;
    return p;
}

/*
 * Up to four controllers of AnyPad (0 to 3) and the one the PS5 itself gives to the player (4).
 * The one in use is shown; it stays until it has been quiet for a while and another one moves.
 * A controller of AnyPad shows up twice (AnyPad's message and the PS5's own reading), and AnyPad's
 * is the better of the two: it also has the PS button and is not cut by the system's menus.
 */
class Chooser {
public:
    static constexpr int kSystem = 4;
    static constexpr int kSources = 5;

    void feed(int i, const PadView& p, uint32_t now) {
        if (i < 0 || i >= kSources)
            return;
        Src& s = src_[i];
        if (!s.on) {
            s.on = true;
            s.ref = pad_neutral();
            s.moved = false;
        }
        s.heard = now;
        if (i != kSystem)
            s.pressed |= p.buttons;
        s.now = p;
        if (moved(p, s.ref)) {
            s.ref = p;
            s.moved = true;
            s.active = now;
        } else if (s.moved && held(p)) {
            s.active = now;
        }
    }

    void gone(int i) {
        if (i >= 0 && i < kSources)
            src_[i] = Src{};
        if (cur_ == i)
            cur_ = -1;
    }

    /* what to draw now; presses shorter than one drawing still show once */
    PadView view(uint32_t now) {
        for (int i = 0; i < kSystem; ++i)
            if (src_[i].on && now - src_[i].heard > 4000)
                gone(i);
        const int best = latest(kSources), ours = latest(kSystem);
        if (cur_ < 0 || !src_[cur_].on)
            cur_ = ours >= 0 && now - src_[ours].active < 300 ? ours : best >= 0 ? best : first();
        else if (cur_ == kSystem) {
            /* the PS5's reading may be AnyPad's own controller, seen a second time */
            if (ours >= 0 && now - src_[ours].active < 300)
                cur_ = ours;
        } else if (best >= 0 && best != cur_ && (!src_[cur_].moved || now - src_[cur_].active > 1500))
            cur_ = best;
        if (cur_ < 0)
            return pad_neutral();
        Src& s = src_[cur_];
        PadView p = s.now;
        p.buttons |= s.pressed;
        for (Src& o : src_)
            o.pressed = 0;
        return p;
    }

    int current() const { return cur_; }

private:
    struct Src {
        bool on, moved;
        uint32_t heard, active, pressed;
        PadView now, ref;
    };

    /* of the first n sources, the one used last (-1: none was touched yet) */
    int latest(int n) const {
        int best = -1;
        for (int i = 0; i < n; ++i)
            if (src_[i].on && src_[i].moved &&
                (best < 0 || (int32_t)(src_[i].active - src_[best].active) > 0))
                best = i;
        return best;
    }

    int first() const {
        for (int i = 0; i < kSources; ++i)
            if (src_[i].on)
                return i;
        return -1;
    }

    static bool far(int a, int b, int d) { return a - b > d || b - a > d; }

    static bool moved(const PadView& a, const PadView& b) {
        return a.buttons != b.buttons || (a.touch != 0) != (b.touch != 0) ||
            far(a.lx, b.lx, 14) || far(a.ly, b.ly, 14) || far(a.rx, b.rx, 14) || far(a.ry, b.ry, 14) ||
            far(a.l2, b.l2, 14) || far(a.r2, b.r2, 14);
    }

    /* something is being pressed or a stick is well away from the middle */
    static bool held(const PadView& p) {
        return p.buttons || p.touch || p.l2 > 20 || p.r2 > 20 ||
            far(p.lx, 128, 40) || far(p.ly, 128, 40) || far(p.rx, 128, 40) || far(p.ry, 128, 40);
    }

    Src src_[kSources]{};
    int cur_ = -1;
};

/* L3 and R3 held together: shows or hides, with no need to leave the game */
class Combo {
public:
    bool fired(const PadView& p, uint32_t now) {
        const bool both = !p.home && (p.buttons & (OB_L3 | OB_R3)) == (OB_L3 | OB_R3);
        if (!both) {
            held_ = done_ = false;
            return false;
        }
        if (!held_) {
            held_ = true;
            since_ = now;
        }
        if (done_ || now - since_ < 1200)
            return false;
        done_ = true;
        return true;
    }

private:
    bool held_ = false, done_ = false;
    uint32_t since_ = 0;
};
