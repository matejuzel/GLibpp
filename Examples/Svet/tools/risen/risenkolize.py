"""Kolizni model Risenu do pripravene sceny (krok 7, backlog Funkce-65).

Hra ma pro narazy vlastni, jednodussi model: site common/physics.pak (._xcom,
uvnitr PhysX "NXS MESH") a u veci i kvadry, kapsle a koule. Skript je precte,
vybere to, co stoji pevne, a do hotove slozky pro Svet.exe pripise kolize.json a
site kolize_*.glmesh; do scena.json prida "include". Svet pak koliduje s timto
modelem misto kresleneho.

Pouziti (z korene repa, python s numpy):
  python Examples/Svet/tools/risen/risenkolize.py <Risen/data> <scena>
Archivy hry se jen ctou. Vystup je z dat hry: jen pro soukrome pouziti, nikdy do gitu.
"""
import collections, json, math, os, re, struct, sys, time
from concurrent.futures import ProcessPoolExecutor
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import numpy as np
import risenpak, risenlrent

SCALE = 0.01                                     # cm -> m
MESH, BOX, CAPSULE, SPHERE = 1, 3, 4, 5          # eECollisionShapeType (vyznam cisel odvozeny z dat)

# Co stoji ve svete pevne. Cislovani podle poradi v Engine.dll, overene na datech
# (stromy, dvere, predmety): eECollisionGroup a eEShapeGroup.
STATIC, TREE = 1, 12                             # eECollisionGroup (2 predmety, 4 postavy, 17 dvere, 19 spoustece)
STATIC_SHAPE, TRUNK = 1, 9                       # eEShapeGroup

Shape = collections.namedtuple('Shape', 'kind body group disabled material matrix data')

def nxs_meshes(d):
    """site z ._xcom -> [(vrcholy n x 3 v METRECH, trojuhelniky m x 3)]; vsechno ostatni ma hra v cm"""
    out = []; i = d.find(b'NXS\x01MESH')
    while i >= 0:
        _ver, flags, _f, _u, _g, nv, nt = struct.unpack_from('<IIfIfII', d, i + 8); o = i + 36
        v = np.frombuffer(d, '<f4', 3 * nv, o).reshape(-1, 3); o += 12 * nv
        kind = '<u1' if flags & 8 else '<u2' if flags & 16 else '<u4'
        t = np.frombuffer(d, kind, 3 * nt, o).reshape(-1, 3).astype(np.int64)
        if nt and t.max() >= nv or not np.isfinite(v).all(): raise ValueError('neplatna sit')
        out.append((v, t)); i = d.find(b'NXS\x01MESH', o)
    return out

def base(s): return os.path.splitext(s.replace('\\', '/').split('/')[-1])[0].lower()

def entities(d, st, end):
    """[(misto v souboru, matice 16 floatu)], stejny vzor jako risenlrent.placements"""
    raw = np.frombuffer(d[:end], np.uint8); out = []; p = 0
    # matice ma na miste [15] cislo 1.0 a na [3], [7], [11] nuly: tim se mista rychle proseji
    one = np.flatnonzero((raw[62:-3] == 0) & (raw[63:-2] == 0) & (raw[64:-1] == 0x80) & (raw[65:] == 0x3f))
    for q in one.tolist():
        if q < p or struct.unpack_from('<H', d, q)[0] >= len(st): continue
        M = struct.unpack_from('<16f', d, q + 2)
        if risenlrent._matrix_ok(M): out.append((q, M)); p = q + 66
    return out

