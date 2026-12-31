"""Zapis a cteni sceny scena.json pro nastroje (format popisuje
GLibpp/src/Engine/Assets/SceneDescription.h). Jen standardni knihovna.

Scena je obycejny slovnik; Scene k nemu pridava to, co nastroje potrebuji vsechny:
material podle textury, kusy po materialech a hromadne umisteni z matic.
"""
import json
import math
import os
import re

WIDTH = 116          # delsi zapis se rozlozi na vic radku
PATHS = ('texture', 'bump', 'normalMap')     # vlastnosti materialu, ktere jsou cesty


# ---- cteni a zapis ----

def read(path):
    """slovnik ze souboru JSON; radky s komentarem // engine dovoluje, Python ne"""
    with open(path, encoding='utf-8-sig') as f:
        text = f.read()
    # texty v uvozovkach se necha byt, i kdyz je v nich //
    return json.loads(re.sub(r'"(?:\\.|[^"\\])*"|//[^\n]*', lambda m: m[0] if m[0][0] == '"' else '', text))


def number(value, digits):
    """cislo zaokrouhlene na tolik mist, cele bez desetinne tecky"""
    value = round(float(value), digits)
    return int(value) if value == int(value) else value


def numbers(values, digits):
    return [number(v, digits) for v in values]


def short(value):
    if isinstance(value, dict):
        inside = ', '.join('%s: %s' % (json.dumps(k, ensure_ascii=False), short(v)) for k, v in value.items())
        return '{ %s }' % inside if inside else '{}'
    if isinstance(value, (list, tuple)):
        return '[%s]' % ', '.join(map(short, value))
    if isinstance(value, float) and value == int(value):
        return str(int(value))
    return json.dumps(value, ensure_ascii=False)


def is_long(value):
    """ma smysl zkouset jeden radek? (velke seznamy se jinak skladaji zbytecne)"""
    return isinstance(value, (list, tuple, dict)) and len(value) > WIDTH


def pretty(value, indent, is_open=False):
    """kratka vec na jednom radku, delsi po clenech; is_open = vzdy po clenech"""
    if not is_open and not is_long(value):
        line = short(value)
        if len(line) + indent <= WIDTH or not isinstance(value, (list, tuple, dict)):
            return line
    pad = ' ' * (indent + 2)
    if isinstance(value, dict):
        rows = ['%s: %s' % (json.dumps(k, ensure_ascii=False), pretty(v, indent + 2)) for k, v in value.items()]
        return '{\n%s%s\n%s}' % (pad, (',\n' + pad).join(rows), ' ' * indent)
    if all(not isinstance(v, (list, tuple, dict)) for v in value):   # cisla a jmena vedle sebe
        rows, row = [], ''
        for text in map(short, value):
            if row and len(row) + len(text) + indent + 4 > WIDTH:
                rows.append(row)
                row = ''
            row += (', ' if row else '') + text
        rows.append(row)
    else:
        rows = [pretty(v, indent + 2) for v in value]
    return '[\n%s%s\n%s]' % (pad, (',\n' + pad).join(rows), ' ' * indent)


def write(path, data, comment=None):
    """data -> soubor; seznamy a tabulky sceny jsou vzdy po polozkach"""
    rows = []
    for key, value in data.items():
        opened = isinstance(value, dict) and key in ('materials', 'models', 'particles') and value \
            or isinstance(value, list) and key in ('objects', 'scatter', 'weather', 'weatherZones', 'pieces') and value
        rows.append('  %s: %s' % (json.dumps(key), pretty(value, 2, bool(opened))))
    with open(path, 'w', encoding='utf-8', newline='\n') as f:
        f.write('%s{\n%s\n}\n' % ('// %s\n' % comment if comment else '', ',\n'.join(rows)))


def add_include(folder, name):
    """scena.json ve slozce bude vkladat soubor name (jednou)"""
    path = os.path.join(folder, 'scena.json')
    data = read(path)
    if name in data.get('include', []):
        return
    data['include'] = data.get('include', []) + [name]
    order = ('version', 'name', 'editable', 'include')
    write(path, dict([(k, data[k]) for k in order if k in data] + [kv for kv in data.items() if kv[0] not in order]))


