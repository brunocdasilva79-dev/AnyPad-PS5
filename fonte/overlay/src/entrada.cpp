/*
 * AnyPad overlay: where the part inside the PS5's interface (SceShellUI) starts. It is a thread of
 * that program: it must never return, and it has no C runtime of its own (no constructors run).
 *
 * After commonfps_shellui_entry.cpp of ps5-dualsense-overlay:
 * Copyright (C) 2026 porhe911 (Common FPS for PS5)
 * Modifications Copyright (C) 2026 erickdavestech (ps5-dualsense-overlay)
 * Modifications Copyright (C) 2026 AnyPad PS5
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "desenho.hpp"
#include "gancho.hpp"
#include "pui.hpp"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

namespace anypad {

void log_line(const char* fmt, ...) {
    FILE* f = fopen(OV_DRAW_LOG, "a");
    if (!f)
        return;
    va_list ap;
    va_start(ap, fmt);
    vfprintf(f, fmt, ap);
    va_end(ap);
    fputc('\n', f);
    fclose(f);
}

static const char* g_stage = "start";

/* how far the start went, for the log of the overlay program if the interface goes down */
void record_stage(const char* stage) {
    g_stage = stage;
    if (FILE* f = fopen(OV_STAGE_FILE, "w")) {
        fprintf(f, "%d %.40s\n", (int)getpid(), stage);
        fclose(f);
    }
}

uint32_t now_ms() {
    timespec t{};
    clock_gettime(CLOCK_MONOTONIC, &t);
    const uint32_t ms = (uint32_t)(t.tv_sec * 1000 + t.tv_nsec / 1000000);
    return ms ? ms : 1;
}

namespace {

/* Going back from this thread can bring the console down: when something fails, stay here, asleep. */
[[noreturn]] void park(const char* why) {
    log_line("stopped: %s (at %s); nothing is drawn", why, g_stage);
    for (;;)
        usleep(1000000);
}

sockaddr_in here(int port) {
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_port = htons((uint16_t)port);
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    return a;
}

} // namespace
} // namespace anypad

extern "C" __attribute__((noreturn, visibility("default"))) void* elf_main(void*) {
    using namespace anypad;

    /* the port first: if another copy of the drawing has it, this one touches nothing */
    const int fd = socket(AF_INET, SOCK_DGRAM, 0);
    sockaddr_in mine = here(OV_DRAW_PORT), program = here(OV_CTL_PORT);
    if (fd < 0 || bind(fd, reinterpret_cast<sockaddr*>(&mine), sizeof mine) < 0) {
        log_line("the drawing is already here");
        for (;;)
            usleep(1000000);
    }
    timeval wait{};
    wait.tv_usec = 33000;
    if (setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &wait, sizeof wait) < 0)
        park("receive timeout");

    record_stage("entry");
    log_line("AnyPad overlay " OV_VERSION " in the interface, pid %d", (int)getpid());
    if (!desenho::write_pictures())
        park("pictures");

    bool ready = false;
    for (int i = 0; i < 60 && !(ready = pui::attach()); ++i)
        usleep(1000000);
    if (!ready)
        park("interface toolkit");

    bool direct = false;
    if (!gancho::install(direct))
        park("no way to draw");
    record_stage("ready");
    log_line("drawing %s", direct ? "on the interface's own update" : "from the spare thread");

    if (FILE* f = fopen(OV_MARKER_FILE, "w")) {
        fprintf(f, "%d\n", (int)getpid());
        fclose(f);
    }

    uint32_t told = 0, drew = 0;
    for (;;) {
        unsigned char m[64];
        const long n = recv(fd, m, sizeof m, 0);
        if (n > 0)
            desenho::heard(m, n);
        const uint32_t now = now_ms();
        if (!direct && now - drew >= 30) {
            drew = now;
            desenho::frame();
        }
        if (now - told >= 1000) {
            told = now;
            StatMsg s{};
            s.magic = OV_STAT_MAGIC;
            s.pid = getpid();
            s.direct = direct;
            desenho::status(s);
            sendto(fd, &s, sizeof s, 0, reinterpret_cast<sockaddr*>(&program), sizeof program);
        }
    }
}
