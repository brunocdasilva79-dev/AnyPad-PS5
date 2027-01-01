/*
 * PC test of hook_protocol.hpp and hook_controller.cpp across PS5 firmware versions:
 * verifies no firmware family is rejected as Unsupported, verifies preferred backends,
 * and exercises read/write fallbacks (MDBG <-> ptrace I/O <-> temporary RWX window)
 * plus original page protection restoration.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "hook_controller.hpp"
#include "hook_protocol.hpp"

#include <cstdio>
#include <cstdlib>
#include <functional>
#include <machine/reg.h>
#include <cstring>
#include <string>
#include <sys/mman.h>
#include <unistd.h>

using namespace common_fps;
using namespace common_fps::ps5;

static int g_ok, g_bad;
#define CHECK(c) ((c) ? (void)++g_ok : (void)(++g_bad, std::printf("FAILED line %d: %s\n", __LINE__, #c)))

static std::string g_tmp_dir = "/tmp/anypad_fw_test";

static std::string remap_path(const char* path) {
    if (!path)
        return {};
    const char* prefix = "/system_tmp/";
    const size_t n = std::strlen(prefix);
    if (std::strncmp(path, prefix, n) == 0)
        return g_tmp_dir + "/" + (path + n);
    return path;
}

extern "C" {
FILE* __real_fopen(const char* path, const char* mode);
FILE* __wrap_fopen(const char* path, const char* mode) {
    const std::string p = remap_path(path);
    return __real_fopen(p.c_str(), mode);
}
int __real_rename(const char* a, const char* b);
int __wrap_rename(const char* a, const char* b) {
    const std::string pa = remap_path(a);
    const std::string pb = remap_path(b);
    return __real_rename(pa.c_str(), pb.c_str());
}
int __real_unlink(const char* path);
int __wrap_unlink(const char* path) {
    const std::string p = remap_path(path);
    return __real_unlink(p.c_str());
}
int __wrap_kill(pid_t, int) { return 0; }
}

/* ---- mocked PS5 primitives */
struct MockState {
    uint32_t sysctl_sdk = 0;
    uint32_t kern_fw = 0;
    uint64_t authid = 0x4800000000000001ULL;
    uint64_t method_addr = 0x200003ff8ULL; /* straddles a 0x4000 page boundary */
    uint8_t mem[32]{};
    int page_prot = PROT_READ | PROT_EXEC;
    bool mdbg_read_ok = true;
    bool pt_read_ok = true;
    bool mdbg_write_ok = true;
    bool mdbg_write_rwx_ok = true;
    bool pt_write_ok = true;
    bool pt_write_rwx_ok = true;
    bool get_prot_ok = true;
    bool mprotect_ok = true;
    bool rwx_seen = false;
    int mprotect_calls = 0;
    int mdbg_write_calls = 0;
    int pt_write_calls = 0;
    int last_prot = -1;
    int attached = 0, attaches = 0;
    std::function<uint64_t(int)> rip = [](int) { return 0x300005000ULL; }; /* onde a thread principal parou, por parada */
};

static MockState g_mock;

static void reset_mock(uint32_t sdk, uint32_t kern_fw = 0) {
    g_mock = MockState{};
    g_mock.sysctl_sdk = sdk;
    g_mock.kern_fw = kern_fw;
    for (size_t i = 0; i < kShellUiHookPatchSize; ++i)
        g_mock.mem[i] = static_cast<uint8_t>(0x50 + (i & 0x0f));
}

