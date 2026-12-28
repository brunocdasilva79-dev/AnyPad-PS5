/*
 * AnyPad overlay: the controller drawn over the game.
 *
 * The pictures (arte.h) are the parts of one 3D model: the body, the triggers that really go down
 * behind it, each button lit, the sticks. Every drawing changes only what is different.
 *
 * The way the pictures reach the screen and the reading of the PS5's own controller come from
 * ps5-dualsense-overlay:
 * Copyright (C) 2026 porhe911 (Common FPS for PS5)
 * Modifications Copyright (C) 2026 erickdavestech (ps5-dualsense-overlay)
 * Modifications Copyright (C) 2026 AnyPad PS5
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "desenho.hpp"

#include "arte.h"
#include "controle_visto.h"
#include "pui.hpp"

#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

extern "C" {
int scePadOpen(int user, int type, int index, const void* param);
int scePadClose(int handle);
int scePadGetHandle(int user, int type, int index);
int scePadReadState(int handle, void* data);
int sceUserServiceGetForegroundUser(int* user);
}

namespace anypad::desenho {
namespace {

/* widths on the 1920-wide screen, and the free space left around */
constexpr float kWidth[3] = {270, 364, 468};
constexpr float kSideMargin = 44, kEndMargin = 32;
constexpr float kFadeMs = 180, kGlowMs = 110;

/* where the interface may read files from (never /data: that hangs the console;
   never /system_tmp: it fills up fast with PNGs and causes ENOSPC) */
#ifndef OV_PICTURE_DIRS
#define OV_PICTURE_DIRS "/Temp", "/download"
#endif

struct ArteExport {
    uint32_t magic;      /* "ARt1" */
    uint32_t count;      /* ARTE_N */
    uint32_t entry_size; /* sizeof(Arte) */
    uint32_t reserved;
    const Arte* table;
};

} // namespace

extern "C" __attribute__((visibility("default")))
const ArteExport anypad_arte_export = {
    0x31745241u,
    ARTE_N,
    static_cast<uint32_t>(sizeof(Arte)),
    0,
    k_arte,
};

