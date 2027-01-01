/*
 * Common FPS for PS5
 * Copyright (C) 2026 porhe911
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include <cstdint>
#include <sys/types.h>

namespace common_fps::ps5 {

/*
 * Call a function while the target is already ptrace-attached. The remote
 * bootstrap must execute INT3 before returning. When stack_top is non-zero,
 * the call executes on that dedicated aligned scratch stack so the stopped
 * thread's stack and x86-64 red zone are never modified. Original GPR and FP
 * register sets are restored before this function returns.
 */
[[nodiscard]] long call_until_breakpoint_on_target_stack(
    pid_t pid,
    std::uintptr_t address,
    std::uint64_t arg0 = 0,
    std::uint64_t arg1 = 0,
    std::uint64_t arg2 = 0,
    std::uint64_t arg3 = 0,
    std::uint64_t arg4 = 0,
    std::uint64_t arg5 = 0,
    std::uintptr_t stack_top = 0,
    bool* fpregs_saved = nullptr,
    bool* trap_hit = nullptr,
    int* stop_signal = nullptr,
    bool* timed_out = nullptr) noexcept;    /* a chamada não voltou no prazo */

} // namespace common_fps::ps5