def shapes(d):
    """tvary vsech entit vrstvy; data: sit = jmeno, kvadr = (stred, polovicni rozmery, natoceni),
    kapsle = (vyska valce, polomer, natoceni, stred), koule = (polomer, stred)"""
    found = risenlrent.strings(d)
    if not found: return []
    st, end = found
    if 'ShapeType' not in st or 'bTPropertyContainer<enum eECollisionGroup>' not in st: return []
    at = {s: i for i, s in enumerate(st)}
    bodies = [(m.start(), m[1][0]) for m in re.finditer(re.escape(struct.pack('<HHHIH', at['Group'],
              at['bTPropertyContainer<enum eECollisionGroup>'], 0x1e, 6, 0xc9)) + b'(.)\0\0\0', d[:end], re.S)]
    places = entities(d, st, end); out = []; ib = ip = -1
    for m in re.finditer(re.escape(struct.pack('<H', at['ShapeType'])) + b'..\x1e\0\x06\0\0\0\xc9\0(.)\0\0\0', d[:end], re.S):
        while ib + 1 < len(bodies) and bodies[ib + 1][0] < m.start(): ib += 1
        while ip + 1 < len(places) and places[ip + 1][0] < m.start(): ip += 1
        o = m.start(); prop = {}
        while True:                              # vlastnosti za sebou: jmeno, typ, 1e 00, velikost, hodnota
            a, b, c, n = struct.unpack_from('<HHHI', d, o)
            if c != 0x1e or a >= len(st) or n > 64: break
            prop[st[a]] = d[o + 10:o + 10 + n]; o += 10 + n
        if ip < 0 or ib < 0 or 'FileVersion' not in prop: continue
        o += 2; kind = m[1][0]                   # za vlastnostmi verze a pak tvar
        if kind == MESH: data = st[struct.unpack_from('<H', d, o)[0]]
        elif kind == BOX: data = struct.unpack_from('<15f', d, o)
        elif kind == CAPSULE: data = struct.unpack_from('<14f', d, o)
        elif kind == SPHERE: data = struct.unpack_from('<4f', d, o)
        else: continue
        body_flags = d[bodies[ib][0]:bodies[ib][0] + 54]       # Group 16 B, Range 16 B, DisableCollision, DisableResponse
        out.append(Shape(kind, bodies[ib][1], prop['Group'][2], bool(body_flags[42] or body_flags[53] or
                   prop['DisableCollision'][0] or prop['DisableResponse'][0]), prop['Material'][2], places[ip][1], data))
    return out

def _layer(e): return e.path, shapes(risenpak.read_data(e))

def read_world(data):
    """[(vrstva, Shape)] z celeho sveta bez zkusebnich urovni"""
    layers = [e for e in risenpak.read_pak(os.path.join(data, 'common/projects.pak'))
              if e.path.startswith('World/') and e.path.endswith('.lrent') and 'test' not in e.path.lower()]
    with ProcessPoolExecutor(6) as pool:
        return [(path, s) for path, found in pool.map(_layer, layers, chunksize=8) for s in found]

def drawn_places(data):
    """mista (matice) vseho, co ma v datech kresleny model"""
    places = set()
    for e in risenpak.read_pak(os.path.join(data, 'common/projects.pak')):
        if not (e.path.startswith('World/') and e.path.endswith('.lrent')): continue
        d = risenpak.read_data(e)
        places.update(M for _n, _m, M in risenlrent.meshes(d))
        places.update(M for _n, _m, M in risenlrent.placements(d, 'ResourceFilePath', 'bCString', ('.xac',)))
    return places

def is_solid(shape, drawn):
    """postavy, predmety, dvere a spoustece ne; jednoduche tvary jen u veci, ktera je videt
    (hra ma i neviditelne zabrany, nekolik desitek metru velke)"""
    if shape.disabled or (shape.body, shape.group) not in ((STATIC, STATIC_SHAPE), (TREE, TRUNK)): return False
    return shape.kind == MESH or shape.body == TREE or shape.matrix in drawn

FLIP = np.diag([1.0, 1.0, -1.0, 1.0])            # levotociva soustava hry -> pravotociva

def entity_matrix(M):
    """radkova matice hry v cm -> sloupcova 4x4 v metrech"""
    world = np.array(M, float).reshape(4, 4).T
    world[:3, 3] *= SCALE
    return FLIP @ world @ FLIP

def local_matrix(rotation, center, size):
    """natoceni (radky = osy tvaru) a stred v cm hry, rozmery v metrech -> sloupcova 4x4"""
    local = np.eye(4)
    local[:3, :3] = np.array(rotation, float).reshape(3, 3).T
    local[:3, 3] = np.array(center, float) * SCALE
    return FLIP @ local @ FLIP @ np.diag([*size, 1.0])

def unit_box():
    v = np.array([(x, y, z) for x in (-1, 1) for y in (-1, 1) for z in (-1, 1)], float)
    quads = [(0, 1, 3, 2), (4, 6, 7, 5), (0, 4, 5, 1), (2, 3, 7, 6), (0, 2, 6, 4), (1, 5, 7, 3)]
    return v, np.array([t for a, b, c, d in quads for t in ((a, b, c), (a, c, d))])

