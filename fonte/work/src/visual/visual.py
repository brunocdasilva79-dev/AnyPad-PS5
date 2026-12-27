#!/usr/bin/env python3
"""The page's letters and backgrounds, which AnyPad serves at /visual/<file>.

  python3 -I visual.py index.html OUT     compare the files with what the page asks for,
                                          and write OUT/visual.bin and OUT/visual.h

mkfont.py makes the .woff files from the Inter fonts (OFL.txt) and mkwall.py draws the two .jpg
files; the controller's .webp files come out of arte/exporta.py. All are run by hand; the build only
packs what is here."""
import os, re, sys

HERE = os.path.dirname(os.path.abspath(__file__))
LIMIT = 65000                                   # an answer of the web server: 65,536 with its head

page, out = open(sys.argv[1], encoding='utf-8').read(), sys.argv[2]
names = sorted(n for n in os.listdir(HERE) if n.endswith(('.jpg', '.webp', '.woff')))
asked = set(re.findall(r'visual/([\w.-]+)', page))
if asked != set(names):
    raise SystemExit('visual: asked but not here: %s; here but not asked: %s' % (
        sorted(asked - set(names)), sorted(set(names) - asked)))
jpg = [n for n in names if n.endswith('.jpg')]
pictures = jpg + [n for n in names if n.endswith('.webp')]
names = pictures + [n for n in names if n not in pictures]
HEAD = {'.woff': b'wOFF', '.jpg': b'\xff\xd8\xff\xe0', '.webp': b'RIFF'}
blob, rows = b'', []
for n in names:
    data = open(os.path.join(HERE, n), 'rb').read()
    if len(data) > LIMIT or len(n) > 19 or data[:4] != HEAD[os.path.splitext(n)[1]]:
        raise SystemExit('visual: %s does not fit' % n)
    rows.append('    { "%s", %d, %d },' % (n, len(data), len(blob)))
    blob += data
os.makedirs(out, exist_ok=True)
open(os.path.join(out, 'visual.bin'), 'wb').write(blob)
open(os.path.join(out, 'visual.h'), 'w').write(
    '/* made by visual.py: the name, the size, the place in visual.bin; first .jpg, then .webp, then the letters */\n'
    '#define VISUAL_N %d\n#define VISUAL_JPG %d\n#define VISUAL_PICTURES %d\n'
    'static const struct { char name[20]; uint16_t len; uint32_t off; } k_visual[VISUAL_N] = {\n%s\n};\n' % (
        len(names), len(jpg), len(pictures), '\n'.join(rows)))
print('%d letters and backgrounds: %d bytes' % (len(names), len(blob)))
