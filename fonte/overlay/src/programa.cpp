/*
 * AnyPad overlay: the program. It reads the settings AnyPad saves, puts the drawing part (arte +
 * desenho) inside the PS5's interface once, only with no game open, and tells it what to show. De
 * fora da interface, é também a caixa-preta: conta no registro a memória dela e quem parou.
 *
 * Waiting for the interface and for a game, the entry and the hook requests follow
 * commonfps_ps5_main.cpp and shellui_injector.cpp of ps5-dualsense-overlay:
 * Copyright (C) 2026 porhe911 (Common FPS for PS5)
 * Modifications Copyright (C) 2026 erickdavestech (ps5-dualsense-overlay)
 * Modifications Copyright (C) 2026 AnyPad PS5
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "caixa.h"
#include "formato.h"
#include "regras.h"

#include "calma.h"
#include "hook_controller.hpp"
#include "injector.hpp"

#include <arpa/inet.h>
#include <dirent.h>
#include <elf.h>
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
    char tmp[160];
    const size_t len = strlen(text);
    if (snprintf(tmp, sizeof tmp, "%s.tmp", path) < (int)sizeof tmp) {
        const int tfd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC, 0666);
        if (tfd >= 0) {
            const bool ok = write(tfd, text, len) == (ssize_t)len;
            fsync(tfd);
            const bool closed = close(tfd) == 0;
            if (ok && closed && rename(tmp, path) == 0)
                return true;
            unlink(tmp);
        }
    }
    const int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0666);
    if (fd < 0)
        return false;
    const bool ok = write(fd, text, len) == (ssize_t)len;
    fsync(fd);
    close(fd);
    return ok;
}

/* ---- who is running */

