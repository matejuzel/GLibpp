# Generator stromu Risen z predpisu SpeedTree (risenspt.py): kmen a vetve jako trubky,
# vetvicky (frond) jako pasy podel vetvi, listi jako ctverce s texturou. Vlastni postup podle
# parametru predpisu - ne knihovna SpeedTree, takze jednotlive vetve jsou jine nez ve hre,
# ale druh, rozmery, pocty, textury a siluety z dalky souhlasi.
#
# Vyznam parametru urovne vetvi (odvozeno z dat, overeno proti siluetam v atlasu hry):
#   6000 kroutivost (stupne)  6001 ohyb nahoru   6004 delka  6005 polomer (nasobky velikosti)
#   6006 polomer podel vetve  6007 uhel od rodice  6008/6009 dilky po obvodu / delce
#   6010-6011 usek rodice, kde vyrustaji potomci   6012 potomku na jednotku delky (delka / velikost)
#   6013/6014 opakovani textury; posledni uroven jsou listy
# Souradnice: vysledek v cm, Y nahoru, jako ostatni modely hry.
import math, random
import numpy as np

UP = np.array([0.0, 0.0, 1.0])
BEND = -0.9       # ohyb (6001) je nahoru, ke svetlu; jen listy palem padaji k zemi (podle siluet)
THICK = 0.7       # polomer trubky z 6005 (podle siluet)

def unit(v):
    n = math.sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2])
    return v / n if n > 1e-9 else np.array([1.0, 0.0, 0.0])

def side(d):
    return unit(np.cross(d, UP if abs(d[2]) < 0.95 else np.array([1.0, 0.0, 0.0])))

def turn(v, axis, a):
    c, s = math.cos(a), math.sin(a)
    return v * c + np.cross(axis, v) * s + axis * float(np.dot(axis, v)) * (1 - c)

class Part:
    """trojuhelniky jedne textury"""
    def __init__(self): self.v = []; self.uv = []; self.t = []
    def quad(self, pts, uvs):
        b = len(self.v); self.v += pts; self.uv += uvs; self.t += [(b, b + 1, b + 2), (b, b + 2, b + 3)]

