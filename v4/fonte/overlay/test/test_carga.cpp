/*
 * Teste no PC da carga do desenho dentro da interface (base/elfldr_bridge.c de verdade, com a
 * biblioteca compilada para o PS5 que esta em AnyPad-Overlay.elf): a imagem fica certa, e quando a
 * hora calma nao vem nada fica la dentro e a interface nao fica parada.
 * A memoria da interface e um pedaco de memoria daqui; as chamadas do sistema sao de mentira.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <elf.h>
#include <map>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <string>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>

extern "C" {
intptr_t commonfps_stable_elfldr_load(pid_t pid, uint8_t* elf);
void commonfps_stable_calm(int (*calm)(pid_t));
int commonfps_stable_busy(void);
unsigned commonfps_stable_import_resolved_count(void);
unsigned commonfps_stable_import_unresolved_count(void);
const char* commonfps_stable_first_unresolved(void);
#include "pt.h"
}

static int g_ok, g_bad;
#define CHECK(c) ((c) ? (void)++g_ok : (void)(++g_bad, printf("FALHOU linha %d: %s\n", __LINE__, #c)))

static bool g_parada, g_calma;
static long g_dormiu;
static std::string g_ordem, g_sem;            /* o que foi feito, na ordem; um import que nao existe */
static uint8_t* g_mem;
static size_t g_tam;
static std::map<intptr_t, std::pair<size_t, int>> g_protecao;
static std::vector<std::string> g_nomes;

static intptr_t endereco(const char* nome) {   /* um endereco para cada funcao do PS5 */
    for (size_t i = 0; i < g_nomes.size(); ++i) if (g_nomes[i] == nome) return 0x7000000 + (intptr_t)i * 16;
    g_nomes.push_back(nome);
    return 0x7000000 + (intptr_t)(g_nomes.size() - 1) * 16;
}

