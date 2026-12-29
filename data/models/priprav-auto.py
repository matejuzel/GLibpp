"""Pripravi auto hlavniho dema (Examples/Auto) z modelu Khronos Car Concept.

Zdroj a licence: auto-licence.txt. Model ma pres 200 tisic trojuhelniku,
interier a pruhledna skla; engine kresli skla neprusvitne a DIB kresli na
procesoru, proto skript:
  1. rozdeli dily podle barvy (engine ma jednu barvu na mesh) a vynecha
     loga, sterace, brzdove celisti a interier,
  2. zahodi trojuhelniky, ktere zvenku neni videt (body na povrchu proti
     hloubce z mnoha smeru),
  3. zjednodusi site slucovanim hran s nejmensi chybou (Garland-Heckbert).

Vystup: auto-<dil>.obj (karoserie; pocatek = stred zadni napravy, jako
BicycleModel) a auto-kolo-<dil>.obj (leve kolo; pocatek = stred kola, vnejsi
strana k +X). Metry, +Z dopredu, +Y nahoru, +X vlevo. Jen pozice: normaly
pocita demo (MeshModifier::SmoothNormals). Vypise i rozmery pro Car.h.

Pouziti (Python 3 + numpy; CarConcept.gltf a CarConcept.data.bin ve <vstup>):
  python data/models/priprav-auto.py <vstup> [<vystupni slozka>]
"""

import heapq
import json
import os
import sys

import numpy as np

# material glTF -> dil; co tu neni, se vynecha
BODY = {
    'Paint 1 Carmine': 'lak',
    'Paint 2 Carmine': 'tmave', 'Mechanical': 'tmave', None: 'tmave', 'None': 'tmave', 'Mirror': 'tmave',
    'Glass': 'skla',
    'Headlight': 'svetla-predni',
    'Brakelight': 'svetla-zadni', 'Signallight': 'svetla-zadni',
}
WHEEL = {'Tireside': 'pneumatika', 'Tiretread': 'pneumatika', 'Rim1': 'rafek', 'Rim2': 'rafek', 'Disc': 'rafek'}
SKIP = ('Interior', 'BodyWindshieldWipers', 'Engine', 'License')

# kolik trojuhelniku ma dilu zustat
TARGET = {'lak': 7000, 'tmave': 5000, 'skla': 900, 'svetla-predni': 200, 'svetla-zadni': 250,
          'pneumatika': 250, 'rafek': 1100}


class Gltf:
    def __init__(self, folder):
        with open(os.path.join(folder, 'CarConcept.gltf'), encoding='utf-8', errors='replace') as f:
            self.g = json.load(f)
        with open(os.path.join(folder, 'CarConcept.data.bin'), 'rb') as f:
            self.data = f.read()

    def accessor(self, i):
        a = self.g['accessors'][i]
        v = self.g['bufferViews'][a['bufferView']]
        kind = {5123: '<u2', 5125: '<u4', 5126: '<f4'}[a['componentType']]
        width = {'SCALAR': 1, 'VEC3': 3}[a['type']]
        size = np.dtype(kind).itemsize * width
        start = v.get('byteOffset', 0) + a.get('byteOffset', 0)
        stride = v.get('byteStride', size)
        raw = b''.join(self.data[start + k * stride:start + k * stride + size] for k in range(a['count']))
        return np.frombuffer(raw, kind).reshape(-1, width)

    def local(self, node):
        if 'matrix' in node:
            return np.array(node['matrix'], float).reshape(4, 4).T
        m = np.eye(4)
        if 'rotation' in node and abs(abs(node['rotation'][3]) - 1) > 1e-6:
            raise SystemExit('rotace uzlu %s neni podporovana' % node.get('name'))
        if 'scale' in node:
            m[:3, :3] = np.diag(node['scale'])
        m[:3, 3] = node.get('translation', (0, 0, 0))
        return m

    def parts(self):
        """(jmeno uzlu nebo rodice, material, matice, vrcholy, trojuhelniky)"""
        def walk(i, parent, owner):
            node = self.g['nodes'][i]
            m = parent @ self.local(node)
            name = node.get('name', owner)
            self.world[name] = m
            for p in self.g['meshes'][node['mesh']]['primitives'] if 'mesh' in node else ():
                v = self.accessor(p['attributes']['POSITION']).astype(float)
                material = self.g['materials'][p['material']].get('name') if 'material' in p else None
                yield name, material, m, v, self.accessor(p['indices']).reshape(-1, 3).astype(int)
            for c in node.get('children', ()):
                yield from walk(c, m, name)
        self.world = {}
        for root in self.g['scenes'][0]['nodes']:
            yield from walk(root, np.eye(4), '')


def apply(m, v):
    return v @ m[:3, :3].T + m[:3, 3]