extern "C" {
int sysctlbyname(const char* name, void* oldp, size_t* oldlenp, const void*, size_t) {
    if (!name || std::strcmp(name, "kern.sdk_version") != 0 || !oldp || !oldlenp || *oldlenp < 4)
        return -1;
    std::memcpy(oldp, &g_mock.sysctl_sdk, 4);
    *oldlenp = 4;
    return 0;
}
int mdbg_copyout(pid_t, intptr_t addr, void* buf, size_t len) {
    if (!g_mock.mdbg_read_ok || addr < (intptr_t)g_mock.method_addr)
        return -1;
    std::memcpy(buf, g_mock.mem + (addr - (intptr_t)g_mock.method_addr), len);
    return 0;
}
int mdbg_copyin(pid_t, const void* buf, intptr_t addr, size_t len) {
    ++g_mock.mdbg_write_calls;
    const bool rwx = (g_mock.page_prot & (PROT_READ | PROT_WRITE | PROT_EXEC)) ==
                     (PROT_READ | PROT_WRITE | PROT_EXEC);
    const bool ok = rwx ? g_mock.mdbg_write_rwx_ok : g_mock.mdbg_write_ok;
    if (!ok || addr < (intptr_t)g_mock.method_addr)
        return -1;
    std::memcpy(g_mock.mem + (addr - (intptr_t)g_mock.method_addr), buf, len);
    return 0;
}
int pt_attach(pid_t) { ++g_mock.attached; ++g_mock.attaches; return 0; }
int pt_detach(pid_t, int) { --g_mock.attached; return 0; }
lwpid_t pt_get_lwp(pid_t pid) { return pid + 1000; }
int pt_getregs(pid_t tid, struct reg* r) {
    CHECK(tid == 59 + 1000 && g_mock.attached == 1);
    memset(r, 0, sizeof *r);
    r->r_rip = g_mock.rip(g_mock.attaches);
    return 0;
}
int pt_copyout(pid_t, intptr_t addr, void* buf, size_t len) {
    if (!g_mock.pt_read_ok || addr < (intptr_t)g_mock.method_addr)
        return -1;
    std::memcpy(buf, g_mock.mem + (addr - (intptr_t)g_mock.method_addr), len);
    return 0;
}
int pt_copyin(pid_t, const void* buf, intptr_t addr, size_t len) {
    ++g_mock.pt_write_calls;
    const bool rwx = (g_mock.page_prot & (PROT_READ | PROT_WRITE | PROT_EXEC)) ==
                     (PROT_READ | PROT_WRITE | PROT_EXEC);
    const bool ok = rwx ? g_mock.pt_write_rwx_ok : g_mock.pt_write_ok;
    if (!ok || addr < (intptr_t)g_mock.method_addr)
        return -1;
    std::memcpy(g_mock.mem + (addr - (intptr_t)g_mock.method_addr), buf, len);
    return 0;
}
int pt_copyin_code(pid_t pid, const void* buf, intptr_t addr, size_t len) {
    return pt_copyin(pid, buf, addr, len);
}
uint32_t kernel_get_fw_version(void) { return g_mock.kern_fw; }
uint64_t kernel_get_ucred_authid(pid_t) { return g_mock.authid; }
int32_t kernel_set_ucred_authid(pid_t, uint64_t id) { g_mock.authid = id; return 0; }
int kernel_get_vmem_protection(pid_t, intptr_t, size_t len) {
    CHECK(len == 0x8000); /* patch at 0x...3ff8..0x...4007 crosses 0x4000 page boundary */
    return g_mock.get_prot_ok ? g_mock.page_prot : -1;
}
int kernel_mprotect(pid_t, intptr_t addr, size_t len, int prot) {
    CHECK((addr & 0x3fff) == 0 && len == 0x8000);
    if (!g_mock.mprotect_ok)
        return -1;
    ++g_mock.mprotect_calls;
    if ((prot & (PROT_READ | PROT_WRITE | PROT_EXEC)) == (PROT_READ | PROT_WRITE | PROT_EXEC))
        g_mock.rwx_seen = true;
    g_mock.page_prot = prot;
    g_mock.last_prot = prot;
    return 0;
}
}

static bool write_req(const ShellUiHookRequest& req) {
    FILE* fp = std::fopen(kShellUiHookRequestPath, "wb");
    if (!fp) return false;
    const bool ok = std::fwrite(&req, 1, sizeof(req), fp) == sizeof(req);
    std::fclose(fp);
    return ok;
}

