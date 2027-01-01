#pragma once
#include <cstddef>
#include <cstdint>
#include <sys/types.h>
extern "C" {
uint32_t kernel_get_fw_version(void);
uint64_t kernel_get_ucred_authid(pid_t pid);
int32_t kernel_set_ucred_authid(pid_t pid, uint64_t authid);
int kernel_get_vmem_protection(pid_t pid, intptr_t addr, size_t len);
int kernel_mprotect(pid_t pid, intptr_t addr, size_t len, int prot);
}
