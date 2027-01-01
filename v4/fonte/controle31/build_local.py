#!/usr/bin/env python3
"""Reconstrói o núcleo opcional do HTML local com clang-21 e wasm-ld-21."""
# SPDX-License-Identifier: GPL-3.0-or-later
from pathlib import Path
import hashlib
import os
import subprocess

MODULE=Path('local/controles.wasm')
MANIFEST=Path('local/controles.sha256')
CORE=['src/config.c','src/buttons.c','src/sensors.c','src/motion.c','local/bridge.c']
FILES=CORE+['src/pad.h','src/buttons.h','src/motion.h']
API=['input_buffer','output_buffer','local_start','local_config','local_action','local_input',
     'local_factory','local_example','local_bind','local_pad','local_read']


def signature():
    return ''.join(hashlib.sha256(Path(p).read_bytes()).hexdigest()+'  '+str(p)+'\n'
                   for p in FILES+[MODULE])


def offline_binary():
    if not MODULE.is_file() or not MANIFEST.is_file() or MANIFEST.read_text()!=signature():
        return None
    return MODULE.read_bytes()


if __name__=='__main__':
    os.chdir(Path(__file__).resolve().parent)
    args=[os.environ.get('WASM_CC','clang-21'),'--target=wasm32','-Oz','-std=c11',
          '-Isrc','-ffreestanding','-fno-math-errno','-fno-strict-aliasing','-nostdlib',
          '-Wall','-Wextra','-Werror','-Wl,--strip-all','-Wl,--no-entry',
          '-Wl,--initial-memory=131072','-Wl,--max-memory=131072']
    args+=['-Wl,--export='+name for name in API]
    subprocess.run(args+CORE+['-o',str(MODULE)],check=True)
    MANIFEST.write_text(signature())
    print(f'{MODULE}   {MODULE.stat().st_size} bytes')
