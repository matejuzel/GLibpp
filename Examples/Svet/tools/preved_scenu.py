"""Prevod slozky se starsim popisem sveta (scena.txt, pocasi.txt, castice.txt) na scena.json,
pocasi.json a castice.json (Funkce-97). Site a obrazky zustanou, jak jsou, a puvodni textove
soubory taky; Svet je uz necte.

Pouziti (z korene repa):
  python Examples/Svet/tools/preved_scenu.py <slozka> [jmeno sceny]
Hotovy soubor .json neprepise.
"""
import os
import sys

import scena

CURVES = {'slunce': 'sun', 'slunce_sila': 'sunPower', 'okoli': 'ambient', 'okoli_sila': 'ambientPower',
          'mlha': 'fog', 'mlha_sila': 'fogPower', 'zacatek': 'fogStart', 'dohled': 'fogEnd', 'obloha': 'sky',
          'opar': 'haze', 'mraky': 'clouds', 'mraky_barva': 'cloudColor'}
COLORS = ('sun', 'ambient', 'fog', 'sky', 'haze', 'cloudColor')

# vlastnost textury -> (kolik cisel nebo slov je pred jmenem textury, co z nich vznikne)
TRAITS = {
    'alpha': (0, lambda v: {'alphaTest': True}),
    'unlit': (0, lambda v: {'unlit': True}),
    'solid': (0, lambda v: {'solid': True}),
    'bump': (2, lambda v: {'bump': v[1], 'bumpDepth': float(v[0])}),
    'normal': (2, lambda v: {'normalMap': v[1]} if float(v[0]) == 1 else {'normalMap': v[1], 'normalStrength': float(v[0])}),
    'gloss': (2, lambda v: {'specular': float(v[0]), 'shininess': scena.number(v[1], 3)}),
    'shadow': (1, lambda v: {'shadowOpacity': float(v[0])}),
    'range': (1, lambda v: {'range': scena.number(v[0], 3)}),
    'ripple': (3, lambda v: {'ripple': {'scale': float(v[0]), 'scroll': scena.numbers(v[1:], 5)}}),
    'refract': (1, lambda v: {'refraction': scena.number(v[0], 4)}),
    'scroll': (2, lambda v: {'scroll': scena.numbers(v, 5)}),
    'frames': (3, lambda v: {'frames': {'columns': int(v[0]), 'rows': int(v[1]), 'rate': scena.number(v[2], 3)}}),
}


def scene_from(lines, name):
    out = scena.Scene(name)
    traits = {}

    def material(texture, blend):
        if texture == '-':
            return out.material(None, blend)
        return out.material(texture, blend, **traits.get(texture, {}))

    model, detail, lamp = None, None, 0
    for line in lines:
        words = line.split()
        if not words:
            continue
        key = words[0]
        if key in TRAITS:
            count, make = TRAITS[key]
            split = line.split(None, count + 1)
            if len(split) > count + 1:
                traits.setdefault(split[-1].rstrip(), {}).update(make(split[1:-1]))
        elif key == 'bounds':
            v = scena.numbers(words[1:], 3)
            out.head['bounds'] = {'min': v[:3], 'max': v[3:]}
        elif key == 'start' and len(words) > 3:
            yaw = float(words[4]) if len(words) > 4 else 0.0
            out.head['start'] = {'position': scena.numbers(words[1:4], 3), 'yaw': scena.number(yaw * 57.29577951308232, 3)}
        elif key == 'light':
            v = [float(w) for w in words[1:]] + [0.0]
            lamp += 1
            out.objects.append({'name': 'světlo %d' % lamp, 'position': scena.numbers(v[:3], 3),
                                'light': scena.light((0, 0, 0), v[3:6], v[6], v[7])})
        elif key == 'hand':
            v = [float(w) for w in words[2:]] + [0.0]
            out.head['hand'] = {'model': words[1], 'light': scena.light((0, v[0], 0), v[1:4], v[4], v[5])}
        elif key in ('mesh', 'meshblend'):
            mesh, texture = line.split(None, 2)[1:]
            out.piece(mesh, material(texture.rstrip(), key == 'meshblend'))
        elif key == 'model':
            model, detail = words[1], None
            out.models[model] = {'parts': []}
        elif key == 'shadowdetail':
            out.models[model]['shadowDetail'] = scena.number(words[1], 4)
        elif key in ('part', 'partblend'):
            _, near, far, mesh, texture = line.split(None, 4)
            out.part(model, mesh, material(texture.rstrip(), key == 'partblend'), float(near), float(far))
        elif key == 'place':
            out.place(words[1], [float(w) for w in words[2:14]])
    return out