def curve(keys, digits=4):
    """[(hodina, hodnoty ...), ...] -> krivka pocasi; jediny klic plati cely den"""
    rows = [[number(k[0], 3)] + numbers(k[1:], digits) for k in keys]
    if len(rows) > 1:
        return rows
    return rows[0][1] if len(rows[0]) == 2 else rows[0][1:]


# ---- umisteni ----

def transform(matrix):
    """matice 3x4 (12 cisel po radcich) -> (poloha, uhly kolem X Y Z ve stupnich, meritko po
    osach); None = tak zapsat nejde (zkoseni, zrcadleni). Totez co sceneTransformOf v enginu."""
    m = [matrix[0:4], matrix[4:8], matrix[8:12]]
    scale = [math.sqrt(sum(m[r][c] ** 2 for r in range(3))) for c in range(3)]
    if min(scale) <= 0:
        return None
    r = [[m[row][c] / scale[c] for c in range(3)] for row in range(3)]
    cos_x = math.hypot(r[0][2], r[2][2])
    x = math.atan2(-r[1][2], cos_x)
    if cos_x > 1e-4:
        y, z = math.atan2(r[0][2], r[2][2]), math.atan2(r[1][0], r[1][1])
    else:
        y, z = math.atan2(-r[2][0], r[0][0]), 0.0
    back = rotation(x, y, z)
    if max(abs(back[a][b] - r[a][b]) for a in range(3) for b in range(3)) > 1e-3:
        return None
    return [m[row][3] for row in range(3)], [math.degrees(v) for v in (x, y, z)], scale


def rotation(x, y, z):
    """RotationY * RotationX * RotationZ, uhly v radianech"""
    cx, sx, cy, sy, cz, sz = math.cos(x), math.sin(x), math.cos(y), math.sin(y), math.cos(z), math.sin(z)
    return [[cy * cz + sy * sx * sz, sy * sx * cz - cy * sz, sy * cx],
            [cx * sz, cx * cz, -sx],
            [cy * sx * sz - sy * cz, cy * sx * cz + sy * sz, cy * cx]]


def scatter(model, matrices):
    """hromadna umisteni modelu: kazdy kus do te skupiny, ktere staci nejmin sloupcu"""
    groups = {}
    for matrix in matrices:
        parts = transform(matrix)
        if parts is None:
            groups.setdefault(('matrix',), []).append([float('%.6g' % v) for v in matrix])
            continue
        at, angle, scale = parts
        row = dict(zip('xyz', numbers(at, 3)))
        row.update(pitch=number(angle[0], 3), yaw=number(angle[1] % 360.0, 3), roll=number(angle[2], 3))
        columns = ['x', 'y', 'z', 'yaw']
        if row['pitch'] or row['roll']:
            columns += ['pitch', 'roll']
        if max(scale) - min(scale) < 1e-3 * max(scale):
            row['scale'] = number(sum(scale) / 3, 4)
            columns.append('scale')
        else:
            row.update(zip(('scaleX', 'scaleY', 'scaleZ'), numbers(scale, 4)))
            columns += ['scaleX', 'scaleY', 'scaleZ']
        groups.setdefault(tuple(columns), []).append([row[c] for c in columns])
    return [{'model': model, 'columns': list(c), 'items': rows} for c, rows in sorted(groups.items())]


# ---- skladani ----

