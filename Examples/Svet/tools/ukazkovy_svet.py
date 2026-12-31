"""Maly ukazkovy svet pro Examples/Svet: vsechno je vypoctene, nic stazeneho.

Udoli s jezerem, les ze tri druhu stromu (risen/risentrees.py s vlastnimi
parametry), trava, kameny, chata a dve pochodne; k tomu pocasi, denni doba a obloha
(pocasi.txt, popis v Examples/Svet/src/Weather.h). Vysledek je v gitu ve slozce
data/ukazkovy_svet, proto ma jen nekolik MB. Stejne seminko = stejny svet.

Pouziti (z korene repa, potrebuje numpy a Pillow):
  python Examples/Svet/tools/ukazkovy_svet.py data/ukazkovy_svet
Cilova slozka nesmi existovat (nic se neprepisuje).
"""
import math
import os
import random
import struct
import sys

import numpy as np
from PIL import Image, ImageDraw

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), 'risen'))
sys.dont_write_bytecode = True
import risentrees  # noqa: E402

SIZE = 384.0        # strana sveta v metrech, stred v pocatku
CELLS = 128         # ctverecku terenu na stranu (3 m)
PIECES = 8          # kusu terenu na stranu, at jde odrezavat
WATER = 0.0         # hladina jezera
TREE_NEAR = 55.0    # do teto vzdalenosti cely strom, dal dva obdelniky se siluetou
rng = np.random.default_rng(20261230)
rnd = random.Random(20261230)


# ---- sum a textury ----

def noise(n, power, low=1.0, high=1e9):
    """opakovatelny sum n x n v rozsahu 0..1: nahodna spektra ~ 1 / f^power"""
    f = np.hypot(np.fft.fftfreq(n)[:, None], np.fft.fftfreq(n)[None, :]) * n
    with np.errstate(divide='ignore'):
        a = np.where((f >= low) & (f <= high), f ** -power, 0.0)
    v = np.fft.ifft2(np.fft.fft2(rng.standard_normal((n, n))) * a).real
    lo, hi = np.quantile(v, (0.005, 0.995))
    return np.clip((v - lo) / (hi - lo), 0, 1)


def ramp(t, *colors):
    """barva mezi zadanymi barvami podle t 0..1"""
    c = np.array(colors, float)
    x = np.clip(t, 0, 1) * (len(c) - 1)
    i = np.minimum(x.astype(int), len(c) - 2)
    return c[i] + (c[i + 1] - c[i]) * (x - i)[..., None]


def save(name, rgb, alpha=None):
    """bez pruhlednosti JPEG (desetina velikosti), s ni PNG"""
    a = np.clip(rgb, 0, 255).astype(np.uint8)
    if alpha is None:
        Image.fromarray(a).save(os.path.join(OUT, name + '.jpg'), quality=86)
        return name + '.jpg'
    a = np.dstack([a, np.clip(alpha, 0, 255).astype(np.uint8)])
    Image.fromarray(a, 'RGBA').save(os.path.join(OUT, name + '.png'), optimize=True)
    return name + '.png'


def bumps(texture, h, depth):
    """mapa vysek 0..1 k texture; depth = metry reliefu / metry na sirku textury"""
    a = (np.clip(h, 0, 1) * 255).astype(np.uint8)
    name = texture.split('.')[0] + '_vyska.jpg'
    Image.fromarray(a).convert('RGB').save(os.path.join(OUT, name), quality=80)
    BUMPS.append('bump %g %s %s' % (depth, name, texture))


BUMPS = []


def ground_textures():
    n = 512
    blades = np.zeros((n, n))
    for _ in range(26000):      # kratke tahy stebel, pres okraj navazuji
        x, y, a = rng.uniform(0, n), rng.uniform(0, n), rng.normal(-1.57, 0.7)
        level = rng.uniform(-1, 1)
        for s in range(rng.integers(4, 11)):
            blades[int(y + math.sin(a) * s) % n, int(x + math.cos(a) * s) % n] = level
    t = 0.45 * noise(n, 1.2) + 0.25 * noise(n, 0.5) + 0.15 + 0.17 * blades
    grass = save('trava', ramp(t, (38, 52, 20), (72, 94, 34), (112, 128, 56), (150, 152, 84)))
    bumps(grass, 0.75 * t + 0.25 * blades, 0.006)

    layers = np.sin((np.arange(n)[:, None] / n * 7 + noise(n, 1.8) * 1.6) * 2 * math.pi) * 0.5 + 0.5
    cracks = np.abs(noise(n, 1.35) - 0.5) * 2
    t = 0.45 * noise(n, 1.0) + 0.2 * layers + 0.35 * np.clip(cracks * 4, 0, 1)
    rock = save('skala', ramp(t, (48, 46, 44), (104, 101, 96), (142, 138, 130), (176, 172, 162)))
    bumps(rock, t, 0.03)

    pebbles = np.clip((noise(n, 0.3, 14, 60) - 0.62) * 5, 0, 1)
    t = 0.5 * noise(n, 1.1) + 0.3 * noise(n, 0.2) + 0.3 * pebbles
    sand = save('pisek', ramp(t, (92, 74, 52), (136, 112, 80), (168, 146, 110), (190, 176, 150)))
    bumps(sand, t, 0.01)
    return grass, rock, sand


