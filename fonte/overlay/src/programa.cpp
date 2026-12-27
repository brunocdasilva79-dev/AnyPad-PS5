/*
 * AnyPad overlay: the program. It reads the settings AnyPad saves, waits for a game, puts the
 * drawing part (arte + desenho) inside the PS5's interface once, and tells it what to show.
 *
 * Waiting for the interface and for a game, the entry and the hook requests follow
 * commonfps_ps5_main.cpp and shellui_injector.cpp of ps5-dualsense-overlay:
 * Copyright (C) 2026 porhe911 (Common FPS for PS5)
 * Modifications Copyright (C) 2026 erickdavestech (ps5-dualsense-overlay)
 * Modifications Copyright (C) 2026 AnyPad PS5
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "formato.h"
#include "regras.h"

#include "hook_controller.hpp"
#include "injector.hpp"

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>

extern "C" {
extern const unsigned char k_drawing_elf[];
extern const size_t k_drawing_elf_size;

struct app_info_t {
    uint32_t app_id;
    uint64_t unknown1;
    char title_id[14];
    char unknown2[0x3c];
};
int sceKernelGetAppInfo(pid_t pid, app_info_t* info);
}

namespace {

using namespace common_fps;
using namespace common_fps::ps5;

uint32_t now_ms() {
    timespec t{};
    clock_gettime(CLOCK_MONOTONIC, &t);
    const uint32_t ms = (uint32_t)(t.tv_sec * 1000 + t.tv_nsec / 1000000);
    return ms ? ms : 1;
}

/* something done every so often, and at once when asked; right also when the clock of a console
   that has been on for 49 days starts over */
class Every {
public:
    explicit Every(uint32_t ms) : ms_(ms) {}
    bool due(uint32_t now) {
        if (!soon_ && now - last_ < ms_)
            return false;
        soon_ = false;
        last_ = now;
        return true;
    }
    void soon() { soon_ = true; }

private:
    uint32_t ms_, last_ = 0;
    bool soon_ = true;
};

/* ---- the log: AnyPad's own, so that one file tells everything */

void log_raw(const char* text) {
    const int fd = open(OV_LOG_FILE, O_WRONLY | O_CREAT | O_APPEND, 0666);
    if (fd < 0)
        return;
    (void)!write(fd, text, strlen(text));
    close(fd);
}

__attribute__((format(printf, 1, 2))) void say(const char* fmt, ...) {
    char line[512];
    const int n = snprintf(line, sizeof line, "[%8u] overlay: ", now_ms());
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(line + n, sizeof line - (size_t)n - 1, fmt, ap);
    va_end(ap);
    strcat(line, "\n");
    log_raw(line);
}

/* what the drawing part wrote since the last time (it cannot reach /data) */
void bring_drawing_log() {
    static long at;
    FILE* f = fopen(OV_DRAW_LOG, "r");
    if (!f)
        return;
    fseek(f, 0, SEEK_END);
    if (ftell(f) < at)
        at = 0;
    fseek(f, at, SEEK_SET);
    char line[300];
    for (int n = 0; n < 60 && fgets(line, sizeof line, f); ++n) {
        line[strcspn(line, "\r\n")] = 0;
        say("(interface) %s", line);
    }
    at = ftell(f);
    fclose(f);
}

/* ---- settings, as AnyPad saves them */

bool read_text(const char* path, char* out, size_t size) {
    FILE* f = fopen(path, "r");
    if (!f)
        return false;
    const size_t n = fread(out, 1, size - 1, f);
    fclose(f);
    out[n] = 0;
    return true;
}

bool write_text(const char* path, const char* text) {
    const int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0666);
    if (fd < 0)
        return false;
    const bool ok = write(fd, text, strlen(text)) == (ssize_t)strlen(text);
    fsync(fd);
    close(fd);
    return ok;
}

/* ---- who is running */

struct Running {
    pid_t interface = -1, game = -1;
    char title[14]{};
};

