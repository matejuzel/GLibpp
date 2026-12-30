"""Vitr ve stromech, kerich a trave (Funkce-60): vlastni hodnoty vrcholu do siti sceny.

Do NOVE slozky napise scenu, ve ktere maji stromy, kere a trava u kazdeho vrcholu tri
cisla pro Examples/Svet/src/VertexWind.h (MeshData::custom):
  0  naklon v metrech pri nejsilnejsim vetru, 1  houpani v metrech, 2  faze v radianech
Strom (model s texturou SpeedTree, st_*) stoji korenem v pocatku: kmen se naklani s
druhou mocninou vysky, vetve se houpou podle vzdalenosti od osy. Trava a kere jsou slite
do kusu terenu, proto se vyska nad zemi pocita od nejblizsi rostliny hry pod vrcholem
(risenveg.py). Ostatni kusy se nekopiruji, nova scena na ne ukazuje relativni cestou.

Pouziti (z korene repa, python s numpy):
  python Examples/Svet/tools/risen/risenvitr.py <Risen/data> <scena> <nova scena>
Archivy hry se jen ctou. Vystup je z dat hry: jen pro soukrome pouziti, nikdy do gitu.
"""
import argparse, os, shutil, struct, sys, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import numpy as np
import risenpak, risenveg

ap = argparse.ArgumentParser(description='vitr do stromu, keru a travy sceny pro Svet')
ap.add_argument('data')
ap.add_argument('scena')
ap.add_argument('vystup')
a = ap.parse_args()
if os.path.exists(a.vystup):
    sys.exit('chyba: %s uz existuje - zvol novou slozku' % a.vystup)

PLANTS = ('nat_veg_herbs_01_diffuse_01__veg.png', 'nat_veg_herbs_02_diffuse_01__veg.png')
MESH_LINES = {'mesh': 1, 'meshblend': 1, 'part': 3, 'partblend': 3}   # kolikate slovo je soubor site
CUSTOM_SHIFT = 3                                                      # GlmeshLoader::kCustomShift
CELL = 1.0                                                            # bunka hledani korenu v metrech
PER_CELL = 4                                                          # tolik korenu se v bunce zkusi
t0 = time.time()


def plant_roots():
    """koreny rostlin hry v osach enginu (metry, z opacne)"""
    path = os.path.join(a.data, 'common', 'projects.pak')
    out = []
    with open(path, 'rb') as f:
        for e in risenpak.read_pak(path):
            if e.path.startswith('World/') and e.path.endswith('_Vegetation.lrent'):
                for _name, pos, _q, _sw, _sh in risenveg.instances(risenpak.read_data(e, f)):
                    out.append(pos)
    return np.array(out, np.float64) * (0.01, 0.01, -0.01)


def cell_key(x, z):
    return (np.floor(x / CELL).astype(np.int64) << 32) + np.floor(z / CELL).astype(np.int64)


def height_above_ground(points, roots, keys):
    """vyska nad korenem vodorovne nejblizsi rostliny; bez rostliny v okoli 0 (stoji)"""
    best = np.full(len(points), np.inf)
    ground = points[:, 1].copy()
    for dx in (-1, 0, 1):
        for dz in (-1, 0, 1):
            wanted = cell_key(points[:, 0] + dx * CELL, points[:, 2] + dz * CELL)
            first = np.searchsorted(keys, wanted)
            for k in range(PER_CELL):
                at = np.minimum(first + k, len(keys) - 1)
                root = roots[at]
                distance = (root[:, 0] - points[:, 0]) ** 2 + (root[:, 2] - points[:, 2]) ** 2
                usable = (keys[at] == wanted) & (root[:, 1] <= points[:, 1] + 0.3) & (root[:, 1] >= points[:, 1] - 4.0)
                closer = usable & (distance < best)
                best[closer] = distance[closer]
                ground[closer] = root[closer, 1]
    return np.maximum(points[:, 1] - ground, 0.0), np.isfinite(best)


