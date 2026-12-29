"""Plameny pro Svet.exe (Funkce-37): textura = mrizka obrazku smycky a zkrizene obdelniky nad modelem.

Hra plameny dela casticemi (tisice malych obrazku pocitanych za behu). Tady se
tataz podivana spocita predem: castice s obrazky ze hry (ParticleFXShapes*) se
nakresli do FRAMES snimku smycky, ktere pak engine strida (Assets::TextureMotion).
"""
import math, os, random
import numpy as np
from PIL import Image

COLUMNS = ROWS = 4                       # mrizka snimku v texture
FRAMES = COLUMNS * ROWS
RATES = (15.0, 13.0, 17.0)               # snimku za sekundu; ruzne, at sousedni ohne neblikaji spolecne

# model (jmeno bez pripony, malymi) -> (druh, kde, sirka, vyska) v cm. kde: None = stred vrcholu
# modelu, 'knoty' = nad kazdou svickou, jinak bod v souradnicich modelu (pata plamene)
FLAMES = {
    'obj_ls_wall_ring_torch_01': ('ohen', None, 48, 72),
    'obj_ls_torch_wall_01':      ('ohen', None, 40, 60),
    'obj_ls_torch_ground_01':    ('ohen', None, 48, 72),
    'obj_ls_temple_lighter_01':  ('ohen', None, 95, 120),
    'obj_ls_temple_bowl_fire_01': ('ohen', (0, 85, 0), 150, 170),
    'object_interact_campfire':  ('ohen', (0, -5, 0), 165, 180),
    'object_interact_cauldron':  ('ohen', (0, -5, 0), 110, 65),
    'object_interact_forge':     ('ohen', (0, 82, 0), 110, 70),
    'obj_ls_candle_01':          ('svicka', 'knoty', 12, 17),
    'obj_ls_candle_02':          ('svicka', 'knoty', 12, 17),
    'obj_ls_candle_03':          ('svicka', 'knoty', 12, 17),
    'obj_ls_candle_04':          ('svicka', 'knoty', 12, 17),
    'obj_ls_candelabra_monastery_01': ('svicka', 'knoty', 13, 18),
    'obj_ls_sconce_monastery_01': ('svicka', 'knoty', 12, 17),
}

