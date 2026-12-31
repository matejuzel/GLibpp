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
sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
import numpy as np
import risenpak, risenveg, scena

ap = argparse.ArgumentParser(description='vitr do stromu, keru a travy sceny pro Svet')
ap.add_argument('data')
ap.add_argument('scena')
ap.add_argument('vystup')
a = ap.parse_args()
if os.path.exists(a.vystup):
    sys.exit('chyba: %s uz existuje - zvol novou slozku' % a.vystup)

PLANTS = ('nat_veg_herbs_01_diffuse_01__veg.png', 'nat_veg_herbs_02_diffuse_01__veg.png')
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

scene = scena.Scene.load(a.scena)
scene.move(a.scena, a.vystup)
scene.name = os.path.basename(os.path.normpath(a.vystup))


def texture_of(material):
    return os.path.basename(scene.materials[material].get('texture', '')).lower()


# model je strom, kdyz ma aspon jeden dil s texturou SpeedTree
trees = {name for name, model in scene.models.items()
         if any(texture_of(part['material']).startswith('st_') for part in model['parts'])}

os.makedirs(a.vystup)
for name in os.listdir(a.scena):
    if name != 'scena.json' and not name.endswith('.glmesh'):
        shutil.copy2(os.path.join(a.scena, name), a.vystup)

totals = {'vrcholu travy': 0, 'bez korene': 0, 'nejvyssi': 0.0}


def plants(points):
    height, found = height_above_ground(points, roots, keys)
    totals['vrcholu travy'] += len(points)
    totals['bez korene'] += int((~found).sum())
    totals['nejvyssi'] = max(totals['nejvyssi'], float(height.max()))
    return plant_values(points, height)


done = set()


def in_wind(mesh, values):
    """sit s vlastnimi hodnotami vrcholu ve slozce nove sceny -> jeji jmeno"""
    name = os.path.basename(mesh)
    if mesh not in done:
        done.add(mesh)
        with_custom(os.path.join(a.vystup, mesh), os.path.join(a.vystup, name), values)
    return name


for piece in scene.pieces:
    if texture_of(piece['material']) in PLANTS:
        piece['meshes'] = [in_wind(mesh, plants) for mesh in piece['meshes']]
for name in trees:
    for part in scene.models[name]['parts']:
        part['mesh'] = in_wind(part['mesh'], tree_values)
scene.save(a.vystup, 'pripravil Examples/Svet/tools/risen/risenvitr.py; data hry, jen pro soukrome pouziti')
print('stromu %d, siti s vetrem %d, %s (%.0f s)' % (len(trees), len(done), totals, time.time() - t0))
