"""Skutecne posunuti terenu a skal (displacement, backlog Funkce-57) pro hotovou scenu Risenu.

    python posunuti.py <slozka sceny> <vstupni scena.json> <vystupni scena.json>

Puvodni soubory nemeni: upravene kusy zapise do <slozka sceny>/posunuti a nova scena na ne ukazuje.

Teren je z nekolika vrstev, ktere lezi presne na sobe a maji ruzne UV i normaly. Aby se po posunuti
neprolinaly, nesmi posun na vrstve zaviset. Kazdy vrchol proto dostane tri vlastni hodnoty (custom v .glmesh):
smer posunu krat jeho sila 0..1, stejne pro vsechno, co se v tom miste potkava. Nula je tam, kde teren
navazuje na neco, co se neposouva (stavby), a na volnem okraji. Trojuhelniky zacinaji vsude stejnym
rohem, aby je karta ve vsech vrstvach rozdelila na bit stejne.
"""
import json, os, re, struct, sys
import numpy as np

NATURE = re.compile(r'^nat_(stone|ground)', re.I)
STONE = re.compile(r'^nat_stone', re.I)
GROUND_STRENGTH = 0.4      # hlina, trava a cesty jsou rovnejsi nez skala
DEPTH = 0.12               # m mezi nejhlubsim a nejvyssim mistem; kolize zustavaji na puvodnim povrchu
TILE = 3.0                 # m, po kterych se mapa vysek opakuje
HEIGHTS = 'nat_stone_rock_01_diffuse_01'   # jeji vysky (alfa normalove mapy) plati pro vsechny vrstvy
UV, COLORS, NORMALS = 1, 2, 4


