"""The shapes of AnyPad's controller: every part is drawn as a path in a 1000-wide plan
(y goes down, the left half is mirrored) and becomes a height map for controle3d.py.
Our own drawing, made for AnyPad; nothing here comes from a photo or from someone's art."""
import math
import re

import numpy as np
from PIL import Image, ImageDraw
from scipy.spatial import cKDTree

X0, Y0, X1, Y1 = -20.0, -75.0, 1020.0, 705.0          # the plan: 1040 x 780 (4:3)

BODY = ("M500 50 H330 C292 50 262 43 233 45 C168 49 126 72 96 118 C60 176 34 262 18 354 "
        "C4 438 2 520 14 580 C27 645 64 690 112 690 C158 690 188 660 210 616 C230 574 244 528 268 494 "
        "C286 468 312 458 346 458 H500")
BLACK = ("M500 225 H352 L340 244 C300 266 262 298 245 350 C233 388 236 430 238 474 C240 526 228 574 200 634 "
         "C193 649 186 660 176 672 L230 690 L300 520 L500 520")
TOUCH = "M500 49 H337 Q317 49 319.5 70 L342 239 Q345 262 368 264 Q430 270 500 270"
L1 = "M104 150 C102 92 138 22 202 7 C241 -1 284 1 304 13 Q315 20 315 36 V120 L300 150"
L2 = "M126 90 C122 20 136 -43 180 -56 C214 -65 262 -64 283 -51 Q297 -42 299 -16 L304 90"

STICKS = ((346.0, 366.0), (654.0, 366.0))
DPAD = (190.0, 212.0)
FACE = (810.0, 212.0)
STEP = 61.0                                          # from the middle of the cross to each button
HOME = (500.0, 368.0)


def _bez(p, t):
    p = np.asarray(p, float)
    n = len(p) - 1
    return sum(math.comb(n, i) * (1 - t)[:, None] ** (n - i) * t[:, None] ** i * p[i] for i in range(n + 1))


def path(d, step=0.6):
    """Points along an absolute M L H V C Q path."""
    out, cur = [], None
    for cmd, args in re.findall(r"([MLHVCQZ])([^MLHVCQZ]*)", d):
        v = [float(x) for x in re.findall(r"-?\d+\.?\d*", args)]
        if cmd == "M":
            cur = (v[0], v[1])
            out.append(np.array([cur]))
            v = v[2:]
            cmd = "L"
        if cmd == "H":
            pts = [((x, None),) for x in v]
        elif cmd == "V":
            pts = [((None, y),) for y in v]
        else:
            k = {"L": 1, "Q": 2, "C": 3, "Z": 1}[cmd]
            pts = [tuple((v[i + 2 * j], v[i + 2 * j + 1]) for j in range(k)) for i in range(0, len(v), 2 * k)]
        for seg in pts:
            seg = [(cur[0] if x is None else x, cur[1] if y is None else y) for x, y in seg]
            ctl = [cur] + seg
            length = sum(math.dist(a, b) for a, b in zip(ctl, ctl[1:]))
            n = max(2, int(length / step))
            out.append(_bez(ctl, np.linspace(0, 1, n + 1)[1:]))
            cur = seg[-1]
    return np.concatenate(out)


def mirror(p):
    q = p.copy()
    q[:, 0] = 1000 - q[:, 0]
    return q


def both(d):
    """A path of the left half that starts and ends on the middle line: the whole shape."""
    p = path(d)
    return np.concatenate([p, mirror(p)[::-1]])


def close(p):
    return np.concatenate([p, p[:1]])


def dense(p, step=0.25):
    p = close(p)
    seg = np.hypot(*np.diff(p, axis=0).T)
    s = np.concatenate([[0], np.cumsum(seg)])
    t = np.arange(0, s[-1], step)
    return np.stack([np.interp(t, s, p[:, 0]), np.interp(t, s, p[:, 1])], 1)


