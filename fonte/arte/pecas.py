"""The rendered parts, cut on their exact outlines, and the controller put together from them.
Used by exporta.py (pictures of the page and of the overlay) and to look at the result."""
import os

import numpy as np
from PIL import Image
from scipy.ndimage import gaussian_filter

import forma as f

GRID = 0.25
TRAVEL = {"l2": 13.0, "r2": 13.0, "l1": 5.0, "r1": 5.0}  # how far a trigger goes down (units)
STICK = 27.0                                             # how far a stick moves each way
ALL = ("l2", "r2", "l1", "r1")


def premul(im):
    a = np.asarray(im.convert("RGBA"), np.float32) / 255
    a[..., :3] *= a[..., 3:]
    return a


def over(top, back):
    return top + back * (1 - top[..., 3:])


def to_image(p):
    a = np.clip(p, 0, 1).copy()
    al = a[..., 3:]
    a[..., :3] = np.where(al > 1e-4, a[..., :3] / np.maximum(al, 1e-4), 0)
    return Image.fromarray((np.clip(a, 0, 1) * 255 + .5).astype(np.uint8), "RGBA")


def resize(p, size):
    """Premultiplied resize, one plane at a time (no dark fringe)."""
    p = np.ascontiguousarray(p, np.float32)      # "F" is 32-bit: anything else would be read as noise
    out = [np.asarray(Image.fromarray(p[..., i]).resize(size, Image.BOX if p.shape[1] > 3 * size[0] else Image.LANCZOS))
           for i in range(4)]
    return np.clip(np.stack(out, -1), 0, 1)


def matte(back, lit):
    """The most see-through picture that turns `back` into `lit` when laid over it (premultiplied)."""
    d = lit - back
    big = gaussian_filter(np.abs(d).max(-1), 1.0)
    d = d * f.smooth(1.2 / 255, 4.5 / 255, big)[..., None]        # the noise of two renders is not light
    a = np.where(d > 0, d / np.maximum(1 - back, 1e-3), -d / np.maximum(back, 1e-3)).max(-1, keepdims=True)
    a = np.clip(a, 0, 1)
    return np.concatenate([np.clip(back + d - (1 - a) * back, 0, a), a], -1)


GLOW = ((.24, .53, 1.0), (1.0, .27, .30), (.16, .86, .47), (1.0, .38, .75))      # the players' lights, on the shell


def halo(lit, name, box, ppu):
    """The soft light around a bar, and a paler line along its middle."""
    h, w = lit.shape[:2]
    g = f.Grid((box[0] + .5 / ppu, box[1] + .5 / ppu, box[0] + (w - .5) / ppu, box[1] + (h - .5) / ppu), 1 / ppu)
    d = np.minimum(g.sd(f.outline("luz_" + name[-1])), -g.sd(f.outline("touch")))[:h, :w]   # what the touchpad leaves in view
    out = np.where(d < 0, .40 * np.exp(-(d / 7.5) ** 2) + .14 * np.exp(-(d / 19) ** 2), 0)[..., None]
    core = (f.smooth(2.5, 7.5, d) * .40)[..., None]
    lit = lit * (1 - out) + np.array(GLOW[int(name[3]) - 1]) * out
    return lit * (1 - core) + core