def read_mesh(path):
    data = open(path, 'rb').read()
    version, flags, vertices, indices = struct.unpack('<4I', data[8:24])
    at = 24
    def take(count, kind, width):
        nonlocal at
        part = np.frombuffer(data, kind, count * width, at).reshape(count, width)
        at += part.nbytes
        return part
    mesh = {'positions': take(vertices, '<f4', 3)}
    if flags & UV: mesh['uvs'] = take(vertices, '<f4', 2)
    if flags & COLORS: mesh['colors'] = take(vertices, '<u4', 1)
    if flags & NORMALS: mesh['normals'] = take(vertices, '<f4', 3)
    if (flags >> 3) & 7: mesh['custom'] = take(vertices, '<f4', (flags >> 3) & 7)
    mesh['triangles'] = take(indices // 3, '<u4', 3)
    if version != 1 or at != len(data): raise SystemExit('necekany format: ' + path)
    return mesh


def write_mesh(path, mesh):
    flags = (UV if 'uvs' in mesh else 0) | (COLORS if 'colors' in mesh else 0) | (NORMALS if 'normals' in mesh else 0)
    flags |= mesh['custom'].shape[1] << 3
    with open(path, 'wb') as out:
        out.write(b'GLMESH\0\0' + struct.pack('<4I', 1, flags, len(mesh['positions']), mesh['triangles'].size))
        for name, kind in (('positions', '<f4'), ('uvs', '<f4'), ('colors', '<u4'), ('normals', '<f4'), ('custom', '<f4'), ('triangles', '<u4')):
            if name in mesh: out.write(np.ascontiguousarray(mesh[name], kind).tobytes())


def unit(v):
    return v / np.maximum(np.linalg.norm(v, axis=1, keepdims=True), 1e-9)


def main(folder, source, target):
    scene = json.load(open(os.path.join(folder, source), encoding='utf-8-sig'))
    listed = scene['materials']
    materials = listed if isinstance(listed, dict) else {m['name']: m for m in listed}
    texture = lambda name: os.path.basename(materials[name].get('texture', ''))
    heights = next(m['normalMap'] for m in materials.values()
                   if os.path.basename(m.get('texture', '')).lower().startswith(HEIGHTS) and '__nv' in m.get('normalMap', ''))

    meshes = []                     # (kus, poradi meshe v nem, mesh, material)
    for piece in scene['pieces']:
        name = piece.get('material')
        if not name or '__veg' in texture(name) or materials[name].get('alphaTest'): continue
        for k, file in enumerate(piece['meshes']):
            meshes.append((piece, k, read_mesh(os.path.join(folder, file)), name))
    names = sorted({m[3] for m in meshes})
    starts = np.cumsum([0] + [len(m[2]['positions']) for m in meshes])
    triangles = np.concatenate([m[2]['triangles'].astype(np.int64) + s for m, s in zip(meshes, starts)])
    owner = np.concatenate([np.full(len(m[2]['triangles']), names.index(m[3])) for m in meshes])
    positions = np.concatenate([m[2]['positions'] for m in meshes]) + np.float32(0)     # -0 -> 0
    _, place = np.unique(positions.view('V12').ravel(), return_inverse=True)            # stejne misto = na bit stejna poloha
    places = place.max() + 1

    corners = place[triangles]
    _, group = np.unique(np.sort(corners, 1), axis=0, return_inverse=True)
    group = group.ravel()
    groups = group.max() + 1
    nature = np.array([bool(NATURE.match(texture(n))) for n in names])

    # co lezi na posouvanem povrchu nebo pod nim, musi se delit stejne, i kdyz se samo neposune
    moving = nature.copy()
    while True:
        touched = np.zeros(groups, bool)
        touched[group[moving[owner]]] = True
        layered = np.bincount(group, minlength=groups) > 1
        more = moving.copy()
        more[np.unique(owner[touched[group] & layered[group]])] = True
        if (more == moving).all(): break
        moving = more

    natural_group = np.zeros(groups, bool)
    natural_group[group[nature[owner]]] = True
    natural = natural_group[group]
    fixed = np.zeros(places, bool)
    fixed[corners[~natural]] = True                     # navazuje na neco, co stoji
    surface = np.unique(np.sort(corners[natural], 1), axis=0)
    edges, uses = np.unique(np.concatenate([surface[:, [0, 1]], surface[:, [1, 2]], surface[:, [0, 2]]]), axis=0, return_counts=True)
    fixed[edges[uses != 2]] = True                      # volny okraj

    normals = np.concatenate([m[2].get('normals', np.zeros_like(m[2]['positions'])) for m in meshes]).astype(np.float64)
    alpha = np.concatenate([(m[2]['colors'].ravel() >> 24) / 255.0 if 'colors' in m[2] and materials[m[3]].get('blend')
                            else np.ones(len(m[2]['positions'])) for m in meshes])
    strength = np.array([1.0 if STONE.match(texture(n)) else GROUND_STRENGTH for n in names])
    used = triangles[natural].ravel()
    a, b, c = (positions[triangles[natural][:, k]].astype(np.float64) for k in range(3))
    flat = np.repeat(np.cross(b - a, c - a), 3, axis=0)
    direction = np.zeros((places, 3))
    own = unit(normals[used])
    np.add.at(direction, place[used], np.where(np.abs(own).sum(1, keepdims=True) > 0, own, unit(flat)))
    count = np.maximum(np.bincount(place[used], minlength=places), 1)
    fixed |= np.linalg.norm(direction, axis=1) / count < 0.3     # protichudne normaly: kam, neni jasne
    weights = np.repeat(strength[owner[natural]], 3)
    share = alpha[used]
    amount = np.bincount(place[used], weights * share, places) / np.maximum(np.bincount(place[used], share, places), 1e-6)
    custom = (unit(direction) * np.where(fixed, 0.0, amount)[:, None]).astype(np.float32) + np.float32(0)

    os.makedirs(os.path.join(folder, 'posunuti'), exist_ok=True)
    first_triangle = np.cumsum([0] + [len(m[2]['triangles']) for m in meshes])
    written = 0
    for i, (piece, k, mesh, name) in enumerate(meshes):
        if not moving[names.index(name)]: continue
        if 'custom' in mesh: raise SystemExit('kus uz ma vlastni hodnoty vrcholu: ' + piece['meshes'][k])
        mesh['custom'] = custom[place[starts[i]:starts[i + 1]]]
        start = np.argmin(corners[first_triangle[i]:first_triangle[i + 1]], 1)
        order = (start[:, None] + np.arange(3)) % 3
        mesh['triangles'] = np.take_along_axis(mesh['triangles'], order, 1)
        file = 'posunuti/%s' % os.path.basename(piece['meshes'][k])
        write_mesh(os.path.join(folder, file), mesh)
        piece['meshes'][k] = file
        written += 1
    for n, name in enumerate(names):
        if moving[n]: materials[name].update(displacement=DEPTH, displacementMap=heights, displacementTile=TILE)
    with open(os.path.join(folder, target), 'w', encoding='utf-8') as out:
        json.dump(scene, out, ensure_ascii=False, separators=(',', ':'))

    windings = np.zeros((groups, 2), bool)
    rolled = np.take_along_axis(corners, (np.argmin(corners, 1)[:, None] + np.arange(3)) % 3, 1)
    windings[group, (rolled[:, 1] < rolled[:, 2]).astype(int)] = True
    print('kusu %d, materialu %d (z toho jen delenych %d), mist %d, z nich se posouva %d'
          % (written, moving.sum(), (moving & ~nature).sum(), len(np.unique(corners[natural])), (np.abs(custom).sum(1) > 0).sum()))
    print('jen delene:', [names[n] for n in np.nonzero(moving & ~nature)[0]][:12])
    print('vrstev s opacnym poradim vrcholu:', int((windings.all(1) & natural_group).sum()))


if __name__ == '__main__':
    if len(sys.argv) != 4: raise SystemExit(__doc__)
    main(*sys.argv[1:])
