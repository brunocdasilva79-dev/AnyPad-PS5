"""AnyPad's controller in 3D (Blender as a module): height maps from forma.py, studio light, one
picture per state. usage: controle3d.py <out dir> <pixels per unit> <samples> [what ...]"""
import math
import os
import sys

import bpy
import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import forma as f

S = 0.01                                             # 100 units of the plan are 1 of Blender
COLORS = {"triangle": (0.10, 0.92, 0.55), "circle": (1.0, 0.16, 0.20), "cross": (0.16, 0.46, 1.0),
          "square": (1.0, 0.28, 0.78)}
ACCENT = (0.12, 0.50, 1.0)
PLAYER = ((0.08, 0.44, 1.0), (1.0, 0.13, 0.15), (0.05, 0.85, 0.36), (1.0, 0.22, 0.70))   # the light of each player
QUICK = bool(os.environ.get("QUICK"))
RES = 1.6 if QUICK else 0.5
BLACK_PAD = bool(os.environ.get("PRETO"))            # the black version of the controller


def srgb(c):
    c = np.asarray(c, float)
    return np.where(c <= 0.04045, c / 12.92, ((c + 0.055) / 1.055) ** 2.4)


# ------------------------------------------------------------------ blender helpers

def image(name, arr, color=True):
    """numpy (h, w, 3|4), 0..1 -> a Blender picture."""
    h, w = arr.shape[:2]
    im = bpy.data.images.new(name, w, h, alpha=False, float_buffer=False)
    im.colorspace_settings.name = "sRGB" if color else "Non-Color"
    px = np.ones((h, w, 4), np.float32)
    px[..., :3] = arr[::-1, :, :3]
    im.pixels.foreach_set(px.ravel())
    im.update()
    im.pack()
    return im


def material(name, base=(0.8, 0.8, 0.8), rough=0.4, coat=0.0, coat_rough=0.08, spec=0.5, metal=0.0, sss=0.0,
             tex=None, glow=None, bump=None, bump_strength=0.2):
    m = bpy.data.materials.new(name)
    m.use_nodes = True
    nt = m.node_tree
    b = nt.nodes["Principled BSDF"]
    b.inputs["Base Color"].default_value = (*base, 1)
    b.inputs["Roughness"].default_value = rough
    b.inputs["Coat Weight"].default_value = coat
    b.inputs["Coat Roughness"].default_value = coat_rough
    b.inputs["Specular IOR Level"].default_value = spec
    b.inputs["Metallic"].default_value = metal
    if sss:
        b.inputs["Subsurface Weight"].default_value = sss
        b.inputs["Subsurface Radius"].default_value = (0.06, 0.05, 0.05)
    b.inputs["Emission Strength"].default_value = 0
    if tex is not None:
        n = nt.nodes.new("ShaderNodeTexImage")
        n.image = tex
        nt.links.new(n.outputs[0], b.inputs["Base Color"])
    if glow is not None:                              # the mask of what shines, in colour
        n = nt.nodes.new("ShaderNodeTexImage")
        n.image = glow
        nt.links.new(n.outputs[0], b.inputs["Emission Color"])
    if bump is not None:
        n = nt.nodes.new("ShaderNodeTexImage")
        n.image = bump
        bn = nt.nodes.new("ShaderNodeBump")
        bn.inputs["Strength"].default_value = bump_strength
        bn.inputs["Distance"].default_value = 0.01
        nt.links.new(n.outputs[0], bn.inputs["Height"])
        nt.links.new(bn.outputs[0], b.inputs["Normal"])
    return m