class Parts:
    """name -> (box in the plan, premultiplied picture)"""

    def __init__(self, src, scale):
        self.scale, self.pic, self.box = scale, {}, {}
        full = (f.X0, f.Y0, f.X1, f.Y1)
        probe = Image.open(os.path.join(src, "corpo.png"))
        self.ppu = ppu = probe.width / (f.X1 - f.X0)

        def load(name, box, alpha):
            p = premul(Image.open(os.path.join(src, name + ".png")))
            h, w = p.shape[:2]
            p = p * alpha(box, ppu, (h, w))[..., None]
            return p

        def cut(shape):
            return lambda box, k, hw: f.mask([shape], box, k)[:hw[0], :hw[1]]

        def soft(name):
            a, b = f.feather(name)
            shape = f.outline(name)

            def g(box, k, hw):
                gr = f.Grid((box[0] + .5 / k, box[1] + .5 / k, box[0] + (hw[1] - .5) / k, box[1] + (hw[0] - .5) / k), 1 / k)
                return f.smooth(-b, -a, gr.sd(shape))[:hw[0], :hw[1]]
            return g

        body = load("corpo", full, cut(f.outline("body")))
        self.put("corpo", full, body)
        for n in ALL:
            b = f.crop_box(n, GRID)
            for v in ("", "_on"):
                self.put(n + v, b, load(n + v, b, cut(f.outline(n))))
        for n in ("l3", "r3"):
            b = f.crop_box(n, GRID)
            for v in ("", "_on"):
                self.put(n + v, b, load(n + v, b, cut(f.outline(n))))
        for n in ("touch",) + f.KEYS:
            b = f.crop_box(n, GRID)
            self.put(n + "_on", b, load(n + "_on", b, soft(n)))
        for s in "lr":
            b = f.crop_box("luz_" + s, GRID)
            for i in "1234":
                self.put("luz%s_%s" % (i, s), b, load("luz%s_%s" % (i, s), b, soft("luz_" + s)))
        # what lights up becomes only its difference to the unlit body: see-through where nothing changes
        A = body[..., 3]
        B = np.where(A[..., None] > 1e-3, body[..., :3] / np.maximum(A, 1e-3)[..., None], 0)
        for n in list(self.pic):
            if n.endswith("_on") and n[:-3] not in ALL + ("l3", "r3") or n.startswith("luz"):
                x, y = self.at(n)
                h, w = self.pic[n].shape[:2]
                cut_ = np.s_[y:y + h, x:x + w]
                t = self.pic[n]
                lit = t[..., :3] + B[cut_] * (1 - t[..., 3:])
                if n.startswith("luz"):
                    lit = halo(lit, n, self.box[n], ppu)
                self.pic[n] = (matte(B[cut_], lit) * A[cut_][..., None]).astype(np.float32)

    def put(self, name, box, pic):
        self.box[name], self.pic[name] = box, pic.astype(np.float32)

    def at(self, name):
        b = self.box[name]
        return int(round((b[0] - f.X0) * self.ppu)), int(round((b[1] - f.Y0) * self.ppu))


def shadow(alpha, blur, dy, power, pad=0):
    s = gaussian_filter(np.roll(alpha, int(dy), 0), blur) * power
    p = np.zeros(alpha.shape + (4,), np.float32)
    p[..., 3] = s
    return p


def paste(canvas, pic, x, y):
    """premultiplied over, at a whole pixel, clipped"""
    H, W = canvas.shape[:2]
    h, w = pic.shape[:2]
    x, y = int(round(x)), int(round(y))
    x0, y0, x1, y1 = max(x, 0), max(y, 0), min(x + w, W), min(y + h, H)
    if x1 > x0 and y1 > y0:
        t = pic[y0 - y:y1 - y, x0 - x:x1 - x]
        canvas[y0:y1, x0:x1] = t + canvas[y0:y1, x0:x1] * (1 - t[..., 3:])


def compose(parts, on=(), l2=0.0, r2=0.0, left=(0, 0), right=(0, 0), player=1, touches=()):
    """The whole controller in one state: the same steps the page and the overlay follow."""
    k = parts.ppu
    c = np.zeros_like(parts.pic["corpo"])
    val = {"l2": l2, "r2": r2, "l1": float("l1" in on), "r1": float("r1" in on)}
    for n in ALL:
        x, y = parts.at(n)
        y += val[n] * TRAVEL[n] * k
        pic = parts.pic[n] + (parts.pic[n + "_on"] - parts.pic[n]) * val[n]
        paste(c, pic, x, y)
    paste(c, parts.pic["corpo"], 0, 0)
    if player:
        for s in "lr":
            n = "luz%d_%s" % (player, s)
            paste(c, parts.pic[n], *parts.at(n))
    for n in ("touch",) + f.KEYS:
        if n in on:
            paste(c, parts.pic[n + "_on"], *parts.at(n + "_on"))
    for n, (dx, dy) in (("l3", left), ("r3", right)):
        pic = parts.pic[n + ("_on" if n in on else "")]
        x, y = parts.at(n)
        x, y = x + dx * STICK * k, y + dy * STICK * k
        pad = int(12 * k)
        al = np.pad(pic[..., 3], pad)
        paste(c, shadow(al, 5 * k, 7 * k, .62), x - pad, y - pad)
        paste(c, pic, x, y)
    return c
