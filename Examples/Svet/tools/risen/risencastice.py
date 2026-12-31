"""Mistni mlha, prach, trist vodopadu, kour a poletujici listi Risenu pro Svet (Funkce-61).

Do slozky hotove sceny napise castice.json (a vlozi ho do scena.json; popis v Examples/Svet/src/Particles.h) a obrazky
castice_<n>.png. Hra ma u kazdeho zdroje castic jen jmeno sablony a misto (World/**_VFX.lrent);
sablona (VFX/Emitter/*.tple) rika, odkud, jak rychle a jak velke castice litaji, a za
vlastnostmi ma krivky zivota: velikost a barvu s krytim. Tvary jsou policka 8 x 8 v obrazku
ParticleFXShapes. Polohy a rychlosti jsou ve hre v cm a osa z je opacna.

Pouziti (z korene repa, python s numpy a Pillow):
  python Examples/Svet/tools/risen/risencastice.py <Risen/data> <scena>
Archivy hry se jen ctou. Vystup je z dat hry: jen pro soukrome pouziti, nikdy do gitu.
"""
import argparse, io, math, os, re, struct, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
import numpy as np
from PIL import Image
import risenpak, risenlrent, scena

WANTED = re.compile(r'VFX_EMT_(AreaFog_0\d\w*|Fog_\w+|Environment_\w*Winddrift\w*|Environment_CrystalFog\w+'
                    r'|Waterfall_Dust\w*|Lava_Smoke\w+)$')
DRIFTING = re.compile(r'Winddrift|Pollon')         # nese je vitr
GLOWING = re.compile(r'CrystalFog|Lava_Smoke')
# hra tu ma ostrou trist; mekky oblak vypada jako mlha lip
SHAPE = {35: 19}
SOFT_ONLY = re.compile(r'AreaFog')
ADDED = 6                                        # DrawStyle: castice se k obrazu pricita
SHAPES = 8                                       # policek v radku obrazku
NUMBERS = {'float': 'f', 'bool': 'B', 'long': 'i', 'int': 'i'}

ap = argparse.ArgumentParser(description='castice Risenu pro Svet')
ap.add_argument('data')
ap.add_argument('scena')
a = ap.parse_args()


