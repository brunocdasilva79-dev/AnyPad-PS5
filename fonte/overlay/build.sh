#!/bin/sh
# Builds AnyPad-Overlay.elf: the program, with the drawing part inside it.
# Needs the PS5 payload SDK (https://github.com/ps5-payload-dev/sdk, v0.43) in PS5_PAYLOAD_SDK.
# Sem argumento, o resultado fica guardado aqui, com a lista das fontes que entraram nele: e dessa
# copia que controle31/build.py monta o AnyPad, sem precisar do SDK.
set -eu
cd "$(dirname "$0")"
: "${PS5_PAYLOAD_SDK:?set PS5_PAYLOAD_SDK to the folder of ps5-payload-sdk}"
CC="$PS5_PAYLOAD_SDK/bin/prospero-clang"
CXX="$PS5_PAYLOAD_SDK/bin/prospero-clang++"
# A ligacao e feita direto, sem passar pelo clang: a partir do 20 ele acrescenta bibliotecas e opcoes
# por conta propria (pedia libkernel_web a mais), e o arquivo perdia a forma que ja roda no PS5.
LD="$PS5_PAYLOAD_SDK/bin/prospero-lld"
LIB="$PS5_PAYLOAD_SDK/target/lib"
OUT=${1:-build}
mkdir -p "$OUT"
here=$(pwd)
common="-DPS5 -march=znver2 -O2 -Wall -Wextra -ffunction-sections -fdata-sections -ffile-prefix-map=$here=. -fno-ident -fno-jump-tables"
plus="-std=c++20 -fno-exceptions -fno-rtti -fno-threadsafe-statics"

# 1. the drawing part: a library that the program puts inside the PS5's interface
for f in entrada gancho pui desenho; do
    "$CXX" $common $plus -fPIC -fvisibility=hidden -Isrc -Ibase -Iarte -c src/$f.cpp -o "$OUT/$f.o"
done
"$CXX" $common $plus -fPIC -fvisibility=hidden -Iarte -Wa,-Iarte -c arte/arte.cpp -o "$OUT/arte.o"
"$LD" --shared -L "$LIB" -lc --gc-sections -Bsymbolic -e elf_main -soname libAnyPadOverlay.so -z now -s \
    "$OUT/entrada.o" "$OUT/gancho.o" "$OUT/pui.o" "$OUT/desenho.o" "$OUT/arte.o" \
    -lkernel_sys -lSceLibcInternal -lSceNet --unresolved-symbols=ignore-all -o "$OUT/desenho.elf"

# 2. the program
printf '%s\n' 'extern "C" {' \
    '__asm__(".section .rodata.desenho,\"a\",@progbits\n.balign 16\n.globl k_drawing_elf\nk_drawing_elf: .incbin \"desenho.elf\"\nk_drawing_end:\n.balign 8\n.globl k_drawing_elf_size\nk_drawing_elf_size: .quad k_drawing_end - k_drawing_elf\n.previous");' \
    '}' > "$OUT/dentro.cpp"
"$CXX" $common $plus -fPIC -Wa,-I"$OUT" -c "$OUT/dentro.cpp" -o "$OUT/dentro.o"
"$CXX" $common $plus -fPIC -fPIE -Isrc -Ibase -c src/programa.cpp -o "$OUT/programa.o"
for f in hook_controller injector remote_call; do
    "$CXX" $common $plus -fPIC -fPIE -Ibase -c base/$f.cpp -o "$OUT/$f.o"
done
for f in elfldr_bridge pt; do
    "$CC" $common -std=c17 -fPIC -fPIE -Ibase -c base/$f.c -o "$OUT/$f.o"
done
"$PS5_PAYLOAD_SDK/bin/prospero-objcopy" --remove-section=.llvm_jump_table_sizes "$LIB/crt1.o" "$OUT/crt1.o"
"$LD" -L "$LIB" -lc --gc-sections -s "$OUT/programa.o" "$OUT/dentro.o" "$OUT/hook_controller.o" "$OUT/injector.o" \
    "$OUT/remote_call.o" "$OUT/elfldr_bridge.o" "$OUT/pt.o" -lkernel_sys -lSceLibcInternal -lSceSystemService \
    "$OUT/crt1.o" -lSceNet -o "$OUT/AnyPad-Overlay.elf"
ls -l "$OUT/desenho.elf" "$OUT/AnyPad-Overlay.elf"
if [ "$OUT" = build ]; then
    cp "$OUT/AnyPad-Overlay.elf" AnyPad-Overlay.elf
    sha256sum AnyPad-Overlay.elf build.sh src/*.cpp src/*.h src/*.hpp base/*.c base/*.h base/*.cpp base/*.hpp \
        arte/arte.cpp arte/arte.h arte/*.png > AnyPad-Overlay.sha256
fi
