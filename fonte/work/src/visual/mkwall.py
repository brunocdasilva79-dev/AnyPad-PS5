#!/usr/bin/env python3
"""The page's two backgrounds: sheets of light seen through frosted glass, dark and light.
  python3 -I mkwall.py OUT"""
import os, sys
import numpy as np
from PIL import Image

W, H, S = 1600, 900, 2                                          # drawn twice as large, then reduced

# height at the left, slope, bend, wave, its phase; softness of the edge; reach of the light; where along x
# it shines, how wide; colour; strength
AZURE, VIOLET, AQUA, FOLD, DUSK = (
    ((1.12, -.40, -.06, .05, .4), .034, .19, (.88, .58)),
    ((.97, -.18, -.22, .06, 1.2), .022, .15, (1.02, .66)),
    ((.62, .16, -.20, .05, 2.6), .030, .19, (1.78, .50)),
    ((1.36, -.40, -.09, .04, .1), .018, .15, (1.22, .52)),
    ((.16, .16, -.16, .06, 3.4), .045, .20, (.06, .42)))
DARK = (AZURE + ('1746ff', .60), VIOLET + ('5a45f5', .44), AQUA + ('0fa8e8', .40), FOLD + ('29d3e6', .30), DUSK + ('2b3be0', .27))
LIGHT = (AZURE + ('7db4ff', .66), VIOLET + ('b9a7ff', .60), AQUA + ('8fe0f7', .66), FOLD + ('ffc9dc', .62), DUSK + ('b9d0ff', .66))


def smooth(a, b, v):
    t = np.clip((v - a) / (b - a), 0, 1)
    return t * t * (3 - 2 * t)

def sheet(x, y, p, soft, fall, lit):
    """light on one side of a curve: bright at its edge, fading with the distance to it.
    p: height at the left, slope, bend, wave, phase; lit: where along x it shines"""
    a, b, c, d, e = p
    f = a + b * x + c * x * x + d * np.sin(3.1 * x + e)
    g = b + 2 * c * x + 3.1 * d * np.cos(3.1 * x + e)
    dist = (y - f) / np.sqrt(1 + g * g)
    glow = smooth(-soft, soft, dist) * np.exp(-np.maximum(dist, 0) / fall)
    return glow * np.exp(-((x - lit[0]) / lit[1]) ** 2)

def srgb(h):
    c = np.array([int(h[i:i + 2], 16) for i in (0, 2, 4)]) / 255
    return np.where(c <= .04045, c / 12.92, ((c + .055) / 1.055) ** 2.4)

def out(img, path, q):
    img = np.where(img <= .0031308, img * 12.92, 1.055 * np.clip(img, 0, 1) ** (1 / 2.4) - .055)
    img = img.reshape(H, S, W, S, 3).mean((1, 3))
    Image.fromarray(np.uint8(np.clip(np.rint(img * 255), 0, 255))).save(path, quality=q, subsampling=0, optimize=True)
    print(path, os.path.getsize(path))

def main(folder):
    y, x = np.mgrid[0:H * S, 0:W * S]
    x, y = (x + .5) / (H * S), (y + .5) / (H * S)                 # y 0..1, x 0..1.78
    # the picture repeats downwards on long pages: every sheet that leaves at the bottom comes in at the top
    lights = lambda p, soft, fall, lit: sum(sheet(x, y + k, p, soft, fall, lit) for k in (-2, -1, 0, 1, 2))
    day = .5 + .5 * np.cos(2 * np.pi * y)                         # 1 at the top and at the bottom edge
    # dark: night blue, sheets of azure, violet and aqua
    img = srgb('05070f') + srgb('0c1330') * day[..., None] * .5
    for p, soft, fall, lit, col, k in DARK:
        img = img + lights(p, soft, fall, lit)[..., None] * srgb(col) * k
    out(img, os.path.join(folder, 'fundo-escuro.jpg'), 86)
    # light: the same sheets as tints on a pale sky
    img = srgb('eef3fc') + np.zeros((H * S, W * S, 1))
    for p, soft, fall, lit, col, k in LIGHT:
        a = np.minimum(lights(p, soft, fall, lit) * k, 1)[..., None]
        img = img * (1 - a) + srgb(col) * a
    out(img, os.path.join(folder, 'fundo-claro.jpg'), 86)

main(sys.argv[1])
