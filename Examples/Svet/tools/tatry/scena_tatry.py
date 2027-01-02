"""Scena Tater pro prohlizec Svet (Funkce-94): napise scena.json nad slozkami, ktere
pripravily terrainviews tools/export_glibpp.py a presna_sit.py + skala.py odsud. Data
samotna necte ani nemeni, jen na ne scena odkazuje relativni cestou.

  python scena_tatry.py <nova slozka> --blizko <slozka> --daleko <slozka> [--detail <slozka>]
         [--zmereny <slozka>] [--okoli <slozka>] [--vyhled <slozka>]

Nova slozka musi byt na tomtez disku. Jen standardni knihovna.
"""
import argparse
import os
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
import scena    # noqa: E402

# pripona textury, nacist a pustit (m od kusu), nejvic kusu naraz; pamet i s
# filtracnimi urovnemi: 2 m/px ~25 MB na kus, 1 m/px ~80, 0,5 m/px ~320, 0,25 m/px ~1300
TEXTURY = (('.jpg', 3000, 3600, 64), ('_r1.jpg', 1000, 1400, 16),
           ('_r05.jpg', 400, 600, 4), ('_r025.jpg', 150, 250, 2))

# okoli ma kusy 10 x 8 km: 8 m/px ~7 MB na kus, 4 m/px ~27, 2 m/px ~107
TEXTURY_OKOLI = (('_r8.jpg', 30000, 34000, 60), ('_r4.jpg', 10000, 12000, 12), ('.jpg', 2500, 3500, 4))

# vyhled ma kusy 15 x 10 km: 20 m/px ~2 MB na kus, 8 m/px ~13, 4 m/px ~50, 2 m/px ~200; jemne jen kde jsou snimky
TEXTURY_VYHLED = (('_r20.jpg', 50000, 56000, 120), ('_r8.jpg', 20000, 24000, 24),
                  ('_r4.jpg', 8000, 10000, 8), ('.jpg', 3000, 4000, 3))


def read_list(folder):
    """scena.txt exportu -> (jmena kusu, obalka x z x z)"""
    blocks, bounds = [], None
    with open(os.path.join(folder, 'scena.txt'), encoding='utf-8') as f:
        for line in f:
            words = line.split()
            if words[:1] == ['block']:
                blocks.append(words[1])
            elif words[:1] == ['bounds']:
                bounds = [float(w) for w in words[1:5]]
    if not blocks or not bounds:
        sys.exit('%s/scena.txt nema kusy (block) nebo obalku (bounds)' % folder)
    return blocks, bounds


def highest(path):
    """nejvyssi cislo vyskove mrizky"""
    with open(path, encoding='utf-8') as f:
        return max(float(w) for line in f if line[:1] not in '#g' for w in line.split())