def mesh(name, g, z, mat, floor=-90.0, drop=30.0):
    """A height map (units of the plan) as a mesh; points under the floor are dropped."""
    ny, nx = z.shape
    keep = z > floor
    k2 = keep.copy()                                  # keep one more ring, so that the edge reaches the floor
    k2[1:] |= keep[:-1]; k2[:-1] |= keep[1:]; k2[:, 1:] |= keep[:, :-1]; k2[:, :-1] |= keep[:, 1:]
    cell = k2[:-1, :-1] & k2[1:, :-1] & k2[:-1, 1:] & k2[1:, 1:]
    j, i = np.nonzero(cell)
    a = j * nx + i
    faces = np.stack([a, a + nx, a + nx + 1, a + 1], 1)
    used, inv = np.unique(faces, return_inverse=True)
    faces = inv.reshape(-1, 4)
    X, Y = g.X.ravel()[used], g.Y.ravel()[used]
    co = np.stack([(X - 500) * S, (315 - Y) * S, np.maximum(z.ravel()[used], floor - drop) * S], 1).astype(np.float32)
    me = bpy.data.meshes.new(name)
    me.vertices.add(len(co))
    me.vertices.foreach_set("co", co.ravel())
    me.loops.add(faces.size)
    me.loops.foreach_set("vertex_index", faces.ravel().astype(np.int32))
    me.polygons.add(len(faces))
    me.polygons.foreach_set("loop_start", np.arange(0, faces.size, 4, dtype=np.int32))
    me.polygons.foreach_set("use_smooth", np.ones(len(faces), bool))
    x0, y0, x1, y1 = g.box
    uv = me.uv_layers.new(name="uv")
    u = np.stack([(X - x0) / (x1 - x0), 1 - (Y - y0) / (y1 - y0)], 1).astype(np.float32)
    uv.data.foreach_set("uv", u[faces.ravel()].ravel())
    me.update(calc_edges=True)
    me.materials.append(mat)
    ob = bpy.data.objects.new(name, me)
    bpy.context.collection.objects.link(ob)
    return ob


def area(name, loc, aim, size, power, color=(1, 1, 1)):
    l = bpy.data.lights.new(name, "AREA")
    l.shape = "RECTANGLE"
    l.size, l.size_y = size
    l.energy = power
    l.color = color
    o = bpy.data.objects.new(name, l)
    o.location = loc
    from mathutils import Vector
    o.rotation_euler = (Vector(aim) - Vector(loc)).to_track_quat("-Z", "Y").to_euler()
    bpy.context.collection.objects.link(o)
    return o


# ------------------------------------------------------------------ the parts

G = f.Grid((f.X0, f.Y0, f.X1, f.Y1), RES)
print("grid", G.nx, G.ny, flush=True)


def sub(box):
    """A window of the big net, and its index."""
    i0 = max(0, int((box[0] - G.box[0]) / G.res)); i1 = min(G.nx, int((box[2] - G.box[0]) / G.res) + 2)
    j0 = max(0, int((box[1] - G.box[1]) / G.res)); j1 = min(G.ny, int((box[3] - G.box[1]) / G.res) + 2)
    g = object.__new__(f.Grid)
    g.res, g.nx, g.ny = G.res, i1 - i0, j1 - j0
    g.x, g.y = G.x[i0:i1], G.y[j0:j1]
    g.box = (g.x[0], g.y[0], g.x[-1], g.y[-1])
    g.X, g.Y = G.X[j0:j1, i0:i1], G.Y[j0:j1, i0:i1]
    return g, (slice(j0, j1), slice(i0, i1))


def box_of(p, pad=8):
    return p[:, 0].min() - pad, p[:, 1].min() - pad, p[:, 0].max() + pad, p[:, 1].max() + pad


def far(poly, grow=0.0):
    """Signed distance over the whole net, exact near the shape only (the rest is just 'far outside')."""
    g, at = sub(box_of(poly, 30 + grow))
    d = np.full(G.X.shape, -30.0)
    d[at] = np.maximum(g.sd(poly), -30)
    return d


def cut(z, d_hole, r, h):
    """The surface near a hole: rounded by r, h down, and gone inside it."""
    t = -d_hole
    return z - h * (1 - f.dome(t, r)) + np.minimum(t, 0) * 14


def raised(z, d, r, h):
    """A part that stands h above z, with an edge rounded by r, and falls straight down outside."""
    return z + h - h * (1 - f.dome(d, r)) + np.minimum(d, 0) * 30


body, black = f.both(f.BODY), f.both(f.BLACK)
touch = f.both(f.TOUCH)
d_body, d_black, d_touch = G.sd(body), G.sd(black), G.sd(touch)
X, Y = G.X, G.Y

