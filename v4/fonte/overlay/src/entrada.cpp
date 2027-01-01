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

namespace {

int g_draw_fd = -1;

sockaddr_in here(int port) {
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_port = htons((uint16_t)port);
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    return a;
}

template <typename T>
void send_ctl(const T& msg) {
    if (g_draw_fd < 0)
        return;
    const sockaddr_in program = here(OV_CTL_PORT);
    sendto(g_draw_fd, &msg, sizeof msg, 0, reinterpret_cast<const sockaddr*>(&program), sizeof program);
}

/* Going back from this thread can bring the console down: when something fails, stay here, asleep.
   O programa fica sabendo na hora: antes, ele esperava mais de um minuto por uma resposta que não vinha. */
[[noreturn]] void park(const char* why);

} // namespace

namespace desenho {
int draw_socket() noexcept { return g_draw_fd; }
} // namespace desenho

void log_line(const char* fmt, ...) {
    LogMsg msg{};
    msg.magic = OV_LOG_MAGIC;
    msg.pid = getpid();
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(msg.line, sizeof msg.line, fmt, ap);
    va_end(ap);
    if (g_draw_fd >= 0) {
        send_ctl(msg);
    }
#ifndef PS5
    if (FILE* f = fopen(OV_DRAW_LOG, "a")) {
        fprintf(f, "%s\n", msg.line);
        fclose(f);
    }
#endif
}

static const char* g_stage = "start";

/* how far the start went, for the log of the overlay program if the interface goes down */
void record_stage(const char* stage) {
    g_stage = stage;
    if (g_draw_fd >= 0) {
        StageMsg msg{};
        msg.magic = OV_STAGE_MAGIC;
        msg.pid = getpid();
        snprintf(msg.stage, sizeof msg.stage, "%.47s", stage ? stage : "");
        send_ctl(msg);
    }
#ifndef PS5
    if (FILE* f = fopen(OV_STAGE_FILE, "w")) {
        fprintf(f, "%d %.40s\n", (int)getpid(), stage);
        fclose(f);
    }
#endif
}

uint32_t now_ms() {
    timespec t{};
    clock_gettime(CLOCK_MONOTONIC, &t);
    const uint32_t ms = (uint32_t)(t.tv_sec * 1000 + t.tv_nsec / 1000000);
    return ms ? ms : 1;
}

uint64_t now_us() {
    timespec t{};
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000000 + (uint64_t)t.tv_nsec / 1000;
}

namespace {

[[noreturn]] void park(const char* why) {
    log_line("stopped: %s (at %s); nothing is drawn", why, g_stage);
    record_stage("parked");
    for (;;)
        usleep(1000000);
}

} // namespace
} // namespace anypad

extern "C" __attribute__((noreturn, visibility("default"))) void* elf_main(void*) {
    using namespace anypad;

    /* the port first: if another copy of the drawing has it, this one touches nothing */
    const int fd = socket(AF_INET, SOCK_DGRAM, 0);
    sockaddr_in mine = here(OV_DRAW_PORT), program = here(OV_CTL_PORT);
    if (fd < 0 || bind(fd, reinterpret_cast<sockaddr*>(&mine), sizeof mine) < 0) {
        if (fd >= 0)
            close(fd);
        for (;;)
            usleep(1000000);
    }
    timeval wait{};
    wait.tv_usec = 33000;
    if (setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &wait, sizeof wait) < 0) {
        close(fd);
        park("receive timeout");
    }
    g_draw_fd = fd;

    record_stage("entry");
    log_line("AnyPad overlay " OV_VERSION " in the interface, pid %d", (int)getpid());
    record_stage("pictures_check");
    if (!desenho::write_pictures())
        park("pictures");
    record_stage("pictures_ready");

    bool ready = false;
    for (int i = 0; i < 60 && !(ready = pui::attach()); ++i)
        usleep(1000000);
    if (!ready)
        park("interface toolkit");

    record_stage("hook_start");
    if (!gancho::install())
        park("the interface did not take the drawing in its own update");
    record_stage("ready");
    log_line("drawing on the interface's own update");

    ReadyMsg ready_msg{};
    ready_msg.magic = OV_READY_MAGIC;
    ready_msg.pid = getpid();
    send_ctl(ready_msg);
    {
        StatMsg s0{};
        s0.magic = OV_STAT_MAGIC;
        s0.pid = getpid();
        s0.direct = 1;
        desenho::status(s0);
        sendto(fd, &s0, sizeof s0, 0, reinterpret_cast<sockaddr*>(&program), sizeof program);
    }
#ifndef PS5
    if (FILE* f = fopen(OV_MARKER_FILE, "w")) {
        fprintf(f, "%d\n", (int)getpid());
        fclose(f);
    }
#endif

    /* daqui em diante esta thread só ouve e conta. Desenhar é com a da interface */
    uint32_t told = 0;
    int ready_repeats = 3;
    for (;;) {
        unsigned char m[128];
        const long n = recv(fd, m, sizeof m, 0);
        if (n > 0)
            desenho::heard(m, n);
        const uint32_t now = now_ms();
        if (now - told >= 1000) {
            told = now;
            if (ready_repeats > 0) {
                --ready_repeats;
                send_ctl(ready_msg);
            }
            StatMsg s{};
            s.magic = OV_STAT_MAGIC;
            s.pid = getpid();
            s.direct = 1;
            desenho::status(s);
            sendto(fd, &s, sizeof s, 0, reinterpret_cast<sockaddr*>(&program), sizeof program);
            HealthMsg h{};
            h.magic = OV_HEALTH_MAGIC;
            h.pid = getpid();
            desenho::health(h);
            send_ctl(h);
        }
    }
}
