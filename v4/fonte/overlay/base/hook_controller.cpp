/*
 * Common FPS for PS5
 * Copyright (C) 2026 porhe911
 * Modifications Copyright (C) 2026 khalifa007 (SimpleFPS)
 * Modifications Copyright (C) 2026 erickdavestech
 * Modifications Copyright (C) 2026 AnyPad PS5: standing_on_the_bytes()
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "hook_controller.hpp"

#include "firmware.hpp"

#include <array>
#include <csignal>
#include <cstdio>
#include <cstring>
#include <unistd.h>
#include <machine/reg.h>
#include <sys/mman.h>

extern "C" {
#include <ps5/kernel.h>
#include <ps5/mdbg.h>
#include "pt.h"
}

namespace common_fps::ps5 {
namespace {

constexpr std::uint64_t kPtraceAuthId = 0x4800000000010003ULL;
constexpr std::uint64_t kPs5CodePageSize = 0x4000ULL;

template <typename T>
bool read_exact_file(const char* path, T& value) noexcept {
    FILE* fp = std::fopen(path, "rb");
    if (!fp)
        return false;

    const std::size_t count = std::fread(&value, 1, sizeof(value), fp);
    const int trailing = std::fgetc(fp);
    std::fclose(fp);
    return count == sizeof(value) && trailing == EOF;
}

template <typename T>
bool write_exact_file_atomic(
    const char* temporary_path,
    const char* final_path,
    const T& value) noexcept {

    FILE* fp = std::fopen(temporary_path, "wb");
    if (!fp)
        return false;

    const bool complete =
        std::fwrite(&value, 1, sizeof(value), fp) == sizeof(value) &&
        std::fflush(fp) == 0;
    const bool closed = std::fclose(fp) == 0;
    if (!complete || !closed) {
        (void)unlink(temporary_path);
        return false;
    }

    if (std::rename(temporary_path, final_path) != 0) {
        (void)unlink(temporary_path);
        return false;
    }
    return true;
}

/*
 * AnyPad: a thread principal da interface parou no meio dos bytes que vão mudar? Trocados ali, ela
 * acordaria dentro de uma instrução pela metade. No primeiro byte não há problema: ela já entra no
 * salto novo.
 */
bool standing_on_the_bytes(
    pid_t pid,
    const ShellUiHookRequest& request) noexcept {

    struct reg now {};
    if (pt_getregs(pt_get_lwp(pid), &now) != 0)
        return false;
    const auto at = static_cast<std::uint64_t>(now.r_rip);
    return at > request.method_address &&
        at < request.method_address + request.displaced_size;
}

void fill_ack(
    const ShellUiHookRequest& request,
    const ShellUiHookPatchReport& report,
    ShellUiHookAck& ack) noexcept {

    ack = {};
    ack.pid = request.pid;
    ack.nonce = request.nonce;
    ack.status = static_cast<std::int32_t>(report.status);
    ack.read_rc = report.read_rc;
    ack.write_rc = report.write_rc;
    ack.verified = report.verified ? 1U : 0U;
    ack.restored = report.restored ? 1U : 0U;
    ack.detached = report.detached ? 1U : 0U;
    ack.auth_restored = report.auth_restored ? 1U : 0U;
    ack.phase = static_cast<std::uint8_t>(
        report.probe
            ? ShellUiHookAckPhase::Probe
            : (report.main_thread_guard
                ? ShellUiHookAckPhase::MainThreadGuard
                : ShellUiHookAckPhase::Patch));
    std::memcpy(
        ack.observed,
        report.observed.data(),
        report.observed.size());
    ack.checksum = shellui_hook_ack_checksum(ack);
}

void write_ack(
    const ShellUiHookRequest& request,
    const ShellUiHookPatchReport& report,
    ShellUiHookAck* out_ack) noexcept {

    ShellUiHookAck ack{};
    fill_ack(request, report, ack);
    if (out_ack)
        *out_ack = ack;
    if (!out_ack) {
        (void)write_exact_file_atomic(
            kShellUiHookAckTempPath,
            kShellUiHookAckPath,
            ack);
    }
}

} // namespace

