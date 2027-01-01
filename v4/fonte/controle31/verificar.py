#!/usr/bin/env python3
from pathlib import Path
import subprocess as sp
import tempfile
import sys
import os

os.chdir(Path(__file__).resolve().parent)
cc=os.environ.get("CC","gcc-14")
def check(*args):
    sp.run(args,check=True)

check(sys.executable,'build.py','--cc',cc)
ref=Path('../../AnyPad-PS5-v4.elf')
if not ref.exists():
    ref=Path('..')/ref
if ref.exists():
    check('cmp','build/AnyPad-PS5-v4.elf',str(ref))
check(sys.executable,'test/encaixe.py')
common=[cc,'-std=c11','-g','-O2','-Wall','-Wextra','-Werror','-fno-strict-aliasing','-Isrc']
for name in ('buttons','motion','hid'):
    out='build/test_'+name
    check(*common,'-fsanitize=address,undefined','-fno-sanitize-recover=all',
          '-fno-omit-frame-pointer','test/test_'+name+'.c',
          *['src/'+s+'.c' for s in ('config','buttons','motion','sensors','devices','hid')],
          '-lm','-o',out)
    check(out,'100000')
with tempfile.TemporaryDirectory(prefix='anypad-test-') as tmp:
    for name in ('flow','integration','compare','sem_home','fliperama','reais','correcoes','console','fila','dongle','registro','compat_usb','compat_bt','server'):
        check(*common,'-Ibuild','-Wno-unused-function','test/'+name+'.c',
              '-lm','-ldl','-o','build/'+name)
        if name!='server':
            check('build/'+name,str(Path(tmp)/name))
if '--web' in sys.argv:
    check('node','test/local.cjs')
    check('node','test/browser.cjs','all')
    check('node','test/pagina.cjs','all')