def unit_capsule(straight, sides=8):
    """kapsle kolem osy Y s polomerem 1, cela vysoka 2; straight = jakou cast vysky ma valec"""
    cap = 1 - straight
    rings = [(straight, 1.0), (straight + cap * math.sin(math.pi / 4), math.cos(math.pi / 4))]
    rings = [(-y, r) for y, r in reversed(rings)] + rings
    v = [(r * math.cos(2 * math.pi * i / sides), y, r * math.sin(2 * math.pi * i / sides)) for y, r in rings for i in range(sides)]
    t = []
    for ring in range(len(rings) - 1):
        for i in range(sides):
            a, b = ring * sides + i, ring * sides + (i + 1) % sides
            t += [(a, a + sides, b + sides), (a, b + sides, b)]
    low, high = len(v), len(v) + 1; v += [(0, -1, 0), (0, 1, 0)]; top = (len(rings) - 1) * sides
    for i in range(sides):
        t += [(low, i, (i + 1) % sides), (high, top + (i + 1) % sides, top + i)]
    return np.array(v, float), np.array(t)

def primitive(shape):
    """-> (klic site, matice site do entity)"""
    d = shape.data
    if shape.kind == BOX:
        return ('kvadr',), local_matrix(d[6:15], d[0:3], [max(h, 0.1) * SCALE for h in d[3:6]])
    if shape.kind == SPHERE:
        return ('kapsle', 0), local_matrix(np.eye(3), d[1:4], [d[0] * SCALE] * 3)
    height, radius = d[0], d[1]; half = height / 2 + radius
    straight = round(height / 2 / half * 12) / 12     # par druhu kapsli; cela vyska a polomer sedi presne
    return ('kapsle', min(straight, 11 / 12)), local_matrix(d[2:11], d[11:14], [radius * SCALE, half * SCALE, radius * SCALE])

def main():
    import argparse
    sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
    import scena
    ap = argparse.ArgumentParser(description='kolizni model Risenu do pripravene sceny')
    ap.add_argument('data'); ap.add_argument('scena')
    a = ap.parse_args(); t0 = time.time()
    if not os.path.exists(os.path.join(a.scena, 'scena.json')): sys.exit('chyba: %s nema scena.json' % a.scena)
    files = {base(e.path): e for e in risenpak.read_pak(os.path.join(a.data, 'common/physics.pak')) if e.path.endswith('._xcom')}
    drawn = drawn_places(a.data)
    places = collections.defaultdict(list); seen = set(); counts = collections.Counter(); missing = set()
    for _layer_path, shape in read_world(a.data):
        if not is_solid(shape, drawn): continue
        if shape.kind == MESH:
            key, local = ('sit', base(shape.data)), np.eye(4)
            if key[1] not in files: missing.add(key[1]); continue
        else: key, local = primitive(shape)
        row = tuple(scena.numbers((entity_matrix(shape.matrix) @ local)[:3].reshape(-1), 5))
        if (key, row) in seen: continue          # tataz vec ulozena ve vic vrstvach
        seen.add((key, row)); places[key].append(list(row)); counts[key[0]] += 1
    meshes = []; total = 0
    for i, (key, rows) in enumerate(sorted(places.items(), key=lambda kv: str(kv[0]))):
        if key[0] == 'sit':
            parts = nxs_meshes(risenpak.read_data(files[key[1]])); v = []; t = []; n = 0
            if not any(len(triangles) for _p, triangles in parts): missing.add(key[1]); continue
            for positions, triangles in parts: v.append(positions * [1, 1, -1]); t.append(triangles + n); n += len(positions)
            v = np.concatenate(v); t = np.concatenate(t)
        elif key[0] == 'kvadr': v, t = unit_box()
        else: v, t = unit_capsule(key[1])
        name = 'kolize_%d.glmesh' % i
        with open(os.path.join(a.scena, name), 'wb') as f:
            f.write(b'GLMESH\0\0' + struct.pack('<IIII', 1, 1, len(v), t.size))
            f.write(v.astype('<f4').tobytes() + np.zeros((len(v), 2), '<f4').tobytes() + t.astype('<u4').tobytes())
        meshes.append({'mesh': name, 'places': rows}); total += len(t) * len(rows)
    scena.write(os.path.join(a.scena, 'kolize.json'), {'version': 1, 'collision': meshes},
                'kolizni model hry, pripravil risenkolize.py; popis v SolidWorld.h')
    scena.add_include(a.scena, 'kolize.json')
    print('%s: %s; %d siti, %d trojuhelniku po umisteni, chybi %s (%.0f s)' % (a.scena, ', '.join('%s %d' % kv for kv in counts.items()),
          len(meshes), total, sorted(missing) or 'nic', time.time() - t0))

if __name__ == '__main__': main()