namespace {

/* ---- what to draw */

pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
Chooser g_who;
CfgMsg g_cfg{};
uint32_t g_cfg_at;

/* ---- the pictures on the screen */

struct Shown {
    uint32_t handle;
    float x, y, op;
    bool on;
};

/* arte.h's pictures, once each; the finger's mark is there twice */
constexpr int kPictures = ARTE_N + 1;
Shown g_shown[kPictures];
int g_built;                 /* how many are on the screen; kPictures when done */
int g_settle;                /* drawings to wait after that, while the files load */
int g_retry;                 /* drawings to wait after the interface refused a picture */
bool g_named;                /* leftovers of an older copy were looked for */
float g_k, g_left, g_top;    /* one unit of the art on the screen, and where the art begins */
float g_width = 1920, g_height = 1080;
bool g_size_pending;
uint32_t g_size_checked;
float g_fade;                /* 0 hidden, 1 shown */
float g_glow[ARTE_KEYS + 4]; /* the keys, L1, R1, L3, R3 */
bool g_hidden;               /* by L3 + R3 */
bool g_dirty;                /* settings changed: put everything in its place again */
CfgMsg g_seen{};
Combo g_combo;
uint32_t g_last;
uint32_t g_frames;
uint8_t g_state, g_source = 255;
char g_dir[80];

const Arte& art(int i) { return k_arte[i < ARTE_N ? i : ARTE_DEDO]; }

void picture_name(int i, char* id, unsigned n) { snprintf(id, n, "anypad_%d", i); }

void take_down(MonoObject* root) {
    for (Shown& s : g_shown)
        if (s.handle)
            pui::remove_picture(root, s.handle);
    memset(g_shown, 0, sizeof g_shown);
    g_built = 0;
    g_retry = 0;
    g_named = false;
    g_fade = 0;
}

void work_out_place(const CfgMsg& c) {
    const float screen = g_width / 1920;
    const float w = kWidth[c.size < 3 ? c.size : 1] * screen, side = kSideMargin * screen, end = kEndMargin * screen;
    g_k = w / ARTE_W;
    const float h = ARTE_H * g_k;
    const int column = c.pos == OV_TL || c.pos == OV_L || c.pos == OV_BL ? 0
        : c.pos == OV_T || c.pos == OV_B ? 1 : 2;
    const int row = c.pos <= OV_TR ? 0 : c.pos <= OV_R ? 1 : 2;
    g_left = column == 0 ? side : column == 1 ? (g_width - w) / 2 : g_width - w - side;
    g_top = row == 0 ? end : row == 1 ? (g_height - h) / 2 : g_height - h - end;
}

/* The game root can exist before its first layout pass. Keep a neutral size
   until the dimensions are available, instead of using the previous root's. */
bool read_bounds(MonoObject* root, uint32_t now) {
    g_size_checked = now;
    const float w = pui::number(root, "Width"), h = pui::number(root, "Height");
    g_size_pending = !(w >= 640 && h >= 360 && w <= 16384 && h <= 16384);
    if (g_size_pending || (w == g_width && h == g_height))
        return false;
    g_width = w;
    g_height = h;
    return true;
}

/* A few pictures per drawing, so that the game's interface never stops for them. */
bool build(MonoObject* root) {
    if (!pui::setters())
        return false;
    if (!g_named) {
        char id[24];
        for (int i = 0; i < kPictures; ++i) {
            picture_name(i, id, sizeof id);
            pui::remove_named(root, id);
        }
        g_named = true;
        g_width = 1920;
        g_height = 1080;
        read_bounds(root, now_ms());
        log_line("game scene %.0f x %.0f (layout v2-fix2%s)", (double)g_width, (double)g_height,
                 g_size_pending ? ", waiting for size" : "");
    }
    work_out_place(g_seen);
    for (int n = 0; n < 4 && g_built < kPictures; ++n, ++g_built) {
        const Arte& a = art(g_built);
        char id[24], uri[140];
        picture_name(g_built, id, sizeof id);
        snprintf(uri, sizeof uri, "file://%s/anypad_%s.png", g_dir, a.name);
        Shown& s = g_shown[g_built];
        s.x = g_left + a.x * g_k;
        s.y = g_top + a.y * g_k;
        s.op = 0;
        s.on = false;
        s.handle = pui::add_picture(root, id, uri, s.x, s.y, a.w * g_k, a.h * g_k);
        if (!s.handle && g_built == ARTE_CORPO)
            return false;
    }
    if (g_built == kPictures) {
        g_settle = 20;
        log_line("overlay ready: %d pictures", kPictures);
    }
    return true;
}

/* One picture: dx and dy in units of the art, o from 0 to 1. */
void set(int i, float dx, float dy, float o) {
    Shown& s = g_shown[i];
    const Arte& a = art(i);
    const bool on = o > .004f;
    if (on) {
        const float x = g_left + (a.x + dx) * g_k, y = g_top + (a.y + dy) * g_k;
        if (x - s.x > .05f || s.x - x > .05f || y - s.y > .05f || s.y - y > .05f || g_dirty) {
            pui::place(s.handle, x, y);
            s.x = x;
            s.y = y;
        }
        if (o - s.op > .002f || s.op - o > .002f || !s.on) {
            pui::opacity(s.handle, o);
            s.op = o;
        }
    }
    if (on != s.on) {
        pui::visible(s.handle, on);
        s.on = on;
    }
}

float toward(float v, bool up, float ms, float whole) {
    v += up ? ms / whole : -ms / whole;
    return v < 0 ? 0 : v > 1 ? 1 : v;
}

/* a pressed key is lit at once and goes out softly */
float glow(int i, bool pressed, float ms) {
    float& g = g_glow[i];
    g = pressed ? 1 : toward(g, false, ms, kGlowMs);
    return g;
}

void trigger(int normal, int lit, bool pressed, int level, float a) {
    float v = level / 255.0f;
    if (pressed && v < .05f)
        v = 1;               /* controllers whose L2/R2 are plain buttons */
    const float dy = v * ARTE_TRIGGER_TRAVEL;
    set(normal, 0, dy, a);
    set(lit, 0, dy, v > .02f ? a * (.25f + .75f * v) : 0);
}

void bumper(int normal, int lit, int g, bool pressed, float ms, float a) {
    const float v = glow(g, pressed, ms);
    set(normal, 0, v * ARTE_BUMPER_TRAVEL, a);
    set(lit, 0, v * ARTE_BUMPER_TRAVEL, a * v);
}

void stick(int normal, int lit, int g, int x, int y, bool pressed, float ms, float a) {
    float dx = (x - 128) / 127.0f, dy = (y - 128) / 127.0f;
    const float d2 = dx * dx + dy * dy;
    if (d2 > 1.12f) {        /* the well is round: a corner is not farther than a side */
        float r = d2;
        for (int i = 0; i < 6; ++i)
            r = .5f * (r + d2 / r);
        dx *= 1.058f / r;
        dy *= 1.058f / r;
    }
    dx *= ARTE_STICK_TRAVEL;
    dy *= ARTE_STICK_TRAVEL;
    const float v = glow(g, pressed, ms);
    set(normal, dx, dy, a);
    set(lit, dx, dy, a * v);
}

/* how much of everything is seen now */
float strength() { return g_fade * g_fade * (3 - 2 * g_fade) * g_seen.opacity / 100.0f; }

void draw(const PadView& p, int source, float ms, float a) {
    set(ARTE_SOMBRA, 0, 0, a);
    trigger(ARTE_L2, ARTE_L2_ON, p.buttons & OB_L2, p.l2, a);
    trigger(ARTE_R2, ARTE_R2_ON, p.buttons & OB_R2, p.r2, a);
    bumper(ARTE_L1, ARTE_L1_ON, ARTE_KEYS, p.buttons & OB_L1, ms, a);
    bumper(ARTE_R1, ARTE_R1_ON, ARTE_KEYS + 1, p.buttons & OB_R1, ms, a);
    set(ARTE_CORPO, 0, 0, a);
    const int player = source >= 0 && source < 4 ? source : 0;
    for (int i = 0; i < 4; ++i) {
        set(ARTE_LUZ + 2 * i, 0, 0, i == player ? a : 0);
        set(ARTE_LUZ + 2 * i + 1, 0, 0, i == player ? a : 0);
    }
    for (int i = 0; i < ARTE_KEYS; ++i)
        set(ARTE_KEY + i, 0, 0, a * glow(i, p.buttons & k_arte_key[i], ms));
    for (int i = 0; i < 2; ++i) {
        const float u = p.x[i] / 1920.0f, v = p.y[i] / 1080.0f;
        const float half = ARTE_TOUCH_TOP + (ARTE_TOUCH_END - ARTE_TOUCH_TOP) * v;
        set(i ? ARTE_N : ARTE_DEDO, ARTE_TOUCH_X + (u - .5f) * 2 * half - art(ARTE_DEDO).x,
            ARTE_TOUCH_Y + v * ARTE_TOUCH_H - art(ARTE_DEDO).y, p.touch >> i & 1 ? a : 0);
    }
    stick(ARTE_L3, ARTE_L3_ON, ARTE_KEYS + 2, p.lx, p.ly, p.buttons & OB_L3, ms, a);
    stick(ARTE_R3, ARTE_R3_ON, ARTE_KEYS + 3, p.rx, p.ry, p.buttons & OB_R3, ms, a);
}

/* ---- the controller the PS5 itself gives to whoever is playing */

int g_pad = -1, g_user = -1, g_wait, g_user_wait, g_misses;

void close_pad() {
    if (g_pad >= 0)
        scePadClose(g_pad);
    g_pad = -1;
    g_misses = 0;
}

bool read_pad(PadView& p) {
    int user = -1;
    if (g_pad < 0) {
        if (++g_wait < 30)
            return false;
        g_wait = 0;
        if (sceUserServiceGetForegroundUser(&user) < 0 || user == -1)
            return false;
        int h = scePadOpen(user, 0, 0, nullptr);
        if (h < 0)
            h = scePadGetHandle(user, 0, 0);
        if (h < 0)
            return false;
        g_pad = h;
        g_user = user;
        log_line("reading the PS5's own controller too");
    }
    if (++g_user_wait > 120) {
        g_user_wait = 0;
        if (sceUserServiceGetForegroundUser(&user) == 0 && user != -1 && user != g_user) {
            close_pad();
            return false;
        }
    }
    unsigned char raw[256];
    memset(raw, 0, sizeof raw);
    if (scePadReadState(g_pad, raw) < 0) {
        if (++g_misses > 15)
            close_pad();
        return false;
    }
    g_misses = 0;
    int connected;
    memcpy(&connected, raw + 0x4c, 4);
    p = pad_neutral();
    memcpy(&p.buttons, raw, 4);
    if (!connected || p.buttons & 0x80000000u) {   /* off, or in use by a menu of the system */
        p.buttons = 0;
        return connected != 0;
    }
    p.lx = raw[4]; p.ly = raw[5]; p.rx = raw[6]; p.ry = raw[7];
    p.l2 = raw[8]; p.r2 = raw[9];
    p.touch = raw[0x34] >= 2 ? 3 : raw[0x34];
    for (int i = 0; i < 2; ++i) {
        memcpy(&p.x[i], raw + 0x3c + 8 * i, 2);
        memcpy(&p.y[i], raw + 0x3e + 8 * i, 2);
    }
    return true;
}

} // namespace

