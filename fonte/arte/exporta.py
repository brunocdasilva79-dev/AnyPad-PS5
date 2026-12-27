"""usage: exporta.py <parts folder> <overlay folder> [<the page's folder of pictures> <index.html>]

From the rendered parts to the pictures AnyPad uses:
  overlay: one PNG for each part (8-bit RGBA, as the PS5's interface reads them), arte.h and arte.cpp
  page:    controle.webp (the body and its shadow), pecas.webp (what moves or lights up), and where each
           part stands, written into the page between "/* arte: */" and "/* :arte */"
"""
import io
import os
import struct
import sys
import zlib

import numpy as np
from PIL import Image
from scipy.ndimage import gaussian_filter, maximum_filter

import forma as f
import pecas as P

BITS = {"create": 0x1, "options": 0x8, "up": 0x10, "right": 0x20, "down": 0x40, "left": 0x80,
        "triangle": 0x1000, "circle": 0x2000, "cross": 0x4000, "square": 0x8000, "ps": 0x10000, "touch": 0x100000}
KEYS = ("touch",) + f.KEYS
DOT = 27.0                                     # the finger's mark: radius, in units


def touch_area():
    """The touchpad: middle, top, height and half widths at the top and at the bottom, kept inside."""
    p = f.both(f.TOUCH)
    top, end = 49.0 + DOT, 262.0 - DOT + 3
    half = lambda y: np.interp(y, [70, 239], [500 - 319.5, 500 - 342]) - DOT + 3
    return 500.0, top, end - top, half(top), half(end)


def dot(ppu):
    """A soft blue mark with a light rim."""
    n = int(round(2 * (DOT + 7) * ppu / 4)) * 4
    c = (np.arange(n) + .5) / ppu - n / ppu / 2
    r = np.hypot(*np.meshgrid(c, c))
    disc = f.smooth(DOT + .8, DOT - .8, r)
    rim = f.smooth(DOT - 4.6, DOT - 3.2, r) * disc
    glow = np.exp(-np.clip(r - DOT, 0, None) ** 2 / 14) * .45
    a = np.maximum(disc * (.5 + .5 * rim), glow * (1 - disc))
    col = np.array([.12, .47, 1.0])[None, None] * (1 - rim[..., None]) + rim[..., None] * np.array([.93, .97, 1.0])
    out = np.concatenate([col * a[..., None], a[..., None]], -1).astype(np.float32)
    return n / ppu, out