Running look() {
    Running r;
    int mib[4] = {1, 14, 8, 0};       /* kern.proc.proc */
    size_t size = 0;
    if (syscall(202, mib, 4, nullptr, &size, nullptr, 0) || !size)
        return r;
    const size_t room = size + size / 4 + 4096;
    auto* list = static_cast<uint8_t*>(malloc(room));
    if (!list)
        return r;
    size = room;
    if (syscall(202, mib, 4, list, &size, nullptr, 0) || size > room) {
        free(list);
        return r;
    }
    for (size_t at = 0; at + sizeof(int) <= size;) {
        int len = 0;
        memcpy(&len, list + at, sizeof len);
        if (len <= 0 || (size_t)len > size - at)
            break;
        if (len > 447 + 12) {          /* the PS5's record: pid at 72, thread name at 447 */
            pid_t pid = -1;
            memcpy(&pid, list + at + 72, sizeof pid);
            const char* name = reinterpret_cast<const char*>(list + at + 447);
            if (pid > 0 && !memcmp(name, "SceShellUI", 11)) {
                r.interface = pid;
            } else if (pid > 0 && !memcmp(name, "eboot.bin", 10)) {
                app_info_t info{};
                if (sceKernelGetAppInfo(pid, &info) == 0 && info.title_id[0] &&
                    strncmp(info.title_id, "NPXS", 4)) {
                    r.game = pid;
                    snprintf(r.title, sizeof r.title, "%.13s", info.title_id);
                }
            }
        }
        at += (size_t)len;
    }
    free(list);
    return r;
}

/* ---- entering the interface */

int marker_pid() {
    char t[32];
    return read_text(OV_MARKER_FILE, t, sizeof t) ? atoi(t) : -1;
}

const char* stage() {
    static char t[64];
    if (!read_text(OV_STAGE_FILE, t, sizeof t))
        return "none";
    t[strcspn(t, "\r\n")] = 0;
    return t;
}

enum class Entry { Online, TryLater, Failed, InterfaceRestarted, TooLong };

Entry enter(pid_t ui) {
    clear_shellui_hook_protocol_files();
    unlink(OV_MARKER_FILE);
    unlink(OV_STAGE_FILE);
    say("entering the interface, pid %d, %zu bytes", (int)ui, k_drawing_elf_size);
    const uint32_t start = now_ms();
    const StableInjectionResult r = inject_shellui_stable(ui, k_drawing_elf, k_drawing_elf_size);
    say("entry: auth %d/%d attach %d load %d args %d stack %d call %d thread %d detach %d trace %d/%d "
        "imports %u/%u %s, %u ms",
        r.auth_changed, r.auth_restored, r.attached, r.elf_loaded, r.payload_args_ready, r.target_stack_preserved,
        r.bootstrap_started, r.pthread_create_rc, r.detached, r.trace_continue_seen, r.trace_stop_seen,
        r.imports_resolved, r.imports_unresolved, r.first_unresolved && *r.first_unresolved ? r.first_unresolved : "-",
        now_ms() - start);
    if (!r.pthread_create_ok || !r.auth_restored)
        return r.elf_loaded ? Entry::Failed : Entry::TryLater;

    /* the drawing part asks for the hook through files; it may take a minute to get there */
    for (int i = 0; i < 3500; ++i) {
        if (marker_pid() == ui) {
            say("the drawing is in place, %u ms", now_ms() - start);
            return Entry::Online;
        }
        if (i && i % 50 == 0) {
            const pid_t now = look().interface;
            if (now > 0 && now != ui) {
                say("the interface restarted during the entry (pid %d, last step %s)", (int)now, stage());
                return Entry::InterfaceRestarted;
            }
        }
        ShellUiHookPatchReport h{};
        if (poll_and_apply_shellui_hook(ui, h) != ShellUiHookPollResult::NoRequest)
            say("hook: system %#x, %s, %s, %s, method %#llx, displaced %u, status %d read %d write %d expected %d "
                "verified %d restored %d detached %d auth %d",
                h.sdk_version, h.main_thread_guard ? "guard" : h.eta_chain ? "chain" : "native", h.backend,
                h.probe ? "look" : "change", (unsigned long long)h.method_address, h.displaced_size, (int)h.status,
                h.read_rc, h.write_rc, h.expected_matched, h.verified, h.restored, h.detached, h.auth_restored);
        usleep(20000);
    }
    say("the drawing part never got ready (last step %s)", stage());
    return Entry::TooLong;
}

sockaddr_in here(int port) {
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_port = htons((uint16_t)port);
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    return a;
}

} // namespace