bool have_pictures(const char* d) {
    for (int i = 0; i < ARTE_N; ++i) {
        char path[140];
        snprintf(path, sizeof path, "%s/anypad_%s.png", d, k_arte[i].name);
        FILE* f = fopen(path, "rb");
        if (!f)
            return false;
        const bool ok = fseek(f, 0, SEEK_END) == 0 && ftell(f) == static_cast<long>(k_arte[i].size);
        fclose(f);
        if (!ok)
            return false;
    }
    return true;
}

static bool write_all_raw(int fd, const unsigned char* data, size_t size) {
    for (size_t done = 0; done < size;) {
        const ssize_t n = write(fd, data + done, size - done);
        if (n < 0) {
            if (errno == EINTR)
                continue;
            return false;
        }
        if (n == 0)
            return false;
        done += static_cast<size_t>(n);
    }
    return true;
}

static void unlink_pictures(const char* d, int upto) {
    for (int i = 0; i < upto && i < ARTE_N; ++i) {
        char path[140];
        snprintf(path, sizeof path, "%s/anypad_%s.png", d, k_arte[i].name);
        unlink(path);
    }
}

bool write_pictures() {
    char chosen[80]{};
    if (FILE* f = fopen(OV_DIR_FILE, "r")) {
        const bool got_dir = fgets(chosen, sizeof chosen, f) != nullptr;
        fclose(f);
        if (got_dir) {
            chosen[strcspn(chosen, "\r\n")] = 0;
            if (chosen[0] == '/' && strcmp(chosen, "/system_tmp") != 0 && have_pictures(chosen)) {
                snprintf(g_dir, sizeof g_dir, "%s", chosen);
                log_line("pictures ready in %s", chosen);
                return true;
            }
        }
    }
    static const char* const dirs[] = {OV_PICTURE_DIRS};
    for (const char* d : dirs) {
        if (have_pictures(d)) {
            snprintf(g_dir, sizeof g_dir, "%s", d);
            log_line("pictures ready in %s", d);
            return true;
        }
    }
    /* Fallback: write directly to SceShellUI's /Temp or /download using raw POSIX I/O,
       cleaning up partial files if a directory fails (never touch /system_tmp). */
    for (const char* d : dirs) {
        if (strcmp(d, "/system_tmp") == 0)
            continue;
        bool ok = true;
        int written = 0;
        int err = 0;
        for (int i = 0; ok && i < ARTE_N; ++i) {
            char path[140];
            snprintf(path, sizeof path, "%s/anypad_%s.png", d, k_arte[i].name);
            const int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
            if (fd < 0) {
                ok = false;
                err = errno;
                break;
            }
            ++written;
            const bool wrote = write_all_raw(fd, k_arte[i].data, k_arte[i].size);
            if (!wrote)
                err = errno;
            (void)fchmod(fd, 0644);
            const int close_rc = close(fd);
            if (!wrote || close_rc != 0) {
                ok = false;
                if (wrote)
                    err = errno;
                break;
            }
        }
        if (ok) {
            snprintf(g_dir, sizeof g_dir, "%s", d);
            log_line("pictures in %s", d);
            return true;
        }
        unlink_pictures(d, written);
        log_line("pictures: %s failed at %s (err %d)", d,
                 written > 0 ? k_arte[written - 1].name : k_arte[0].name, err);
    }
    log_line("no folder for the pictures");
    return false;
}