class Grower:
    def __init__(self, tree, scale=(1.0, 1.0), max_twigs=170, max_leaves=900):
        self.t = tree; self.k = np.array([scale[0], scale[0], scale[1]]); self.rnd = random.Random(tree.seed)
        self.size = tree.size
        self.bark = Part(); self.green = Part()
        self.max_twigs = max_twigs; self.max_leaves = max_leaves
        self.branches = [[] for _ in tree.levels]     # (body, smery, polomery, delka)

    def spine(self, L, p, d, length, radius, segs):
        r = self.rnd; segs = max(1, segs)
        pts, dirs, rad = [p], [d], [radius * max(0.0, L[6006].shape(0))]
        g = L[6001].at(r.random(), r) if L[6001].hi != L[6001].lo else L[6001].at(0, r)
        step = length / segs
        for i in range(1, segs + 1):
            t = i / segs
            wob = math.radians(abs(L[6000].var) * L[6000].shape(t) + L[6000].lo) / math.sqrt(segs)
            if wob: d = unit(d + side(d) * r.gauss(0, wob) * .5 + np.cross(d, side(d)) * r.gauss(0, wob) * .5)
            h = math.hypot(d[0], d[1])
            if h > 0.05 and g:                         # ohyb: natoceni ke svislici
                bend = g * h * (3.2 if self.t.palm else BEND) / segs
                d = unit(d - UP * bend)
            p = p + d * step
            pts.append(p); dirs.append(d); rad.append(radius * max(0.0, L[6006].shape(t)))
        return pts, dirs, rad

    def tube(self, L, pts, dirs, rad, sides, length):
        pts = [p * self.k for p in pts]; b = self.bark; s = side(dirs[0]); base = len(b.v); vv = 0.0
        ts, tt = L[6013] or 1, L[6014] or 1
        for i, (p, d, r) in enumerate(zip(pts, dirs, rad)):
            s = unit(s - d * float(np.dot(s, d))); q = np.cross(d, s)
            if i: vv += float(np.linalg.norm(p - pts[i - 1]))
            for k in range(sides + 1):
                a = 2 * math.pi * k / sides
                b.v.append(p + (s * math.cos(a) + q * math.sin(a)) * r * THICK)
                b.uv.append((k / sides * max(1, round(ts / 2)), vv / max(length, .01) * tt * (.5 if L[6016] == 0 else 1)))
        w = sides + 1
        for i in range(len(pts) - 1):
            for k in range(sides):
                a, c = base + i * w + k, base + (i + 1) * w + k
                b.t += [(a, a + 1, c + 1), (a, c + 1, c)]

    def frond(self, pts, dirs, length):
        pts = [p * self.k for p in pts]; o = self.t.one; uv = self.t.uv_frond
        if uv is None: return
        half = 0.5 * length * o[14003] * o[14004]
        (u0, v0), (u1, v1) = uv
        axis = self.rnd.uniform(0, math.pi)
        s = side(dirs[0])
        s = s if self.t.palm else turn(s, dirs[0], axis)
        n = len(pts) - 1
        for i in range(n):
            row = []
            for j in (i, i + 1):
                ss = unit(s - dirs[j] * float(np.dot(s, dirs[j])))
                row.append((pts[j] - ss * half, pts[j] + ss * half, v0 + (v1 - v0) * j / n))
            (a, b, va), (c, d, vb) = row
            if not self.t.palm:
                self.green.quad([a, b, d, c], [(u0, va), (u1, va), (u1, vb), (u0, vb)]); continue
            um = (u0 + u1) / 2; p, q = pts[i], pts[i + 1]        # palma: list prelozeny podel zebra, okraje niz
            dp, dq = (UP - dirs[j] * float(np.dot(UP, dirs[j])) for j in (i, i + 1))
            fold = lambda e, m, n_: m + (e - m) * .8 - n_ * half * .55
            self.green.quad([fold(a, p, dp), p, q, fold(c, q, dq)], [(u0, va), (um, va), (um, vb), (u0, vb)])
            self.green.quad([p, fold(b, p, dp), fold(d, q, dq), q], [(um, va), (u1, va), (u1, vb), (um, vb)])

    def grow(self):
        t = self.t; r = self.rnd; last = len(t.levels) - 1; size = self.size
        frond_level = t.one[13002]
        L = t.levels[0]
        todo = [(np.zeros(3), UP.copy(), max(.01, L[6004].at(0, r)) * size, L[6005].at(0) * size)]
        anchors = []
        for li in range(last):
            L = t.levels[li]; C = t.levels[li + 1]; children = []
            twig = li >= 2
            if twig and len(todo) > self.max_twigs: todo = r.sample(todo, self.max_twigs)
            for p, d, length, radius in todo:
                pts, dirs, rad = self.spine(L, p, d, length, radius, min(max(L[6009], 5) if t.palm and li else L[6009], 12 if li < 2 else 3))
                sides = max(3, min(L[6008], 10 if li == 0 else 5 if li == 1 else 3))
                if max(rad) > .012 and t.bark: self.tube(L, pts, dirs, rad, sides, length)
                if li >= frond_level and t.has_fronds: self.frond(pts, dirs, length)
                want = L[6012] * length / size
                n = int(want) + (r.random() < want - int(want))
                if li == 0: n = max(n, 1)
                n = min(n, 260)
                a0 = r.uniform(0, 2 * math.pi)
                for i in range(n):
                    x = (i + r.random()) / n                     # rovnomerne po useku rodice
                    at = L[6010] + (L[6011] - L[6010]) * x
                    f = at * (len(pts) - 1); k = min(int(f), len(pts) - 2); f -= k
                    q = pts[k] + (pts[k + 1] - pts[k]) * f; pd = dirs[k + 1]
                    az = a0 + i * 2.39996 + r.uniform(-.4, .4)
                    ax = turn(side(pd), pd, az)
                    ang = math.radians(max(18, C[6007].at(x, r)) if t.palm else C[6007].at(x, r))
                    cd = unit(turn(pd, ax, ang))
                    here = rad[k] + (rad[k + 1] - rad[k]) * f
                    if li + 1 == last: anchors.append((q, cd, max(0.0, C[6004].at(x, r)) * size))
                    else:
                        cl = max(.02, C[6004].at(x, r)) * size
                        cr = C[6005].at(x, r) * size
                        children.append((q, cd, cl, min(cr, here * .9)))
            todo = children
        self.leaves(anchors)

    def leaves(self, anchors):
        t = self.t; r = self.rnd
        maps = [(l, uv) for l, uv in zip(t.leaves, t.uv_leaves)]
        if not maps or not anchors: return
        r.shuffle(anchors)
        gap = t.one.get(3010, .5) if t.one.get(3008, 0) or t.one.get(3009, 0) else 0
        lo = np.min([a[0] * self.k for a in anchors], axis=0); hi = np.max([a[0] * self.k for a in anchors], axis=0)
        mid = (lo + hi) / 2
        def place(scale):
            grid = {}; out = []
            for q, d, off in anchors:
                p = (q + d * off) * self.k
                l, uv = maps[len(out) % len(maps)]
                w = l[4006][0]; g = max(.05, gap * w * scale)
                c = tuple(int(math.floor(x / g)) for x in p)
                near = any(np.dot(p - o, p - o) < g * g for i in (-1, 0, 1) for j in (-1, 0, 1) for k in (-1, 0, 1)
                           for o in grid.get((c[0] + i, c[1] + j, c[2] + k), ()))
                if near: continue
                grid.setdefault(c, []).append(p); out.append((p, l, uv))
            return out
        scale = .4; chosen = place(scale)
        while len(chosen) > self.max_leaves: scale *= 1.15; chosen = place(scale)
        for p, l, ((u0, v0), (u1, v1)) in chosen:
            w, h = l[4006][0], l[4006][1]; ox, oy = l[4004][0], l[4004][1]
            out = unit((p - mid) * np.array([1, 1, .8]) + np.array([r.gauss(0, .5) * w for _ in range(3)]))
            up = UP if l[4000] else unit(UP + np.array([r.gauss(0, .35) for _ in range(3)]))
            if l[4000]: out = unit(np.array([out[0], out[1], 0.0]))
            s = unit(np.cross(up, out)); u = np.cross(out, s)
            a = p - s * (ox * w) - u * (oy * h)
            self.green.quad([a, a + s * w, a + s * w + u * h, a + u * h], [(u0, v0), (u1, v0), (u1, v1), (u0, v1)])

