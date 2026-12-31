"""Priprava dat pro prohlizec sveta (Examples/Svet, backlog Funkce-18).

Prevede jeden nebo vic OBJ s materialy (MTL, map_Kd) na slozku, kterou cte
Svet.exe:
  scena.json         popis sceny (GLibpp/src/Engine/Assets/SceneDescription.h):
                     kusy po materialech, material = textura. Z MTL se prevezme
                     "d" < 1 = pruhledne michani (Funkce-34; tyhle kusy jsou az
                     za ostatnimi, v poradi prvniho vyskytu - na poradi vrstev
                     zalezi), map_d = alfa test (listi, trava, ploty - Funkce-32;
                     rozhoduje alfa kanal textury z map_Kd, obsah map_d se necte)
                     a nestandardni "range <metry>" = dosah zobrazeni (trava;
                     jeji kusy maji bunku nejvys tretinu dosahu)
  kus_<n>.glmesh     sit jednoho kusu: trojuhelniky jedne textury v jedne
                     bunce mrizky (--bunka metru) - engine pak odrezava kusy
                     mimo pohled (Funkce-16) a kresli je po texturach;
                     normaly vrcholu (vn) prevezme, kdyz je maji vsechny
                     vrcholy kusu (hladke stinovani)

Prevod souradnic (--z-ven): vstup v levotocive soustave (osa Z dopredu, predni
strana trojuhelniku = vrcholy po smeru hodin, jako export Gothicu) se zrcadli
podle Z - tim vznikne pravotociva soustava enginu a poradi vrcholu se samo
obrati na proti smeru hodin. --meritko prevede jednotky (cm -> m = 0.01).
UV: OBJ ma v = 0 dole, .glmesh nahore - v se otoci.

Pouziti (z korene repa):
  python Examples/Svet/tools/priprav_svet.py data/gothic/svet \\
      data/gothic/world/world.obj data/gothic/world/world_vobs.obj --meritko 0.01 --z-ven
Cilova slozka nesmi existovat (nic se neprepisuje). Jen standardni knihovna.
"""

import argparse
import math
import os
import struct
import sys
import time

sys.dont_write_bytecode = True
import scena  # noqa: E402


ALPHA = set()   # absolutni cesty textur, jejichz material ma map_d (alfa test)
BLEND = set()   # jmena materialu s d < 1 (pruhledne michani)
RANGE = {}      # absolutni cesta textury -> dosah zobrazeni v metrech (MTL "range")
SCROLL = {}     # absolutni cesta textury -> (u, v) posun textury za sekundu (MTL "scroll")
LAYER = {}      # absolutni cesta textury -> poradi michani (MTL "vrstva"; vychozi 0, vyssi pozdeji)


def read_mtl(path):
    """material -> absolutni cesta textury (map_Kd) nebo None; textury materialu
    s map_d (pruhlednost) pridava do ALPHA"""
    textures = {}
    alpha = set()
    ranges = {}
    scrolls = {}
    layers = {}
    current = None
    base = os.path.dirname(os.path.abspath(path))
    with open(path, encoding='utf-8', errors='replace') as f:
        for line in f:
            parts = line.strip().split(None, 1)
            if not parts:
                continue
            if parts[0] == 'newmtl' and len(parts) > 1:
                current = parts[1].strip()
                textures.setdefault(current, None)
            elif parts[0] == 'map_Kd' and len(parts) > 1 and current is not None:
                textures[current] = os.path.normpath(os.path.join(base, parts[1].strip()))
            elif parts[0] == 'map_d' and current is not None:
                alpha.add(current)
            elif parts[0] == 'range' and current is not None and len(parts) > 1:
                try: ranges[current] = float(parts[1])
                except ValueError: pass
            elif parts[0] == 'scroll' and current is not None and len(parts) > 1:
                try:
                    u, v = (float(x) for x in (parts[1].split() + ['0'])[:2])
                    scrolls[current] = (u, v)
                except ValueError: pass
            elif parts[0] == 'vrstva' and current is not None and len(parts) > 1:
                try: layers[current] = int(parts[1])
                except ValueError: pass
            elif parts[0] == 'd' and current is not None and len(parts) > 1:
                try:
                    if float(parts[1]) < 1.0: BLEND.add(current)
                except ValueError:
                    pass
    ALPHA.update(textures[m] for m in alpha if textures.get(m))
    RANGE.update((textures[m], r) for m, r in ranges.items() if textures.get(m))
    SCROLL.update((textures[m], r) for m, r in scrolls.items() if textures.get(m))
    LAYER.update((textures[m], r) for m, r in layers.items() if textures.get(m))
    return textures