struct Running {
    pid_t interface = -1, game = -1;
    char title[14]{};
    Proc ui, played;                   /* o que o sistema conta de cada um */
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
                r.ui = proc_from(list + at, pid);
            } else if (pid > 0 && !memcmp(name, "eboot.bin", 10)) {
                app_info_t info{};
                if (sceKernelGetAppInfo(pid, &info) == 0 && info.title_id[0] &&
                    strncmp(info.title_id, "NPXS", 4)) {
                    r.game = pid;
                    r.played = proc_from(list + at, pid);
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

char g_last_stage[48] = "";
int g_ready_pid = -1;

int marker_pid() {
    if (g_ready_pid > 0)
        return g_ready_pid;
    char t[32];
    return read_text(OV_MARKER_FILE, t, sizeof t) ? atoi(t) : -1;
}

const char* stage() {
    if (g_last_stage[0])
        return g_last_stage;
    static char t[64];
    if (!read_text(OV_STAGE_FILE, t, sizeof t))
        return "none";
    t[strcspn(t, "\r\n")] = 0;
    return t;
}

enum class Entry { Online, TryLater, Failed, InterfaceRestarted, TooLong, Busy };

/* a thread principal da interface só está esperando o próximo quadro, e nenhum jogo abriu? */
int good_moment(pid_t ui) {
    const Running r = look();
    return r.interface == ui && r.game <= 0 && calm(r.ui);
}

#ifdef PS5
/* Remove leftover PNGs and stale hook files from /system_tmp created by older builds
   so a previously exhausted tmpfs immediately recovers free space. */
void cleanup_stale_system_tmp() {
    DIR* dir = opendir("/system_tmp");
    if (!dir)
        return;
    int removed = 0;
    while (dirent* ent = readdir(dir)) {
        const char* nm = ent->d_name;
        const size_t len = strlen(nm);
        const bool is_png = strncmp(nm, "anypad_", 7) == 0 && len > 11 && strcmp(nm + len - 4, ".png") == 0;
        const bool is_ipc = strncmp(nm, "anypad_overlay_req", 18) == 0 ||
                            strncmp(nm, "anypad_overlay_ack", 18) == 0;
        if (!is_png && !is_ipc)
            continue;
        char path[280];
        if (snprintf(path, sizeof path, "/system_tmp/%s", nm) < (int)sizeof path && unlink(path) == 0)
            ++removed;
    }
    closedir(dir);
    if (removed > 0)
        say("cleaned %d stale file(s) from /system_tmp", removed);
}

bool write_all(int fd, const unsigned char* data, size_t size) {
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

bool valid_art_name(const char* name) {
    if (!name || !*name)
        return false;
    size_t len = 0;
    for (const char* p = name; *p; ++p, ++len) {
        if (len >= 40)
            return false;
        const char c = *p;
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
              (c >= '0' && c <= '9') || c == '_'))
            return false;
    }
    return true;
}

/* Extract PNG assets from k_drawing_elf outside SceShellUI so the UI process
   never performs 716 KiB of fopen("wb")/fwrite() inside its own thread. */
bool stage_pictures() {
    if (k_drawing_elf_size < sizeof(Elf64_Ehdr)) {
        say("pictures: drawing ELF too small");
        return false;
    }
    const auto* elf = k_drawing_elf;
    const size_t total = k_drawing_elf_size;
    Elf64_Ehdr eh{};
    memcpy(&eh, elf, sizeof eh);
    if (memcmp(eh.e_ident, "\x7f" "ELF", 4) != 0 ||
        eh.e_ident[EI_CLASS] != ELFCLASS64 ||
        eh.e_ident[EI_DATA] != ELFDATA2LSB ||
        eh.e_phentsize != sizeof(Elf64_Phdr) ||
        eh.e_shentsize != sizeof(Elf64_Shdr) ||
        eh.e_phoff + static_cast<size_t>(eh.e_phnum) * sizeof(Elf64_Phdr) > total ||
        eh.e_shoff + static_cast<size_t>(eh.e_shnum) * sizeof(Elf64_Shdr) > total) {
        say("pictures: invalid drawing ELF header");
        return false;
    }

    auto va_to_off = [&](uint64_t va, size_t need, size_t& out) -> bool {
        for (uint16_t i = 0; i < eh.e_phnum; ++i) {
            Elf64_Phdr ph{};
            memcpy(&ph, elf + eh.e_phoff + static_cast<size_t>(i) * sizeof ph, sizeof ph);
            if (ph.p_type != PT_LOAD || va < ph.p_vaddr)
                continue;
            const uint64_t rel = va - ph.p_vaddr;
            if (rel <= ph.p_filesz && need <= ph.p_filesz - rel &&
                ph.p_offset <= total && rel <= total - ph.p_offset &&
                need <= total - (ph.p_offset + rel)) {
                out = static_cast<size_t>(ph.p_offset + rel);
                return true;
            }
        }
        return false;
    };

    const Elf64_Shdr* dynsym_s = nullptr;
    const Elf64_Shdr* dynstr_s = nullptr;
    const Elf64_Shdr* rela_s = nullptr;
    for (uint16_t i = 0; i < eh.e_shnum; ++i) {
        const auto* s = reinterpret_cast<const Elf64_Shdr*>(
            elf + eh.e_shoff + static_cast<size_t>(i) * sizeof(Elf64_Shdr));
        if (s->sh_offset > total || s->sh_size > total - s->sh_offset)
            continue;
        if (s->sh_type == SHT_DYNSYM)
            dynsym_s = s;
        else if (s->sh_type == SHT_RELA)
            rela_s = s;
    }
    if (!dynsym_s || !rela_s || dynsym_s->sh_link >= eh.e_shnum) {
        say("pictures: missing ELF symbol/reloc tables");
        return false;
    }
    dynstr_s = reinterpret_cast<const Elf64_Shdr*>(
        elf + eh.e_shoff + static_cast<size_t>(dynsym_s->sh_link) * sizeof(Elf64_Shdr));
    if (dynstr_s->sh_type != SHT_STRTAB || dynstr_s->sh_offset > total ||
        dynstr_s->sh_size > total - dynstr_s->sh_offset) {
        say("pictures: missing ELF dynstr");
        return false;
    }

    uint64_t export_va = 0;
    bool found = false;
    const size_t nsyms = dynsym_s->sh_size / sizeof(Elf64_Sym);
    for (size_t i = 0; i < nsyms; ++i) {
        Elf64_Sym sym{};
        memcpy(&sym, elf + dynsym_s->sh_offset + i * sizeof sym, sizeof sym);
        if (sym.st_name >= dynstr_s->sh_size)
            continue;
        const char* nm = reinterpret_cast<const char*>(elf + dynstr_s->sh_offset + sym.st_name);
        const size_t avail = dynstr_s->sh_size - sym.st_name;
        if (strnlen(nm, avail) == avail)
            continue;
        if (strcmp(nm, "anypad_arte_export") == 0 && sym.st_shndx != SHN_UNDEF) {
            export_va = sym.st_value;
            found = true;
            break;
        }
    }
    if (!found) {
        say("pictures: anypad_arte_export not found");
        return false;
    }

    auto rel_target = [&](uint64_t va, uint64_t& out) -> bool {
        const size_t nrel = rela_s->sh_size / sizeof(Elf64_Rela);
        for (size_t i = 0; i < nrel; ++i) {
            Elf64_Rela r{};
            memcpy(&r, elf + rela_s->sh_offset + i * sizeof r, sizeof r);
            if (r.r_offset == va && ELF64_R_TYPE(r.r_info) == R_X86_64_RELATIVE) {
                out = static_cast<uint64_t>(r.r_addend);
                return true;
            }
        }
        return false;
    };

    size_t export_off = 0;
    if (!va_to_off(export_va, 24, export_off)) {
        say("pictures: export header out of range");
        return false;
    }
    uint32_t magic = 0, count = 0, entry_size = 0;
    memcpy(&magic, elf + export_off + 0, 4);
    memcpy(&count, elf + export_off + 4, 4);
    memcpy(&entry_size, elf + export_off + 8, 4);
    uint64_t table_va = 0;
    if (magic != 0x31745241u || count == 0 || count > 128 ||
        entry_size < 36 || entry_size > 128 || !rel_target(export_va + 16, table_va)) {
        say("pictures: invalid export table (magic=%#x count=%u entry=%u)", magic, count, entry_size);
        return false;
    }

    struct DirPair {
        char host[128];
        const char* jailed;
    };
    DirPair cands[16];
    int ncands = 0;
    auto push_cand = [&](const char* host, const char* jailed) {
        if (ncands >= 16)
            return;
        snprintf(cands[ncands].host, sizeof cands[ncands].host, "%s", host);
        cands[ncands].jailed = jailed;
        ++ncands;
    };

    /* Locate SceShellUI's sandbox Temp/download on the host filesystem (never /system_tmp). */
    if (DIR* sb = opendir("/mnt/sandbox")) {
        char names[6][64];
        int nnames = 0;
        while (dirent* ent = readdir(sb)) {
            if (strncmp(ent->d_name, "NPXS40087_", 10) == 0 && nnames < 6) {
                snprintf(names[nnames++], sizeof names[0], "%s", ent->d_name);
            }
        }
        closedir(sb);
        for (int i = 0; i < nnames; ++i) {
            char p[128];
            snprintf(p, sizeof p, "/mnt/sandbox/%s/Temp", names[i]);
            push_cand(p, "/Temp");
        }
        for (int i = 0; i < nnames; ++i) {
            char p[128];
            snprintf(p, sizeof p, "/mnt/sandbox/%s/download", names[i]);
            push_cand(p, "/download");
        }
    }
    push_cand("/Temp", "/Temp");
    push_cand("/download", "/download");

    static const unsigned char kPngSig[8] = {0x89, 'P', 'N', 'G', 0x0d, 0x0a, 0x1a, 0x0a};
    for (int ci = 0; ci < ncands; ++ci) {
        const char* dir = cands[ci].host;
        const char* jailed = cands[ci].jailed;
        char created[128][48];
        int ncreated = 0;
        bool ok = true;
        size_t bytes = 0;
        const char* bad_name = "?";
        int bad_err = 0;
        for (uint32_t i = 0; ok && i < count; ++i) {
            const uint64_t entry_va = table_va + static_cast<uint64_t>(i) * entry_size;
            uint64_t name_va = 0, data_va = 0;
            size_t size_off = 0, name_off = 0, data_off = 0;
            uint32_t png_size = 0;
            if (!rel_target(entry_va + 0, name_va) ||
                !rel_target(entry_va + 24, data_va) ||
                !va_to_off(entry_va + 32, 4, size_off)) {
                ok = false;
                bad_err = -1;
                break;
            }
            memcpy(&png_size, elf + size_off, 4);
            if (png_size < sizeof kPngSig || png_size > 1024u * 1024u ||
                !va_to_off(name_va, 2, name_off) ||
                !va_to_off(data_va, png_size, data_off) ||
                memcmp(elf + data_off, kPngSig, sizeof kPngSig) != 0) {
                ok = false;
                bad_err = -2;
                break;
            }
            const char* name = reinterpret_cast<const char*>(elf + name_off);
            char name_buf[48];
            const size_t max_len = total - name_off < sizeof name_buf ? total - name_off : sizeof name_buf;
            const size_t nlen = strnlen(name, max_len);
            if (nlen == 0 || nlen == max_len || nlen >= sizeof name_buf) {
                ok = false;
                bad_err = -3;
                break;
            }
            memcpy(name_buf, name, nlen + 1);
            bad_name = name_buf;
            if (!valid_art_name(name_buf)) {
                ok = false;
                bad_err = -4;
                break;
            }
            char path[200];
            snprintf(path, sizeof path, "%s/anypad_%s.png", dir, name_buf);
            const int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
            if (fd < 0) {
                ok = false;
                bad_err = errno;
                break;
            }
            if (ncreated < 128)
                memcpy(created[ncreated++], name_buf, nlen + 1);
            const bool wrote = write_all(fd, elf + data_off, png_size);
            const int write_err = wrote ? 0 : errno;
            (void)fchmod(fd, 0644);
            const int close_rc = close(fd);
            if (!wrote || close_rc != 0) {
                ok = false;
                bad_err = wrote ? errno : write_err;
                break;
            }
            bytes += png_size;
        }
        if (ok) {
            char dir_text[96];
            snprintf(dir_text, sizeof dir_text, "%s\n", jailed);
            (void)write_text(OV_DIR_FILE, dir_text);
            say("pictures staged in %s (visible as %s, %u files, %zu bytes)", dir, jailed, count, bytes);
            return true;
        }
        for (int j = 0; j < ncreated; ++j) {
            char path[200];
            snprintf(path, sizeof path, "%s/anypad_%s.png", dir, created[j]);
            unlink(path);
        }
        if (bad_err != ENOENT)
            say("pictures: %s failed at %s (err %d)", dir, bad_name, bad_err);
    }
    return false;
}
#endif

sockaddr_in here(int port);

void log_hook_report(const ShellUiHookPatchReport& h) {
    say("hook: system %#x, %s, %s, %s, method %#llx, displaced %u, status %d read %d write %d expected %d "
        "verified %d restored %d detached %d auth %d",
        h.sdk_version, h.main_thread_guard ? "guard" : h.eta_chain ? "chain" : "native", h.backend,
        h.probe ? "look" : "change", (unsigned long long)h.method_address, h.displaced_size, (int)h.status,
        h.read_rc, h.write_rc, h.expected_matched, h.verified, h.restored, h.detached, h.auth_restored);
}

void handle_draw_ctl(const unsigned char* buf, ssize_t n, pid_t ui, int ctl_fd, Rules* rules, uint32_t now, bool* bye,
                     Box* box = nullptr) {
    if (n < 4)
        return;
    uint32_t word = 0;
    memcpy(&word, buf, 4);
    if (word == OV_STAT_MAGIC && n == (ssize_t)sizeof(StatMsg)) {
        StatMsg st{};
        memcpy(&st, buf, sizeof st);
        if (rules)
            rules->heard(st, now);
    } else if (word == OV_HEALTH_MAGIC && n == (ssize_t)sizeof(HealthMsg)) {
        HealthMsg hm{};
        memcpy(&hm, buf, sizeof hm);
        if (rules)
            rules->beat(hm, now);
        if (box && hm.pid == ui)
            box->beat(hm);
    } else if (word == OV_READY_MAGIC && n == (ssize_t)sizeof(ReadyMsg)) {
        ReadyMsg rm{};
        memcpy(&rm, buf, sizeof rm);
        if (rm.pid > 0)
            g_ready_pid = rm.pid;
    } else if (word == OV_STAGE_MAGIC && n == (ssize_t)sizeof(StageMsg)) {
        StageMsg sm{};
        memcpy(&sm, buf, sizeof sm);
        sm.stage[sizeof sm.stage - 1] = 0;
        snprintf(g_last_stage, sizeof g_last_stage, "%s", sm.stage);
    } else if (word == OV_LOG_MAGIC && n == (ssize_t)sizeof(LogMsg)) {
        LogMsg lm{};
        memcpy(&lm, buf, sizeof lm);
        lm.line[sizeof lm.line - 1] = 0;
        say("(interface) %s", lm.line);
    } else if (bye && word == OV_BYE_MAGIC && n == 4) {
        *bye = true;
    } else if (bye && word == OV_STAY_MAGIC && n == 4) {
        *bye = false;
    } else if (ui > 0 && n == (ssize_t)sizeof(ShellUiHookRequest)) {
        uint64_t magic = 0;
        memcpy(&magic, buf, sizeof magic);
        if (magic == kShellUiHookRequestMagic) {
            ShellUiHookRequest req{};
            memcpy(&req, buf, sizeof req);
            ShellUiHookPatchReport h{};
            ShellUiHookAck ack{};
            (void)apply_shellui_hook_request(ui, req, h, &ack);
            log_hook_report(h);
            const sockaddr_in drawing = here(OV_DRAW_PORT);
            sendto(ctl_fd, &ack, sizeof ack, 0, reinterpret_cast<const sockaddr*>(&drawing), sizeof drawing);
        }
    }
}

/* espera a hora boa. Uma linha por tentativa encheria o registro: as primeiras, e depois uma em trinta */
bool quiet(pid_t ui) {
    static int busy;
    if (wait_calm(good_moment, ui)) {
        busy = 0;
        return true;
    }
    const Running r = look();
    if (busy < 3 || busy % 30 == 0)
        say("the interface is busy (state %d, waits in '%s', %d signals held%s): trying again in a while (%d)",
            r.ui.state, r.ui.wait, r.ui.blocked, r.game > 0 ? ", a game just opened" : "", busy + 1);
    ++busy;
    return false;
}

Entry enter(pid_t ui, int ctl_fd) {
    if (!quiet(ui))                    /* antes de tudo: as figuras não são gravadas à toa */
        return Entry::Busy;
    clear_shellui_hook_protocol_files();
    unlink(OV_MARKER_FILE);
    unlink(OV_STAGE_FILE);
    unlink(OV_DIR_FILE);
    g_last_stage[0] = 0;
    g_ready_pid = -1;
#ifdef PS5
    if (!stage_pictures()) {
        say("pictures: host sandbox staging unavailable; drawing part will try /Temp and /download");
    }
#endif
    if (!quiet(ui))
        return Entry::Busy;
    set_calm_probe(good_moment);
    {
        const Running r = look();
        say("entering the interface, pid %d, %zu bytes; %d MB in use, main thread waits in '%s'", (int)ui,
            k_drawing_elf_size, r.ui.megabytes(), r.ui.wait);
    }
    const uint32_t start = now_ms();
    const StableInjectionResult r = inject_shellui_stable(ui, k_drawing_elf, k_drawing_elf_size);
    say("entry: auth %d/%d attach %d load %d args %d stack %d fp %d call %d trap %d sig %d thread %d detach %d "
        "trace %d/%d imports %u/%u %s, %u ms",
        r.auth_changed, r.auth_restored, r.attached, r.elf_loaded, r.payload_args_ready, r.target_stack_preserved,
        r.fpregs_saved, r.bootstrap_started, r.trap_hit, r.stop_signal, r.pthread_create_rc, r.detached,
        r.trace_continue_seen, r.trace_stop_seen, r.imports_resolved, r.imports_unresolved,
        r.first_unresolved && *r.first_unresolved ? r.first_unresolved : "-", now_ms() - start);
    if (r.interface_busy) {
        say("the interface did not stay still for the entry: nothing was left in it, trying again in a while");
        return Entry::Busy;
    }
    if (r.call_timed_out)
        say("the call inside the interface did not come back in time: its thread was given back");
    if (!r.pthread_create_ok || !r.auth_restored)
        return r.elf_loaded ? Entry::Failed : Entry::TryLater;

    /* the drawing part asks for the hook over loopback UDP (with file fallback); it may take a minute */
    for (int i = 0; i < 3500; ++i) {
        unsigned char pkt[320];
        for (ssize_t n; (n = recv(ctl_fd, pkt, sizeof pkt, 0)) > 0;)
            handle_draw_ctl(pkt, n, ui, ctl_fd, nullptr, now_ms(), nullptr);
        if (!strcmp(stage(), "parked")) {
            say("the drawing part gave up by itself");
            return Entry::Failed;
        }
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
            log_hook_report(h);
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
#ifdef PS5
    cleanup_stale_system_tmp();
#endif
    Rules rules;
    Box box;
    Rules::Halt was = Rules::kMoving;
    uint32_t halted_at = 0;
    rules.start(now_ms());
    char text[256];
    struct stat seen{};                /* before reading: what is saved meanwhile is read again */
    stat(OV_CFG_FILE, &seen);
    const bool have_file = read_text(OV_CFG_FILE, text, sizeof text);
    rules.settings(have_file ? text : nullptr, now_ms());
    say("version " OV_VERSION ", pid %d: %s, position %d, size %d, opacity %d%%", (int)getpid(),
        rules.cfg.on ? "on" : "off", rules.cfg.pos, rules.cfg.size, rules.cfg.opacity);
    if (access(OV_TRY_FILE, F_OK) == 0) {
        unlink(OV_TRY_FILE);
        say("the last entry did not end well: the overlay stays off until it is turned on again");
        rules.crashed_last_time();
    }
    char told[96] = "";
    Every look_at(500), send_cfg(500), read_cfg(200), fetch_log(5000), tell_memory(15000);
    bool trying = false, bye = false;
    for (;;) {
        uint32_t now = now_ms();

        unsigned char pkt[320];
        for (ssize_t n; (n = recv(fd, pkt, sizeof pkt, 0)) > 0;)
            handle_draw_ctl(pkt, n, rules.interface, fd, &rules, now, &bye, &box);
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
                if (rules.settings(text, now)) {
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

            /* a caixa-preta: memória, processador, e quem parou */
            const bool stopped = box.stopped();
            box.look(r.ui, r.played, rules.alive(now), now);
            for (char line[400]; box.next(line, sizeof line);)
                say("%s", line);
            if (box.stopped() != stopped) {
                rules.hold(box.stopped());
                send_cfg.soon();
            }
            if (tell_memory.due(now) && rules.alive(now))
                rules.memory(box.interface_mb(), box.grew());
            const Rules::Halt halt = rules.halted(now);
            if (halt != was) {
                static const char* const kStep[OV_STEPS] = {"outside it", "looking for the game's screen",
                    "reading the controller", "putting the pictures", "moving the pictures"};
                const uint8_t at = rules.last_beat().step;
                if (halt == Rules::kMoving)
                    say("the interface is drawing again, after %u s", (now - halted_at) / 1000);
                else
                    say("the interface stopped drawing 3 s ago, %s (%s); its main thread waits in '%s', %d MB in use",
                        halt == Rules::kInside ? "INSIDE our drawing" : "outside our drawing",
                        kStep[at < OV_STEPS ? at : 0], r.ui.wait, r.ui.megabytes());
                if (was == Rules::kMoving)
                    halted_at = now;
                was = halt;
                if (halt == Rules::kInside)
                    rules.froze();
            }
            if (rules.old_drawing(now))
                say("the drawing in the interface is from an older version: restart the PS5 to use this one");
        }

        if (rules.should_enter(now)) {
            const pid_t ui = rules.interface;
            write_text(OV_TRY_FILE, "1\n");
            trying = true;
            write_text(OV_STATUS_FILE, rules.status(told, sizeof told, (int)getpid(), now));
            const Entry e = enter(ui, fd);
            bring_drawing_log();
            now = now_ms();
            rules.entered(e == Entry::Online ? Rules::kIn : e == Entry::TryLater ? Rules::kLater
                : e == Entry::Busy ? Rules::kBusy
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
            const CfgMsg c = rules.to_draw();
            sendto(fd, &c, sizeof c, 0, reinterpret_cast<const sockaddr*>(&drawing), sizeof drawing);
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
