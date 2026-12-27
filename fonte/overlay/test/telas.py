"""usage: telas.py <telas.json> <pictures folder> <game.png> <out folder> [label ...]
Paints what the pretend interface had on it (test_desenho.cpp) over a picture of a game."""
import json, os, sys
import numpy as np
from PIL import Image
src, pics, game, out = sys.argv[1:5]
want = sys.argv[5:]
os.makedirs(out, exist_ok=True)
cache = {}


def get(uri, w, h):
    key = (uri, w, h)
    if key not in cache:
        a = np.asarray(Image.open(os.path.join(pics, os.path.basename(uri))).convert("RGBA"), np.float32) / 255
        a = a.copy()
        a[..., :3] *= a[..., 3:]
        cache[key] = np.stack([np.asarray(Image.fromarray(np.ascontiguousarray(a[..., i])).resize((w, h), Image.LANCZOS)) for i in range(4)], -1)
    return cache[key]


back = Image.open(game).convert("RGB")
for line in open(src):
    d = json.loads(line)
    if want and d["label"] not in want:
        continue
    k = back.width / d["w"]
    c = np.asarray(back, np.float32) / 255
    c = c.copy()
    for uri, x, y, w, h, o in d["pics"]:
        if not uri:
            continue
        x0, y0 = int(round(x * k)), int(round(y * k))
        p = get(uri, max(1, int(round(w * k))), max(1, int(round(h * k)))) * o
        a, b = max(0, y0), max(0, x0)
        p = p[a - y0:, b - x0:][:c.shape[0] - a, :c.shape[1] - b]
        c[a:a + p.shape[0], b:b + p.shape[1]] = p[..., :3] + c[a:a + p.shape[0], b:b + p.shape[1]] * (1 - p[..., 3:])
    Image.fromarray((np.clip(c, 0, 1) * 255 + .5).astype(np.uint8)).save(os.path.join(out, d["label"] + ".png"))
