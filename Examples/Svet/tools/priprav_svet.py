"""Priprava dat pro prohlizec sveta (Examples/Svet, backlog Funkce-18).

Prevede jeden nebo vic OBJ s materialy (MTL, map_Kd) na slozku, kterou cte
Svet.exe:
  scena.txt          radky "mesh <soubor.glmesh> <textura | ->" a
                     "bounds minx miny minz maxx maxy maxz" (metry, osy enginu)
  kus_<n>.glmesh     sit jednoho kusu: trojuhelniky jedne textury v jedne
                     bunce mrizky (--bunka metru) - engine pak odrezava kusy
                     mimo pohled (Funkce-16) a kresli je po texturach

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


def read_mtl(path):
    """material -> absolutni cesta textury (map_Kd) nebo None"""
    textures = {}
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
    return textures


class Chunk:
    __slots__ = ('texture', 'remap', 'positions', 'uvs', 'indices')

    def __init__(self, texture):
        self.texture = texture
        self.remap = {}        # (vi, ti) -> index v kusu
        self.positions = []    # x, y, z ploche
        self.uvs = []          # u, v ploche
        self.indices = []


def convert(out_dir, inputs, scale, flip_z, cell):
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
        uvs = []         # (u, v_engine)
        materials = {}
        texture = None
        obj_dir = os.path.dirname(os.path.abspath(obj))
        with open(obj, encoding='utf-8', errors='replace') as f:
            for line in f:
                if not line or line[0] == '#':
                    continue
                tag, _, rest = line.partition(' ')
                if tag == 'v':
                    x, y, z = rest.split()[:3]
                    p = (float(x) * scale, float(y) * scale, float(z) * scale * zs)
                    positions.append(p)
                    for i in range(3):
                        if p[i] < bmin[i]: bmin[i] = p[i]
                        if p[i] > bmax[i]: bmax[i] = p[i]
                elif tag == 'vt':
                    u, v = rest.split()[:2]
                    uvs.append((float(u), 1.0 - float(v)))
                elif tag == 'mtllib':
                    materials.update(read_mtl(os.path.join(obj_dir, rest.strip())))
                elif tag == 'usemtl':
                    texture = materials.get(rest.strip())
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
                        corners.append((vi, ti))
                    for k in range(1, len(corners) - 1):
                        tri = (corners[0], corners[k], corners[k + 1])
                        cx = sum(positions[c[0]][0] for c in tri) / 3.0
                        cz = sum(positions[c[0]][2] for c in tri) / 3.0
                        key = (texture, math.floor(cx / cell), math.floor(cz / cell))
                        ch = chunks.get(key)
                        if ch is None:
                            ch = chunks[key] = Chunk(texture)
                        for c in tri:
                            idx = ch.remap.get(c)
                            if idx is None:
                                idx = ch.remap[c] = len(ch.positions) // 3
                                ch.positions.extend(positions[c[0]])
                                ch.uvs.extend(uvs[c[1]] if c[1] >= 0 else (0.0, 0.0))
                            ch.indices.append(idx)
                        total_tris += 1
        print(f'{obj}: nacteno ({time.time() - t0:.0f} s, {total_tris} trojuhelniku celkem)')

    os.makedirs(out_dir)
    lines = []
    # po texturach, aby prohlizec menil texturu co nejmene
    ordered = sorted(chunks.items(), key=lambda kv: (kv[0][0] or '', kv[0][1], kv[0][2]))
    for n, (key, ch) in enumerate(ordered):
        name = f'kus_{n}.glmesh'
        v = len(ch.positions) // 3
        with open(os.path.join(out_dir, name), 'wb') as f:
            f.write(b'GLMESH\0\0')
            f.write(struct.pack('<IIII', 1, 1, v, len(ch.indices)))
            f.write(struct.pack(f'<{len(ch.positions)}f', *ch.positions))
            f.write(struct.pack(f'<{len(ch.uvs)}f', *ch.uvs))
            f.write(struct.pack(f'<{len(ch.indices)}I', *ch.indices))
        tex = os.path.relpath(ch.texture, out_dir).replace('\\', '/') if ch.texture else '-'
        lines.append(f'mesh {name} {tex}')
    with open(os.path.join(out_dir, 'scena.txt'), 'w', encoding='utf-8') as f:
        f.write('# pripravil Examples/Svet/tools/priprav_svet.py: ' + ' '.join(os.path.basename(i) for i in inputs) + '\n')
        f.write('bounds ' + ' '.join(f'{x:.3f}' for x in bmin + bmax) + '\n')
        f.write('\n'.join(lines) + '\n')
    print(f'{out_dir}: {len(ordered)} kusu, {total_tris} trojuhelniku, '
          f'rozsah {bmax[0] - bmin[0]:.0f} x {bmax[1] - bmin[1]:.0f} x {bmax[2] - bmin[2]:.0f} m ({time.time() - t0:.0f} s)')


def main():
    ap = argparse.ArgumentParser(description='OBJ + MTL -> kusy .glmesh pro Examples/Svet')
    ap.add_argument('vystup', help='nova cilova slozka')
    ap.add_argument('obj', nargs='+', help='vstupni OBJ (s mtllib a usemtl)')
    ap.add_argument('--meritko', type=float, default=1.0, help='nasobek souradnic (cm -> m: 0.01)')
    ap.add_argument('--z-ven', action='store_true', help='levotocivy vstup: zrcadlit Z (a tim obratit poradi vrcholu)')
    ap.add_argument('--bunka', type=float, default=100.0, help='velikost bunky mrizky kusu v metrech po prevodu')
    a = ap.parse_args()
    convert(a.vystup, a.obj, a.meritko, a.z_ven, a.bunka)


if __name__ == '__main__':
    main()