class Scene:
    """scena.json, jak ji nastroje skladaji; hotovou zapise save"""

    def __init__(self, name):
        self.name = name
        self.include = []
        self.head = {}            # start, bounds, hand ...
        self.materials = {}
        self.models = {}
        self.pieces = []
        self.objects = []
        self.places = {}          # model -> matice
        self._names = {}          # (textura, michani) -> jmeno materialu

    @classmethod
    def load(cls, folder):
        """hotova scena ze slozky; umisteni (scatter) se nerozebira, jen prevezme"""
        data = read(os.path.join(folder, 'scena.json'))
        scene = cls(data.pop('name', ''))
        data.pop('version')
        scene.include = data.pop('include', [])
        scene.materials = data.pop('materials', {})
        scene.models = data.pop('models', {})
        scene.pieces = data.pop('pieces', [])
        scene.objects = data.pop('objects', [])
        scene.scatter = data.pop('scatter', [])
        scene.head = data
        for name, m in scene.materials.items():
            scene._names[m.get('texture'), m.get('blend', False)] = name
        return scene

    scatter = ()                  # uz hotova umisteni z load

    def material(self, texture, blend=False, **properties):
        """jmeno materialu s touto texturou (None = bez textury). Vlastnosti ma od textury, takze
        michana i nemichana varianta teze textury maji stejne"""
        key = texture, blend
        if key not in self._names:
            stem = os.path.splitext(os.path.basename(texture))[0] if texture else 'bez textury'
            name, n = stem, 2
            while name in self.materials:
                name, n = '%s %d' % (stem, n), n + 1
            twin = self.materials.get(self._names.get((texture, not blend)), {}) if texture else {}
            self._names[key] = name
            self.materials[name] = {'texture': texture} if texture else {}
            if blend:
                self.materials[name]['blend'] = True
            self.materials[name].update({k: v for k, v in twin.items() if k not in ('texture', 'blend')})
        if properties:
            self.surface(texture, **properties)
        return self._names[key]

    def surface(self, texture, **properties):
        """vlastnosti vsem materialum s touto texturou"""
        for blend in (False, True):
            if (texture, blend) in self._names:
                self.materials[self._names[texture, blend]].update(properties)

    def piece(self, mesh, material):
        """sit primo ve svete; po sobe jdouci se stejnym materialem jsou jedna polozka"""
        if not self.pieces or self.pieces[-1]['material'] != material:
            self.pieces.append({'material': material, 'meshes': []})
        self.pieces[-1]['meshes'].append(mesh)

    def part(self, model, mesh, material, near=0.0, far=0.0):
        part = {'mesh': mesh, 'material': material}
        if near:
            part['from'] = number(near, 3)
        if far:
            part['to'] = number(far, 3)
        self.models.setdefault(model, {'parts': []})['parts'].append(part)

    def place(self, model, matrix):
        self.places.setdefault(model, []).append(matrix)

    def move(self, old_folder, new_folder):
        """vsechny cesty k souborum: ze slozky old_folder tak, aby platily z new_folder"""
        def moved(name):
            return os.path.relpath(os.path.join(old_folder, name), new_folder).replace(os.sep, '/')
        self.include = [moved(x) for x in self.include]
        for m in self.materials.values():
            m.update({k: moved(m[k]) for k in PATHS if k in m})
        self._names = {(m.get('texture'), m.get('blend', False)): name for name, m in self.materials.items()}
        for p in self.pieces:
            p['meshes'] = [moved(x) for x in p['meshes']]
        for model in self.models.values():
            for p in model['parts']:
                if 'mesh' in p:
                    p['mesh'] = moved(p['mesh'])

    def save(self, folder, comment=None):
        data = {'version': 1, 'name': self.name}
        if self.include:
            data['include'] = self.include
        data.update(self.head)
        scatters = list(self.scatter)
        for model, matrices in self.places.items():
            scatters += scatter(model, matrices)
        for key, value in (('materials', self.materials), ('models', self.models), ('pieces', self.pieces),
                           ('objects', self.objects), ('scatter', scatters)):
            if value:
                data[key] = value
        write(os.path.join(folder, 'scena.json'), data, comment)


def light(offset, color, reach, flicker=0.0):
    """slozka "light" objektu"""
    out = {'offset': numbers(offset, 3), 'color': numbers(color, 3), 'range': number(reach, 3)}
    if flicker:
        out['flicker'] = number(flicker, 3)
    return out


def standing(model, matrix, name=None, **components):
    """polozka "objects": vec, na ktere zalezi jednotlive"""
    out = {'name': name} if name else {}
    if model:
        out['model'] = model
    parts = transform(matrix)
    if parts is None:
        out['matrix'] = [float('%.6g' % v) for v in matrix]
    else:
        at, angle, scale = parts
        out['position'] = numbers(at, 3)
        if any(numbers(angle, 3)):
            out['rotation'] = numbers(angle, 3)
        if max(scale) - min(scale) >= 1e-3 * max(scale):
            out['scale'] = numbers(scale, 4)
        elif number(scale[0], 4) != 1:
            out['scale'] = number(scale[0], 4)
    out.update(components)
    return out