def bark_texture(name, colors, stretch):
    n = 256
    v = noise(n, 0.9)
    v = np.stack([np.roll(v[(np.arange(n) // stretch)], 0, 0)[:, i] for i in range(n)], 1)
    v = 0.7 * v + 0.3 * noise(n, 0.6)
    bumps(name + '.jpg', v, 0.05)
    return save(name, ramp(v, *colors))


def leaf_atlas(name, kind):
    """dva obrazky vedle sebe: vetvicka shora (u 0..0.5) a pas podel vetve (0.5..1)"""
    s = 4
    im = Image.new('RGBA', (256 * s, 128 * s), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)

    def color(k):
        base = {'smrk': (34, 58, 30), 'list': (66, 96, 30), 'briza': (110, 128, 46)}[kind]
        f = k * rnd.uniform(0.75, 1.3)
        return tuple(int(min(255, c * f)) for c in base) + (255,)

    def leaf(x, y, a, length, width, k):
        if kind == 'smrk':
            d.line([x, y, x + math.cos(a) * length, y + math.sin(a) * length], fill=color(k), width=int(width))
            return
        c, q = math.cos(a), math.sin(a)
        pts = []
        for t, w in ((0, 0), (.25, .75), (.55, 1), (.8, .6), (1, 0), (.8, -.6), (.55, -1), (.25, -.75)):
            pts.append((x + c * length * t - q * width * w, y + q * length * t + c * width * w))
        d.polygon(pts, fill=color(k))
        d.line([pts[0], pts[4]], fill=color(k * 0.7), width=s)

    def twig(x, y, a, length, depth):
        n = 34 if kind == 'smrk' else 9
        ex, ey = x + math.cos(a) * length, y + math.sin(a) * length
        d.line([x, y, ex, ey], fill=(62, 48, 32, 255), width=2 * s if depth else 3 * s)
        for i in range(n):
            t = (i + 1) / n
            px, py = x + (ex - x) * t, y + (ey - y) * t
            for side in (-1, 1):
                b = a + side * rnd.uniform(0.6, 1.1)
                if kind == 'smrk':
                    leaf(px, py, b, s * rnd.uniform(6, 10) * (1.1 - 0.4 * t), 1.6 * s, 0.8 + 0.5 * t)
                else:
                    leaf(px, py, b, s * rnd.uniform(13, 19), s * rnd.uniform(3.6, 5.2), 0.75 + 0.5 * t)
        if depth:
            for i in range(5 if kind == 'smrk' else 3):
                t = 0.15 + 0.17 * i if kind == 'smrk' else 0.2 + 0.25 * i
                for side in (-1, 1):
                    twig(x + (ex - x) * t, y + (ey - y) * t, a + side * 0.75, length * (0.52 - 0.4 * t * t), 0)

    twig(64 * s, 124 * s, -math.pi / 2, 100 * s, 1)
    twig(192 * s, 126 * s, -math.pi / 2, 108 * s, 1)
    im = im.resize((256, 128), Image.LANCZOS)
    a = np.asarray(im).astype(float)
    return save(name, *padded(a))


def blurred(x, r):
    """prumer ctverce o strane 2r + 1"""
    for axis in (0, 1):
        side = [(r + 1, r) if k == axis else (0, 0) for k in (0, 1)]
        c = np.cumsum(np.pad(x, side), axis)
        n = x.shape[axis]
        x = (np.take(c, np.arange(2 * r + 1, n + 2 * r + 1), axis) - np.take(c, np.arange(n), axis)) / (2 * r + 1)
    return x


def padded(a):
    """barva pruhlednych mist = okolni barva, jinak by okraj po zmenseni tmavl"""
    rgb, alpha = a[..., :3], a[..., 3]
    w = alpha / 255.0
    fill, weight = rgb * w[..., None], w
    for r in (2, 6, 20, 60):
        near = np.dstack([blurred(rgb[..., i] * w, r) for i in range(3)])
        nw = blurred(w, r)
        miss = weight < 0.02
        fill[miss] = near[miss]
        weight = np.where(miss, nw, weight)
    return fill / np.maximum(weight, 1e-3)[..., None], alpha


def tuft_texture():
    s = 4
    im = Image.new('RGBA', (128 * s, 64 * s), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    for _ in range(170):
        x, lean, h = rnd.uniform(6, 122), rnd.gauss(0, 9), rnd.uniform(18, 60)
        k = rnd.uniform(0.7, 1.35)
        c = tuple(int(v * k) for v in rnd.choice([(74, 96, 34), (98, 114, 46), (134, 134, 70)])) + (255,)
        mid = (x + lean * 0.35) * s, (64 - h * 0.6) * s
        d.polygon([((x - 1.3) * s, 64 * s), ((x + 1.3) * s, 64 * s), (mid[0] + s, mid[1]), ((x + lean) * s, (64 - h) * s), (mid[0] - s, mid[1])], fill=c)
    return save('trsy', *padded(np.asarray(im.resize((128, 64), Image.LANCZOS)).astype(float)))


def building_textures():
    n = 256
    y = np.arange(n)[:, None] / n
    x = np.arange(n)[None, :] / n
    grain = noise(n, 1.0)[:, np.arange(n) // 6]
    beam = (y * 8) % 1.0
    round_ = np.sin(beam * math.pi) ** 0.5
    walls = save('sruby', ramp(0.35 * grain + 0.15 * noise(n, 0.7) + 0.5 * round_, (38, 30, 23), (116, 92, 68), (166, 140, 108)))
    bumps(walls, 0.8 * round_ + 0.2 * grain, 0.03)
    row = np.floor(y * 8)
    tile = (x * 8 + 0.5 * (row % 2)) % 1.0
    each = np.random.default_rng(5).random((8, 9))[row.astype(int), np.floor(x * 8 + 0.5 * (row % 2)).astype(int) % 8]
    t = 0.3 * noise(n, 0.8) + 0.35 * each + 0.35 * ((y * 8) % 1.0)
    t = np.where((tile < 0.06) | ((y * 8) % 1.0 < 0.08), 0.05, t)
    roof = save('sindel', ramp(t, (26, 22, 20), (82, 68, 58), (128, 110, 92)))
    bumps(roof, t, 0.02)
    return walls, roof


def sky_textures():
    n = 512
    c = 0.75 * noise(n, 1.9) + 0.25 * noise(n, 1.1)
    t = np.clip((c - 0.42) / 0.33, 0, 1)
    a = t * t * (3 - 2 * t)
    shade = 255 - 70 * a
    save('obloha_mraky', np.dstack([shade] * 3), a * 235)
    n = 128
    g = (np.arange(n) + 0.5) / n * 2 - 1
    r = np.hypot(g[None, :], g[:, None])
    m = 205 + 50 * noise(n, 1.4) - 60 * np.clip((noise(n, 1.8) - 0.55) * 4, 0, 1)
    m = m * np.sqrt(np.clip(1 - 0.5 * r * r, 0, 1))
    save('obloha_mesic', np.dstack([m, m, m * 0.95]), np.clip((0.86 - r) * 30, 0, 1) * 255)


# ---- site ----

files = 0


def smooth_normals(positions, triangles):
    """normala vrcholu = prumer trojuhelniku kolem; vrcholy na stejnem miste (sev textury) ji maji spolecnou"""
    p, t = np.asarray(positions, float), np.asarray(triangles, np.int64)
    n = np.cross(p[t[:, 1]] - p[t[:, 0]], p[t[:, 2]] - p[t[:, 0]])
    _, at = np.unique(np.round(p, 5), axis=0, return_inverse=True)
    total = np.zeros((at.max() + 1, 3))
    for k in range(3):
        np.add.at(total, at.reshape(-1)[t[:, k]], n)
    out = total[at.reshape(-1)]
    return out / np.maximum(np.linalg.norm(out, axis=1), 1e-12)[:, None]


def write_mesh(positions, uvs, triangles, alpha=None, normals=None):
    """metry, osy enginu, uv s v = 0 nahore; alpha 0..1 na vrchol = vrstva k michani; normals = oble tvary"""
    global files
    used, index = np.unique(np.asarray(triangles, np.int64).reshape(-1), return_inverse=True)
    p, uv = np.asarray(positions, float)[used], np.asarray(uvs, float)[used]
    name = 'sit_%d.glmesh' % files
    files += 1
    with open(os.path.join(OUT, name), 'wb') as f:
        f.write(b'GLMESH\0\0' + struct.pack('<IIII', 1, 1 + (0 if alpha is None else 2) + (0 if normals is None else 4), len(p), len(index)))
        f.write(p.astype('<f4').tobytes() + uv.astype('<f4').tobytes())
        if alpha is not None:
            a = (np.clip(np.asarray(alpha)[used], 0, 1) * 255 + 0.5).astype(np.uint32)
            f.write(((a << 24) | 0xFFFFFF).astype('<u4').tobytes())
        if normals is not None:
            f.write(np.asarray(normals)[used].astype('<f4').tobytes())
        f.write(index.astype('<u4').tobytes())
    return name


def smooth(a, b, x):
    t = np.clip((x - a) / (b - a), 0, 1)
    return t * t * (3 - 2 * t)


HILLS = noise(256, 2.0)
DETAIL = noise(256, 1.7, 6)


def sample(grid, x, z, scale):
    """hladke cteni sumu, ktery se opakuje po scale metrech"""
    n = len(grid)
    u, v = np.asarray(x) / scale * n, np.asarray(z) / scale * n
    i, j = np.floor(u).astype(int), np.floor(v).astype(int)
    a, b = u - i, v - j
    g = lambda q, w: grid[w % n, q % n]
    return (g(i, j) * (1 - a) + g(i + 1, j) * a) * (1 - b) + (g(i, j + 1) * (1 - a) + g(i + 1, j + 1) * a) * b


HUT = (-34.0, 30.0)


def height(x, z):
    x, z = np.asarray(x, float), np.asarray(z, float)
    r = np.hypot(x, z * 1.1)
    h = 5.0 + 9.0 * (sample(HILLS, x, z, 420.0) - 0.5) + 2.2 * (sample(DETAIL, x, z, 190.0) - 0.5)
    h = h + 62.0 * smooth(95, 210, r) * (0.55 + 0.9 * sample(HILLS, x + 90, z, 420.0))
    lake = np.hypot((x - 28.0) / 1.25, z + 26.0) + 9 * (sample(HILLS, z, x, 210.0) - 0.5)
    h = h - (h + 4.5) * (1 - smooth(22, 52, lake))
    flat = 1 - smooth(9, 20, np.hypot(x - HUT[0], z - HUT[1]))   # rovne misto pro chatu
    return h * (1 - flat) + 5.2 * flat


def slope(x, z):
    d = 1.5
    return np.hypot(height(x + d, z) - height(x - d, z), height(x, z + d) - height(x, z - d)) / (2 * d)


def terrain(grass, rock, sand):
    d = 1.5
    lines = []
    g = np.linspace(-SIZE / 2, SIZE / 2, CELLS + 1)
    X, Z = np.meshgrid(g, g)
    Y = height(X, Z)
    P = np.stack([X, Y, Z], -1).reshape(-1, 3)
    N = np.stack([height(X - d, Z) - height(X + d, Z), np.full_like(X, 2 * d), height(X, Z - d) - height(X, Z + d)], -1).reshape(-1, 3)
    N /= np.linalg.norm(N, axis=1)[:, None]
    i, j = np.meshgrid(np.arange(CELLS), np.arange(CELLS))
    a = (j * (CELLS + 1) + i).ravel()
    T = np.stack([a, a + CELLS + 1, a + CELLS + 2, a, a + CELLS + 2, a + 1], 1).reshape(-1, 3)   # proti smeru hodin shora
    piece = np.repeat((j.ravel() * PIECES // CELLS) * PIECES + i.ravel() * PIECES // CELLS, 2)
    rough = sample(DETAIL, X, Z, 60.0) - 0.5
    rocky = smooth(0.55, 0.95, slope(X, Z) + 0.5 * rough)
    sandy = 1 - smooth(0.5, 1.9, Y + 1.6 * rough)
    path = 1 - smooth(1.2, 3.2, np.abs(Z - HUT[1] + 0.55 * (X - HUT[0]) + 7 * np.sin(X * 0.05)) / 1.14 + rough)
    path = path * smooth(-34, -26, X) * (1 - smooth(8, 30, X))
    layers = [('mesh', grass, 5.0, None), ('meshblend', sand, 4.0, np.maximum(sandy, 0.85 * path).ravel()), ('meshblend', rock, 9.0, rocky.ravel())]
    out = []
    for kind, texture, repeat, alpha in layers:
        for k in range(PIECES * PIECES):
            t = T[piece == k]
            if alpha is not None:
                t = t[alpha[t].max(1) > 0.01]
                if len(t) == 0:
                    continue
            out.append('%s %s %s' % (kind, write_mesh(P, P[:, [0, 2]] / repeat, t, alpha, N), texture))
    lines += out
    return lines, float(Y.min()), float(Y.max())


# ---- stromy ----

class Curve:
    """hodnota lo..hi podle lomene cary shape, s nahodnou odchylkou var (jako risenspt.Curve)"""

    def __init__(self, lo, hi=None, var=0.0, shape=((0, 0), (1, 1))):
        self.lo, self.hi, self.var = lo, lo if hi is None else hi, var
        self.x, self.y = zip(*shape)

    def shape(self, x):
        return float(np.interp(x, self.x, self.y))

    def at(self, x, r=None):
        return self.lo + (self.hi - self.lo) * self.shape(x) + (r.uniform(-self.var, self.var) if r else 0.0)


class Tree:
    pass


THIN = ((0, 1), (0.6, 0.45), (1, 0.06))


def level(wobble, up, length, radius, angle, sides, segments, start, end, children, tile=(2, 2)):
    return {6000: Curve(0, 0, wobble, ((0, 1), (1, 1))), 6001: up, 6004: length, 6005: radius, 6006: Curve(0, 1, 0, THIN), 6007: angle,
            6008: sides, 6009: segments, 6010: start, 6011: end, 6012: children, 6013: tile[0], 6014: tile[1], 6016: 1}


def make_tree(seed, size, width, levels, leaf, gap, frond=0.0):
    """delky v nasobcich vysky size (m); posledni uroven jsou listy, vyznam cisel v risentrees.py"""
    t = Tree()
    t.seed, t.size, t.levels, t.bark = seed, size, levels, 'kura'
    t.leaves = [{4000: 0, 4004: (0.5, 0.15, 0), 4006: (leaf, leaf, 0)}]
    rect = lambda u0, u1: (u0, 0.0, u1, 0.0, u1, 1.0, u0, 1.0)
    t.one = {3010: gap, 3008: 1, 10002: [rect(0.0, 0.5)], 13002: 1 if frond else 9, 14003: frond, 14004: 1.0}
    if frond:
        t.one[10004] = [rect(0.5, 1.0)]
        t.one[14002] = 'vetev'
    half = width * 50.0
    t.box = (-half, 0.0, -half, half, size * 100.0, half)
    return t


def species():
    up = Curve(0.0)
    spruce = lambda seed, h: make_tree(seed, h, h * 0.42, [
        level(3, up, Curve(1.0), Curve(0.016), Curve(0), 7, 7, 0.10, 0.99, 74, (3, 6)),
        level(8, Curve(0.12), Curve(0.05, 0.30, 0.02, ((0, 1), (0.15, 0.95), (1, 0))), Curve(0.0035), Curve(80, 60, 8), 3, 3, 0.25, 1.0, 34),
        level(0, up, Curve(0.0), Curve(0.001), Curve(55, 40, 12), 3, 1, 0, 1, 0)], 1.0, 0.55, 0.62)
    broad = lambda seed, h, w: make_tree(seed, h, w, [
        level(14, up, Curve(0.72), Curve(0.026), Curve(0), 8, 7, 0.28, 1.0, 20, (3, 4)),
        level(24, Curve(0.35), Curve(0.26, 0.50, 0.05, ((0, 1), (0.5, 0.9), (1, 0.2))), Curve(0.010), Curve(62, 28, 10), 5, 5, 0.25, 1.0, 26),
        level(26, Curve(0.2), Curve(0.14, 0.2, 0.03), Curve(0.0035), Curve(52, 38, 12), 3, 3, 0.15, 1.0, 70),
        level(0, up, Curve(0.0, 0.02), Curve(0.001), Curve(50, 40, 20), 3, 1, 0, 1, 0)], h * 0.115, 0.42)
    birch = lambda seed, h: make_tree(seed, h, h * 0.42, [
        level(9, up, Curve(0.95), Curve(0.012), Curve(0), 7, 8, 0.25, 1.0, 34, (2, 5)),
        level(18, Curve(0.25), Curve(0.10, 0.27, 0.03, ((0, 1), (0.4, 0.9), (1, 0.1))), Curve(0.0045), Curve(52, 30, 8), 4, 4, 0.2, 1.0, 34),
        level(24, Curve(-0.7), Curve(0.08, 0.12, 0.02), Curve(0.0018), Curve(58, 48, 12), 3, 2, 0.1, 1.0, 80),
        level(0, up, Curve(0.0, 0.01), Curve(0.001), Curve(60, 50, 20), 3, 1, 0, 1, 0)], 1.05, 0.36)
    return [('smrk1', 'smrk', spruce(11, 17.0)), ('smrk2', 'smrk', spruce(23, 12.0)), ('dub', 'list', broad(7, 12.5, 11.5)),
            ('briza', 'briza', birch(5, 13.0))]


def silhouette(parts, turned, w, h):
    """bocni pohled na strom do obrazku s pruhlednosti; ctyrnasobne vzorkovani"""
    k = 2
    W, H = w * k, h * k
    img, zb = np.zeros((H, W, 4)), np.full((H, W), -1e9)
    allp = np.concatenate([p for p, *_ in parts])
    half, top = np.abs(allp[:, [0, 2]]).max(), allp[:, 1].max()
    light = np.array([-0.35, 0.85, 0.4])
    for p, uv, tri, tex in parts:
        th, tw = tex.shape[:2]
        X, D = (p[:, 0], p[:, 2]) if not turned else (-p[:, 2], p[:, 0])
        x, y = (X / half * 0.5 + 0.5) * W, H - np.maximum(p[:, 1], 0) / top * H
        for a, b, c in tri:
            x0, x1 = int(max(0, min(x[a], x[b], x[c]))), int(min(W - 1, max(x[a], x[b], x[c]))) + 1
            y0, y1 = int(max(0, min(y[a], y[b], y[c]))), int(min(H - 1, max(y[a], y[b], y[c]))) + 1
            area = (y[b] - y[c]) * (x[a] - x[c]) + (x[c] - x[b]) * (y[a] - y[c])
            if x0 >= x1 or y0 >= y1 or abs(area) < 1e-6:
                continue
            py, px = np.mgrid[y0:y1, x0:x1] + 0.5
            wa = ((y[b] - y[c]) * (px - x[c]) + (x[c] - x[b]) * (py - y[c])) / area
            wb = ((y[c] - y[a]) * (px - x[c]) + (x[a] - x[c]) * (py - y[c])) / area
            wc = 1 - wa - wb
            z = wa * D[a] + wb * D[b] + wc * D[c]
            u, v = wa * uv[a, 0] + wb * uv[b, 0] + wc * uv[c, 0], wa * uv[a, 1] + wb * uv[b, 1] + wc * uv[c, 1]
            t = tex[np.floor(v * th).astype(int) % th, np.floor(u * tw).astype(int) % tw]
            m = (wa >= 0) & (wb >= 0) & (wc >= 0) & (t[..., 3] > 127) & (z > zb[y0:y1, x0:x1])
            if not m.any():
                continue
            n = np.cross(p[b] - p[a], p[c] - p[a])
            shade = 0.72 + 0.28 * abs(float(n @ light)) / (np.linalg.norm(n) + 1e-9)
            img[y0:y1, x0:x1][m] = np.concatenate([t[m][:, :3] * shade, np.full((m.sum(), 1), 255.0)], 1)
            zb[y0:y1, x0:x1][m] = z[m]
    a = img.reshape(h, k, w, k, 4).mean((1, 3))
    a[..., :3] = a[..., :3] * 255 / np.maximum(a[..., 3:], 1)
    a[..., 3] = np.minimum(255, a[..., 3] * 1.5)     # listi uzsi nez pixel nesmi zmizet
    return a, half, top


def trees(textures):
    """radky modelu a obrazek se siluetami vsech druhu (dva pohledy na strom)"""
    kinds = species()
    w, h = 128, 256
    sheet = np.zeros((h, 2 * w * len(kinds), 4))
    lines, bark_of = [], {'smrk': 'kura', 'list': 'kura', 'briza': 'kura_briza'}
    for n, (name, kind, tree) in enumerate(kinds):
        bark, green = risentrees.build(tree, max_twigs=130, max_leaves=620)
        lines.append('model ' + name)
        parts = []
        for part, tex in ((bark, bark_of[kind] + '.jpg'), (green, textures[kind])):
            p = np.array(part.v) * [0.01, 0.01, -0.01]
            uv = np.array(part.uv) * [1, -1] + [0, 1]
            lines.append('part 0 %g %s %s' % (TREE_NEAR, write_mesh(p, uv, part.t, normals=smooth_normals(p, part.t) if part is bark else None), tex))
            parts.append((p, uv, np.array(part.t), np.asarray(Image.open(os.path.join(OUT, tex)).convert('RGBA')).astype(float)))
        far, uvs, tri = [], [], []
        for s in (0, 1):
            a, half, top = silhouette(parts, s, w, h)
            left = (2 * n + s) * w
            sheet[:, left:left + w] = a
            u0, u1 = (left + 1) / sheet.shape[1], (left + w - 1) / sheet.shape[1]
            for side, u, v in ((-1, u0, 1), (1, u1, 1), (1, u1, 0), (-1, u0, 0)):
                far.append((side * half, top * (1 - v), 0) if s == 0 else (0, top * (1 - v), -side * half))
                uvs.append((u, v))
            b = 4 * s
            tri += [(b, b + 1, b + 2), (b, b + 2, b + 3)]
        lines.append('part %g 0 %s siluety.png' % (TREE_NEAR, write_mesh(far, uvs, tri)))
        print('%s: %d + %d trojuhelniku' % (name, len(bark.t), len(green.t)))
    save('siluety', *padded(sheet))
    return lines


# ---- kameny, trava, chata, rozmisteni ----

def rock_mesh(seed):
    r = np.random.default_rng(seed)
    n = 9
    V, UV, T = [], [], []
    bumps = r.standard_normal((7, 3))
    bumps /= np.linalg.norm(bumps, axis=1)[:, None]
    cut = r.uniform(0.55, 0.9, 7)
    for i in range(n + 1):
        for j in range(2 * n + 1):
            a, b = math.pi * i / n, 2 * math.pi * (j % (2 * n)) / (2 * n)
            d = np.array([math.sin(a) * math.cos(b), math.cos(a), math.sin(a) * math.sin(b)])
            V.append(d * min(1.0, *(c / max(float(d @ q), 1e-3) for q, c in zip(bumps, cut))))
            UV.append((2 * j / n, i / n))
    w = 2 * n + 1
    for i in range(n):
        for j in range(2 * n):
            a = i * w + j
            T += [(a, a + 1, a + w + 1), (a, a + w + 1, a + w)]
    return np.array(V) * [1.0, 0.72, 0.85], UV, T


def hut():
    """chata: steny, stitove trojuhelniky a strecha s presahem"""
    w, d, h, top, over = 3.6, 2.8, 2.7, 4.9, 0.55
    walls, roof = ([], [], []), ([], [], [])

    def face(to, pts, uvs):
        b = len(to[0])
        to[0].extend(pts)
        to[1].extend(uvs)
        to[2].extend((b, b + k, b + k + 1) for k in range(1, len(pts) - 1))

    for sx in (1, -1):      # delsi steny (x = konst) a stity (z = konst)
        face(walls, [(sx * w, -1, sx * d), (sx * w, -1, -sx * d), (sx * w, h, -sx * d), (sx * w, h, sx * d)],
             [(0, 1), (2 * d / 2.2, 1), (2 * d / 2.2, 1 - (h + 1) / 2.2), (0, 1 - (h + 1) / 2.2)])
        pts = [(-sx * w, -1, sx * d), (sx * w, -1, sx * d), (sx * w, h, sx * d), (0, top, sx * d), (-sx * w, h, sx * d)]
        face(walls, pts, [(p[0] / 2.2, 1 - (p[1] + 1) / 2.2) for p in pts])
    fall = (top - h) / w
    for sx in (1, -1):
        e, y, z = sx * (w + over), h - over * fall, d + over
        for lift, back in ((0.14, False), (0.0, True)):
            pts = [(e, y + lift, sx * z), (e, y + lift, -sx * z), (0, top + lift, -sx * z), (0, top + lift, sx * z)]
            uvs = [(0, 2), (2 * z / 2.4, 2), (2 * z / 2.4, 0), (0, 0)]
            face(roof, pts[::-1] if back else pts, uvs[::-1] if back else uvs)
        # cela strechy, aby byla uzavrena: okap a oba stity
        edges = [[(e, y, z), (e, y, -z), (e, y + 0.14, -z), (e, y + 0.14, z)]]
        edges += [[(e, y, q), (0, top, q), (0, top + 0.14, q), (e, y + 0.14, q)] for q in (z, -z)]
        for pts, out in zip(edges, ((sx, 0, 0), (0, 0, 1), (0, 0, -1))):
            a, b, c = (np.array(q, float) for q in pts[:3])
            if np.dot(np.cross(b - a, c - a), out) < 0:   # licem ven
                pts.reverse()
            face(roof, pts, [((q[0] + q[2]) / 2.4, q[1] / 2.4) for q in pts])
    face(walls, [(0.9, -1, -1.2), (1.7, -1, -1.2), (1.7, top + 0.9, -1.2), (0.9, top + 0.9, -1.2)][::-1], [(0, 1), (.4, 1), (.4, 0), (0, 0)][::-1])
    face(walls, [(0.9, -1, -0.4), (1.7, -1, -0.4), (1.7, top + 0.9, -0.4), (0.9, top + 0.9, -0.4)], [(0, 1), (.4, 1), (.4, 0), (0, 0)])
    face(walls, [(1.7, -1, -0.4), (1.7, -1, -1.2), (1.7, top + 0.9, -1.2), (1.7, top + 0.9, -0.4)], [(0, 1), (.4, 1), (.4, 0), (0, 0)])
    face(walls, [(0.9, -1, -1.2), (0.9, -1, -0.4), (0.9, top + 0.9, -0.4), (0.9, top + 0.9, -1.2)], [(0, 1), (.4, 1), (.4, 0), (0, 0)])
    face(walls, [(0.9, top + 0.9, -0.4), (1.7, top + 0.9, -0.4), (1.7, top + 0.9, -1.2), (0.9, top + 0.9, -1.2)], [(0, .4), (.4, .4), (.4, 0), (0, 0)])
    # vnitrni steny: plocha ma jen jednu normalu, vnejsi stena by zevnitr svitila tim, co na ni dopada zvenku
    thick = 0.15
    wi, di, hi = w - thick, d - thick, h + thick * fall
    for sx in (1, -1):
        pts = [(sx * wi, -1, sx * di), (sx * wi, -1, -sx * di), (sx * wi, hi, -sx * di), (sx * wi, hi, sx * di)]
        face(walls, pts[::-1], [(p[2] / 2.2, 1 - (p[1] + 1) / 2.2) for p in pts[::-1]])
        pts = [(-sx * wi, -1, sx * di), (sx * wi, -1, sx * di), (sx * wi, hi, sx * di), (0, top, sx * di), (-sx * wi, hi, sx * di)]
        face(walls, pts[::-1], [(p[0] / 2.2, 1 - (p[1] + 1) / 2.2) for p in pts[::-1]])
    return walls, roof


def place(name, x, y, z, yaw=0.0, scale=1.0):
    c, s = math.cos(yaw) * scale, math.sin(yaw) * scale
    return 'place %s ' % name + ' '.join('%.5g' % v for v in (c, 0, s, x, 0, scale, 0, y, -s, 0, c, z))


def scenery(rock, tufts, walls_texture, roof_texture):
    lines, places = [], []
    for k in range(2):
        lines += ['model kamen%d' % k, 'part 0 0 %s %s' % (write_mesh(*rock_mesh(k + 3)), rock)]
    p, uv, t = [], [], []       # trs travy: tri zkrizene obdelniky, osvetlene shora jako zem
    for i in range(3):
        a = math.pi * i / 3 + 0.3
        x, z = math.cos(a) * 0.75, math.sin(a) * 0.75
        b = len(p)
        p += [(-x, -0.06, -z), (x, -0.06, z), (x, 0.62, z), (-x, 0.62, -z)]
        uv += [(0, 1), (1, 1), (1, 0), (0, 0)]
        t += [(b, b + 1, b + 2), (b, b + 2, b + 3)]
    lines += ['model trs', 'part 0 70 %s %s' % (write_mesh(p, uv, t), tufts)]
    walls, roof = hut()
    lines += ['model chata', 'part 0 0 %s %s' % (write_mesh(*walls), walls_texture), 'part 0 0 %s %s' % (write_mesh(*roof), roof_texture)]
    places.append(place('chata', HUT[0], 5.2, HUT[1], 0.6))

    taken = []

    def spot(gap, limit, low, high, steep):
        """nahodne misto; None = nevhodne"""
        x, z = rnd.uniform(-limit, limit), rnd.uniform(-limit, limit)
        y = float(height(x, z))
        if not low < y < high or float(slope(x, z)) > steep or math.hypot(x - HUT[0], z - HUT[1]) < 9 + gap:
            return None
        if gap and any((x - a) ** 2 + (z - b) ** 2 < gap * gap for a, b in taken):
            return None
        return x, y, z

    count = {}
    for _ in range(9000):
        if count.get('stromu', 0) >= 620:
            break
        s = spot(3.6, 182, 1.2, 60, 0.85)
        if not s:
            continue
        x, y, z = s
        forest = float(sample(HILLS, x + 200, z + 50, 260.0)) + 0.5 * float(smooth(60, 130, math.hypot(x, z)))
        if forest < 0.62 + rnd.uniform(-0.12, 0.12) or math.hypot(x + 4, z - 36) < 17:   # palouk, kde zacina kamera
            continue
        conifer = rnd.random() < 0.25 + 0.03 * y
        name = rnd.choice(('smrk1', 'smrk1', 'smrk2')) if conifer else rnd.choice(('dub', 'briza', 'briza'))
        taken.append((x, z))
        places.append(place(name, x, y - 0.12, z, rnd.uniform(0, 6.28), rnd.uniform(0.75, 1.2)))
        count['stromu'] = count.get('stromu', 0) + 1
    for _ in range(420):
        s = spot(0, 180, -1.5, 70, 2.0)
        if s and rnd.random() < 0.25 + float(slope(s[0], s[2])):
            size = 0.25 + 1.5 * rnd.random() ** 3
            places.append(place('kamen%d' % rnd.randrange(2), s[0], s[1] + 0.15 * size, s[2], rnd.uniform(0, 6.28), size))
            count['kamenu'] = count.get('kamenu', 0) + 1
    for _ in range(9000):
        s = spot(0, 120, 1.3, 40, 0.6)
        if s and float(sample(DETAIL, s[0], s[2], 80.0)) > 0.42:
            places.append(place('trs', *s, rnd.uniform(0, 6.28), rnd.uniform(0.6, 1.2)))
            count['trsu'] = count.get('trsu', 0) + 1
    print(count)
    return lines, places


def water():
    n = 256
    t = 0.6 * noise(n, 1.5, 2) + 0.4 * noise(n, 0.9, 6)
    texture = save('voda', ramp(t, (26, 52, 60), (48, 84, 92), (92, 130, 138)), np.full((n, n), 115.0))
    # vlny: tyz sum bez drobneho zrna, vyhlazeny pres okraje (textura se opakuje)
    fx, fy = np.meshgrid(np.fft.fftfreq(n) * n, np.fft.fftfreq(n) * n)
    waves = np.real(np.fft.ifft2(np.fft.fft2(t) * np.hypot(fx, fy) * np.exp(-(fx ** 2 + fy ** 2) / 11.0 ** 2)))
    waves = (waves - waves.min()) / (waves.max() - waves.min())
    bumps(texture, waves, 0.016)   # vrstvy jsou dve (ripple), sklony se scitaji
    p = [(-45, WATER, -100), (-45, WATER, 48), (110, WATER, 48), (110, WATER, -100)]
    return texture, 'meshblend %s %s' % (write_mesh(p, [(a / 7.0, b / 7.0) for a, _, b in p], [(0, 1, 2), (0, 2, 3)]), texture)


# ---- pochodne ----

def flame_texture():
    """plamen: 4 x 4 obrazky za sebou, posledni navazuje na prvni"""
    n, count = 96, 16
    turb = noise(128, 1.4, 2)
    sheet = np.zeros((4 * n, 4 * n, 4))
    X, Y = np.meshgrid((np.arange(n) + 0.5) / n * 2 - 1, 1 - (np.arange(n) + 0.5) / n)   # y 0 dole
    for k in range(count):
        t = k / count
        read = lambda sx, sy, up: sample(turb, X * sx + 7, (up * t - Y * sy) % 1.0, 1.0)   # sum stoupa o cely pocet opakovani
        sway = (read(0.18, 0.5, 1) - 0.5) * 0.9 * Y
        ragged = read(0.45, 0.9, 2)
        wide = 0.52 * np.sqrt(np.clip(Y * 5, 0, 1)) * np.clip(1 - Y, 0, 1) ** 0.75
        body = 1 - np.abs(X + sway) / np.maximum(wide, 1e-3) - 1.1 * (ragged - 0.35) * smooth(0.1, 0.9, Y)
        heat = np.clip(body, 0, 1) * (1 - 0.35 * Y)
        rgb = ramp(heat * 1.5, (150, 34, 6), (236, 98, 16), (255, 176, 54), (255, 232, 150), (255, 248, 214))
        alpha = 235 * smooth(0.0, 0.28, body) * smooth(0, 0.06, 1 - np.abs(X)) * smooth(0, 0.05, Y) * smooth(0, 0.06, 1 - Y)
        sheet[k // 4 * n:(k // 4 + 1) * n, k % 4 * n:(k % 4 + 1) * n] = np.dstack([rgb, alpha])
    return save('plamen', sheet[..., :3], sheet[..., 3])


def smoke(lights):
    """jemny kour nad pochodnemi: chomac a castice.txt (popis radku je v src/Particles.h)"""
    n = 128
    x, y = np.meshgrid(*[(np.arange(n) + 0.5) / n * 2 - 1] * 2)
    torn = noise(n, 1.6, 2)
    puff = smooth(0.0, 1.0, 1.25 * (1 - np.hypot(x, y)) - 0.45 * (1 - torn)) * smooth(0, 0.15, 1 - np.hypot(x, y))
    texture = save('kour', np.full((n, n, 3), 255.0), 255 * puff)
    kind = {
        'castic': '26',
        'zivot': '6.5',
        'krabice': '-0.07 0.25 -0.07 0.07 0.45 0.07',
        'rychlost': '0 0.6 0',
        'nahodna rychlost': '0.07',
        'zrychleni': '0.02',
        'sirka': '0.35 0.55',
        'vyska': '0.35 0.55',
        'rust': '4',
        'otaceni': '0.3',
        'barva a kryti': '0.5 0.5 0.52 0.13',
        'sviti': '0',
    }
    # Winddrift ve jmene = unasi ho vitr
    lines = ['# vyrobil Examples/Svet/tools/ukazkovy_svet.py, neupravovat rucne',
             'druh kour_Winddrift %s %s' % (texture, ' '.join(kind.values()))]
    lines += ['misto ' + ' '.join(light.split()[1:4]) for light in lights if light.startswith('light ')]
    with open(os.path.join(OUT, 'castice.txt'), 'w', encoding='utf-8', newline='\n') as f:
        f.write('\n'.join(lines) + '\n')


def torches():
    """pochodne: jedna u chaty za plotem, druha mezi stromy za ni; svetlo viz radek light v main.cpp"""
    flame = flame_texture()
    wood = ([], [], [])

    def tube(rings, sides=8):
        b = len(wood[0])
        for k, (y, radius) in enumerate(rings):
            for i in range(sides + 1):
                a = 2 * math.pi * i / sides
                wood[0].append((radius * math.cos(a), y, radius * math.sin(a)))
                wood[1].append((i / sides, y))
        for k in range(len(rings) - 1):
            for i in range(sides):
                q = b + k * (sides + 1) + i
                wood[2].extend([(q, q + sides + 1, q + sides + 2), (q, q + sides + 2, q + 1)])

    tube([(-0.4, 0.055), (1.75, 0.04)])
    tube([(1.7, 0.045), (1.8, 0.09), (2.0, 0.14), (2.0, 0.11), (1.9, 0.02)])
    fire = ([], [], [])
    for i in range(3):
        a = math.pi * i / 3
        x, z = 0.34 * math.cos(a), 0.34 * math.sin(a)
        b = len(fire[0])
        fire[0].extend([(-x, 1.9, -z), (x, 1.9, z), (x, 2.75, z), (-x, 2.75, -z)])
        fire[1].extend([(0, .25), (.25, .25), (.25, 0), (0, 0)])
        fire[2].extend([(b, b + 1, b + 2), (b, b + 2, b + 3)])
    lines = ['model pochoden', 'part 0 0 %s kura.jpg' % write_mesh(*wood), 'partblend 0 0 %s %s' % (write_mesh(*fire), flame)]

    fence = ([], [], [])

    def board(x0, x1, y0, y1, z0, z1):
        for axis, at in ((0, x0), (0, x1), (1, y0), (1, y1), (2, z0), (2, z1)):
            low, high = [x0, y0, z0], [x1, y1, z1]
            u, v = [k for k in range(3) if k != axis]
            pts = []
            for a, c in ((low[u], low[v]), (high[u], low[v]), (high[u], high[v]), (low[u], high[v])):
                q = [0, 0, 0]
                q[axis], q[u], q[v] = at, a, c
                pts.append(q)
            if ((axis == 1) == (at == high[axis])):   # aby plocha mirila ven
                pts.reverse()
            b = len(fence[0])
            fence[0].extend(pts)
            fence[1].extend((q[0] / 0.6 if axis != 0 else q[2] / 0.6, q[1] / 1.2) for q in pts)
            fence[2].extend([(b, b + 1, b + 2), (b, b + 2, b + 3)])

    for k in range(15):
        x = -3.5 + 0.5 * k
        board(x - 0.07, x + 0.07, -0.4, 1.12 + 0.07 * math.sin(k * 2.3), -0.03, 0.0)
    for y in (0.35, 0.85):
        board(-3.7, 3.7, y - 0.05, y + 0.05, 0.0, 0.05)
    lines += ['model plot', 'part 0 0 %s kura.jpg' % write_mesh(*fence)]

    places, lights = [], []
    for x, z in ((HUT[0] + 7.0, HUT[1] + 4.5), (-38.0, 52.0)):
        y = float(height(x, z))
        places.append(place('pochoden', x, y, z))
        lights.append('light %.2f %.2f %.2f 2.4 1.25 0.5 24 0.5' % (x, y + 2.4, z))
    x, z = HUT[0] + 9.6, HUT[1] + 5.0
    places.append(place('plot', x, float(height(x, z)), z, 1.45))
    lights.append('hand pochoden 2.4 1.5 0.8 0.32 20 0.4')
    return ['unlit ' + flame, 'frames 4 4 15 ' + flame] + lines, places, lights


# ---- pocasi ----

def weather():
    """krivky behem dne; cas v hodinach, barvy a sily viz Weather.h"""
    night_sky, night_haze = (0.006, 0.010, 0.028), (0.016, 0.024, 0.050)

    def curve(name, *keys):
        return 'krivka %s %s' % (name, '  '.join(' '.join('%.4g' % v for v in (k[0] / 24.0, *k[1:])) for k in keys))

    def kind(name, rain, thunder, sun, around, sky, haze, fog, sight, start, clouds, tone):
        mul = lambda c, k: tuple(v * k for v in c)
        warm = lambda c: tuple(a * b for a, b in zip(c, (1.25, 0.72, 0.42)))
        dark = 1.0 - 0.45 * clouds
        out = ['pocasi ' + name, 'dest %g' % rain, 'hrom %g' % thunder]
        out.append(curve('slunce', (5.5, .45, .55, .8), (6.5, 1, .5, .24), (8.5, 1, .82, .62), (12, 1, .96, .88), (18, 1, .84, .62), (20.8, 1, .42, .18), (22, .45, .55, .8)))
        out.append(curve('slunce_sila', (0, .16 * sun), (5.8, .10 * sun), (7.5, 1.9 * sun), (12, 3.0 * sun), (19, 2.1 * sun), (21, .3 * sun), (22.3, .16 * sun)))
        out.append(curve('okoli', (5, .4, .5, .85), (7, .72, .68, .78), (12, .72, .82, 1), (20, .78, .66, .68), (22, .4, .5, .85)))
        out.append(curve('okoli_sila', (0, .10), (5, .11), (7.5, .55 * around), (12, .85 * around), (19, .62 * around), (22, .11)))
        for n, c, low in (('obloha', sky, night_sky), ('opar', haze, night_haze), ('mlha', fog, night_haze)):
            edge = mul(c, 0.55) if n == 'obloha' else tuple(0.5 * a + 0.5 * b for a, b in zip(mul(c, 0.7), warm(mul(c, 0.8)))) if clouds < 0.6 else mul(c, 0.55)
            out.append(curve(n, (4.6, *low), (6.7, *edge), (9, *c), (18, *c), (20.9, *edge), (22.4, *low)))
        out.append(curve('mlha_sila', (0, 1)))
        out.append(curve('zacatek', (0, start)))
        out.append(curve('dohled', (0, sight * 0.8), (6, sight * 0.7), (11, sight), (18, sight), (23, sight * 0.8)))
        out.append(curve('mraky', (0, clouds)))
        out.append(curve('mraky_barva', (4.6, .02, .025, .045), (7, *mul(tone, 0.55 * dark)), (10, *mul(tone, dark)), (18, *mul(tone, dark)), (21, *mul(tone, 0.5 * dark)), (22.4, .02, .025, .045)))
        return out

    blue, gray = (0.13, 0.27, 0.50), (0.25, 0.28, 0.32)
    lines = ['# pocasi ukazkoveho sveta (Examples/Svet/tools/ukazkovy_svet.py); cas 0..1, 0 = pulnoc']
    lines += kind('Slunecno', 0, 0, 1.0, 1.0, blue, (0.42, 0.55, 0.66), (0.40, 0.52, 0.62), 1500, 40, 0.25, (0.72, 0.74, 0.78))
    lines += kind('Oblacno', 0, 0, 0.7, 1.1, (0.18, 0.28, 0.42), (0.42, 0.48, 0.54), (0.38, 0.45, 0.50), 1000, 30, 0.62, (0.62, 0.64, 0.68))
    lines += kind('Mlha', 0, 0, 0.35, 1.2, (0.40, 0.43, 0.46), (0.46, 0.49, 0.52), (0.45, 0.48, 0.51), 130, 0, 0.3, (0.9, 0.92, 0.95))
    lines += kind('Mrholeni', 0.35, 0, 0.3, 1.1, gray, (0.34, 0.38, 0.42), (0.33, 0.37, 0.41), 480, 10, 0.88, (0.5, 0.52, 0.56))
    lines += kind('Lijak', 1.0, 0, 0.12, 0.95, (0.17, 0.19, 0.22), (0.25, 0.28, 0.31), (0.25, 0.28, 0.31), 260, 5, 1.0, (0.36, 0.38, 0.42))
    lines += kind('Bourka', 1.0, 0.008, 0.06, 0.72, (0.09, 0.10, 0.13), (0.16, 0.18, 0.21), (0.16, 0.18, 0.21), 300, 5, 1.0, (0.22, 0.24, 0.28))
    with open(os.path.join(OUT, 'pocasi.txt'), 'w', encoding='utf-8', newline='\n') as f:
        f.write('\n'.join(lines) + '\n')


def main():
    grass, rock, sand = ground_textures()
    bark_texture('kura', ((34, 27, 22), (78, 63, 50), (120, 102, 84)), 5)
    white = np.array(Image.open(os.path.join(OUT, bark_texture('kura_briza', ((150, 146, 138), (206, 202, 194), (232, 228, 220)), 1))))
    for _ in range(60):         # tmave pricne pruhy brizy
        x, y, w = rnd.randrange(256), rnd.randrange(256), rnd.randrange(12, 60)
        for k in range(rnd.randrange(2, 5)):
            white[(y + k) % 256, np.arange(x, x + w) % 256] = (46, 42, 40)
    save('kura_briza', white)
    leaves = {k: leaf_atlas('listi_' + k, k) for k in ('smrk', 'list', 'briza')}
    tufts = tuft_texture()
    walls, roof = building_textures()
    sky_textures()
    weather()
    ground, low, high = terrain(grass, rock, sand)
    models = trees(leaves)
    more, places = scenery(rock, tufts, walls, roof)
    water_texture, lake = water()
    torch, torch_places, lights = torches()   # posledni dve: nahoda predchozich se tim nemeni
    smoke(lights)
    start = (4.0, float(height(4.0, 46.0)) + 1.9, 46.0)
    lines = ['# vyrobil Examples/Svet/tools/ukazkovy_svet.py, neupravovat rucne',
             'bounds %g %.2f %g %g %.2f %g' % (-SIZE / 2, low, -SIZE / 2, SIZE / 2, high + 20, SIZE / 2), 'start %.2f %.2f %.2f 0.1' % start]
    lines += ['alpha ' + t for t in (*leaves.values(), tufts, 'siluety.png')]
    lines += ['shadow 0.67 ' + t for t in (*leaves.values(), tufts, 'siluety.png')]   # listim cast svetla projde
    lines += ['solid ' + t for t in (grass, rock, sand, 'kura.jpg', 'kura_briza.jpg', walls, roof)]   # rub neni videt; vegetace a plamen ho maji
    lines += BUMPS
    lines += ['gloss 0.08 160 ' + water_texture, 'gloss 0.05 25 skala.jpg', 'gloss 0.04 30 sindel.jpg', 'gloss 0.03 20 sruby.jpg']
    # dve vrstvy vln jdou napric proti sobe, asi 0,45 m/s: vlna projde za 1,5 az 2,5 s
    lines += ['scroll 0.055 0.032 ' + water_texture, 'ripple 1.7 -0.08 0.075 ' + water_texture, 'refract 1 ' + water_texture]
    lines += lights + torch[:2] + ground + [lake] + models + more + torch[2:] + places + torch_places
    with open(os.path.join(OUT, 'scena.txt'), 'w', encoding='utf-8', newline='\n') as f:
        f.write('\n'.join(lines) + '\n')
    size = sum(os.path.getsize(os.path.join(OUT, n)) for n in os.listdir(OUT))
    print('%s: %d souboru, %.1f MB' % (OUT, len(os.listdir(OUT)), size / 1e6))


if __name__ == '__main__':
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    OUT = sys.argv[1]
    if os.path.exists(OUT):
        sys.exit('chyba: %s uz existuje' % OUT)
    os.makedirs(OUT)
    main()
