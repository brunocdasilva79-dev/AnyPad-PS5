#!/bin/sh
set -eu
cd "$(dirname "$0")/work"
mkdir -p build test build/hostfiles
sh src/build.sh
cc -std=c11 -O1 -g -Ibuild/lang -o build/run_vpad src/test/run_vpad.c
stdbuf -oL build/run_vpad build/AnyPad-PS5-1.0.3.elf test > build/elf-test.log
printf 'Testes de ELF aprovados: '
grep -c '^  ok' build/elf-test.log
python3 -I src/test/page_from_elf.py build/AnyPad-PS5-1.0.3.elf src/index.html build/web.bin
node build/check-panel.cjs
node build/check-ui.cjs
cc -std=gnu11 -O1 -g -Wall -Wextra -o build/run_web src/test/run_web.c -ldl
node build/test-elfweb.cjs --http
cc -std=gnu11 -O1 -g -Wall -Wextra -o build/run_all src/test/run_all.c -ldl
sh src/test/run_all.sh build/AnyPad-PS5-1.0.3.elf
for t in test_fx test_klog test_qos test_102 test_103 test_ds; do
 src=src/inject.c
 case "$t" in test_qos|test_102|test_103|test_ds) src= ;; esac      # these include inject.c themselves
 cc -std=c11 -O1 -g -fno-omit-frame-pointer -fno-strict-aliasing -fsanitize=address,undefined -D_DEFAULT_SOURCE \
   '-DBIND_FILE="build/hostfiles/bind_user"' '-DDZ_FILE="build/hostfiles/deadzone"' \
   '-DTP_FILE="build/hostfiles/touchpad"' '-DDS4_FILE="build/hostfiles/ds4_ms"' \
   '-DST_FILE="build/hostfiles/sticks"' '-DSEND_FILE="build/hostfiles/send"' \
   '-DBTL_FILE="build/hostfiles/btlink"' '-DYIELD_FILE="build/hostfiles/btyield"' \
   '-DFUNC_FILE="build/hostfiles/btfunc"' '-DLANG_FILE="build/hostfiles/lang"' \
   -Ibuild/lang -Wa,-Ibuild/lang \
   -o "build/$t" "src/test/$t.c" src/test/shim.c $src
 env ASAN_OPTIONS=detect_leaks=0 UBSAN_OPTIONS=halt_on_error=1 "build/$t" > "build/$t.log" 2>&1
 tail -n 1 "build/$t.log"
done
sha256sum build/AnyPad-PS5-1.0.3.elf