def _cell(sheet, column, row):
    n = sheet.size[0] // 8                # atlas hry je 8 x 8 obrazku
    im = np.asarray(sheet.crop((column * n, row * n, (column + 1) * n, (row + 1) * n)).convert('RGBA')).copy()
    im[-n // 12:, :, 3] = 0; im[:, :2, 3] = im[:, -2:, 3] = 0     # presah sousednich obrazku atlasu
    return Image.fromarray(im, 'RGBA')

def _finish(color, cover):
    """nascitane svetlo -> RGBA; pruhledne misto ma barvu ohne, ne cernou (jinak tmavy lem pri zmenseni)"""
    alpha = np.maximum(cover, color.max(2)).clip(0, 1)
    rgb = np.where(alpha[..., None] > 0.02, color / np.maximum(alpha, 0.02)[..., None], [1.0, 0.45, 0.1])
    return Image.fromarray((np.dstack([rgb, alpha]).clip(0, 1) * 255).astype(np.uint8), 'RGBA')

def _add(color, cover, sprite, cx, cy, w, h, strength):
    """pricte obrazek se stredem (cx, cy) a rozmerem w x h v bodech snimku"""
    w, h = max(2, int(w)), max(2, int(h)); x, y = int(cx - w / 2), int(cy - h / 2)
    n = cover.shape[0]; im = np.asarray(sprite.resize((w, h), Image.BILINEAR)).astype(np.float32) / 255
    x0, y0, x1, y1 = max(x, 0), max(y, 0), min(x + w, n), min(y + h, n)
    if x0 >= x1 or y0 >= y1: return
    im = im[y0 - y:y1 - y, x0 - x:x1 - x]; a = im[..., 3] * strength
    color[y0:y1, x0:x1] += im[..., :3] * a[..., None]; cover[y0:y1, x0:x1] = 1 - (1 - cover[y0:y1, x0:x1]) * (1 - a)

def fire_texture(shapes02, size=256):
    """ohen: castice stoupaji, zmensuji se a projdou pet fazi plamene ze hry; smycka navazuje"""
    phases = [_cell(shapes02, 3 + i, 5) for i in range(5)]
    rng = random.Random(7); out = Image.new('RGBA', (COLUMNS * size, ROWS * size))
    parts = [(i / 9.0, rng.uniform(-0.09, 0.09), rng.uniform(-0.07, 0.07), rng.random() < 0.5) for i in range(9)]
    for f in range(FRAMES):
        color = np.zeros((size, size, 3), np.float32); cover = np.zeros((size, size), np.float32)
        for birth, x, drift, mirrored in parts:
            t = (f / FRAMES + birth) % 1.0
            sprite = phases[min(4, int(t * 5))]
            if mirrored: sprite = sprite.transpose(Image.FLIP_LEFT_RIGHT)
            s = size * (0.66 - 0.34 * t)
            _add(color, cover, sprite, size * (0.5 + x * (1 - t) + drift * t), size * (0.94 - 0.55 * t) - s * 0.42, s, s * 1.1,
                 0.75 * min(1.0, t * 6) * min(1.0, (1 - t) * 3))
        out.paste(_finish(color, cover), (f % COLUMNS * size, f // COLUMNS * size))
    return out

def candle_texture(shapes, size=128):
    """svicka: jediny plaminek, ktery se mirne natahuje a kyve; smycka navazuje"""
    im = np.asarray(_cell(shapes, 4, 5)).copy()
    glow = im[..., :3].max(2).astype(np.float32) * 1.5           # ma cerny podklad: kryti dela jas
    im[..., 3] = np.minimum(im[..., 3], glow.clip(0, 255).astype(np.uint8))
    flame = Image.fromarray(im, 'RGBA'); out = Image.new('RGBA', (COLUMNS * size, ROWS * size))
    for f in range(FRAMES):
        a = 2 * math.pi * f / FRAMES
        color = np.zeros((size, size, 3), np.float32); cover = np.zeros((size, size), np.float32)
        h = size * (0.86 + 0.07 * math.sin(a) + 0.04 * math.sin(3 * a))
        _add(color, cover, flame, size * (0.5 + 0.02 * math.sin(2 * a)), size * 0.97 - h / 2, size * 2.2, h, 1.0)   # v atlasu je velmi uzky
        out.paste(_finish(color, cover), (f % COLUMNS * size, f // COLUMNS * size))
    return out

def _wicks(points, triangles):
    """vrcholy svicek: souvisle uzke casti site, ktere nahore nic neprevysuje"""
    _, weld = np.unique(points.round(1), axis=0, return_inverse=True); weld = weld.reshape(-1)
    parent = list(range(weld.max() + 1))
    def root(i):
        while parent[i] != i: parent[i] = parent[parent[i]]; i = parent[i]
        return i
    for a, b, c in weld[np.asarray(triangles).reshape(-1, 3)]: parent[root(a)] = root(b); parent[root(b)] = root(c)
    group = np.array([root(i) for i in weld]); out = []
    for g in np.unique(group):
        p = points[group == g]; size = p.max(0) - p.min(0)
        if max(size[0], size[2]) < 9 and size[1] > 5:
            out.append(np.array([(p[:, 0].max() + p[:, 0].min()) / 2, p[:, 1].max(), (p[:, 2].max() + p[:, 2].min()) / 2]))
    keep = []
    for p in sorted(out, key=lambda q: -q[1]):   # knot a svicka zvlast: jen to nejvyssi v miste
        if all(math.hypot(p[0] - q[0], p[2] - q[2]) > 4 for q in keep): keep.append(p)
    return keep

def flame_mesh(name, pieces):
    """(druh, body, uv, trojuhelniky) plamenu modelu, nebo None; pieces jako v export_objekty.add_model"""
    if name not in FLAMES: return None
    kind, where, width, height = FLAMES[name]
    points = np.concatenate([p for p, _uv, _t, _x in pieces])
    if where == 'knoty':
        shift = 0; tris = []
        for p, _uv, t, _x in pieces: tris.append(np.asarray(t) + shift); shift += len(p)
        feet = _wicks(points, np.concatenate(tris))
        if feet and points[:, 1].max() > feet[0][1] + 3:       # hlavni svicka je sirsi nez hledane knoty
            top = points[points[:, 1] > points[:, 1].max() - 3]; feet.append((top.max(0) + top.min(0)) / 2)
    elif where is None: feet = []
    else: feet = [np.array(where, float)]
    if not feet:
        top = points[points[:, 1] > points[:, 1].max() - 3]; feet = [(top.max(0) + top.min(0)) / 2]
    pos, uv, tri = [], [], []
    for foot in feet:
        for k in range(3 if kind == 'ohen' else 2):       # dole ma snimek prazdny okraj (0,16); tri (dva) obdelniky do hvezdy: vypada stejne ze vsech stran
            angle = math.pi * k / (3 if kind == 'ohen' else 2)
            dx, dz = math.cos(angle) * width / 2, math.sin(angle) * width / 2; n = len(pos)
            for sx, y, u, v in ((-1, 0, 0, 1), (1, 0, 1, 1), (1, 1, 1, 0), (-1, 1, 0, 0)):
                pos.append((foot[0] + sx * dx, foot[1] + (y - 0.16) * height, foot[2] + sx * dz))
                uv.append(((0.01 + 0.98 * u) / COLUMNS, (0.01 + 0.98 * v) / ROWS))
            tri += [(n, n + 1, n + 2), (n, n + 2, n + 3)]
    return kind, np.array(pos), np.array(uv), np.array(tri)