# the whole front as one soft surface: round at the outline, almost flat in the middle, the handles
# bend away from the eye
soft = f.arc(np.maximum(d_body, 0), 100, 70)
Z = 78 * soft + 18 * soft * np.exp(-(((X - 500) / 420) ** 2 + ((Y - 220) / 260) ** 2))
Z -= 46 * f.smooth(400, 720, Y) + 14 * f.smooth(150, -20, Y)
out_ = np.minimum(d_body, 0)
Z += out_ * 3.2 - np.minimum(out_ + 3, 0) ** 2 * 1.4

ZT = Z                                                # the touchpad stands on the same surface
strips = {}
for side, sgn in (("l", 1), ("r", -1)):
    strips[side] = f.strip(side)
d_strip = np.maximum(far(strips["l"]), far(strips["r"]))
d_open = np.maximum(d_touch + 1.6, d_strip + 1.2)

keys = {k: f.dkey(k) for k in ("up", "right", "down", "left")}
d_keys = {k: far(p) for k, p in keys.items()}
d_face = {k: np.maximum(G.circle(c, f.FACE_R), -30) for k, c in f.FACES.items()}
d_create, d_options = far(f.CREATE), far(f.OPTIONS)
d_wells = np.maximum(G.circle(f.STICKS[0], 59), G.circle(f.STICKS[1], 59))
d_home = G.circle(f.HOME, 27)
mute = f.pill((500, 420), 44, 11)
d_mute = far(mute)

dish = f.smooth(0, 16, G.circle(f.DPAD, 97)) + f.smooth(0, 16, G.circle(f.FACE, 104))
Z_SHELL = Z - 5.5 * dish
shell = Z_SHELL.copy()
shell = cut(shell, d_black + 1.0, 6, 7)
shell = cut(shell, d_open, 5, 6)
for d in d_keys.values():
    shell = cut(shell, d + 2.6, 3, 3)
for d in d_face.values():
    shell = cut(shell, d + 2.8, 3, 3)
shell = cut(shell, np.maximum(d_create, d_options) + 2.0, 2.4, 2.4)

Z_BLACK = Z - 5
blk = Z_BLACK - 7 * (1 - f.dome(d_black - 0.9, 7)) + np.minimum(d_black - 0.9, 0) * 14
blk = cut(blk, d_open, 5, 6)
blk = cut(blk, d_wells, 3, 3)
blk = cut(blk, d_home + 1.8, 2.5, 2.5)
blk = cut(blk, d_mute + 1.6, 2, 2)
holes = [(500 + dx * 13, 300 + dy * 11.2) for dy, row in enumerate(((-2, -1, 0, 1, 2), (-1.5, -.5, .5, 1.5), (-1, 0, 1)))
         for dx in row]
for c in holes:
    d = 3.4 - np.hypot(X - c[0], Y - c[1])
    blk -= 9 * f.smooth(-1.0, 1.4, d)

if BLACK_PAD:
    m_shell = material("casca", srgb((.13, .135, .155)), .42, .25, .22, sss=0)
    m_touch = material("touch", srgb((.15, .155, .18)), .5, .12, .3)
    m_black = material("centro", srgb((.045, .047, .058)), .36, .25, .2)
else:
    m_shell = material("casca", srgb((.905, .915, .94)), .40, .30, .20, sss=.04)
    m_black = material("centro", srgb((.085, .09, .11)), .36, .30, .16)

scene = bpy.context.scene
for o in list(bpy.data.objects):
    bpy.data.objects.remove(o)

FLOOR = -92.0
obs = {}
obs["shell"] = mesh("shell", G, shell, m_shell, FLOOR)
g, at = sub(box_of(black, 6))
obs["black"] = mesh("black", g, np.where(d_black > -9, blk, -200)[at], m_black, FLOOR)

# touchpad, with fine dots that catch the light and AnyPad's mark
g, at = sub(box_of(touch, 6))
k = 3.0
tb = g.box
if BLACK_PAD:
    back, ink = (38, 39, 46), (92, 96, 112)
