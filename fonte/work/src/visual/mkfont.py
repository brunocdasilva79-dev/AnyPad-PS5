#!/usr/bin/env python3
"""The page's letters: Inter 4 (https://github.com/rsms/inter, SIL OFL 1.1), the sister of the iPhone's San
Francisco, cut down to the letters of the page's languages and with its curves as TrueType.

  python3 -I mkfont.py FOLDER_WITH_THE_OTF OUT
"""
import os, sys
from fontTools import subset
from fontTools.pens.boundsPen import BoundsPen
from fontTools.pens.cu2quPen import Cu2QuPen
from fontTools.pens.transformPen import TransformPen
from fontTools.pens.ttGlyphPen import TTGlyphPen
from fontTools.ttLib import TTFont, newTable, sfnt

sfnt.ZLIB_COMPRESSION_LEVEL = 9

R = lambda a, b: ''.join(map(chr, range(a, b + 1)))
# Portuguese, Spanish, English, French, German, Italian, Dutch, Nordic, Polish, Czech, Hungarian, Romanian,
# Turkish, Indonesian; then Vietnamese; signs
LATIN = (R(0x20, 0x7e) + R(0xa0, 0xff) + 'ĀāĂăĄąĆćČčĎďĐđĘęĚěĞğĨĩİıŁłŃńŇňŌōŐőŒœŘřŚśŞşŠšŢţŤťŨũŪūŮůŰűŸŹźŻżŽžƠơƯưȘșȚț' +
         R(0x1ea0, 0x1ef9) + '–—‘’‚“”„•…‹›‑−≈≤≥™€←→↑↓○□△✓●')
OTHER = R(0x386, 0x3ce) + 'ЁЄІЇҐ' + R(0x410, 0x44f) + 'ёєіїґ'
FILES = (('Inter-Regular', '400'), ('Inter-SemiBold', '600'), ('InterDisplay-Bold', '700'))


def truetype(f):
    """cubic curves (CFF) to quadratic ones (glyf), 0.5/1000 em apart at most"""
    glyphs, order = f.getGlyphSet(), f.getGlyphOrder()
    out = {}
    for name in order:
        pen = TTGlyphPen(None)
        glyphs[name].draw(Cu2QuPen(pen, f['head'].unitsPerEm / 2000, reverse_direction=True))
        out[name] = pen.glyph()
    f['loca'] = newTable('loca')
    f['glyf'] = glyf = newTable('glyf')
    glyf.glyphOrder, glyf.glyphs = order, out
    m = f['maxp']
    m.tableVersion = 0x00010000
    m.maxZones, m.maxTwilightPoints, m.maxStorage, m.maxFunctionDefs = 1, 0, 0, 0
    m.maxInstructionDefs = m.maxStackElements = m.maxSizeOfInstructions = 0
    m.maxComponentElements = m.maxComponentDepth = m.maxPoints = m.maxContours = 0
    m.maxCompositePoints = m.maxCompositeContours = 0
    del f['CFF ']
    if 'VORG' in f:
        del f['VORG']
    f.sfntVersion = '\0\1\0\0'
    f['post'].formatType = 3.0
    for name in order:                          # the side bearing of glyf counts from its own box
        glyf[name].recalcBounds(glyf)
        f['hmtx'].metrics[name] = (f['hmtx'].metrics[name][0], getattr(glyf[name], 'xMin', 0))
    m.recalc(f)


def cross(f):
    """Inter has no U+2715 (the PS5's own font shows an empty box for it): its multiplication sign, larger"""
    glyphs, name = f.getGlyphSet(), 'uni2715'
    box = BoundsPen(glyphs)
    glyphs['multiply'].draw(box)
    x0, y0, x1, y1 = box.bounds
    width, k = f['hmtx'].metrics['multiply'][0], 1.55
    pen = TTGlyphPen(None)
    glyphs['multiply'].draw(TransformPen(pen, (k, 0, 0, k, (width * 1.2 - (x0 + x1) * k) / 2, (y0 + y1) / 2 * (1 - k))))
    f.setGlyphOrder(f.getGlyphOrder() + [name])
    f['glyf'].glyphs[name] = g = pen.glyph()
    f['glyf'].glyphOrder = f.getGlyphOrder()
    g.recalcBounds(f['glyf'])
    f['hmtx'].metrics[name] = (int(width * 1.2), g.xMin)
    f['maxp'].numGlyphs = len(f.getGlyphOrder())
    for t in f['cmap'].tables:
        if t.isUnicode():
            t.cmap[0x2715] = name


def cut(path, chars, out):
    f = TTFont(path, recalcTimestamp=False)     # the same file every time
    o = subset.Options()
    o.layout_features = ['kern', 'tnum', 'ccmp', 'locl']
    o.name_IDs = [0, 1, 2, 5, 13, 14]
    o.name_languages = [0x409]
    o.hinting, o.notdef_outline = False, True
    o.drop_tables += ['STAT', 'GDEF', 'DSIG', 'BASE']
    s = subset.Subsetter(o)
    s.populate(unicodes=map(ord, chars))
    s.subset(f)
    truetype(f)
    if '×' in chars:
        cross(f)
    f.flavor = 'woff'
    f.save(out)
    return os.path.getsize(out)


if __name__ == '__main__':
    os.makedirs(sys.argv[2], exist_ok=True)
    for name, weight in FILES:
        for tail, chars in (('', LATIN), ('x', OTHER)):
            out = os.path.join(sys.argv[2], 'inter-%s%s.woff' % (weight, tail))
            print(out, cut(os.path.join(sys.argv[1], name + '.otf'), chars, out))