def visible(v, f, pixel=0.004, views=60):
    """maska trojuhelniku, ktere jsou z nektereho smeru zvenku videt predni stranou"""
    a, b, c = v[f[:, 0]], v[f[:, 1]], v[f[:, 2]]
    n = np.cross(b - a, c - a)
    area = np.linalg.norm(n, axis=1) / 2
    n /= np.maximum(2 * area, 1e-20)[:, None]
    # body na trojuhelnicich, asi dva na pixel
    count = np.maximum(np.ceil(2.5 * area / pixel ** 2), 3).astype(int)
    owner = np.repeat(np.arange(len(f)), count)
    rng = np.random.default_rng(1)
    s, t = rng.random(len(owner)), rng.random(len(owner))
    over = s + t > 1
    s[over], t[over] = 1 - s[over], 1 - t[over]
    p = a[owner] + (b - a)[owner] * s[:, None] + (c - a)[owner] * t[:, None]
    seen = np.zeros(len(f), int)
    for k in range(views):   # smery rovnomerne po kouli, zdola jen mirne
        y = -0.35 + 1.33 * (k + 0.5) / views
        angle = k * 2.399963
        d = np.array([np.cos(angle) * np.sqrt(1 - y * y), y, np.sin(angle) * np.sqrt(1 - y * y)])
        u = np.cross([0.0, 1.0, 0.0], d)
        u /= np.linalg.norm(u)
        w = np.cross(d, u)
        x, z = np.floor(p @ u / pixel).astype(int), np.floor(p @ w / pixel).astype(int)
        x -= x.min()
        z -= z.min()
        cell = x * (z.max() + 1) + z
        depth = p @ d   # vetsi = bliz pozorovateli
        top = np.full(cell.max() + 1, -1e9)
        np.maximum.at(top, cell, depth)
        facing = n @ d
        ok = (facing[owner] > 0.05) & (depth > top[cell] - 0.006)
        seen += np.bincount(owner[ok], minlength=len(f))
    return seen >= 2


def weld(v, f):
    """slouci vrcholy ve stejnem bode (0,02 mm) a zahodi trojuhelniky bez plochy"""
    _, first, inverse = np.unique(np.round(v / 2e-5).astype(np.int64), axis=0, return_index=True, return_inverse=True)
    f = inverse.reshape(-1)[f]
    return v[first], f[(f[:, 0] != f[:, 1]) & (f[:, 1] != f[:, 2]) & (f[:, 2] != f[:, 0])]


def cross(a, b):
    return (a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0])


def sub(a, b):
    return (a[0] - b[0], a[1] - b[1], a[2] - b[2])


def dot(a, b):
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]


def simplify(v, f, target):
    v = [tuple(p) for p in v.tolist()]
    faces = {i: t for i, t in enumerate(f.tolist())}
    at = [set() for _ in v]
    quadric = [[0.0] * 10 for _ in v]
    edges = {}

    def plane(i, n, p, weight):
        d = -dot(n, p)
        q = quadric[i]
        for k, value in enumerate((n[0] * n[0], n[0] * n[1], n[0] * n[2], n[0] * d, n[1] * n[1], n[1] * n[2],
                                   n[1] * d, n[2] * n[2], n[2] * d, d * d)):
            q[k] += weight * value

    for i, t in faces.items():
        n = cross(sub(v[t[1]], v[t[0]]), sub(v[t[2]], v[t[0]]))
        length = dot(n, n) ** 0.5
        for k in range(3):
            at[t[k]].add(i)
            e = (t[k], t[(k + 1) % 3])
            edges.setdefault((min(e), max(e)), []).append(i)
        if length > 0:
            unit = (n[0] / length, n[1] / length, n[2] / length)
            for k in t:
                plane(k, unit, v[t[0]], length / 2)
    # okraj site drzi rovina kolma na plochu
    for (a, b), owners in edges.items():
        if len(owners) != 1:
            continue
        t = faces[owners[0]]
        n = cross(sub(v[t[1]], v[t[0]]), sub(v[t[2]], v[t[0]]))
        e = sub(v[b], v[a])
        m = cross(e, n)
        length = dot(m, m) ** 0.5
        if length > 0:
            unit = (m[0] / length, m[1] / length, m[2] / length)
            plane(a, unit, v[a], 10 * dot(e, e))
            plane(b, unit, v[a], 10 * dot(e, e))

    def error(q, p):
        x, y, z = p
        return (q[0] * x * x + 2 * q[1] * x * y + 2 * q[2] * x * z + 2 * q[3] * x + q[4] * y * y + 2 * q[5] * y * z
                + 2 * q[6] * y + q[7] * z * z + 2 * q[8] * z + q[9])

    def best(a, b):
        q = [s + t for s, t in zip(quadric[a], quadric[b])]
        middle = tuple((s + t) / 2 for s, t in zip(v[a], v[b]))
        options = [v[a], v[b], middle]
        # misto s nejmensi chybou (Cramer), jen kdyz lezi pobliz hrany
        a00, a01, a02, b0, a11, a12, b1, a22, b2, _ = q
        c0, c1, c2 = a11 * a22 - a12 * a12, a02 * a12 - a01 * a22, a01 * a12 - a02 * a11
        det = a00 * c0 + a01 * c1 + a02 * c2
        if abs(det) > 1e-9 * (a00 + a11 + a22) ** 3:
            p = (-(c0 * b0 + c1 * b1 + c2 * b2) / det,
                 -(c1 * b0 + (a00 * a22 - a02 * a02) * b1 + (a01 * a02 - a00 * a12) * b2) / det,
                 -(c2 * b0 + (a01 * a02 - a00 * a12) * b1 + (a00 * a11 - a01 * a01) * b2) / det)
            e, r = sub(v[a], v[b]), sub(p, middle)
            if dot(r, r) < dot(e, e):
                options.append(p)
        cost, p = min((max(error(q, o), 0.0), o) for o in options)
        e = sub(v[a], v[b])
        return cost + 1e-9 * dot(e, e), p

    version = [0] * len(v)
    heap = []

    def push(a, b):
        cost, p = best(a, b)
        heapq.heappush(heap, (cost, a, b, version[a], version[b], p))

    for a, b in edges:
        push(a, b)

    def flips(i, other, p):
        for t in at[i]:
            corners = faces[t]
            if other in corners:
                continue
            old = [v[k] for k in corners]
            new = [p if k == i else v[k] for k in corners]
            n = cross(sub(old[1], old[0]), sub(old[2], old[0]))
            m = cross(sub(new[1], new[0]), sub(new[2], new[0]))
            if dot(n, m) <= 0.3 * (dot(n, n) * dot(m, m)) ** 0.5:
                return True
        return False

    while len(faces) > target and heap:
        cost, a, b, va, vb, p = heapq.heappop(heap)
        if version[a] != va or version[b] != vb:
            continue
        shared = at[a] & at[b]
        near_a = {k for t in at[a] for k in faces[t]}
        near_b = {k for t in at[b] for k in faces[t]}
        if not shared or len(near_a & near_b) != 2 + len(shared) or flips(a, b, p) or flips(b, a, p):
            continue
        for t in shared:
            for k in faces.pop(t):
                at[k].discard(t)
        for t in at[b]:
            faces[t] = [a if k == b else k for k in faces[t]]
            at[a].add(t)
        at[b] = set()
        v[a] = p
        quadric[a] = [s + t for s, t in zip(quadric[a], quadric[b])]
        version[a] += 1
        version[b] += 1
        for k in {k for t in at[a] for k in faces[t]} - {a}:
            push(a, k)

    used = sorted({k for t in faces.values() for k in t})
    index = {k: i for i, k in enumerate(used)}
    return [v[k] for k in used], [[index[k] for k in t] for t in faces.values()]