def weather_from(lines):
    kinds, zones = [], []
    for line in lines:
        words = line.split()
        if not words or words[0].startswith('#'):
            continue
        key = words[0]
        if key in ('pocasi', 'pocasizony'):
            kinds.append({'name': words[1]})
            if key == 'pocasizony':
                kinds[-1]['zoneOnly'] = True
            kinds[-1].update({'rain': 0, 'thunder': 0, 'wind': 0, 'curves': {}})
        elif key in ('dest', 'hrom', 'vitr'):
            kinds[-1][{'dest': 'rain', 'hrom': 'thunder', 'vitr': 'wind'}[key]] = scena.number(words[1], 6)
        elif key == 'krivka':
            name = CURVES[words[1]]
            kinds[-1]['curves'][name] = curve([float(w) for w in words[2:]], 4 if name in COLORS else 2)
        elif key == 'zona':
            box = words[1] == 'kvadr'
            v = [scena.number(w, 5) for w in words[3:]]
            zone = {'weather': words[2], 'shape': 'box' if box else 'sphere', 'center': v[:3]}
            if box:
                zone.update(axes=v[3:12], inner=v[12:15], outer=v[15:18])
            else:
                zone.update(inner=v[3], outer=v[4])
            if v[-1]:
                zone['fogEnd'] = v[-1]
            zones.append(zone)
    out = {'version': 1, 'weather': kinds}
    if zones:
        out['weatherZones'] = zones
    return out


def curve(values, size):
    """radek krivky (cas 0..1 a za nim hodnoty, porad dokola) -> krivka s hodinami"""
    return scena.curve([[values[i] * 24] + values[i + 1:i + size] for i in range(0, len(values), size)], 5)


def particles_from(lines):
    kinds, last = {}, None
    for line in lines:
        words = line.split()
        if words and words[0] == 'druh':
            v = [scena.number(w, 5) for w in words[3:]]
            last = {'texture': words[2], 'count': v[0], 'lifetime': v[1], 'box': {'min': v[2:5], 'max': v[5:8]},
                    'velocity': v[8:11], 'spread': v[11], 'rise': v[12], 'width': v[13:15], 'height': v[15:17],
                    'growth': v[17], 'spin': v[18], 'color': v[19:22], 'opacity': v[22]}
            if v[23]:
                last['glows'] = True
            if 'Winddrift' in words[1] or 'Pollon' in words[1]:
                last['windDrift'] = True
            last['places'] = []
            kinds[words[1]] = last
        elif words and words[0] == 'misto':
            last['places'].append(scena.numbers(words[1:4], 3))
    return {'version': 1, 'particles': kinds}


def lines_of(folder, name):
    path = os.path.join(folder, name)
    if not os.path.exists(path):
        return None
    with open(path, encoding='utf-8-sig') as f:
        return f.read().splitlines()


def main():
    if len(sys.argv) not in (2, 3):
        sys.exit(__doc__)
    folder = sys.argv[1]
    old = {name: lines_of(folder, name + '.txt') for name in ('scena', 'pocasi', 'castice')}
    if old['scena'] is None:
        sys.exit('chyba: ve slozce %s neni scena.txt' % folder)
    for name in old:
        if old[name] is not None and os.path.exists(os.path.join(folder, name + '.json')):
            sys.exit('chyba: %s.json uz ve slozce je' % name)
    name = sys.argv[2] if len(sys.argv) > 2 else os.path.basename(os.path.normpath(folder))
    scene = scene_from(old['scena'], name)
    comment = 'prevedl Examples/Svet/tools/preved_scenu.py'
    for part, convert in (('pocasi', weather_from), ('castice', particles_from)):
        if old[part] is not None:
            scena.write(os.path.join(folder, part + '.json'), convert(old[part]), comment)
            scene.include.append(part + '.json')
    scene.save(folder, comment)
    print('%s: %d modelu, %d umisteni, %d materialu' % (folder, len(scene.models),
                                                        sum(map(len, scene.places.values())), len(scene.materials)))


if __name__ == '__main__':
    sys.dont_write_bytecode = True
    main()