void heard(const void* data, long n) {
    uint32_t magic = 0;
    if (n >= 4)
        memcpy(&magic, data, 4);
    if (magic == OV_CFG_MAGIC && n == sizeof(CfgMsg)) {
        pthread_mutex_lock(&g_lock);
        memcpy(&g_cfg, data, sizeof g_cfg);
        g_cfg_at = now_ms();
        pthread_mutex_unlock(&g_lock);
    } else if (magic == OV_PAD_MAGIC && n == sizeof(PadMsg)) {
        PadMsg m;
        memcpy(&m, data, sizeof m);
        if (m.slot > 3)
            return;
        PadView p{};
        p.buttons = m.buttons;
        p.lx = m.lx; p.ly = m.ly; p.rx = m.rx; p.ry = m.ry; p.l2 = m.l2; p.r2 = m.r2;
        p.touch = m.touch;
        p.home = m.home;
        memcpy(p.x, m.x, sizeof p.x);
        memcpy(p.y, m.y, sizeof p.y);
        pthread_mutex_lock(&g_lock);
        if (m.on)
            g_who.feed(m.slot, p, now_ms());
        else
            g_who.gone(m.slot);
        pthread_mutex_unlock(&g_lock);
    }
}

void frame() {
    __atomic_store_n(&g_frames, g_frames + 1, __ATOMIC_RELAXED);
    const uint32_t now = now_ms();
    float ms = (float)(now - g_last);
    if (!g_last || ms > 100)
        ms = 16;
    g_last = now;

    MonoObject* root = pui::game_root(take_down);
    if (!root) {
        g_state = OV_ST_NOGAME;
        return;
    }

    PadView own;
    const bool have_own = read_pad(own);
    pthread_mutex_lock(&g_lock);
    CfgMsg cfg = g_cfg;
    cfg.opacity = cfg.opacity < 20 ? 20 : cfg.opacity > 100 ? 100 : cfg.opacity;
    if (!g_cfg_at || now - g_cfg_at > 6000)
        cfg.on = 0;          /* the overlay program is gone: nobody could turn it off */
    if (have_own)
        g_who.feed(Chooser::kSystem, own, now);
    else if (g_pad < 0)
        g_who.gone(Chooser::kSystem);
    const PadView p = g_who.view(now);
    const int source = g_who.current();
    pthread_mutex_unlock(&g_lock);
    g_source = source < 0 ? 255 : (uint8_t)source;

    if (cfg.stamp != g_seen.stamp || cfg.on != g_seen.on)
        g_hidden = false;
    const bool moved = cfg.pos != g_seen.pos || cfg.size != g_seen.size;
    if (cfg.on && g_combo.fired(p, now))
        g_hidden = !g_hidden;
    if (moved && g_fade > 0 && g_built == kPictures) {
        g_fade = toward(g_fade, false, ms, kFadeMs * .6f); /* fade out, then come back in the new place */
        if (g_fade > 0) {
            draw(p, source, ms, strength());
            return;
        }
    }
    g_seen = cfg;

    if (g_built < kPictures) {
        g_state = OV_ST_LOADING;
        if (!cfg.on && !g_built)
            g_state = OV_ST_HIDDEN;  /* nothing on the screen before it is asked for */
        else if (g_retry > 0)
            --g_retry;
        else if (!build(root)) {
            take_down(root);
            g_retry = 300;
        }
        return;
    }
    const bool resized = g_size_pending && now - g_size_checked >= 250 && read_bounds(root, now);
    if (moved || resized) {
        work_out_place(cfg);
        for (int i = 0; i < kPictures; ++i)
            pui::size(g_shown[i].handle, art(i).w * g_k, art(i).h * g_k);
        g_dirty = true;
    }
    if (g_settle > 0) {
        --g_settle;
        return;
    }
    const bool want = cfg.on && !g_hidden;
    g_fade = toward(g_fade, want, ms, kFadeMs);
    draw(p, source, ms, strength());
    g_dirty = false;
    g_state = g_fade > 0 ? OV_ST_SHOWN : OV_ST_HIDDEN;
}

void status(StatMsg& out) {
    out.state = __atomic_load_n(&g_state, __ATOMIC_RELAXED);
    out.source = __atomic_load_n(&g_source, __ATOMIC_RELAXED);
    out.frames = __atomic_load_n(&g_frames, __ATOMIC_RELAXED);
    out.width = (uint16_t)g_width;
    out.height = (uint16_t)g_height;
}

} // namespace anypad::desenho