def write(path, what, size, v, f):
    with open(path, 'w', encoding='ascii', newline='\n') as o:
        o.write('# %s - Car Concept, (c) 2024 Eric Chadwick, Darmstadt Graphics Group GmbH, CC BY 4.0, upraveno\n' % what)
        o.write('# vyrobeno skriptem priprav-auto.py, neupravovat rucne\n')
        o.write('# kola: polomer %.3f rozvor %.3f rozchod %.3f\n' % size)
        for p in v:
            o.write('v %.4f %.4f %.4f\n' % tuple(p))
        for t in f:
            o.write('f %d %d %d\n' % tuple(k + 1 for k in t))


def main():
    source = Gltf(sys.argv[1])
    out = sys.argv[2] if len(sys.argv) > 2 else os.path.dirname(os.path.abspath(__file__))
    body, wheel = {}, {}
    parts = list(source.parts())
    rear, front = source.world['WheelRearL'][:3, 3], source.world['WheelFrontL'][:3, 3]
    size = (rear[1], front[2] - rear[2], 2 * rear[0])   # hlida je test_assetloader.cpp
    for name, material, m, v, f in parts:
        if name.startswith('WheelRearL'):
            if material in WHEEL and 'BrakePad' not in name:
                wheel.setdefault(WHEEL[material], []).append((apply(m, v) - rear, f))
        elif not name.startswith(('Wheel',) + SKIP) and material in BODY:
            body.setdefault(BODY[material], []).append((apply(m, v) - (0.0, rear[1], rear[2]), f))

    total = 0
    for prefix, groups in (('auto-', body), ('auto-kolo-', wheel)):
        names, vs, fs, base = [], [], [], 0
        for key, meshes in groups.items():
            for v, f in meshes:
                vs.append(v)
                fs.append(f + base)
                names += [key] * len(f)
                base += len(v)
        v, f, names = np.concatenate(vs), np.concatenate(fs), np.array(names)
        keep = visible(v, f, 0.004 if prefix == 'auto-' else 0.0015)
        for key in groups:
            pv, pf = weld(v, f[keep & (names == key)])
            sv, sf = simplify(pv, pf, TARGET[key])
            write(os.path.join(out, prefix + key + '.obj'), key, size, sv, sf)
            total += len(sf) * (4 if prefix == 'auto-kolo-' else 1)
            print('%-26s %6d -> videt %6d -> %5d trojuhelniku' % (prefix + key, (names == key).sum(), len(pf), len(sf)))
        used = v[f[keep]].reshape(-1, 3)
        print('  rozmery', used.min(0).round(3), used.max(0).round(3))
    print('cele auto %d trojuhelniku; polomer kola %.4f, rozvor %.4f, rozchod %.4f' % ((total,) + size))


main()