else:
    back, ink = (226, 229, 237), (163, 168, 184)
tex = f.paint(tb, k, [(p, ink) for p in f.logo((500, 158), 66)], back=back)
h, w = tex.shape[:2]
yy, xx = np.mgrid[0:h, 0:w] / k
pt = 7.0
dots = np.exp(-((((xx + (np.floor(yy / pt) % 2) * pt / 2) % pt) - pt / 2) ** 2 + ((yy % pt) - pt / 2) ** 2) / 1.6)
m_touch = material("touch", rough=.52, coat=.10, coat_rough=.35, tex=image("touch", tex),
                   bump=image("dots", np.repeat(dots[..., None], 3, 2).astype(np.float32), False), bump_strength=.35)
zt = ZT + 3.0 - 6 * (1 - f.dome(d_touch, 7)) + np.minimum(d_touch, 0) * 16 - 2.2 * f.smooth(40, 90, d_touch) * 0
obs["touch"] = mesh("touch", g, np.where(d_touch > -7, zt, -200)[at], m_touch, FLOOR)

# the light bar: two strips of milky plastic beside the touchpad
m_bar = material("barra", srgb((.50, .54, .64)), .30, .6, .15)
for s, p in strips.items():
    g, at = sub(box_of(p, 5))
    d = far(p)
    obs["bar_" + s] = mesh("bar_" + s, g, np.where(d > -4, ZT - 6 + 3 * f.dome(d, 5) + np.minimum(d, 0) * 10, -200)[at],
                           m_bar, FLOOR)

# d-pad and face buttons: glossy dark plastic with the marks inside
INKS = {"triangle": (62, 214, 156), "circle": (244, 92, 100), "cross": (92, 152, 255), "square": (240, 120, 205)}


marks_of = {}


def key(name, d, z, r, hgt, box, marks, ink, rough=.16, base=(26, 28, 36), extra=None):
    g, at = sub(box)
    solid, hole = marks
    marks_of[name] = (g.box, solid, hole)
    cb = g.box
    layers = [(p, ink) for p in solid] + [(p, base) for p in hole]
    tex = f.paint(cb, 5, layers, back=base)
    m = material(name, rough=rough, coat=1.0, coat_rough=.04, tex=image(name, tex))
    top = raised(z, d, r, hgt)
    if extra is not None:
        top = top + extra
    obs[name] = mesh(name, g, np.where(d > -5, top, -200)[at], m, FLOOR)
    return m


mats = {}
for n, d in d_keys.items():
    rr = np.hypot(X - f.DPAD[0], Y - f.DPAD[1])
    mats[n] = key(n, d, Z_SHELL - 1, 9, 9, box_of(keys[n], 6), f.symbol(n, None), (205, 210, 224),
                  extra=5 * f.smooth(18, 78, rr) - 1.5)
for n, d in d_face.items():
    c = f.FACES[n]
    rr = np.hypot(X - c[0], Y - c[1]) / f.FACE_R
    mats[n] = key(n, d, Z_SHELL - 2, 15, 13, (c[0] - 38, c[1] - 38, c[0] + 38, c[1] + 38), f.symbol(n, c), INKS[n],
                  extra=4 * np.clip(1 - rr ** 2, 0, 1))
for n, d, p in (("create", d_create, f.CREATE), ("options", d_options, f.OPTIONS)):
    mats[n] = key(n, d, Z_SHELL - 2, 6, 6.5, box_of(p, 6), ([], []), (0, 0, 0), .22, (34, 36, 45))
c = f.HOME
mats["ps"] = key("ps", d_home, Z_BLACK - 3, 6, 6, (c[0] - 34, c[1] - 34, c[0] + 34, c[1] + 34),
                 (f.logo((c[0], c[1] - .5), 31), []), (214, 219, 232), .25, (22, 23, 30),
                 extra=-2.5 * np.clip(1 - (np.hypot(X - c[0], Y - c[1]) / 27) ** 2, 0, 1))
mats["mute"] = key("mute", d_mute, Z_BLACK - 2, 5, 5, box_of(mute, 6), ([], []), (0, 0, 0), .3, (40, 42, 52))