void clear_shellui_hook_protocol_files() noexcept {
    (void)unlink(kShellUiHookRequestPath);
    (void)unlink(kShellUiHookRequestTempPath);
    (void)unlink(kShellUiHookAckPath);
    (void)unlink(kShellUiHookAckTempPath);
}

ShellUiHookPollResult poll_and_apply_shellui_hook(
    pid_t shellui_pid,
    ShellUiHookPatchReport& report) noexcept {

    report = {};
    ShellUiHookRequest request{};
    if (!read_exact_file(kShellUiHookRequestPath, request))
        return ShellUiHookPollResult::NoRequest;

    /* Consume one complete request; short files are retried on the next poll. */
    (void)unlink(kShellUiHookRequestPath);
    return apply_shellui_hook_request(shellui_pid, request, report, nullptr);
}

ShellUiHookPollResult apply_shellui_hook_request(
    pid_t shellui_pid,
    const ShellUiHookRequest& request,
    ShellUiHookPatchReport& report,
    ShellUiHookAck* out_ack) noexcept {

    report = {};
    report.sdk_version = stable_sampler::firmware_sdk_version();
    if (report.sdk_version == 0)
        report.sdk_version = kernel_get_fw_version();
    report.method_address = request.method_address;
    report.displaced_size = request.displaced_size;

    report.probe = shellui_hook_request_is_probe(request);
    report.main_thread_guard =
        shellui_hook_request_is_main_thread_guard(request);
    const bool valid = report.probe
        ? shellui_hook_probe_request_is_valid(request, shellui_pid)
        : (report.main_thread_guard
            ? shellui_main_thread_guard_request_is_valid(
                request, shellui_pid)
            : shellui_hook_request_is_valid(request, shellui_pid));
    if (!valid) {
        report.status = ShellUiHookStatus::InvalidRequest;
        write_ack(request, report, out_ack);
        return ShellUiHookPollResult::Failed;
    }

    report.eta_chain =
        !report.probe &&
        !report.main_thread_guard &&
        shellui_hook_is_eta_chain(request);
    const ShellUiHookBackend backend = report.probe
        ? shellui_hook_probe_backend(report.sdk_version)
        : (report.main_thread_guard
            ? shellui_main_thread_guard_backend(report.sdk_version)
            : shellui_hook_backend(report.sdk_version, report.eta_chain));
    if (backend == ShellUiHookBackend::Unsupported) {
        report.status = ShellUiHookStatus::UnsupportedFirmware;
        write_ack(request, report, out_ack);
        return ShellUiHookPollResult::Failed;
    }

    const std::uint32_t firmware_family =
        report.sdk_version & 0xffff0000U;
    const ShellUiHookBackend primary = backend;
    const ShellUiHookBackend secondary =
        primary == ShellUiHookBackend::Mdbg
            ? ShellUiHookBackend::PtraceIo
            : ShellUiHookBackend::Mdbg;
    const bool is_fw_900 = firmware_family == 0x09000000U;
    const bool skip_direct_write = false; /* Always try primary -> secondary before RWX */
    (void)is_fw_900;

    report.backend = primary == ShellUiHookBackend::Mdbg ? "mdbg" : "ptrace-io";

    const auto read_with = [&](ShellUiHookBackend which,
                               void* destination,
                               std::size_t size) {
        if (which == ShellUiHookBackend::Mdbg)
            return mdbg_copyout(shellui_pid,
                static_cast<intptr_t>(request.method_address), destination, size);
        return pt_copyout(shellui_pid,
            static_cast<intptr_t>(request.method_address), destination, size);
    };
    const auto write_with = [&](ShellUiHookBackend which,
                                const std::uint8_t* src,
                                intptr_t address,
                                std::size_t size) {
        if (which == ShellUiHookBackend::Mdbg)
            return mdbg_copyin(shellui_pid, src, address, size);
        return pt_copyin_code(shellui_pid, src, address, size);
    };
    const auto read_target = [&](void* destination,
                                 std::size_t size,
                                 bool track_backend) {
        const int rc = read_with(primary, destination, size);
        if (rc == 0)
            return 0;
        const int fallback_rc = read_with(secondary, destination, size);
        if (fallback_rc == 0) {
            if (track_backend) {
                report.backend = primary == ShellUiHookBackend::Mdbg
                    ? "mdbg->pt"
                    : "pt->mdbg";
            }
            return 0;
        }
        return rc;
    };
    const auto write_target = [&](const std::uint8_t* bytes) {
        /*
         * Try the firmware's preferred backend first (except FW 9.00 MDBG,
         * which rejects writes while the JIT page is RX). If direct writes fail,
         * fall back across MDBG / ptrace I/O and, while ShellUI is stopped,
         * temporarily enable RWX on the code page and restore its original
         * protection before verification. No game process memory is written.
         */
        const std::size_t offset =
            report.main_thread_guard ? 0U : (report.eta_chain ? 6U : 0U);
        const std::size_t size =
            report.main_thread_guard ? 1U :
            (report.eta_chain ? 8U :
             (request.displaced_size > 0 && request.displaced_size <= kShellUiHookPatchSize
                  ? static_cast<std::size_t>(request.displaced_size)
                  : kShellUiHookPatchSize));
        const intptr_t address =
            static_cast<intptr_t>(request.method_address + offset);
        const std::uint8_t* src = bytes + offset;

        int rc = -1;
        bool tried_primary = false;
        bool tried_secondary = false;

        if (!skip_direct_write) {
            tried_primary = true;
            rc = write_with(primary, src, address, size);
            if (rc == 0) {
                report.backend = primary == ShellUiHookBackend::Mdbg
                    ? "mdbg"
                    : "ptrace-io";
                return 0;
            }
            tried_secondary = true;
            const int alt_rc = write_with(secondary, src, address, size);
            if (alt_rc == 0) {
                report.backend = primary == ShellUiHookBackend::Mdbg
                    ? "mdbg-pt"
                    : "pt-mdbg";
                return 0;
            }
        }

        const std::uint64_t patch_addr = static_cast<std::uint64_t>(address);
        const std::uint64_t page_start =
            patch_addr & ~(kPs5CodePageSize - 1ULL);
        const std::uint64_t page_end =
            (patch_addr + size + (kPs5CodePageSize - 1ULL)) &
            ~(kPs5CodePageSize - 1ULL);
        const std::size_t prot_len =
            static_cast<std::size_t>(page_end - page_start);

        constexpr int kRwx = PROT_READ | PROT_WRITE | PROT_EXEC;
        const int orig_prot = kernel_get_vmem_protection(
            shellui_pid,
            static_cast<intptr_t>(page_start),
            prot_len);
        const bool need_prot_change =
            orig_prot < 0 || (orig_prot & kRwx) != kRwx;

        if (need_prot_change) {
            if (kernel_mprotect(
                    shellui_pid,
                    static_cast<intptr_t>(page_start),
                    prot_len,
                    kRwx) != 0) {
                if (!tried_secondary) {
                    const int alt_rc = write_with(secondary, src, address, size);
                    if (alt_rc == 0) {
                        report.backend = primary == ShellUiHookBackend::Mdbg
                            ? "mdbg-pt"
                            : "pt-mdbg";
                        return 0;
                    }
                }
                return -1000;
            }

            rc = write_with(primary, src, address, size);
            if (rc == 0) {
                report.backend = primary == ShellUiHookBackend::Mdbg
                    ? "mdbg-rwx"
                    : "ptrace-io-rwx";
            } else {
                rc = write_with(secondary, src, address, size);
                if (rc == 0) {
                    report.backend = primary == ShellUiHookBackend::Mdbg
                        ? "mdbg-pt-rwx"
                        : "pt-mdbg-rwx";
                }
            }

            const int restore_prot = orig_prot >= 0
                ? orig_prot
                : (PROT_READ | PROT_EXEC);
            if (kernel_mprotect(
                    shellui_pid,
                    static_cast<intptr_t>(page_start),
                    prot_len,
                    restore_prot) != 0) {
                return -1001;
            }
            return rc;
        }

        if (!tried_primary) {
            rc = write_with(primary, src, address, size);
            if (rc == 0) {
                report.backend = primary == ShellUiHookBackend::Mdbg
                    ? "mdbg"
                    : "ptrace-io";
                return 0;
            }
        }
        if (!tried_secondary) {
            rc = write_with(secondary, src, address, size);
            if (rc == 0) {
                report.backend = primary == ShellUiHookBackend::Mdbg
                    ? "mdbg-pt"
                    : "pt-mdbg";
                return 0;
            }
        }
        return rc;
    };

    const pid_t self = getpid();
    const std::uint64_t original_auth = kernel_get_ucred_authid(self);
    if (original_auth == 0 ||
        kernel_set_ucred_authid(self, kPtraceAuthId) != 0) {
        report.status = ShellUiHookStatus::AuthFailure;
        write_ack(request, report, out_ack);
        return ShellUiHookPollResult::Failed;
    }

    bool attached = false;
    bool patch_applied = false;
    std::array<std::uint8_t, kShellUiHookPatchSize> observed{};
    std::array<std::uint8_t, kShellUiHookPatchSize> verified{};

    bool standing = false;
    for (int tries = 0; tries < 20; ++tries) {
        if (pt_attach(shellui_pid) != 0)
            break;
        attached = true;
        standing = !report.probe &&
            standing_on_the_bytes(shellui_pid, request);
        if (!standing)
            break;
        (void)pt_detach(shellui_pid, 0);
        (void)kill(shellui_pid, SIGCONT);
        attached = false;
        usleep(3000);
    }

    if (!attached) {
        report.status = standing
            ? ShellUiHookStatus::WriteFailure
            : ShellUiHookStatus::AttachFailure;
    } else {
        report.read_rc = read_target(observed.data(), observed.size(), true);

        if (report.probe) {
            if (report.read_rc == 0) {
                report.observed = observed;
                report.eta_chain =
                    std::memcmp(
                        observed.data(),
                        kShellUiAbsoluteJumpPrefix,
                        sizeof(kShellUiAbsoluteJumpPrefix)) == 0;
                report.expected_matched = true;
                report.verified = true;
                report.status = ShellUiHookStatus::Success;
            } else {
                report.status = ShellUiHookStatus::ExpectedBytesMismatch;
            }
        } else if (report.read_rc != 0 ||
            std::memcmp(
                observed.data(),
                request.expected,
                observed.size()) != 0) {
            report.status = ShellUiHookStatus::ExpectedBytesMismatch;
        } else {
            report.expected_matched = true;
            report.write_rc = write_target(request.desired);

            const int verify_rc = read_target(verified.data(), verified.size(), false);
            report.verified = verify_rc == 0 &&
                std::memcmp(
                    verified.data(),
                    request.desired,
                    verified.size()) == 0;
            if (report.verified && report.write_rc == 0) {
                patch_applied = true;
                report.status = ShellUiHookStatus::Success;
            } else {
                report.status = report.write_rc == 0
                    ? ShellUiHookStatus::VerifyFailure
                    : ShellUiHookStatus::WriteFailure;

                const bool still_original = verify_rc == 0 &&
                    std::memcmp(
                        verified.data(),
                        request.expected,
                        verified.size()) == 0;
                if (still_original) {
                    report.restored = true;
                } else {
                    const int restore_rc = write_target(request.expected);
                    std::array<std::uint8_t, kShellUiHookPatchSize>
                        restore_check{};
                    report.restored = restore_rc == 0 &&
                        read_target(restore_check.data(), restore_check.size(), false) == 0 &&
                        std::memcmp(
                            restore_check.data(),
                            request.expected,
                            restore_check.size()) == 0;
                }
            }
        }
    }

    if (attached) {
        report.detached = pt_detach(shellui_pid, 0) == 0;
        (void)kill(shellui_pid, SIGCONT);
        if (!report.detached && patch_applied)
            report.status = ShellUiHookStatus::DetachFailure;
    }

    if (kernel_set_ucred_authid(self, original_auth) == 0) {
        report.auth_restored =
            kernel_get_ucred_authid(self) == original_auth;
    }
    if (!report.auth_restored && patch_applied)
        report.status = ShellUiHookStatus::AuthRestoreFailure;

    write_ack(request, report, out_ack);
    return report.status == ShellUiHookStatus::Success
        ? ShellUiHookPollResult::Applied
        : ShellUiHookPollResult::Failed;
}

} // namespace common_fps::ps5
