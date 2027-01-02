"""Podrobny teren kolem kamery (Funkce-113): do sceny z scena_tatry.py vlozi cast "details".

  python podrobne.py <slozka se scena.json> <slozka siti> <slozka snimku>

Site (derived/tin projektu s terenem) ani snimky (derived/ortho/pyr) se nekopiruji, program je
cte za letu z mista, kde jsou. Skript jen vybere, ktera dlazdice ma ktere, a zapise jejich
polohu. Jen standardni knihovna.
"""
import json
import sys
from pathlib import Path

CENTER = (-348750.0, -1179000.0)      # S-JTSK bod, kde ma scena pocatek (scena.txt exportu)
TILE = (2500, 2000)                   # m
AREA = (-321250, -219000, 68750, 61000)   # x z x z, kam sahaji prstence okoli (vyhled_cr.py)
MOST_MISSING = 25.0                   # % plochy bez vysek; vic by se uz dopocitavalo prilis

# sady siti od nejpresnejsi urovne; v urovni plati prvni, ktera dlazdici ma (a uplnejsi pred deravou)
LEVELS = (
    (('tatry_sire_sk_1m_r1_e012', 'oj_cz_pl_1m_r1_e012', 'kj_cz_pl_05m_zlomy_A', 'cz_dmr5g_1m_r1_e012'),
     {'load': 900, 'release': 1200, 'most': 4}),
    (('tatry_sire_sk_1m_r1_e025', 'oj_cz_pl_1m_r1_e025', 'kj_cz_pl_05m_zlomy_B', 'cz_dmr5g_1m_r1_e025'),
     {'load': 3000, 'release': 3600, 'most': 12}),
    (('tatry_sire_sk_1m_r1_e050', 'oj_cz_pl_1m_r1_e050', 'kj_cz_pl_05m_mid', 'cz_dmr5g_1m_r1_e050'),
     {'load': 9000, 'release': 10500, 'most': 100}),
)
# snimky od nejhorsich; posledni je totez rozliseni, jake maji Tatry (0,25 m na bod)
IMAGES = (
    ('r4', {'load': 11000, 'release': 13000, 'most': 150}),
    ('r2', {'load': 4500, 'release': 5500, 'most': 40}),
    ('r1', {'load': 1500, 'release': 2000, 'most': 12}),
    ('r0.5', {'load': 500, 'release': 700, 'most': 3}),
    ('r0.25', {'load': 200, 'release': 300, 'most': 1}),
)
RING_IMAGES = ('_r20.jpg', '_r8.jpg')   # jemnejsi snimky vzdaleneho prstence nahradi dlazdice


def read_index(folder):
    index = json.loads((folder / 'index.json').read_text(encoding='utf-8'))
    origin = index['origin']['x'], index['origin']['y']
    blocks = {tuple(round(v) for v in b['bbox']): b for b in index['blocks'] if 'bbox' in b}
    return origin, blocks


def main():
    scene, tin, images = (Path(text) for text in sys.argv[1:4])
    target = scene / 'scena.json'
    description = json.loads(target.read_text(encoding='utf-8'))
    names = {path.name[:-4] for path in (images / IMAGES[0][0]).glob('*.jpg')}
    main_area = description['terrain']['blocks']
    half = len({name.split('_')[1] for name in main_area}), len({name.split('_')[2] for name in main_area})

    origins, chosen, picture = set(), {}, {}
    for level, (folders, _) in enumerate(LEVELS):
        for folder in folders:
            origin, blocks = read_index(tin / folder)
            origins.add(origin)
            for box, block in blocks.items():
                if (box[2] - box[0], box[3] - box[1]) != TILE or not (tin / folder / f"{block['block']}.ply").exists():
                    continue
                missing = block.get('nodata_pct', 0.0)
                if block['block'] in names:
                    picture.setdefault(box, block['block'])
                best = chosen.setdefault(box, [None] * len(LEVELS))
                if missing <= MOST_MISSING and (best[level] is None or missing + 0.5 < best[level][0]):
                    best[level] = missing, f"{folder}/{block['block']}.ply"
    if len(origins) != 1:
        sys.exit(f'sady siti maji ruzne pocatky: {origins}')
    origin = origins.pop()

    # hlavni teren sceny ma vlastni site i snimky
    covered = (half[0] * TILE[0] / 2, half[1] * TILE[1] / 2)
    blocks = []
    for box, levels in sorted(chosen.items()):
        left, top = box[0] - CENTER[0], CENTER[1] - box[3]
        inside = -covered[0] <= left < covered[0] and -covered[1] <= top < covered[1]
        outside = not (AREA[0] <= left < AREA[2] and AREA[1] <= top < AREA[3])
        if outside or levels[-1] is None or box not in picture or inside:
            continue
        blocks.append([picture[box], left, top, [found[1] if found else '' for found in levels]])

    description['details'] = {
        'tile': list(TILE),
        'origin': [origin[0] - CENTER[0], CENTER[1] - origin[1]],
        'meshFolder': tin.as_posix(),
        'levels': [limits for _, limits in LEVELS],
        'imageFolder': images.as_posix(),
        'images': [{'folder': folder, **limits} for folder, limits in IMAGES],
        'blocks': blocks,
    }
    rings = description['surroundings']
    for ring in rings:
        ring['levels'][0]['to'] = max(ring['levels'][0]['to'], 14000)
    rings[-1]['textures']['streamed'] = [item for item in rings[-1]['textures']['streamed'] if item['suffix'] in RING_IMAGES]
    target.write_text(json.dumps(description, ensure_ascii=False, indent=1), encoding='utf-8')
    counts = [sum(1 for block in blocks if block[3][level]) for level in range(len(LEVELS))]
    print(f'{len(blocks)} dlazdic, site po urovnich {counts}')


if __name__ == '__main__':
    main()
