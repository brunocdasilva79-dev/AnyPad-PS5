#pragma once
/* Teste no PC: o pouco do cabecalho do FreeBSD que o codigo da base usa.
   lwpid_t faltava aqui: sem ele o test_fw nao compilava. */
#include <stdint.h>
#include <sys/types.h>
typedef int32_t lwpid_t;
struct reg {
    uint64_t r_rip, r_rsp, r_rbp, r_rdi, r_rsi, r_rdx, r_rcx, r_r8, r_r9, r_rax, r_outros[14];
};
struct fpreg { uint64_t r[64]; };