# sticks: a ring around each well, the well, and the cap
m_ring = material("anel", srgb((.17, .18, .21)), .22, .8, .08, metal=.35)
m_well = material("poco", srgb((.030, .031, .038)), .55)
for s, c in zip("lr", f.STICKS):
    r = np.hypot(X - c[0], Y - c[1])
    g, at = sub((c[0] - 80, c[1] - 80, c[0] + 80, c[1] + 80))
    d = 7.0 - np.abs(r - 65)
    zr = float(Z_BLACK[int((c[1] - f.Y0) / RES), int((c[0] - f.X0) / RES)])
    obs["ring_" + s] = mesh("ring_" + s, g, np.where(d > -3, Z_BLACK - 2 + 9.5 * f.dome(d, 7) + np.minimum(d, 0) * 16, -200)[at],
                            m_ring, FLOOR)
    obs["well_" + s] = mesh("well_" + s, g, np.where(r < 61, zr - 40 + 22 * (r / 60) ** 4, -200)[at], m_well, FLOOR)

RUB = (.155, .16, .185) if not BLACK_PAD else (.12, .123, .14)
m_cap = material("borracha", srgb(RUB), .44, .25, .30)
m_dish = m_cap
for s, c in zip("lr", f.STICKS):
    gg = f.Grid((c[0] - 56, c[1] - 56, c[0] + 56, c[1] + 56), RES * .5)
    dx, dy = gg.X - c[0], gg.Y - c[1]
    r, th = np.hypot(dx, dy), np.arctan2(dy, dx)
    zr = float(Z_BLACK[int((c[1] - f.Y0) / RES), int((c[0] - f.X0) / RES)])
    top = 13 - 8.5 * (1 - f.smooth(5, 34, r))
    knurl = .55 * np.sin(th * 80) * f.smooth(37, 39, r) * f.smooth(47.5, 45.5, r)
    groove = -1.6 * np.exp(-((r - 35.5) / 1.1) ** 2)
    z = zr + 20 + top * f.dome(48 - r, 8) + knurl + groove + np.minimum(48 - r, 0) * 30
    obs["cap_" + s] = mesh("cap_" + s, gg, np.where(r < 51, z, -200), m_cap, zr - 20)
    d = 1.5 - np.abs(r - 35.5)                        # a thin ring of light: L3/R3
    mr = material("luz_" + s, srgb((.10, .11, .13)), .3, .5)
    obs["led_" + s] = mesh("led_" + s, gg, np.where(d > -.4, zr + 20 + 11.4 + .6 * f.dome(d, 1.5), -200), mr, zr + 29, 1)
    mats[s + "3"] = mr

# bumpers and triggers: behind the body, only their tops show
trig_words = {}
for n, d0, base_z, hgt, rad, deg in (("l1", f.L1, -52, 40, 30, 72), ("l2", f.L2, -98, 46, 40, 72)):
    for side in "lr":
        p = f.trigger(side + n[1])
        d = far(p, 60)
        g0, at0 = sub(box_of(p, 6))
        d = np.full(G.X.shape, -30.0)
        d[at0] = g0.sd(p)
        nm = side + n[1]
        word = f.paint(g0.box, 5, [])
        base = (30, 32, 41) if n == "l1" else (24, 26, 34)
        # the name, drawn by Pillow with the page's own typeface
        from PIL import Image, ImageDraw, ImageFont
        hh, ww = word.shape[:2]
        im = Image.new("RGB", (ww, hh), base)
        gl = Image.new("RGB", (ww, hh), (0, 0, 0))
        cx = 229 if n == "l1" else 221
        cy = 26 if n == "l1" else -29
        if side == "r":
            cx = 1000 - cx
        size = 18 if n == "l1" else 25
        font = ImageFont.truetype(os.environ.get("FONTE", "/usr/share/fonts/opentype/inter/Inter-Bold.otf"), int(size * 5))
        pos = ((cx - g0.box[0]) * 5, (cy - g0.box[1]) * 5)
        ImageDraw.Draw(im).text(pos, nm.upper(), font=font, fill=(176, 182, 200), anchor="mm")
        ImageDraw.Draw(gl).text(pos, nm.upper(), font=font, fill=(255, 255, 255), anchor="mm")
        m = material(nm, rough=.30, coat=.6, coat_rough=.12, tex=image(nm, np.asarray(im, np.float32) / 255))
        trig_words[nm] = (g0.box, np.asarray(gl, np.float32) / 255)
        z = base_z + hgt * f.arc(np.maximum(d, 0), rad, deg) + np.minimum(d, 0) * 2.6 - np.minimum(d + 3, 0) ** 2 * 2
        obs[nm] = mesh(nm, g0, np.where(d > -5, z, -300)[at0], m, FLOOR - 40)
        mats[nm] = m