class Grid:
    """A regular net of points over a box of the plan."""

    def __init__(self, box, res):
        self.box, self.res = box, res
        x0, y0, x1, y1 = box
        self.nx, self.ny = int(round((x1 - x0) / res)) + 1, int(round((y1 - y0) / res)) + 1
        self.x = np.linspace(x0, x1, self.nx)
        self.y = np.linspace(y0, y1, self.ny)
        self.X, self.Y = np.meshgrid(self.x, self.y)

    def sd(self, poly):
        """Signed distance to a closed shape: positive inside."""
        d, _ = cKDTree(dense(poly)).query(np.stack([self.X.ravel(), self.Y.ravel()], 1), workers=-1)
        ss = 3
        im = Image.new("L", (self.nx * ss, self.ny * ss))
        x0, y0 = self.box[:2]
        k = ss / self.res
        ImageDraw.Draw(im).polygon([((x - x0) * k + ss / 2, (y - y0) * k + ss / 2) for x, y in poly], fill=255)
        inside = np.asarray(im)[ss // 2::ss, ss // 2::ss] > 127
        return np.where(inside, 1, -1) * d.reshape(self.X.shape)

    def circle(self, c, r):
        return r - np.hypot(self.X - c[0], self.Y - c[1])


def rounded(pts, r, n=14):
    """A polygon with every corner rounded by r."""
    out = []
    m = len(pts)
    for i in range(m):
        a, b, c = (np.array(pts[(i + k) % m], float) for k in (-1, 0, 1))
        u, v = (a - b) / np.linalg.norm(a - b), (c - b) / np.linalg.norm(c - b)
        ang = math.acos(np.clip(u @ v, -1, 1))
        rr = r[i] if isinstance(r, (list, tuple)) else r
        t = min(rr / math.tan(ang / 2), 0.49 * np.linalg.norm(a - b), 0.49 * np.linalg.norm(c - b))
        p, q = b + u * t, b + v * t
        out.append(_bez([p, b, q], np.linspace(0, 1, n)))
    return np.concatenate(out)


def dome(d, r):
    """Quarter circle: 0 at the edge, 1 from r inwards."""
    t = np.clip(d / r, 0, 1)
    return np.sqrt(np.clip(1 - (1 - t) ** 2, 0, 1))


def arc(d, r, deg=68.0):
    """Like dome(), but the edge leans deg instead of falling straight down: a clean outline."""
    s = math.sin(math.radians(deg))
    c = math.sqrt(1 - s * s)
    t = np.clip(d / r, 0, 1)
    return (np.sqrt(1 - (s * (1 - t)) ** 2) - c) / (1 - c)


def smooth(a, b, x):
    t = np.clip((x - a) / (b - a), 0, 1)
    return t * t * (3 - 2 * t)


def dkey(which):
    """One key of the d-pad: a rounded arrow that points to the middle."""
    w, tip, near, far = 23.0, 9.0, 24.0, 80.0
    pts = [(0, -tip), (w, -near - 6), (w, -far), (-w, -far), (-w, -near - 6)]
    p = rounded(pts, [3, 7, 11, 11, 7])
    a = {"up": 0, "right": 90, "down": 180, "left": 270}[which] * math.pi / 180
    q = np.stack([p[:, 0] * math.cos(a) - p[:, 1] * math.sin(a), p[:, 0] * math.sin(a) + p[:, 1] * math.cos(a)], 1)
    return q + np.array(DPAD)


def pill(c, w, h, deg=0.0, n=40):
    r = min(w, h) / 2
    a = np.linspace(0, 2 * math.pi, 4 * n, endpoint=False)
    p = np.stack([np.cos(a) * r, np.sin(a) * r], 1)
    p[:, 0] += np.sign(p[:, 0]) * (w / 2 - r)
    p[:, 1] += np.sign(p[:, 1]) * (h / 2 - r)
    t = math.radians(deg)
    return np.stack([p[:, 0] * math.cos(t) - p[:, 1] * math.sin(t) + c[0],
                     p[:, 0] * math.sin(t) + p[:, 1] * math.cos(t) + c[1]], 1)


CREATE = pill((284, 92), 17, 42, -6.4)
OPTIONS = pill((716, 92), 17, 42, 6.4)
FACES = {"triangle": (FACE[0], FACE[1] - STEP), "circle": (FACE[0] + STEP, FACE[1]),
         "cross": (FACE[0], FACE[1] + STEP), "square": (FACE[0] - STEP, FACE[1])}
FACE_R = 31.0


def logo(c, w):
    """AnyPad's mark: two slanted strokes and a dot. Shapes in the plan, w wide."""
    k = w / 28.0
    a = [(166, 86), (176, 69), (182, 69), (172, 86)]
    b = [(176, 86), (184, 72), (194, 86), (188, 86), (184, 80), (181, 86)]
    f = lambda p: np.array([((x - 180) * k + c[0], (y - 77) * k + c[1]) for x, y in p])
    t = np.linspace(0, 2 * math.pi, 48, endpoint=False)
    dot = np.stack([187 + 1.95 * np.cos(t), 69.2 + 1.95 * np.sin(t)], 1)
    return [f(a), f(b), f(dot)]


def symbol(name, c, s=1.0):
    """The marks on the buttons, as closed shapes (outer, holes)."""
    x, y = c or (0, 0)
    if name == "triangle":
        r = 16.5 * s
        out = rounded([(x + r * math.sin(a), y + 2 - r * math.cos(a)) for a in (0, 2 * math.pi / 3, 4 * math.pi / 3)], 1.4)
        r = 9.0 * s
        inn = rounded([(x + r * math.sin(a), y + 2 - r * math.cos(a)) for a in (0, 2 * math.pi / 3, 4 * math.pi / 3)], 0.8)
        return [out], [inn]
    if name == "circle":
        a = np.linspace(0, 2 * math.pi, 120, endpoint=False)
        ring = lambda r: np.stack([x + r * np.cos(a), y + r * np.sin(a)], 1)
        return [ring(14.6 * s)], [ring(10.7 * s)]
    if name == "square":
        q = lambda r, k: rounded([(x - r, y - r), (x + r, y - r), (x + r, y + r), (x - r, y + r)], k)
        return [q(13.2 * s, 2.0)], [q(9.3 * s, 1.0)]
    if name == "cross":
        return [pill(c, 35 * s, 4.1 * s, 45), pill(c, 35 * s, 4.1 * s, -45)], []
    dx, dy = {"up": (0, -1), "down": (0, 1), "left": (-1, 0), "right": (1, 0)}[name]
    x, y = DPAD[0] + dx * 60, DPAD[1] + dy * 60
    r = 9.0
    pts = [(x + dx * r, y + dy * r), (x - dx * r * .62 + dy * r * .98, y - dy * r * .62 + dx * r * .98),
           (x - dx * r * .62 - dy * r * .98, y - dy * r * .62 - dx * r * .98)]
    return [rounded(pts, 1.4)], []


def mask(polys, box, scale, ss=6):
    """How much of each pixel is inside any of the shapes (0..1): the exact outline of a picture."""
    x0, y0, x1, y1 = box
    w, h = int(round((x1 - x0) * scale)), int(round((y1 - y0) * scale))
    im = Image.new("L", (w * ss, h * ss))
    k = scale * ss
    for p in polys:
        ImageDraw.Draw(im).polygon([((x - x0) * k, (y - y0) * k) for x, y in p], fill=255)
    a = np.asarray(im, np.float32).reshape(h, ss, w, ss).mean((1, 3)) / 255
    return a


def paint(box, scale, layers, ss=3, mode="RGB", back=(0, 0, 0)):
    """Flat colours painted from shapes: [(shape, colour)] -> array (h, w, 3) in 0..1."""
    x0, y0, x1, y1 = box
    w, h = int(round((x1 - x0) * scale)), int(round((y1 - y0) * scale))
    im = Image.new(mode, (w * ss, h * ss), back)
    d = ImageDraw.Draw(im)
    k = scale * ss
    for poly, col in layers:
        d.polygon([((x - x0) * k, (y - y0) * k) for x, y in poly], fill=col)
    return np.asarray(im.resize((w, h), Image.LANCZOS), np.float32) / 255


# ------------------------------------------------------------------ the pictures: what each one shows

def strip(side):
    """One light bar, beside the touchpad."""
    p = rounded([(303, 60), (322, 52), (349, 250), (331, 253)], [7, 3, 3, 8])
    return p if side == "l" else mirror(p)[::-1]


def trigger(name):
    p = path(L1 if name[1] == "1" else L2)
    return p if name[0] == "l" else mirror(p)[::-1]


def outline(name):
    """The shape of a part, in the plan."""
    if name in ("up", "right", "down", "left"):
        return dkey(name)
    if name in FACES or name == "ps":
        c, r = (FACES[name], FACE_R) if name in FACES else (HOME, 27.0)
        a = np.linspace(0, 2 * math.pi, 240, endpoint=False)
        return np.stack([c[0] + r * np.cos(a), c[1] + r * np.sin(a)], 1)
    if name in ("l3", "r3"):
        c = STICKS["lr".index(name[0])]
        a = np.linspace(0, 2 * math.pi, 240, endpoint=False)
        return np.stack([c[0] + CAP_R * np.cos(a), c[1] + CAP_R * np.sin(a)], 1)
    if name in ("l1", "r1", "l2", "r2"):
        return trigger(name)
    return {"create": lambda: CREATE, "options": lambda: OPTIONS, "touch": lambda: both(TOUCH),
            "body": lambda: both(BODY), "luz_l": lambda: strip("l"), "luz_r": lambda: strip("r")}[name]()


CAP_R = 48.5
KEYS = ("up", "right", "down", "left", "triangle", "circle", "cross", "square", "create", "options", "ps")
FEATHER = {"touch": (4, 14), "luz_l": (9, 34), "luz_r": (9, 34)}  # full up to a, gone at b (units outside)


def feather(name):
    return FEATHER.get(name, (7, 24))


def crop_box(name, scale):
    """The box of a part's picture, on whole pixels of every size we export (a multiple of 1/scale)."""
    p = outline(name)
    pad = feather(name)[1] if name not in ("l1", "r1", "l2", "r2", "l3", "r3") else 3
    q = 1.0 / scale
    lo = [math.floor((v - o) / q) * q + o for v, o in zip(p.min(0) - pad, (X0, Y0))]
    hi = [math.ceil((v - o) / q) * q + o for v, o in zip(p.max(0) + pad, (X0, Y0))]
    lo = [max(lo[0], X0), max(lo[1], Y0)]
    hi = [min(hi[0], X1), min(hi[1], Y1)]
    return (*lo, *hi)