static ShellUiHookRequest make_native_patch(pid_t pid, uint64_t method, uint64_t hook, uint64_t orig, uint32_t displaced = 16) {
    ShellUiHookRequest r{};
    r.pid = pid;
    r.nonce = 0x12345678ULL;
    r.method_address = method;
    r.hook_address = hook;
    r.original_call_address = orig;
    r.displaced_size = displaced;
    std::memcpy(r.expected, g_mock.mem, kShellUiHookPatchSize);
    std::memcpy(r.desired, g_mock.mem, kShellUiHookPatchSize);
    std::memcpy(r.desired, kShellUiAbsoluteJumpPrefix, 6);
    std::memcpy(r.desired + 6, &hook, 8);
    for (uint32_t i = 14; i < displaced; ++i)
        r.desired[i] = 0x90;
    r.checksum = shellui_hook_request_checksum(r);
    return r;
}

static ShellUiHookRequest make_eta_patch(pid_t pid, uint64_t method, uint64_t hook, uint64_t prev) {
    std::memcpy(g_mock.mem, kShellUiAbsoluteJumpPrefix, 6);
    std::memcpy(g_mock.mem + 6, &prev, 8);
    g_mock.mem[14] = 0x90;
    g_mock.mem[15] = 0x90;
    ShellUiHookRequest r{};
    r.pid = pid;
    r.nonce = 0x22334455ULL;
    r.method_address = method;
    r.hook_address = hook;
    r.original_call_address = prev;
    r.displaced_size = 14;
    std::memcpy(r.expected, g_mock.mem, kShellUiHookPatchSize);
    std::memcpy(r.desired, r.expected, kShellUiHookPatchSize);
    std::memcpy(r.desired + 6, &hook, 8);
    r.checksum = shellui_hook_request_checksum(r);
    return r;
}

static ShellUiHookRequest make_guard_patch(pid_t pid, uint64_t method) {
    ShellUiHookRequest r{};
    r.pid = pid;
    r.nonce = 0x33445566ULL;
    r.method_address = method;
    r.hook_address = method;
    r.original_call_address = 0;
    r.displaced_size = 1;
    std::memcpy(r.expected, g_mock.mem, kShellUiHookPatchSize);
    std::memcpy(r.desired, g_mock.mem, kShellUiHookPatchSize);
    r.desired[0] = 0xc3;
    r.checksum = shellui_hook_request_checksum(r);
    return r;
}

static ShellUiHookRequest make_probe(pid_t pid, uint64_t method) {
    ShellUiHookRequest r{};
    r.pid = pid;
    r.nonce = 0xabcdef01ULL;
    r.method_address = method;
    r.hook_address = method;
    r.original_call_address = 0;
    r.displaced_size = 0;
    r.checksum = shellui_hook_request_checksum(r);
    return r;
}

