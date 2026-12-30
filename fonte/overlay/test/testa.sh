#!/bin/sh
# The overlay's tests on this PC (needs only g++): the rules, the drawing over a pretend interface,
# and the whole program over a pretend console.
set -eu
cd "$(dirname "$0")/.."
OUT=${1:-build/teste}
mkdir -p "$OUT/dados" "$OUT/tmp" "$OUT/fotos"
OUT=$(cd "$OUT" && pwd)
export ASAN_OPTIONS=detect_leaks=0 UBSAN_OPTIONS=halt_on_error=1
flags="-std=c++20 -O1 -g -fsanitize=${SANITIZE:-address,undefined} -Wall -Wextra -Isrc -Ibase -Iarte -Itest -Wa,-Iarte"
dirs="-DOV_DATA_DIR=\"$OUT/dados\" -DOV_TMP_DIR=\"$OUT/tmp\" -DOV_PICTURE_DIRS=\"$OUT/nada\",\"$OUT/fotos\""
fake="-Dmain=overlay_main -Dsyscall=fake_syscall -DSYS_thr_set_name=464 -Dusleep=fake_usleep -Dclock_gettime=fake_clock"
g++ $flags test/test_regras.cpp -o "$OUT/test_regras"
g++ $flags $dirs test/test_desenho.cpp test/falso_pui.cpp src/desenho.cpp src/pui.cpp arte/arte.cpp -lpthread -o "$OUT/test_desenho"
g++ $flags $dirs $fake -c src/programa.cpp -o "$OUT/programa.o"
g++ $flags $dirs test/test_programa.cpp test/falso_pui.cpp src/desenho.cpp src/pui.cpp arte/arte.cpp "$OUT/programa.o" -lpthread -o "$OUT/test_programa"
g++ $flags -Itest/stub -Wl,--wrap=fopen -Wl,--wrap=rename -Wl,--wrap=unlink -Wl,--wrap=kill test/test_fw.cpp base/hook_controller.cpp -o "$OUT/test_fw"
"$OUT/test_regras"
"$OUT/test_desenho" "$OUT/telas.json"
OV_TEST_WIDGET_BASE=1 "$OUT/test_desenho" "$OUT/telas-base.json"
"$OUT/test_programa"
"$OUT/test_fw" "$OUT/tmp"