# what is outside stays transparent: a plane that only the camera sees cuts every part at one height
bpy.ops.mesh.primitive_plane_add(size=40, location=(0, 0, -200 * S))
hold = bpy.context.object
hold.is_holdout = True
for a in ("visible_diffuse", "visible_glossy", "visible_transmission", "visible_volume_scatter", "visible_shadow"):
    setattr(hold, a, False)

# ------------------------------------------------------------------ light and camera
wd = bpy.data.worlds.new("w")
scene.world = wd
wd.use_nodes = True
nt = wd.node_tree
bg = nt.nodes["Background"]
bg.inputs[0].default_value = (.60, .68, .85, 1)
bg.inputs[1].default_value = .32
area("principal", (-1.5, 8.5, 9.0), (0, 0.4, 0), (11, 4.5), 1050, (1, .985, .97))
area("cheia", (0, -5.5, 12), (0, -.5, 0), (12, 5), 190, (.86, .91, 1))
area("esq", (-11, 1.0, 3.2), (-1, 0, 0), (2.2, 8), 380, (.72, .84, 1))
area("dir", (11, 1.0, 3.2), (1, 0, 0), (2.2, 8), 380, (.86, .82, 1))

cam = bpy.data.cameras.new("cam")
cam.type = "ORTHO"
cam.ortho_scale = (f.X1 - f.X0) * S
co = bpy.data.objects.new("cam", cam)
co.location = (0, 0, 20)
bpy.context.collection.objects.link(co)
scene.camera = co

out, ppu, spp = sys.argv[1], float(sys.argv[2]), int(sys.argv[3])
what = sys.argv[4:] or ["corpo", "pecas"]
os.makedirs(out, exist_ok=True)
r = scene.render
r.engine = "CYCLES"
r.resolution_x, r.resolution_y = int(1040 * ppu), int(780 * ppu)
r.film_transparent = True
r.image_settings.file_format = "PNG"
r.image_settings.color_mode = "RGBA"
r.image_settings.color_depth = "8"
scene.cycles.device = "CPU"
scene.cycles.samples = spp
scene.cycles.use_adaptive_sampling = False
scene.cycles.use_denoising = True
scene.cycles.denoiser = "OPENIMAGEDENOISE"
scene.cycles.max_bounces = 6
scene.cycles.seed = 7
scene.view_settings.view_transform = os.environ.get("VISTA", "Khronos PBR Neutral")
scene.view_settings.look = os.environ.get("LOOK", "None")
scene.view_settings.exposure = float(os.environ.get("EXPO", "0.0"))


def shine(m, color, power, name=None):
    """Light a material; with a name, the button's body gets the colour and its mark turns white."""
    nt = m.node_tree
    b = nt.nodes["Principled BSDF"]
    for l in list(b.inputs["Emission Color"].links):
        nt.links.remove(l)
    b.inputs["Emission Color"].default_value = (*srgb(color), 1)
    if name in marks_of:
        box, solid, hole = marks_of[name]
        c = tuple(int(255 * v) for v in color)
        n = nt.nodes.new("ShaderNodeTexImage")
        n.image = image(name + "_lit", f.paint(box, 5, [(p, (255, 255, 255)) for p in solid] + [(p, c) for p in hole],
                                               back=c))
        nt.links.new(n.outputs[0], b.inputs["Emission Color"])
    b.inputs["Emission Strength"].default_value = power