class Chunk:
    __slots__ = ('texture', 'blend', 'order', 'remap', 'positions', 'uvs', 'colors', 'colored', 'normals', 'smooth', 'indices')

    def __init__(self, texture, blend, order):
        self.texture = texture
        self.blend = blend     # pruhledne michani (material s d < 1)
        self.order = order     # poradi prvniho vyskytu (pruhledne kusy se kresli v nem)
        self.remap = {}        # (vi, ti, ni) -> index v kusu
        self.positions = []    # x, y, z ploche
        self.uvs = []          # u, v ploche
        self.colors = []       # ARGB na vrchol (jen kdyz colored)
        self.colored = False
        self.normals = []      # x, y, z ploche (jen kdyz smooth: vsechny vrcholy maji vn)
        self.smooth = True
        self.indices = []


def convert(out_dir, inputs, scale, flip_z, cell, start=None):
    if os.path.exists(out_dir):
        sys.exit(f'chyba: {out_dir} uz existuje - zvol novou slozku')

    chunks = {}
    zs = -1.0 if flip_z else 1.0
    bmin = [math.inf] * 3
    bmax = [-math.inf] * 3
    total_tris = 0
    t0 = time.time()

    for obj in inputs:
        positions = []   # prevedene (x, y, z)
        colors = []      # ARGB vrcholu, None = bez barvy ("v x y z r g b [a]", 0..1)
        uvs = []         # (u, v_engine)
        normals = []     # jednotkove, v osach enginu
        materials = {}
        texture = None
        blend = False
        obj_dir = os.path.dirname(os.path.abspath(obj))
        with open(obj, encoding='utf-8', errors='replace') as f:
            for line in f:
                if not line or line[0] == '#':
                    continue
                tag, _, rest = line.partition(' ')
                if tag == 'v':
                    vals = rest.split()
                    x, y, z = vals[:3]
                    p = (float(x) * scale, float(y) * scale, float(z) * scale * zs)
                    positions.append(p)
                    if len(vals) >= 6:
                        c = [min(255, max(0, int(float(t) * 255.0 + 0.5))) for t in vals[3:7]] + [255]
                        colors.append((c[3] << 24) | (c[0] << 16) | (c[1] << 8) | c[2])
                    else:
                        colors.append(None)
                    for i in range(3):
                        if p[i] < bmin[i]: bmin[i] = p[i]
                        if p[i] > bmax[i]: bmax[i] = p[i]
                elif tag == 'vt':
                    u, v = rest.split()[:2]
                    uvs.append((float(u), 1.0 - float(v)))
                elif tag == 'vn':
                    x, y, z = (float(t) for t in rest.split()[:3])
                    z *= zs
                    length = math.sqrt(x * x + y * y + z * z)
                    normals.append((x / length, y / length, z / length) if length > 1e-6 else (0.0, 1.0, 0.0))
                elif tag == 'mtllib':
                    materials.update(read_mtl(os.path.join(obj_dir, rest.strip())))
                elif tag == 'usemtl':
                    texture = materials.get(rest.strip())
                    blend = rest.strip() in BLEND
                elif tag == 'f':
                    corners = []
                    for c in rest.split():
                        a = c.split('/')
                        vi = int(a[0])
                        vi = vi - 1 if vi > 0 else len(positions) + vi
                        ti = -1
                        if len(a) > 1 and a[1]:
                            ti = int(a[1])
                            ti = ti - 1 if ti > 0 else len(uvs) + ti
                        ni = -1
                        if len(a) > 2 and a[2]:
                            ni = int(a[2])
                            ni = ni - 1 if ni > 0 else len(normals) + ni
                        corners.append((vi, ti, ni))
                    for k in range(1, len(corners) - 1):
                        tri = (corners[0], corners[k], corners[k + 1])
                        cx = sum(positions[c[0]][0] for c in tri) / 3.0
                        cz = sum(positions[c[0]][2] for c in tri) / 3.0
                        c = min(cell, RANGE[texture] / 3.0) if texture in RANGE else cell
                        key = (texture, blend, math.floor(cx / c), math.floor(cz / c))
                        ch = chunks.get(key)
                        if ch is None:
                            ch = chunks[key] = Chunk(texture, blend, len(chunks))
                        for c in tri:
                            idx = ch.remap.get(c)
                            if idx is None:
                                idx = ch.remap[c] = len(ch.positions) // 3
                                ch.positions.extend(positions[c[0]])
                                ch.uvs.extend(uvs[c[1]] if c[1] >= 0 else (0.0, 0.0))
                                col = colors[c[0]]
                                ch.colors.append(0xFFFFFFFF if col is None else col)
                                ch.colored = ch.colored or col is not None
                                ch.normals.extend(normals[c[2]] if c[2] >= 0 else (0.0, 1.0, 0.0))
                                ch.smooth = ch.smooth and c[2] >= 0
                            ch.indices.append(idx)
                        total_tris += 1
        print(f'{obj}: nacteno ({time.time() - t0:.0f} s, {total_tris} trojuhelniku celkem)')

    os.makedirs(out_dir)
    scene = scena.Scene(os.path.basename(os.path.normpath(out_dir)))
    scene.head['bounds'] = {'min': scena.numbers(bmin, 3), 'max': scena.numbers(bmax, 3)}
    if start:
        scene.head['start'] = {'position': scena.numbers(start[:3], 3), 'yaw': scena.number(start[3], 3)}
    # nepruhledne po texturach (prohlizec meni texturu co nejmene), pruhledne
    # az za nimi v poradi prvniho vyskytu (vrstvy se michaji v poradi)
    # (vrstva = textura, poradi vrstev podle jejiho prvniho vyskytu; uvnitr
    # vrstvy po bunkach, aby sly kusy jedne vrstvy po sobe - jedna davka)
    first = {}
    for ch in chunks.values():
        if ch.blend: first[ch.texture] = min(first.get(ch.texture, ch.order), ch.order)
    ordered = sorted(chunks.items(), key=lambda kv: (1, LAYER.get(kv[1].texture, 0), first[kv[1].texture], kv[0][2], kv[0][3]) if kv[1].blend
                     else (0, kv[0][0] or '', kv[1].colored, kv[0][2], kv[0][3]))   # s barvami jiny shader: po sobe
    for n, (key, ch) in enumerate(ordered):
        name = f'kus_{n}.glmesh'
        v = len(ch.positions) // 3
        with open(os.path.join(out_dir, name), 'wb') as f:
            f.write(b'GLMESH\0\0')
            f.write(struct.pack('<IIII', 1, 1 | (2 if ch.colored else 0) | (4 if ch.smooth else 0), v, len(ch.indices)))
            f.write(struct.pack(f'<{len(ch.positions)}f', *ch.positions))
            f.write(struct.pack(f'<{len(ch.uvs)}f', *ch.uvs))
            if ch.colored:
                f.write(struct.pack(f'<{len(ch.colors)}I', *ch.colors))
            if ch.smooth:
                f.write(struct.pack(f'<{len(ch.normals)}f', *ch.normals))
            f.write(struct.pack(f'<{len(ch.indices)}I', *ch.indices))
        scene.piece(name, scene.material(*surface_of(ch, out_dir)))
        scene.surface(surface_of(ch, out_dir)[0], **traits_of(ch.texture))
    scene.save(out_dir, 'pripravil Examples/Svet/tools/priprav_svet.py: ' + ' '.join(os.path.basename(i) for i in inputs))
    print(f'{out_dir}: {len(ordered)} kusu, {total_tris} trojuhelniku, '
          f'rozsah {bmax[0] - bmin[0]:.0f} x {bmax[1] - bmin[1]:.0f} x {bmax[2] - bmin[2]:.0f} m ({time.time() - t0:.0f} s)')