int main(int argc, char** argv) {
    if (argc > 1)
        g_tmp_dir = argv[1];
    clear_shellui_hook_protocol_files();

    /* All 67 PS5 firmwares supported by ps5-payload-sdk v0.43 + 14.xx+ + 0x0 */
    const uint32_t all_fws[] = {
        0x01000000U, 0x01010000U, 0x01020000U, 0x01050000U, 0x01100000U,
        0x01110000U, 0x01120000U, 0x01130000U, 0x01140000U,
        0x02000000U, 0x02200000U, 0x02250000U, 0x02260000U, 0x02300000U,
        0x02500000U, 0x02700000U,
        0x03000000U, 0x03100000U, 0x03200000U, 0x03210000U,
        0x04000000U, 0x04020000U, 0x04030000U, 0x04500000U, 0x04510000U,
        0x05000000U, 0x05020000U, 0x05100000U, 0x05500000U,
        0x06000000U, 0x06020000U, 0x06500000U,
        0x07000000U, 0x07010000U, 0x07200000U, 0x07400000U, 0x07600000U, 0x07610000U,
        0x08000000U, 0x08200000U, 0x08400000U, 0x08600000U,
        0x09000000U, 0x09050000U, 0x09200000U, 0x09400000U, 0x09600000U,
        0x10000000U, 0x10010000U, 0x10200000U, 0x10400000U, 0x10600000U,
        0x11000000U, 0x11200000U, 0x11400000U, 0x11600000U,
        0x12000000U, 0x12020000U, 0x12200000U, 0x12400000U, 0x12600000U, 0x12700000U,
        0x13000000U, 0x13200000U, 0x13400000U, 0x13420000U, 0x13600000U,
        0x14000000U, 0x14100000U, 0x14200000U, 0x14400000U, 0x14420000U,
        0x15000000U, 0x00000000U,
    };

    for (uint32_t fw : all_fws) {
        const auto p = shellui_hook_probe_backend(fw);
        const auto h0 = shellui_hook_backend(fw, false);
        const auto h1 = shellui_hook_backend(fw, true);
        const auto g = shellui_main_thread_guard_backend(fw);
        CHECK(p != ShellUiHookBackend::Unsupported);
        CHECK(h0 == p && h1 == p && g == p);
        const uint32_t fam = fw & 0xffff0000U;
        const bool expect_pt = (fam >= 0x08300000U && fam != 0x09000000U);
        CHECK(p == (expect_pt ? ShellUiHookBackend::PtraceIo : ShellUiHookBackend::Mdbg));
    }

    const pid_t pid = 59;
    const uint64_t hook_addr = 0x300001000ULL;
    const uint64_t orig_addr = 0x300002000ULL;
    ShellUiHookPatchReport rep{};

    /* 1. FW 1.00 (MDBG direct) */
    reset_mock(0x01000000U);
    CHECK(write_req(make_native_patch(pid, g_mock.method_addr, hook_addr, orig_addr)));
    CHECK(poll_and_apply_shellui_hook(pid, rep) == ShellUiHookPollResult::Applied);
    CHECK(rep.verified && rep.auth_restored && std::strcmp(rep.backend, "mdbg") == 0);
    CHECK(g_mock.mprotect_calls == 0);

    /* 2. FW 9.00: tries MDBG -> PtraceIo before RWX; falls back to mdbg-rwx & restores RX */
    reset_mock(0x09000000U);
    g_mock.mdbg_write_ok = false;
    g_mock.pt_write_ok = false;
    CHECK(write_req(make_native_patch(pid, g_mock.method_addr, hook_addr, orig_addr)));
    CHECK(poll_and_apply_shellui_hook(pid, rep) == ShellUiHookPollResult::Applied);
    CHECK(rep.verified && std::strcmp(rep.backend, "mdbg-rwx") == 0);
    CHECK(g_mock.rwx_seen && g_mock.mprotect_calls == 2 && g_mock.last_prot == (PROT_READ | PROT_EXEC));

    /* 3. FW 9.60 native (without etaHEN): ptrace-io */
    reset_mock(0x09600000U);
    CHECK(write_req(make_native_patch(pid, g_mock.method_addr, hook_addr, orig_addr)));
    CHECK(poll_and_apply_shellui_hook(pid, rep) == ShellUiHookPollResult::Applied);
    CHECK(rep.verified && !rep.eta_chain && std::strcmp(rep.backend, "ptrace-io") == 0);

    /* 4. FW 9.60 eta_chain: still ptrace-io */
    reset_mock(0x09600000U);
    CHECK(write_req(make_eta_patch(pid, g_mock.method_addr, hook_addr, orig_addr)));
    CHECK(poll_and_apply_shellui_hook(pid, rep) == ShellUiHookPollResult::Applied);
    CHECK(rep.verified && rep.eta_chain && std::strcmp(rep.backend, "ptrace-io") == 0);

    /* 5. FW 9.60 main-thread guard fallback */
    reset_mock(0x09600000U);
    CHECK(write_req(make_guard_patch(pid, g_mock.method_addr)));
    CHECK(poll_and_apply_shellui_hook(pid, rep) == ShellUiHookPollResult::Applied);
    CHECK(rep.verified && rep.main_thread_guard && std::strcmp(rep.backend, "ptrace-io") == 0);
    CHECK(g_mock.mem[0] == 0xc3 && g_mock.mem[1] == 0x51);

    /* 6. FW 10.01: ptrace-io fails -> MDBG fails -> RWX -> ptrace-io succeeds */
    reset_mock(0x10010000U);
    g_mock.pt_write_ok = false;
    g_mock.mdbg_write_ok = false;
    g_mock.pt_write_rwx_ok = true;
    CHECK(write_req(make_native_patch(pid, g_mock.method_addr, hook_addr, orig_addr)));
    CHECK(poll_and_apply_shellui_hook(pid, rep) == ShellUiHookPollResult::Applied);
    CHECK(rep.verified && std::strcmp(rep.backend, "ptrace-io-rwx") == 0);
    CHECK(g_mock.last_prot == (PROT_READ | PROT_EXEC));

    /* 7. FW 13.60: direct PtraceIo fast path (avoids kstuff RWX!) */
    reset_mock(0x13600007U);
    CHECK(write_req(make_native_patch(pid, g_mock.method_addr, hook_addr, orig_addr, 20)));
    CHECK(poll_and_apply_shellui_hook(pid, rep) == ShellUiHookPollResult::Applied);
    CHECK(rep.verified && std::strcmp(rep.backend, "ptrace-io") == 0 && g_mock.mprotect_calls == 0);

    /* 8. FW 13.60 PtraceIo+MDBG RX rejection -> RWX -> MDBG succeeds, restores RX */
    reset_mock(0x13600007U);
    g_mock.pt_write_ok = false;
    g_mock.mdbg_write_ok = false;
    g_mock.pt_write_rwx_ok = false;
    g_mock.mdbg_write_rwx_ok = true;
    CHECK(write_req(make_native_patch(pid, g_mock.method_addr, hook_addr, orig_addr)));
    CHECK(poll_and_apply_shellui_hook(pid, rep) == ShellUiHookPollResult::Applied);
    CHECK(rep.verified && std::strcmp(rep.backend, "pt-mdbg-rwx") == 0);
    CHECK(g_mock.rwx_seen && g_mock.mprotect_calls == 2 && g_mock.last_prot == (PROT_READ | PROT_EXEC));

    /* 9. FW 14.00 with sysctl=0 falling back to kernel_get_fw_version() */
    reset_mock(0x00000000U, 0x14000000U);
    g_mock.pt_read_ok = false; /* probe falls back to mdbg_copyout */
    CHECK(write_req(make_probe(pid, g_mock.method_addr)));
    CHECK(poll_and_apply_shellui_hook(pid, rep) == ShellUiHookPollResult::Applied);
    CHECK(rep.sdk_version == 0x14000000U && std::strcmp(rep.backend, "pt->mdbg") == 0);

    /* 10. Already-RWX page on FW 4.50 is not downgraded to RX */
    reset_mock(0x04500000U);
    g_mock.page_prot = PROT_READ | PROT_WRITE | PROT_EXEC;
    g_mock.mdbg_write_rwx_ok = false;
    g_mock.pt_write_rwx_ok = true;
    CHECK(write_req(make_native_patch(pid, g_mock.method_addr, hook_addr, orig_addr)));
    CHECK(poll_and_apply_shellui_hook(pid, rep) == ShellUiHookPollResult::Applied);
    CHECK(rep.verified && std::strcmp(rep.backend, "mdbg-pt") == 0);
    CHECK(g_mock.mprotect_calls == 0 && g_mock.page_prot == (PROT_READ | PROT_WRITE | PROT_EXEC));

    /* 11. Failed kernel_get_vmem_protection falls back to restoring RX */
    reset_mock(0x08400000U);
    g_mock.get_prot_ok = false;
    g_mock.pt_write_ok = false;
    g_mock.mdbg_write_ok = false;
    g_mock.pt_write_rwx_ok = false;
    g_mock.mdbg_write_rwx_ok = true;
    CHECK(write_req(make_native_patch(pid, g_mock.method_addr, hook_addr, orig_addr)));
    CHECK(poll_and_apply_shellui_hook(pid, rep) == ShellUiHookPollResult::Applied);
    CHECK(rep.verified && std::strcmp(rep.backend, "pt-mdbg-rwx") == 0);
    CHECK(g_mock.last_prot == (PROT_READ | PROT_EXEC));

    /* 12. FW 14.20 with PtraceIo write fail falls back to MDBG without mprotect */
    reset_mock(0x14200000U);
    g_mock.pt_write_ok = false;
    g_mock.mprotect_ok = false;
    g_mock.mdbg_write_ok = true;
    CHECK(write_req(make_native_patch(pid, g_mock.method_addr, hook_addr, orig_addr)));
    CHECK(poll_and_apply_shellui_hook(pid, rep) == ShellUiHookPollResult::Applied);
    CHECK(rep.verified && std::strcmp(rep.backend, "pt-mdbg") == 0 && g_mock.mprotect_calls == 0);

    /* 13. Verify fallback preserves write backend name on FW 13.60 */
    reset_mock(0x13600007U);
    g_mock.mdbg_read_ok = true;
    g_mock.pt_read_ok = true;
    g_mock.pt_write_ok = false;
    g_mock.mdbg_write_ok = false;
    g_mock.pt_write_rwx_ok = true;
    CHECK(write_req(make_native_patch(pid, g_mock.method_addr, hook_addr, orig_addr)));
    CHECK(poll_and_apply_shellui_hook(pid, rep) == ShellUiHookPollResult::Applied);
    CHECK(std::strcmp(rep.backend, "ptrace-io-rwx") == 0);

    /* 14. AnyPad: a thread principal parou no meio dos bytes que vao mudar. Trocar ali a faria acordar
       dentro de uma instrucao pela metade: solta, espera um pouco e tenta de novo */
    for (int meio : {1, 7, 15}) {
        reset_mock(0x13600007U);
        g_mock.rip = [meio](int vez) { return vez < 3 ? g_mock.method_addr + (uint64_t)meio : 0x300005000ULL; };
        CHECK(write_req(make_native_patch(pid, g_mock.method_addr, hook_addr, orig_addr)));
        CHECK(poll_and_apply_shellui_hook(pid, rep) == ShellUiHookPollResult::Applied);
        CHECK(rep.verified && rep.detached && g_mock.attaches == 3 && g_mock.attached == 0);
        CHECK(g_mock.pt_write_calls + g_mock.mdbg_write_calls == 1);
    }
    /* no primeiro byte, ou logo depois do ultimo, nao ha problema: nao se espera por nada */
    for (int borda : {0, 16}) {
        reset_mock(0x13600007U);
        g_mock.rip = [borda](int) { return g_mock.method_addr + (uint64_t)borda; };
        CHECK(write_req(make_native_patch(pid, g_mock.method_addr, hook_addr, orig_addr)));
        CHECK(poll_and_apply_shellui_hook(pid, rep) == ShellUiHookPollResult::Applied && g_mock.attaches == 1);
    }
    /* se ela nunca sai dali, nao troca nada e solta a interface */
    reset_mock(0x13600007U);
    g_mock.rip = [](int) { return g_mock.method_addr + 3; };
    CHECK(write_req(make_native_patch(pid, g_mock.method_addr, hook_addr, orig_addr)));
    CHECK(poll_and_apply_shellui_hook(pid, rep) == ShellUiHookPollResult::Failed);
    CHECK(!rep.verified && g_mock.attached == 0 && g_mock.pt_write_calls + g_mock.mdbg_write_calls == 0);
    CHECK(g_mock.mem[0] == 0x50 && g_mock.authid == 0x4800000000000001ULL);
    /* so olhar os bytes nao depende de onde ela esta */
    reset_mock(0x13600007U);
    g_mock.rip = [](int) { return g_mock.method_addr + 3; };
    CHECK(write_req(make_probe(pid, g_mock.method_addr)));
    CHECK(poll_and_apply_shellui_hook(pid, rep) == ShellUiHookPollResult::Applied && g_mock.attaches == 1);

    clear_shellui_hook_protocol_files();
    std::printf("fw: %d ok, %d failed\n", g_ok, g_bad);
    return g_bad != 0;
}