def properties(d, st, end):
    """vlastnosti sablony: jmeno -> cisla nebo text (u16 jmeno, u16 typ, 1e 00, u32 velikost, data)"""
    out = {}
    last = 0
    for p in range(end - 10):
        if d[p + 4:p + 6] != b'\x1e\x00':
            continue
        name, kind = struct.unpack_from('<HH', d, p)
        size, = struct.unpack_from('<I', d, p + 6)
        if name >= len(st) or kind >= len(st) or size > 64 or p + 10 + size > end:
            continue
        value = d[p + 10:p + 10 + size]
        kind = st[kind]
        if kind.startswith('bC') and 'String' in kind and size == 2:
            i, = struct.unpack('<H', value)
            out[st[name]] = st[i] if i < len(st) else ''
        elif kind.startswith('bC') and size % 4 == 0:
            out[st[name]] = struct.unpack('<%df' % (size // 4), value)
        elif kind.startswith('bTPropertyContainer<enum') and size == 6:
            out[st[name]], = struct.unpack_from('<i', value, 2)   # pred hodnotou je verze
        elif size == 4:
            out[st[name]] = struct.unpack('<f' if kind == 'float' else '<i', value)[0]
        elif size == 1:
            out[st[name]] = value[0]
        if st[name] == 'GlobalSizeScale':
            last = p + 10 + size
    return out, last


def curves(d, p):
    """krivky za vlastnostmi: rychlost, obeh, otaceni, barva (t r g b a), velikost (t x y z)"""
    p += 2
    out = []
    for _ in range(6):
        flag, size, count = struct.unpack_from('<III', d, p)
        if flag != 1 or count == 0 or size % count or size > 4096:
            break
        floats = size // 4 // count
        out.append(np.frombuffer(d, '<f4', size // 4, p + 12).reshape(count, floats))
        p += 12 + size
        # za krivkou jsou jeste 4 bajty
        if p + 4 <= len(d) and struct.unpack_from('<I', d, p)[0] == 0:
            p += 4
    return out


def places():
    out = {}
    path = os.path.join(a.data, 'common', 'projects.pak')
    for e in risenpak.read_pak(path):
        if not (e.path.startswith('World/') and e.path.endswith('_VFX.lrent')):
            continue
        d = risenpak.read_data(e)
        found = risenlrent.strings(d)
        if not found:
            continue
        st, end = found
        for i, name in enumerate(st):
            if not WANTED.match(name):
                continue
            q = d.find(struct.pack('<H', i), 0, end)
            while 0 <= q and q + 66 <= end:
                M = struct.unpack_from('<16f', d, q + 2)
                if risenlrent._matrix_ok(M):
                    out.setdefault(name, []).append((M[12] / 100, M[13] / 100, -M[14] / 100))
                q = d.find(struct.pack('<H', i), q + 1, end)
    return out


def shape(images, texture, index, added):
    """policko obrazku s krytim; co hra k obrazu pricita (added), ma cerne pozadi: kryti je pak jas"""
    name = 'castice_%s%d%s.png' % ('b' if '02' in texture else '', index, '_zare' if added else '')
    target = os.path.join(a.scena, name)
    sheet = images[texture]
    side = sheet.shape[0] // SHAPES
    row, column = divmod(index, SHAPES)
    cell = sheet[row * side:(row + 1) * side, column * side:(column + 1) * side].copy()
    if added:
        light = cell[:, :, :3].max(2) * cell[:, :, 3] / 255.0
        light *= 255.0 / max(light.max(), 1.0)
        cell[:, :, :3] = np.where(light[:, :, None] > 0, cell[:, :, :3] * 255.0 / np.maximum(cell[:, :, :3].max(2), 1)[:, :, None], 255)
        cell[:, :, 3] = light
    cell[[0, -1], :, 3] = 0
    cell[:, [0, -1], 3] = 0
    Image.fromarray(cell.clip(0, 255).astype(np.uint8), 'RGBA').save(target)
    return name


images = {}
for e in risenpak.read_pak(os.path.join(a.data, 'compiled', 'images.pak')):
    name = os.path.basename(e.path)
    if name.startswith('ParticleFXShapes'):
        data = risenpak.read_data(e)
        picture = Image.open(io.BytesIO(data[data.find(b'DDS '):])).convert('RGBA')
        images[name.split('.')[0]] = np.asarray(picture).astype(np.float32)

found = places()
kinds = {}
total = 0
for e in risenpak.read_pak(os.path.join(a.data, 'common', 'templates.pak')):
    name = os.path.basename(e.path).split('.')[0]
    if name not in found:
        continue
    d = risenpak.read_data(e)
    st, end = risenlrent.strings(d)
    p, after = properties(d, st, end)
    c = curves(d, after)
    color = next(x for x in c if x.shape[1] == 5)
    size = c[-1]
    peak = color[color[:, 4].argmax()]
    scale = p['GlobalSizeScale'][0] * 0.01
    life = max(sum(p['Lifetime']) / 2, 0.5)
    # vic nez 200 castic na zdroj Svet neprijme (Particles.h)
    count = max(1, min(int(p['MaxNumParticles']), int(p['ParticlesPerSecond'] * life), 200))
    box = [v * 0.01 for v in p['StartBoxLocation']]
    offset = [v * 0.01 for v in p['StartLocationOffset']]
    box = [box[0] + offset[0], box[1] + offset[1], -box[5] - offset[2], box[3] + offset[0], box[4] + offset[1], -box[2] - offset[2]]
    v = [x * 0.01 for x in p['StartVelocity']]
    mean = [(v[0] + v[3]) / 2, (v[1] + v[4]) / 2, -(v[2] + v[5]) / 2]
    spread = max(v[3] - v[0], v[5] - v[2]) / 2
    rise = p['Acceleration'][1] * 0.01
    # u mlhy hra rychlost behem zivota rozjede a zase zastavi, prumer je polovicni
    if len(c) and len(c[1 if len(c) > 5 else 0]) == 3:
        mean = [x / 2 for x in mean]
        spread /= 2
        rise /= 2
    low = p['StartSize'][:3]
    high = p['StartSize'][3:]
    begin, finish = float(size[0][1]), float(size[-1][1])
    if not p.get('UseSizeScale'):
        begin = finish = 1.0
    if begin < 0.05:
        begin = 0.05
    height = 1 if p.get('UniformSize') == 0 or low[1] != low[0] else 0
    index = int(p['SubdivisionStart'])
    if SOFT_ONLY.search(name):
        index = SHAPE.get(index, index)
    texture = shape(images, os.path.basename(str(p['Texture'])).split('.')[0], index, p['DrawStyle'] == ADDED)
    spin = max(abs(p['SpinsPerSecond'][2]), abs(p['SpinsPerSecond'][5])) * 2 * math.pi if p.get('SpinParticles') else 0.0
    kind = {
        'texture': texture,
        'count': count,
        'lifetime': scena.number(life, 3),
        'box': {'min': scena.numbers(box[:3], 3), 'max': scena.numbers(box[3:], 3)},
        'velocity': scena.numbers(mean, 4),
        'spread': scena.number(spread, 4),
        'rise': scena.number(rise, 4),
        'width': scena.numbers((low[0] * scale * begin, high[0] * scale * begin), 4),
        'height': scena.numbers((low[height] * scale * begin, high[height] * scale * begin), 4),
        'growth': scena.number(finish / begin, 4),
        'spin': scena.number(spin, 4),
        'color': scena.numbers(peak[1:4], 4),
        'opacity': scena.number(peak[4], 4),
    }
    if GLOWING.search(name):
        kind['glows'] = True
    if DRIFTING.search(name):
        kind['windDrift'] = True
    kind['places'] = [scena.numbers(x, 2) for x in found[name]]
    kinds[name[8:]] = kind
    total += len(found[name])
scena.write(os.path.join(a.scena, 'castice.json'), {'version': 1, 'particles': kinds},
            'mistni mlha a dalsi castice, pripravil risencastice.py; popis v Particles.h')
scena.add_include(a.scena, 'castice.json')
print('%s: %d druhu, %d mist' % (a.scena, len(kinds), total))