def surface_of(chunk, out_dir):
    """(cesta textury ze slozky sceny nebo None, michani)"""
    texture = os.path.relpath(chunk.texture, out_dir).replace('\\', '/') if chunk.texture else None
    return texture, bool(chunk.blend)


def traits_of(texture):
    """vlastnosti materialu, ktere jeho textura dostala z MTL"""
    out = {}
    if texture in ALPHA:
        out['alphaTest'] = True
    if texture in RANGE:
        out['range'] = scena.number(RANGE[texture], 3)
    if texture in SCROLL:
        out['scroll'] = scena.numbers(SCROLL[texture], 5)
    return out


def main():
    ap = argparse.ArgumentParser(description='OBJ + MTL -> kusy .glmesh pro Examples/Svet')
    ap.add_argument('vystup', help='nova cilova slozka')
    ap.add_argument('obj', nargs='+', help='vstupni OBJ (s mtllib a usemtl)')
    ap.add_argument('--meritko', type=float, default=1.0, help='nasobek souradnic (cm -> m: 0.01)')
    ap.add_argument('--z-ven', action='store_true', help='levotocivy vstup: zrcadlit Z (a tim obratit poradi vrcholu)')
    ap.add_argument('--bunka', type=float, default=100.0, help='velikost bunky mrizky kusu v metrech po prevodu')
    ap.add_argument('--start', type=float, nargs=4, metavar=('X', 'Y', 'Z', 'NATOCENI'), help='kde kamera zacne: metry a stupne')
    a = ap.parse_args()
    convert(a.vystup, a.obj, a.meritko, a.z_ven, a.bunka, a.start)


if __name__ == '__main__':
    main()