def span(q):
    us, vs = q[0::2], q[1::2]
    return (min(us), min(vs)), (max(us), max(vs))

def build(tree, **kw):
    """-> (Part kury, Part listi) v cm, Y nahoru; meritko srovnane s hranicemi stromu ze hry"""
    o = tree.one
    tree.uv_leaves = [span(q) for q in o.get(10002, [])]
    tree.uv_frond = span(o[10004][0]) if o.get(10004) else None
    tree.palm = o[13002] == 1 and 'Palm' in o.get(14002, '')
    # kere bez kury a uroven vetvicek 0-1 bez vlastniho pasu: vychozi (nepouzita) textura vetvicky
    tree.has_fronds = bool(tree.uv_frond) and bool(o.get(14002)) and (tree.palm or bool(tree.bark) or 'Coral' in o[14002])
    b = np.array(tree.box) / 100.0                              # x, vyska, z
    want = (b[3] - b[0] + b[5] - b[2]) / 4 * 1.05
    kx = kz = 1.0
    for _ in range(3):                                          # stejny strom (seminko), jen srovnane meritko; tloustky se nemeni
        g = Grower(tree, (kx, kz), **kw); g.grow()
        allv = np.array(g.bark.v + g.green.v)
        top = np.quantile(allv[:, 2], .999); reach = np.quantile(np.hypot(allv[:, 0], allv[:, 1]), .995)
        kz = min(max(kz * b[4] / max(top, .01), .3), 3); kx = min(max(kx * want / max(reach, .01), .35), 2.5)
    for part in (g.bark, g.green):
        part.v = [(p[0] * 100, p[2] * 100, p[1] * 100) for p in part.v]
    return g.bark, g.green

def billboard(tree, sides=(0, 2)):
    """vzdaleny strom: dva zkrizene obdelniky se siluetami z atlasu hry (pohledy po 45 stupnich)"""
    b = tree.box; q = tree.one[10003]; part = Part()
    half = max(-b[0], b[3], -b[2], b[5]); y0, y1 = min(0.0, b[1]) , b[4]
    for n, s in enumerate(sides):
        (u0, v0), (u1, v1) = span(q[s % len(q)])
        dx, dz = ((1, 0), (0, 1))[n]
        part.quad([(-half * dx, y0, -half * dz), (half * dx, y0, half * dz), (half * dx, y1, half * dz), (-half * dx, y1, -half * dz)],
                  [(u0, v0), (u1, v0), (u1, v1), (u0, v1)])
    return part
