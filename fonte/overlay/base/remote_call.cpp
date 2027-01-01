/*
 * Common FPS for PS5
 * Copyright (C) 2026 porhe911
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "remote_call.hpp"

#include <csignal>
#include <cstring>
#include <machine/reg.h>
#include <sys/ptrace.h>
#include <sys/wait.h>
#include <unistd.h>

extern "C" {
#include "pt.h"
}

namespace common_fps::ps5 {
namespace {

/* AnyPad: a chamada leva poucos milissegundos. Passando disto, ela não volta mais. */
constexpr int kCallMs = 4000;

/* espera a interface parar, com prazo: 1 parou, 0 o prazo acabou, -1 ela se foi */
int wait_stop(pid_t pid, int* status, int& left_ms) {
    for (;;) {
        const pid_t r = waitpid(pid, status, WNOHANG);
        if (r != 0)
            return r < 0 ? -1 : 1;
        if (left_ms <= 0)
            return 0;
        usleep(1000);
        --left_ms;
    }
}

} // namespace

long call_until_breakpoint_on_target_stack(
    pid_t pid,
    std::uintptr_t address,
    std::uint64_t arg0,
    std::uint64_t arg1,
    std::uint64_t arg2,
    std::uint64_t arg3,
    std::uint64_t arg4,
    std::uint64_t arg5,
    std::uintptr_t stack_top,
    bool* fpregs_saved,
    bool* trap_hit,
    int* stop_signal,
    bool* timed_out) noexcept {

    if (timed_out)
        *timed_out = false;

    if (fpregs_saved)
        *fpregs_saved = false;
    if (trap_hit)
        *trap_hit = false;
    if (stop_signal)
        *stop_signal = 0;

    if (pid <= 0 || address == 0)
        return -1;

    const lwpid_t tid = pt_get_lwp(pid);
    reg original{};
    reg remote{};
    fpreg original_fp{};

    if (pt_getregs(tid, &original) != 0)
        return -1;

    const bool have_fp = pt_getfpregs(tid, &original_fp) == 0;
    if (fpregs_saved)
        *fpregs_saved = have_fp;

    std::memcpy(&remote, &original, sizeof(remote));
    remote.r_rip = address;
    /*
     * Use the dedicated scratch stack when provided (or skip the x86-64
     * 128-byte red zone as fallback), keeping rsp % 16 == 8 at entry to match
     * the System V AMD64 ABI after a call instruction.
     */
    const std::uintptr_t target_top = stack_top != 0
        ? stack_top
        : static_cast<std::uintptr_t>(original.r_rsp - 128ULL);
    remote.r_rsp = ((target_top - 16ULL) & ~0xFULL) - 8ULL;
    remote.r_rbp = remote.r_rsp;
    remote.r_rdi = arg0;
    remote.r_rsi = arg1;
    remote.r_rdx = arg2;
    remote.r_rcx = arg3;
    remote.r_r8 = arg4;
    remote.r_r9 = arg5;

    if (pt_setregs(tid, &remote) != 0)
        return -1;

    if (pt_continue(pid, 0) != 0) {
        (void)pt_setregs(tid, &original);
        if (have_fp)
            (void)pt_setfpregs(tid, &original_fp);
        return -1;
    }

    reg stopped{};
    bool got_trap = false;
    int last_sig = 0;
    int left_ms = kCallMs;
    for (int seen = 0;; ++seen) {
        int status = 0;
        const int waited = wait_stop(pid, &status, left_ms);
        if (waited == 0 || seen > 4096) {
            /*
             * AnyPad: a thread emprestada ficou presa, talvez numa trava que ela mesma segurava.
             * Para a interface, devolve os registradores dela (logo abaixo) e solta. Sem o prazo,
             * este programa ficava aqui para sempre e a interface do PS5 com ele.
             */
            if (timed_out)
                *timed_out = true;
            last_sig = 0;
            int stop_ms = 1000;
            if (kill(pid, SIGSTOP) == 0)
                (void)wait_stop(pid, &status, stop_ms);
            break;
        }
        if (waited < 0 || !WIFSTOPPED(status)) {
            last_sig = 0;
            break;
        }
        const int sig = WSTOPSIG(status);
        last_sig = sig;
        struct ptrace_lwpinfo info{};
        const bool have_info = pt_lwpinfo(pid, &info, sizeof(info)) == 0;
        const bool same_lwp = !have_info || info.pl_lwpid == tid;

        if (same_lwp && sig == SIGTRAP) {
            got_trap = pt_getregs(tid, &stopped) == 0;
            break;
        }
        if (same_lwp && (sig == SIGSEGV || sig == SIGBUS || sig == SIGILL ||
                         sig == SIGFPE || sig == SIGABRT)) {
            break;
        }
        /* Another thread stopped or non-fatal async signal arrived: pass it
           through cleanly without corrupting the wrong LWP's registers. */
        const int deliver = (sig == SIGSTOP || sig == SIGTRAP) ? 0 : sig;
        if (pt_continue(pid, deliver) != 0)
            break;
    }

    if (stop_signal)
        *stop_signal = last_sig;
    if (trap_hit)
        *trap_hit = got_trap;

    const int restore_gpr = pt_setregs(tid, &original);
    const int restore_fp = have_fp ? pt_setfpregs(tid, &original_fp) : 0;
    if (!got_trap || restore_gpr != 0 || restore_fp != 0)
        return -1;

    return static_cast<long>(stopped.r_rax);
}

} // namespace common_fps::ps5