extern "C" {
int kernel_dynlib_handle(pid_t, const char* nome, uint32_t* h) { *h = 1; return strcmp(nome, "libkernel_sys.sprx") ? -1 : 0; }
intptr_t kernel_dynlib_dlsym(pid_t, uint32_t, const char* nome) { return g_sem == nome ? 0 : endereco(nome); }
intptr_t kernel_dynlib_resolve(pid_t, uint32_t, const char*) { return 0; }
char* nid_encode(const char*, char* b) { strcpy(b, "nid"); return b; }
int kernel_mprotect(pid_t, intptr_t a, size_t n, int p) { CHECK(g_parada); g_protecao[a - (intptr_t)g_mem] = {n, p}; return 0; }
int pt_mprotect(pid_t pid, intptr_t a, size_t n, int p) { CHECK(!(p & PROT_EXEC)); return kernel_mprotect(pid, a, n, p); }
intptr_t pt_mmap(pid_t, intptr_t, size_t n, int, int, int, off_t) {
    CHECK(g_parada); g_ordem += "separa ";
    g_tam = n; g_mem = (uint8_t*)mmap(nullptr, n, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    return (intptr_t)g_mem;
}
int pt_munmap(pid_t, intptr_t a, size_t n) { CHECK(g_parada && a == (intptr_t)g_mem && n == g_tam); munmap(g_mem, n); g_mem = nullptr; g_ordem += "devolve "; return 0; }
int pt_msync(pid_t, intptr_t, size_t, int) { CHECK(g_parada); return 0; }
int pt_copyin(pid_t, const void* de, intptr_t a, size_t n) { CHECK(g_parada && a == (intptr_t)g_mem && n == g_tam); memcpy(g_mem, de, n); g_ordem += "copia "; return 0; }
int pt_continue(pid_t, int) { CHECK(g_parada); g_parada = false; g_ordem += "solta "; return 0; }
int __wrap_kill(pid_t, int s) { CHECK(s == SIGSTOP && !g_parada); return 0; }
pid_t __wrap_waitpid(pid_t pid, int* st, int) { g_parada = true; g_ordem += "para "; *st = W_STOPCODE(SIGSTOP); return pid; }
int __wrap_usleep(useconds_t us) { g_dormiu += (long)us; return 0; }
}
static int calma(pid_t pid) { CHECK(pid == 57 && !g_parada); return g_calma; }

static std::vector<uint8_t> desenho() {
    std::vector<uint8_t> f;
    if (FILE* a = fopen("AnyPad-Overlay.elf", "rb")) { for (int c; (c = fgetc(a)) != EOF;) f.push_back((uint8_t)c); fclose(a); }
    for (size_t i = 16; i + 64 < f.size(); i += 16)
        if (!memcmp(&f[i], "\177ELF\2\1", 6)) {
            Elf64_Ehdr h; memcpy(&h, &f[i], sizeof h);
            if (h.e_type != ET_DYN || i + h.e_shoff + h.e_shnum * 64ul > f.size()) continue;
            return {f.begin() + (long)i, f.begin() + (long)(i + h.e_shoff + h.e_shnum * 64)};
        }
    return {};
}

int main() {
    std::vector<uint8_t> elf = desenho();
    CHECK(elf.size() > 700000);
    if (g_bad) return 1;
    const Elf64_Ehdr* h = (const Elf64_Ehdr*)elf.data();
    const Elf64_Phdr* p = (const Elf64_Phdr*)(elf.data() + h->e_phoff);
    const Elf64_Shdr* s = (const Elf64_Shdr*)(elf.data() + h->e_shoff);
    commonfps_stable_calm(calma);

    /* tudo certo: separa, solta enquanto prepara, para, copia. A interface so para para copiar */
    g_parada = g_calma = true;
    const intptr_t entrada = commonfps_stable_elfldr_load(57, elf.data());
    CHECK(entrada == (intptr_t)g_mem + (intptr_t)h->e_entry && g_ordem == "separa solta para copia " && g_parada && !commonfps_stable_busy());
    CHECK(g_dormiu == 0 && commonfps_stable_import_unresolved_count() == 0 && commonfps_stable_import_resolved_count() == g_nomes.size());
    int relativas = 0, nomes = 0, erradas = 0;
    std::vector<bool> mexida(g_tam);
    for (int i = 0; i < h->e_shnum; ++i) {
        if (s[i].sh_type != SHT_RELA) continue;
        const Elf64_Sym* sim = (const Elf64_Sym*)(elf.data() + s[s[i].sh_link].sh_offset);
        const char* txt = (const char*)elf.data() + s[s[s[i].sh_link].sh_link].sh_offset;
        for (size_t j = 0; j < s[i].sh_size / sizeof(Elf64_Rela); ++j) {
            const Elf64_Rela& r = ((const Elf64_Rela*)(elf.data() + s[i].sh_offset))[j];
            const Elf64_Sym& q = sim[ELF64_R_SYM(r.r_info)];
            intptr_t la; memcpy(&la, g_mem + r.r_offset, 8);
            const bool rel = ELF64_R_TYPE(r.r_info) == R_X86_64_RELATIVE;
            const intptr_t certo = (rel ? (intptr_t)g_mem : q.st_shndx ? (intptr_t)g_mem + (intptr_t)q.st_value : endereco(txt + q.st_name)) + r.r_addend;
            erradas += la != certo; (rel ? relativas : nomes)++;
            for (int k = 0; k < 8; ++k) mexida[r.r_offset + (size_t)k] = true;
        }
    }
    CHECK(erradas == 0 && relativas > 50 && nomes > 40);
    for (int i = 0; i < h->e_phnum; ++i) {
        if (p[i].p_type != PT_LOAD) continue;
        int dif = 0;
        for (size_t k = 0; k < p[i].p_memsz; ++k)
            dif += !mexida[p[i].p_vaddr + k] && g_mem[p[i].p_vaddr + k] != (k < p[i].p_filesz ? elf[p[i].p_offset + k] : 0);
        CHECK(dif == 0);
        CHECK(g_protecao.count((intptr_t)p[i].p_vaddr) && g_protecao[(intptr_t)p[i].p_vaddr].second == (((p[i].p_flags & PF_R) ? PROT_READ : 0) | ((p[i].p_flags & PF_W) ? PROT_WRITE : 0) | ((p[i].p_flags & PF_X) ? PROT_EXEC : 0)));
    }

    /* a hora calma nao veio: espera meio segundo, para so para tirar o que separou, e avisa */
    munmap(g_mem, g_tam); g_ordem.clear(); g_protecao.clear(); g_parada = true; g_calma = false;
    CHECK(commonfps_stable_elfldr_load(57, elf.data()) == 0);
    CHECK(g_ordem == "separa solta para devolve " && !g_mem && g_protecao.empty() && g_parada && commonfps_stable_busy());
    CHECK(g_dormiu >= 300000 && g_dormiu <= 1000000);

    /* falta uma funcao neste firmware: nada fica la, e diz qual. E um erro, nao "ocupada" */
    g_ordem.clear(); g_parada = g_calma = true; g_sem = "mono_runtime_invoke";
    CHECK(commonfps_stable_elfldr_load(57, elf.data()) == 0);
    CHECK(g_ordem == "separa solta para devolve " && !g_mem && !commonfps_stable_busy());
    CHECK(commonfps_stable_import_unresolved_count() == 1 && g_sem == commonfps_stable_first_unresolved());

    printf("carga: %d ok, %d falhas (%d funcoes do PS5, %d enderecos)\n", g_ok, g_bad, (int)g_nomes.size(), relativas + nomes);
    return g_bad != 0;
}