int main() {
    signal(SIGPIPE, SIG_IGN);
    /* the loader's connection is our output: let it go, or whoever sent us keeps waiting */
    const int null = open("/dev/null", O_RDWR);
    if (null >= 0)
        for (int i = 0; i < 3; ++i)
            dup2(null, i);
    syscall(SYS_thr_set_name, -1, "AnyPad-Overlay.elf");

    const int fd = socket(AF_INET, SOCK_DGRAM, 0);
    sockaddr_in mine = here(OV_CTL_PORT), drawing = here(OV_DRAW_PORT);
    if (fd < 0 || bind(fd, reinterpret_cast<sockaddr*>(&mine), sizeof mine) < 0)
        return 0;                      /* one is running already */
    fcntl(fd, F_SETFL, O_NONBLOCK);

    mkdir(OV_DATA_DIR, 0777);
    Rules rules;
    rules.start(now_ms());
    char text[256];
    struct stat seen{};                /* before reading: what is saved meanwhile is read again */
    stat(OV_CFG_FILE, &seen);
    const bool have_file = read_text(OV_CFG_FILE, text, sizeof text);
    rules.settings(have_file ? text : nullptr);
    say("version " OV_VERSION ", pid %d: %s, position %d, size %d, opacity %d%%", (int)getpid(),
        rules.cfg.on ? "on" : "off", rules.cfg.pos, rules.cfg.size, rules.cfg.opacity);
    if (access(OV_TRY_FILE, F_OK) == 0) {
        unlink(OV_TRY_FILE);
        say("the last entry did not end well: the overlay stays off until it is turned on again");
        rules.crashed_last_time();
    }
    char told[96] = "";
    Every look_at(500), send_cfg(500), read_cfg(200), fetch_log(5000);
    bool trying = false, bye = false;
    for (;;) {
        uint32_t now = now_ms();

        union {
            StatMsg stat;
            uint32_t word;
            char room[64];
        } m;
        for (ssize_t n; (n = recv(fd, &m, sizeof m, 0)) > 0;) {
            if (n == (ssize_t)sizeof m.stat && m.word == OV_STAT_MAGIC)
                rules.heard(m.stat, now);
            else if (n == (ssize_t)sizeof m.word && m.word == OV_BYE_MAGIC)
                bye = true;
            else if (n == (ssize_t)sizeof m.word && m.word == OV_STAY_MAGIC)
                bye = false;
        }
        if (bye && !trying) {          /* never while an entry is still being judged */
            CfgMsg c = rules.cfg;
            c.magic = OV_CFG_MAGIC;
            c.on = 0;
            sendto(fd, &c, sizeof c, 0, reinterpret_cast<sockaddr*>(&drawing), sizeof drawing);
            unlink(OV_STATUS_FILE);
            say("AnyPad closed: the overlay goes with it");
            return 0;
        }

        if (read_cfg.due(now)) {
            struct stat st{};
            if (stat(OV_CFG_FILE, &st) == 0 &&
                (st.st_mtim.tv_sec != seen.st_mtim.tv_sec || st.st_mtim.tv_nsec != seen.st_mtim.tv_nsec ||
                 st.st_size != seen.st_size || st.st_ino != seen.st_ino) &&
                read_text(OV_CFG_FILE, text, sizeof text)) {
                seen = st;
                if (rules.settings(text)) {
                    say("settings: %s, position %d, size %d, opacity %d%%", rules.cfg.on ? "on" : "off",
                        rules.cfg.pos, rules.cfg.size, rules.cfg.opacity);
                    send_cfg.soon();
                }
            }
        }

        if (look_at.due(now)) {
            const Running r = look();
            if (r.game > 0 && r.game != rules.game)
                say("game %s, pid %d", r.title, (int)r.game);
            if (rules.running(r.interface, r.game, now))
                say("the interface restarted right after the entry (last step %s): overlay off", stage());
        }

        if (rules.should_enter(now)) {
            const pid_t ui = rules.interface;
            write_text(OV_TRY_FILE, "1\n");
            trying = true;
            write_text(OV_STATUS_FILE, rules.status(told, sizeof told, (int)getpid(), now));
            const Entry e = enter(ui);
            bring_drawing_log();
            now = now_ms();
            rules.entered(e == Entry::Online ? Rules::kIn : e == Entry::TryLater ? Rules::kLater
                : e == Entry::InterfaceRestarted ? Rules::kRestarted : e == Entry::TooLong ? Rules::kTooLong
                : Rules::kNo, now);
            look_at.soon();
            send_cfg.soon();
        }
        if (trying && rules.settled(now)) {
            trying = false;
            unlink(OV_TRY_FILE);       /* it works, or it failed without taking anything down */
        }

        if (send_cfg.due(now)) {
            CfgMsg c = rules.cfg;
            c.magic = OV_CFG_MAGIC;
            sendto(fd, &c, sizeof c, 0, reinterpret_cast<sockaddr*>(&drawing), sizeof drawing);
        }

        char st[96];
        rules.status(st, sizeof st, (int)getpid(), now);
        if (strcmp(st, told)) {
            strcpy(told, st);
            write_text(OV_STATUS_FILE, st);
        }
        if (rules.switched_off_by_failure()) {
            write_text(OV_CFG_FILE, rules.text(text, sizeof text));
            stat(OV_CFG_FILE, &seen);
        }
        if (fetch_log.due(now))
            bring_drawing_log();
        usleep(rules.cfg.on ? 50000 : 150000);
    }
}