def dark(m):
    m.node_tree.nodes["Principled BSDF"].inputs["Emission Strength"].default_value = 0


def region(box):
    if box is None:
        r.use_border = r.use_crop_to_border = False
        return
    r.use_border = r.use_crop_to_border = True
    r.border_min_x, r.border_max_x = (box[0] - f.X0) / 1040, (box[2] - f.X0) / 1040
    r.border_min_y, r.border_max_y = 1 - (box[3] - f.Y0) / 780, 1 - (box[1] - f.Y0) / 780


def shoot(name):
    r.filepath = os.path.join(out, name + ".png")
    bpy.ops.render.render(write_still=True)
    print("ok", name, flush=True)


CAPS = [n for n in obs if n.startswith(("cap_", "led_"))]
TRIG = ["l1", "r1", "l2", "r2"]


def show(what, gone=()):
    """Only `what` is seen (the rest still makes shade); `gone` is not there at all."""
    for n, o in obs.items():
        o.hide_render = n in gone
        o.visible_camera = n in what


def lower(names, units):
    for n in names:
        obs[n].location.z = -units * S


BAR = 1.35
bar_off = tuple(m_bar.node_tree.nodes["Principled BSDF"].inputs["Base Color"].default_value)


def bars(color):
    """The light bars: milky plastic when off; the light's own colour when on."""
    b = m_bar.node_tree.nodes["Principled BSDF"].inputs["Base Color"]
    b.default_value = (*srgb([.12 * v for v in color]), 1) if color else bar_off
    if color:
        shine(m_bar, color, BAR)
    else:
        dark(m_bar)


body = [n for n in obs if n not in CAPS and n not in TRIG]
if "tudo" in what:                                    # a look at everything together
    region(None)
    show(list(obs))
    bars(PLAYER[0])
    shine(mats["cross"], COLORS["cross"], 1.25, "cross")
    shine(mats["l3"], ACCENT, 2.2)
    shoot("tudo")
    for m in (mats["cross"], mats["l3"]):
        dark(m)
    bars(None)
if "corpo" in what:
    region(None)
    show(body, CAPS)
    shoot("corpo")
GRID = 0.25                                           # crops start on every fourth unit of the plan
todo = [w for w in what if w not in ("tudo", "corpo")]
if "pecas" in todo:
    todo = TRIG + ["l3", "r3", "touch", "luz"] + list(f.KEYS)
for w in todo:
    if w == "luz":
        for side in "lr":
            region(f.crop_box("luz_" + side, GRID))
            show(body, CAPS)
            for i, c in enumerate(PLAYER):
                bars(c)
                shoot("luz%d_%s" % (i + 1, side))
            bars(None)
        continue
    region(f.crop_box(w, GRID))
    if w in TRIG:
        show([w], CAPS)
        shoot(w)
        shine(mats[w], ACCENT, 1.1)
        b = mats[w].node_tree.nodes["Principled BSDF"]
        g0, word = trig_words[w]
        n = mats[w].node_tree.nodes.new("ShaderNodeTexImage")
        n.image = image(w + "_lit", word * np.array([1, 1, 1], np.float32) + (1 - word) * np.array(ACCENT, np.float32))
        mats[w].node_tree.links.new(n.outputs[0], b.inputs["Emission Color"])
        shoot(w + "_on")
        dark(mats[w])
    elif w in ("l3", "r3"):
        show(["cap_" + w[0], "led_" + w[0]])
        shoot(w)
        shine(mats[w], ACCENT, 2.4)
        lower(["cap_" + w[0], "led_" + w[0]], 5)
        shoot(w + "_on")
        dark(mats[w])
        lower(["cap_" + w[0], "led_" + w[0]], 0)
    elif w == "touch":
        show(body, CAPS)
        lower(["touch"], 2.5)
        shine(m_touch, ACCENT, .42)
        shoot(w + "_on")
        dark(m_touch)
        lower(["touch"], 0)
    else:
        show(body, CAPS)
        lower([w], 5)
        shine(mats[w], COLORS.get(w, ACCENT), 1.25, w)
        shoot(w + "_on")
        dark(mats[w])
        lower([w], 0)