def main():
    arguments = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    arguments.add_argument('slozka')
    arguments.add_argument('--blizko', required=True, help='blizka uroven site; z ni jsou i textury, vysky a stiny')
    arguments.add_argument('--daleko', required=True)
    arguments.add_argument('--detail', help='nejpresnejsi uroven')
    arguments.add_argument('--okoli', help='sirsi okoli (okruh.py)')
    arguments.add_argument('--vyhled', help='dalsi prstenec kolem okoli (vyhled_cr.py), potrebuje --okoli')
    arguments.add_argument('--zmereny', help='namereny povrch nejpresnejsi urovne (zmereny.py)')
    options = arguments.parse_args()

    if options.zmereny and not options.detail:
        sys.exit('--zmereny je rozdil proti nejpresnejsi siti, potrebuje --detail')
    target = os.path.join(options.slozka, 'scena.json')
    if os.path.exists(target):
        sys.exit('%s uz je' % target)
    blocks, (left, top, right, bottom) = read_list(options.blizko)

    def relative(path):
        return os.path.relpath(path, options.slozka).replace('\\', '/')

    near = relative(options.blizko)
    levels = []
    if options.detail:
        levels.append({'folder': relative(options.detail), 'to': 2000})
    levels += [{'folder': near, 'to': 6000, 'castsShadow': True}, {'folder': relative(options.daleko)}]
    for folder in filter(None, (options.blizko, options.daleko, options.detail)):
        missing = [b for b in blocks if not any(os.path.exists(os.path.join(folder, b + e)) for e in ('.glmesh', '.obj'))]
        if missing:
            sys.exit('%s: chybi %d kusu, treba %s' % (folder, len(missing), missing[0]))

    base = '_r4.jpg' if os.path.exists(os.path.join(options.blizko, blocks[0] + '_r4.jpg')) else '.jpg'
    terrain = {
        'blocks': blocks,
        'levels': levels,
        'textures': {
            'folder': near,
            'base': base,
            'streamed': [dict(zip(('suffix', 'load', 'release', 'most'), t)) for t in TEXTURY if t[0] != base],
        },
        'specular': 0.02,      # sucha skala
        'shininess': 6,
    }
    if options.detail and os.path.exists(os.path.join(options.detail, 'skala.png')):
        terrain['displacement'] = {'map': relative(options.detail) + '/skala.png', 'depth': 1.2, 'tile': 40}
    if options.zmereny:
        with open(os.path.join(options.zmereny, 'zmereny.txt'), encoding='ascii') as f:
            depth = float(f.read().split()[1])
        terrain['surveyed'] = {'folder': relative(options.zmereny), 'depth': depth, 'range': 1500, 'detail': 0.5}
    heights = os.path.join(options.blizko, 'vysky.txt')
    top_height = 2700.0
    if os.path.exists(heights):
        terrain.update(heights=near + '/vysky.txt', clearance=15)
        top_height = highest(heights)
    terrain.update(earthCurvature=True, refraction=0.13)

    surroundings = None
    if options.okoli:
        around = relative(options.okoli)
        names, (left, top, right, bottom) = read_list(options.okoli)
        surroundings = {
            'blocks': names,
            'levels': [{'folder': around + '/blizko', 'to': 6000}, {'folder': around + '/stred', 'to': 18000},
                       {'folder': around + '/daleko'}],
            'textures': {
                'folder': around + '/snimky',
                'base': '_r16.jpg',
                'streamed': [dict(zip(('suffix', 'load', 'release', 'most'), t)) for t in TEXTURY_OKOLI],
            },
            'specular': 0.02,
            'shininess': 6,
            'heights': around + '/vysky.txt',
            'clearance': 15,
        }

    far = 200000
    if options.vyhled:
        if not options.okoli:
            sys.exit('--vyhled lezi kolem --okoli')
        around = relative(options.vyhled)
        names, (left, top, right, bottom) = read_list(options.vyhled)
        surroundings = [surroundings, {
            'blocks': names,
            'levels': [{'folder': around + '/blizko', 'to': 30000}, {'folder': around + '/daleko'}],
            'textures': {
                'folder': around + '/snimky',
                'base': '_r40.jpg',
                'streamed': [dict(zip(('suffix', 'load', 'release', 'most'), t)) for t in TEXTURY_VYHLED],
            },
            'heights': around + '/vysky.txt',
            'clearance': 15,
        }]
        far = 450000   # z Krkonos za Tatry

    os.makedirs(options.slozka, exist_ok=True)
    scena.write(target, {
        'version': 1,
        'name': 'Tatry',
        'start': {'position': [0, 2600, 12000], 'yaw': 0, 'pitch': -8.6},
        'bounds': {'min': [left, 0, top], 'max': [right, scena.number(top_height, 1), bottom]},
        'view': {'fov': 60, 'near': 5, 'far': far, 'speed': 150, 'shadowRange': 10000, 'shadowSoftness': 0,
                 'shadowReach': 12000, 'displacementRange': 600, 'displacementDetail': 0.3},
        'daylight': {'latitude': 49.22, 'longitude': 20.13, 'year': 2027, 'dayOfYear': 172, 'northTurn': 3.58, 'hour': 3.5, 'dayMinutes': 4,
                     'haze': 60000, 'valleyFog': {'range': 1000, 'base': 700, 'falloff': 250}},
        'terrain': terrain,
        **({'surroundings': surroundings} if surroundings else {}),
    }, 'Vysoke Tatry; vysky CUZK, UGKK SR, GUGiK, ortofoto CUZK, UGKK SR (CC BY 4.0), GUGiK')
    print('%s: %d kusu, %d urovne site' % (target, len(blocks), len(levels)))


if __name__ == '__main__':
    main()
