#!/bin/sh
# The overlay's tests on this PC (needs only g++): the rules, the drawing over a pretend interface,
# and the whole program over a pretend console. Da v4: a caixa-preta, os limites do desenho, a parte
# que mora na interface e o prazo da entrada.
set -eu
cd "$(dirname "$0")/.."
OUT=${1:-build/teste}
mkdir -p "$OUT/dados" "$OUT/tmp" "$OUT/fotos"
OUT=$(cd "$OUT" && pwd)
export ASAN_OPTIONS=detect_leaks=0 UBSAN_OPTIONS=halt_on_error=1
flags="-std=c++20 -O1 -g -fsanitize=address,undefined -Wall -Wextra -Isrc -Ibase -Iarte -Itest -Wa,-Iarte"
dirs="-DOV_DATA_DIR=\"$OUT/dados\" -DOV_TMP_DIR=\"$OUT/tmp\" -DOV_PICTURE_DIRS=\"$OUT/nada\",\"$OUT/fotos\""
fake="-Dmain=overlay_main -Dsyscall=fake_syscall -DSYS_thr_set_name=464 -Dusleep=fake_usleep -Dclock_gettime=fake_clock"
stub="-Itest/stub -Wl,--wrap=kill"
g++ $flags test/test_regras.cpp -o "$OUT/test_regras"
g++ $flags test/test_caixa.cpp -o "$OUT/test_caixa"
g++ $flags $stub -Wl,--wrap=waitpid -Wl,--wrap=usleep test/test_espera.cpp base/remote_call.cpp -o "$OUT/test_espera"
# a carga: de elfldr.c entram so as macros, a estrutura e pt_load; o resto e do FreeBSD e nao e usado
{ printf '%s\n' '#include "pt.h"' '#define PAGE_SIZE 0x4000'; sed -n '/^ \* Convenient macros/,/^ \* Load an ELF/p' base/elfldr.c | sed '1s,^,/*,; $s,$, */,' | sed '/^static const char\* SceSpZeroConf/d; /^extern char\*\* environ/d'; } > "$OUT/mini_elfldr.h"
sed 's/#include "elfldr.c"/#include "mini_elfldr.h"/' base/elfldr_bridge.c > "$OUT/ponte.c"
gcc -std=gnu17 -O1 -g -w -Itest/stub -Ibase -I"$OUT" -c "$OUT/ponte.c" -o "$OUT/ponte.o"
g++ $flags $stub -Wl,--wrap=waitpid -Wl,--wrap=usleep test/test_carga.cpp "$OUT/ponte.o" -o "$OUT/test_carga"
g++ $flags $dirs test/test_protecoes.cpp test/falso_pui.cpp src/desenho.cpp src/pui.cpp arte/arte.cpp -lpthread -o "$OUT/test_protecoes"
g++ $flags $dirs test/test_entrada.cpp test/falso_pui.cpp src/entrada.cpp src/gancho.cpp src/desenho.cpp src/pui.cpp arte/arte.cpp -lpthread -o "$OUT/test_entrada"
g++ $flags $dirs test/test_desenho.cpp test/falso_pui.cpp src/desenho.cpp src/pui.cpp arte/arte.cpp -lpthread -o "$OUT/test_desenho"
g++ $flags $dirs $fake -c src/programa.cpp -o "$OUT/programa.o"
g++ $flags $dirs test/test_programa.cpp test/falso_pui.cpp src/desenho.cpp src/pui.cpp arte/arte.cpp "$OUT/programa.o" -lpthread -o "$OUT/test_programa"
g++ $flags $stub -Wl,--wrap=fopen -Wl,--wrap=rename -Wl,--wrap=unlink test/test_fw.cpp base/hook_controller.cpp -o "$OUT/test_fw"
"$OUT/test_regras"
"$OUT/test_caixa"
"$OUT/test_espera"
"$OUT/test_carga"
"$OUT/test_protecoes"
"$OUT/test_entrada"
"$OUT/test_desenho" "$OUT/telas.json"
OV_TEST_WIDGET_BASE=1 "$OUT/test_desenho" "$OUT/telas-base.json"
"$OUT/test_programa"
"$OUT/test_fw" "$OUT/tmp"