def plant_values(points, height):
    # steblo se ohyba s vyskou cim dal vic, ker je tuzsi: naklon nejvys 0,5 m
    lean = np.minimum(0.5 * height * height / (0.4 + height), 0.5)
    sway = 0.1 * np.minimum(height, 1.0)
    phase = points[:, 0] * 0.9 + points[:, 2] * 1.1
    return np.column_stack((lean, sway, np.mod(phase, 2.0 * np.pi * 10.0)))


def tree_values(points):
    height = np.maximum(points[:, 1], 0.0)
    lean = height * height * 0.0035
    sway = np.hypot(points[:, 0], points[:, 2]) * 0.05
    phase = points[:, 0] * 0.9 + points[:, 1] * 0.5 + points[:, 2] * 1.1
    return np.column_stack((lean, sway, phase))


def with_custom(source, target, values):
    with open(source, 'rb') as f:
        data = f.read()
    _version, flags, vertices, indices = struct.unpack_from('<4I', data, 8)
    if (flags >> CUSTOM_SHIFT) & 7:
        sys.exit('chyba: %s uz vlastni hodnoty ma' % source)
    points = np.frombuffer(data, '<f4', vertices * 3, 24).reshape(-1, 3).astype(np.float64)
    custom = values(points).astype('<f4')
    indices_at = len(data) - 4 * indices
    with open(target, 'wb') as f:
        f.write(data[:12] + struct.pack('<I', flags | (custom.shape[1] << CUSTOM_SHIFT)) + data[16:indices_at])
        f.write(custom.tobytes())
        f.write(data[indices_at:])


roots = plant_roots()
keys = cell_key(roots[:, 0], roots[:, 2])
order = np.argsort(keys, kind='stable')
roots = roots[order]
keys = keys[order]
print('koreny rostlin: %d (%.0f s)' % (len(roots), time.time() - t0))

with open(os.path.join(a.scena, 'scena.txt'), encoding='utf-8') as f:
    lines = f.read().splitlines()

# model je strom, kdyz ma aspon jeden dil s texturou SpeedTree
trees = set()
model = None
for line in lines:
    words = line.split()
    if words and words[0] == 'model':
        model = words[1]
    elif words and words[0] in ('part', 'partblend'):
        texture = line.split(None, 4)[4]
        if os.path.basename(texture).lower().startswith('st_'):
            trees.add(model)

os.makedirs(a.vystup)
for name in os.listdir(a.scena):
    if name != 'scena.txt' and not name.endswith('.glmesh'):
        shutil.copy2(os.path.join(a.scena, name), a.vystup)

totals = {'vrcholu travy': 0, 'bez korene': 0, 'nejvyssi': 0.0}


def plants(points):
    height, found = height_above_ground(points, roots, keys)
    totals['vrcholu travy'] += len(points)
    totals['bez korene'] += int((~found).sum())
    totals['nejvyssi'] = max(totals['nejvyssi'], float(height.max()))
    return plant_values(points, height)


out = []
done = set()
model = None
for line in lines:
    words = line.split()
    if not words or words[0] not in MESH_LINES:
        if words and words[0] == 'model':
            model = words[1]
        if line.strip() != 'wind':          # driv se vitr psal k modelu
            out.append(line)
        continue
    at = MESH_LINES[words[0]]
    fields = line.split(None, at + 1)
    source = os.path.normpath(os.path.join(a.scena, fields[at]))
    texture = os.path.basename(fields[at + 1]).lower()
    values = None
    if words[0].startswith('part'):
        values = tree_values if model in trees else None
    elif texture in PLANTS:
        values = plants
    if values:
        fields[at] = os.path.basename(source)
        if source not in done:
            done.add(source)
            with_custom(source, os.path.join(a.vystup, fields[at]), values)
    else:
        fields[at] = os.path.relpath(source, a.vystup).replace(os.sep, '/')
    out.append(' '.join(fields))
with open(os.path.join(a.vystup, 'scena.txt'), 'w', encoding='utf-8', newline='\n') as f:
    f.write('\n'.join(out) + '\n')
print('stromu %d, siti s vetrem %d, %s (%.0f s)' % (len(trees), len(done), totals, time.time() - t0))