def cropped(pic, box, ppu, q):
    """Without its empty edges; the box stays on whole pixels of the exported picture (q units each)."""
    ys, xs = np.nonzero(pic[..., 3] > 1 / 512)
    if not len(xs):
        return pic, box
    k = int(round(q * ppu))
    x0, y0 = xs.min() // k * k, ys.min() // k * k
    x1, y1 = min(-(-(xs.max() + 1) // k) * k, pic.shape[1]), min(-(-(ys.max() + 1) // k) * k, pic.shape[0])
    return pic[y0:y1, x0:x1], (box[0] + x0 / ppu, box[1] + y0 / ppu, box[0] + x1 / ppu, box[1] + y1 / ppu)


def png(im):
    """The smallest plain PNG: 8-bit RGBA, not interlaced, no extra blocks."""
    a = np.asarray(im).astype(np.int16)
    a[a[..., 3] == 0] = 0
    h, w = a.shape[:2]
    left = np.zeros_like(a); left[:, 1:] = a[:, :-1]
    up = np.zeros_like(a); up[1:] = a[:-1]
    ul = np.zeros_like(a); ul[1:, 1:] = a[:-1, :-1]
    p = left + up - ul
    pa, pb, pc = abs(p - left), abs(p - up), abs(p - ul)
    pred = np.where((pa <= pb) & (pa <= pc), left, np.where(pb <= pc, up, ul))
    tries = np.stack([a, a - left, a - up, a - (left + up) // 2, a - pred]).astype(np.uint8)
    cost = np.abs(tries.astype(np.int8).astype(np.int32)).sum((2, 3))
    pick = cost.argmin(0)
    raw = b"".join(bytes([pick[y]]) + tries[pick[y], y].tobytes() for y in range(h))
    best = min((zlib.compress(raw, 9),
                *(lambda c: (c.compress(raw) + c.flush(),))(zlib.compressobj(9, zlib.DEFLATED, 15, 9, zlib.Z_FILTERED))),
               key=len)
    block = lambda t, d: struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d))
    out = (b"\x89PNG\r\n\x1a\n" + block(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 6, 0, 0, 0)) +
           block(b"IDAT", best) + block(b"IEND", b""))
    back = np.asarray(Image.open(io.BytesIO(out)))
    assert back.shape == a.shape and (back == a.astype(np.uint8)).all()
    return out


def shifted(m, dy):
    r = np.zeros_like(m)
    r[dy:] = m[:-dy] if dy else m
    return r


class Set:
    """The controller's pictures ready to be put one over the other, bottom first."""

    def __init__(self, parts):
        self.k, self.list, self.parts = parts.ppu, [], parts
        k = parts.ppu
        body = parts.pic["corpo"][..., 3]
        # everything together, for the shadow on the game (or on the page)
        rest = P.compose(parts, player=0)[..., 3]
        pad = 64
        big = np.pad(rest, int(pad * k))
        s = gaussian_filter(np.roll(big, int(9 * k), 0), 15 * k) * .46 + gaussian_filter(big, 4 * k) * .22
        sh = np.zeros(big.shape + (4,), np.float32)
        sh[..., 3] = np.clip(s, 0, .62)
        self.add("sombra", sh, (f.X0 - pad, f.Y0 - pad, f.X1 + pad, f.Y1 + pad))
        # what is behind something else is cut there, or it would show through when see-through
        behind = gaussian_filter(body, .4 * k)
        H, W = body.shape
        l1 = np.zeros_like(body)
        for n in ("l1", "r1"):
            x, y = parts.at(n)
            a = parts.pic[n][..., 3]
            l1[y:y + a.shape[0], x:x + a.shape[1]] = np.maximum(l1[y:y + a.shape[0], x:x + a.shape[1]], a)
        for n in P.ALL:
            for v in ("", "_on"):
                pic = parts.pic[n + v].copy()
                x, y = parts.at(n + v)
                h, w = pic.shape[:2]
                hide = shifted(behind, int(round(4 * k)))
                if n[1] == "2":
                    hide = np.maximum(hide, shifted(l1, int(round((P.TRAVEL["l1"] + 4) * k))))
                full = np.zeros((h, w), np.float32)
                ph, pw = min(h, H - y), min(w, W - x)
                full[:ph, :pw] = hide[y:y + ph, x:x + pw]
                self.add(n + v, pic * (1 - full[..., None]), parts.box[n + v])
        self.add("corpo", parts.pic["corpo"], parts.box["corpo"])
        for i in "1234":
            for s in "lr":
                self.add("luz%s_%s" % (i, s), parts.pic["luz%s_%s" % (i, s)], parts.box["luz%s_%s" % (i, s)])
        for n in KEYS:
            self.add(n + "_on", parts.pic[n + "_on"], parts.box[n + "_on"])
        self.dot_size, d = dot(k)
        self.add("dedo", d, (0, 0, self.dot_size, self.dot_size))
        for n in ("l3", "r3"):
            pic, box = parts.pic[n], parts.box[n]
            pad = 16
            m = int(round(pad * k))
            al = np.pad(pic[..., 3], m)
            whole = P.over(np.pad(pic, ((m, m), (m, m), (0, 0))), P.shadow(al, 5 * k, 7 * k, .62))
            self.add(n, whole, (box[0] - pad, box[1] - pad, box[2] + pad, box[3] + pad))
            self.add(n + "_on", parts.pic[n + "_on"], parts.box[n + "_on"])

    def add(self, name, pic, box):
        self.list.append([name, pic, box])


def at_scale(pic, box, k, ppu, q):
    """Trimmed and at the exported size; ppu exported pixels per unit, whole numbers of them."""
    pic, box = cropped(pic, box, k, q)
    w, h = int(round((box[2] - box[0]) * ppu)), int(round((box[3] - box[1]) * ppu))
    if (h, w) != pic.shape[:2]:
        pic = P.resize(pic, (w, h))
    return pic, (box[0], box[1], box[0] + w / ppu, box[1] + h / ppu)


def overlay(s, out, ppu=.75):
    os.makedirs(out, exist_ok=True)
    for n in os.listdir(out):
        if n.endswith(".png"):
            os.remove(os.path.join(out, n))
    q = 4.0                                     # 4 units are 3 pixels
    rows, blobs, total = [], [], 0
    for name, pic, box in s.list:
        if name == "sombra":                    # blurred: a quarter of the size is enough
            p, b = at_scale(pic, box, s.k, ppu / 4, 16.0)
        elif name == "dedo":
            p, b = P.resize(pic, (int(round(s.dot_size * ppu)),) * 2), box
        else:
            p, b = at_scale(pic, box, s.k, ppu, q)
        data = png(P.to_image(p))
        open(os.path.join(out, name + ".png"), "wb").write(data)
        total += len(data)
        rows.append('    {"%s", %.3ff, %.3ff, %.3ff, %.3ff, d_%s, %d},' %
                    (name, b[0] - f.X0, b[1] - f.Y0, b[2] - b[0], b[3] - b[1], name, len(data)))
        blobs.append('__asm__(".section .rodata.arte,\\"a\\",@progbits\\n.balign 16\\nd_%s: .incbin \\"%s.png\\"\\n.previous");\n'
                     'extern const unsigned char d_%s[] __attribute__((visibility("hidden")));' % (name, name, name))
    ids = [("ARTE_" + r[0].upper()) for r in s.list]
    cx, top, high, h0, h1 = touch_area()
    head = ['/* Made by arte/exporta.py from the 3D model: do not edit. One unit is 1/%d of the drawing. */' % (f.X1 - f.X0),
            '#pragma once', '#include <stdint.h>', '',
            'struct Arte { const char* name; float x, y, w, h; const unsigned char* data; unsigned size; };', '',
            '/* bottom first */', 'enum { ' + ", ".join(ids) + ', ARTE_N };',
            'enum { ARTE_LUZ = ARTE_LUZ1_L, ARTE_KEY = ARTE_%s_ON, ARTE_KEYS = %d };' % (KEYS[0].upper(), len(KEYS)), '',
            '#define ARTE_W %.1ff' % (f.X1 - f.X0), '#define ARTE_H %.1ff' % (f.Y1 - f.Y0),
            '#define ARTE_TRIGGER_TRAVEL %.1ff' % P.TRAVEL["l2"], '#define ARTE_BUMPER_TRAVEL %.1ff' % P.TRAVEL["l1"],
            '#define ARTE_STICK_TRAVEL %.1ff' % P.STICK,
            '/* where the corner of the finger\'s mark goes: middle, top, height, and half widths */',
            '#define ARTE_TOUCH_X %.2ff' % (cx - s.dot_size / 2 - f.X0), '#define ARTE_TOUCH_Y %.2ff' % (top - s.dot_size / 2 - f.Y0),
            '#define ARTE_TOUCH_H %.2ff' % high, '#define ARTE_TOUCH_TOP %.2ff' % h0, '#define ARTE_TOUCH_END %.2ff' % h1, '',
            'extern "C" const Arte k_arte[ARTE_N] __attribute__((visibility("hidden")));',
            'extern "C" const uint32_t k_arte_key[ARTE_KEYS] __attribute__((visibility("hidden")));', '']
    open(os.path.join(out, "arte.h"), "w").write("\n".join(head))
    body = ['/* Made by arte/exporta.py: do not edit. Build with this folder in the assembler\'s search path. */',
            '#include "arte.h"', '', 'extern "C" {'] + blobs + ['', 'const Arte k_arte[ARTE_N] = {'] + rows + ['};', '',
            'const uint32_t k_arte_key[ARTE_KEYS] = {' + ", ".join("0x%x" % BITS[n] for n in KEYS) + '};', '}', '']
    open(os.path.join(out, "arte.cpp"), "w").write("\n".join(body))
    print("overlay: %d pictures, %d bytes" % (len(rows), total))


BOX = (0.0, -66.0, 1000.0, 694.0)               # the piece of the plan that is the drawing's box on the page
SMALL = .6                                      # a second set, for screens of one pixel per point (the PS5's browser)
LIMIT = 64000                                   # AnyPad's web server sends 65,536 bytes at most, head included


def webp(im, quality):
    b = io.BytesIO()
    im.save(b, "WEBP", quality=quality, alpha_quality=92, method=6, exact=False)
    assert len(b.getvalue()) < LIMIT, "%d bytes" % len(b.getvalue())
    return b.getvalue()


def files(out, name, pic, quality):
    """name.webp, and the same picture at SMALL of its size: where the drawing is about that big, the
    browser has almost nothing to scale at each change, and there is less to load."""
    h, w = pic.shape[:2]
    for tail, p in (("", pic), ("-p", P.resize(pic, (int(round(w * SMALL)), int(round(h * SMALL)))))):
        data = webp(P.to_image(p), quality)
        open(os.path.join(out, name + tail + ".webp"), "wb").write(data)
        print("page: %s%s.webp %d x %d, %d bytes" % (name, tail, p.shape[1], p.shape[0], len(data)))


def pct(v):
    return ("%.3f" % v).rstrip("0").rstrip(".") + "%"


def place(b):
    """A part's place in the drawing's box."""
    w, h = BOX[2] - BOX[0], BOX[3] - BOX[1]
    return "left:%s;top:%s;width:%s;height:%s" % (pct((b[0] - BOX[0]) / w * 100), pct((b[1] - BOX[1]) / h * 100),
                                                  pct((b[2] - b[0]) / w * 100), pct((b[3] - b[1]) / h * 100))


def patch(light, body, k):
    """A lit part as it looks on the body, whole, with a soft edge around what the light changes. The
    light alone (what the overlay uses) is as see-through as the shell's texture: far more bytes."""
    m = int(24 * k)
    seen = gaussian_filter(np.pad(light[..., 3], m), .8 * k) > 3 / 255
    edge = gaussian_filter(maximum_filter(seen.astype(np.float32), 2 * int(1.5 * k) + 1), 1.4 * k)[m:-m, m:-m]
    both = P.over(light, body)
    return both / np.maximum(both[..., 3:], 1e-3) * f.smooth(.25, .95, edge)[..., None]


def page(s, out, html, ppu=1.0):
    pic = {n: (p, b) for n, p, b in s.list}
    k = s.k
    # the body with the shadow of the whole controller around it, cut where the triggers stand (they are drawn under it)
    sh, sb = pic["sombra"]
    body, bb = pic["corpo"]
    under = np.zeros(sh.shape[:2], np.float32)
    for n in P.ALL:
        p, b = pic[n]
        i, j = int(round((b[0] - sb[0]) * k)), int(round((b[1] - sb[1]) * k))
        under[j:j + p.shape[0], i:i + p.shape[1]] = np.maximum(under[j:j + p.shape[0], i:i + p.shape[1]], p[..., 3])
    base = sh * (1 - under[..., None])
    P.paste(base, body, (bb[0] - sb[0]) * k, (bb[1] - sb[1]) * k)
    base, bx = at_scale(base, sb, k, ppu, 2.0)
    files(out, "controle", base, 86)
    css = [".g-body{%s}" % place(bx)]
    # everything else on two sheets, tallest first, with clear pixels in between
    cut, spot, size = {}, {}, {}
    glow = ["luz%d_%s" % (i, sd) for sd in "lr" for i in (1, 2, 3, 4)] + ["touch_on"]
    rest = [n for n in pic if n not in glow + ["sombra", "corpo", "dedo"]]
    for file, names, wide, quality in (("pecas", rest, 770, 86), ("luzes", glow, 880, 82)):
        for n in names:
            p, b = pic[n]
            if n in glow or n[:-3] in f.KEYS:
                x, y = int(round((b[0] - bb[0]) * k)), int(round((b[1] - bb[1]) * k))
                p = patch(p, body[y:y + p.shape[0], x:x + p.shape[1]], k)
            cut[n] = at_scale(p, b, k, ppu, 2.0)
        cx, cy, row = 2, 2, 0
        for n in sorted(names, key=lambda n: -cut[n][0].shape[0]):
            h, w = cut[n][0].shape[:2]
            if cx + w + 2 > wide:
                cx, cy, row = 2, cy + row + 6, 0
            spot[n] = (cx, cy)
            cx, row = cx + w + 6, max(row, h)
        sheet = np.zeros(((cy + row + 6) // 5 * 5, wide, 4), np.float32)      # whole pixels in the small one too
        for n in names:
            p, (i, j) = cut[n][0], spot[n]
            sheet[j:j + p.shape[0], i:i + p.shape[1]] = p
            size[n] = sheet.shape[1::-1]
        files(out, file, sheet, quality)

    def back(n):
        (h, w), (i, j), (W, H) = cut[n][0].shape[:2], spot[n], size[n]
        return "background-position:%s %s;background-size:%s %s" % (
            pct(i / (W - w) * 100), pct(j / (H - h) * 100), pct(W / w * 100), pct(H / h * 100))

    def inside(n, m):
        """where part n stands in the box of part m"""
        a, b = cut[n][1], cut[m][1]
        w, h = b[2] - b[0], b[3] - b[1]
        return "left:%s;top:%s;width:%s;height:%s" % (pct((a[0] - b[0]) / w * 100), pct((a[1] - b[1]) / h * 100),
                                                      pct((a[2] - a[0]) / w * 100), pct((a[3] - a[1]) / h * 100))
    for n in P.ALL:
        assert cut[n][1] == cut[n + "_on"][1]
        css.append(".g-%s{%s}.g-%s i{%s}.g-%s i+i{%s}" % (n, place(cut[n][1]), n, back(n), n, back(n + "_on")))
    for sd in "lr":
        for i in (1, 2, 3, 4):
            n = "luz%d_%s" % (i, sd)
            css.append("%s.g-z%s{%s;%s}" % ('[data-p="%d"] ' % i if i > 1 else "", sd, place(cut[n][1]), back(n)))
    for n in KEYS:
        css.append(".g-%s{%s;%s}" % (n, place(cut[n + "_on"][1]), back(n + "_on")))
    for n in ("l3", "r3"):
        css.append(".g-%s{%s}.g-%s i{%s}.g-%s i+i{%s;%s}" % (n, place(cut[n][1]), n, back(n), n, inside(n + "_on", n), back(n + "_on")))
    tall = lambda n: cut[n][1][3] - cut[n][1][1]
    assert cut["l3"][1][2] - cut["l3"][1][0] == tall("l3") == tall("r3") == cut["r3"][1][2] - cut["r3"][1][0]
    print("page: travel, for the script: trigger %.3f%%, stick %.3f%%" % (P.TRAVEL["l2"] / tall("l2") * 100, P.STICK / tall("l3") * 100))
    css.append(".g-l1.on,.g-r1.on{transform:translateY(%s)}" % pct(P.TRAVEL["l1"] / tall("l1") * 100))
    text = open(html, encoding="utf-8").read()
    a, b = text.index("/* arte: */"), text.index("/* :arte */")
    text = text[:a] + "/* arte: */\n.gpw{aspect-ratio:%d/%d}\n" % (BOX[2] - BOX[0], BOX[3] - BOX[1]) + "\n".join(css) + "\n" + text[b:]
    open(html, "w", encoding="utf-8").write(text)


if __name__ == "__main__":
    parts = P.Parts(sys.argv[1], 1)
    s = Set(parts)
    overlay(s, sys.argv[2])
    if len(sys.argv) > 4:
        page(s, sys.argv[3], sys.argv[4])
