"""Pocasi a denni doby Risenu pro Svet.exe (Funkce-39).

Hra ma v common/library.pak soubor WeatherStates.g3ws: pro kazde pocasi krivky
hodnot behem dne (cas 0..1, 0 = pulnoc). Format je tentyz GENOMFLE jako .lrent:
19 vlastnosti (dest, hrom, vitr), jmeno a za nim rada krivek
  u32 1, u32 bajtu, u32 bodu, body po 5 floatech (cas, R, G, B, A) nebo 2 (cas, hodnota).
Vyznam krivek neni v souboru popsany; TRACKS je odvozeny z hodnot (noc tmava, vychod
oranzovy, zacatek mlhy a dohled v cm) a z shaderu oblohy post_sky.fx.

Pouziti: python risenpocasi.py <Risen/data> <slozka sceny>
Zony (OutMain_Weather.lrent) jsou mista s vlastnim vzduchem: bazina, tabory, kazda
jeskyne. Ukazuji na prostredi (seznam pocasi s vahami, bere se to s nejvetsi) nebo
primo na pocasi. V jeskynich hra nema zadne svetlo okoli, sviti tam jen pochodne;
ty Svet neumi, proto dostanou slabe svetlo v barve mlhy.

Do slozky zapise pocasi.txt a obloha_mraky.png, obloha_mesic.png. Vystup je z dat
hry: jen pro soukrome pouziti, nikdy do gitu.
"""
import io, os, struct, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import numpy as np
from PIL import Image
import risenpak, risenlrent

# poradi krivky v souboru -> jmeno v pocasi.txt
TRACKS = {0: 'slunce', 2: 'slunce_sila', 6: 'okoli', 7: 'okoli_sila', 8: 'mlha', 9: 'zacatek', 10: 'obloha', 11: 'opar',
          12: 'dohled', 13: 'mlha_sila', 14: 'mraky', 15: 'mraky_barva'}
# co Svet strida klavesou, v tomto poradi
WEATHERS = ('Sunny_Full', 'Sunny_Half', 'Foggy', 'Stormy', 'Stormy_Rain', 'Foggy_Rain', 'Swamp_Don_Sunny', 'Gyrger_Sunny_Temp')

def read_environments(d):
    """prostredi z WeatherStates.g3ws -> {jmeno: pocasi s nejvetsi vahou}"""
    names, end = risenlrent.strings(d); out = {}
    for p in range(0x20, end - 9):
        if d[p:p + 2] != b'\x05\x00' or d[p + 4] != 1: continue
        name, = struct.unpack_from('<H', d, p + 2); n, = struct.unpack_from('<I', d, p + 5)
        if name >= len(names) or not 10 < n < 200 or p + 9 + 14 * n > end: continue
        items = [struct.unpack_from('<Hf', d, p + 9 + 14 * i) for i in range(n)]   # za vahou jeste nejkratsi a nejdelsi trvani
        if all(s < len(names) and 0 <= w <= 1 for s, w in items): out[names[name]] = names[max(items, key=lambda i: i[1])[0]]
    return out

def read_zones(d):
    """OutMain_Weather.lrent -> [(jmeno, matice, {vlastnost: hodnota})]"""
    names, end = risenlrent.strings(d); zones = []; p = 0
    while p + 66 <= end:
        i, = struct.unpack_from('<H', d, p)
        if i < len(names) and 'WeatherZone' in names[i]:
            m = struct.unpack_from('<16f', d, p + 2)
            if risenlrent._matrix_ok(m): zones.append((names[i], m, {})); p += 66; continue
        if zones and p + 10 <= end:
            n, t, mark, size = struct.unpack_from('<HHHI', d, p)
            if mark == 0x1e and n < len(names) and t < len(names) and p + 10 + size <= end:
                v = d[p + 10:p + 10 + size]; kind = names[t]
                if kind == 'float': v = struct.unpack('<f', v)[0]
                elif kind == 'bCVector': v = struct.unpack('<3f', v)
                elif kind == 'bCString': v = names[struct.unpack('<H', v)[0]]
                elif 'enum' in kind: v = struct.unpack_from('<I', v, 2)[0]
                zones[-1][2][names[n]] = v; p += 10 + size; continue
        p += 1
    return zones

def read_weather(d):
    """obsah WeatherStates.g3ws -> {jmeno: ({vlastnost: cislo}, [krivky])}"""
    names, end = risenlrent.strings(d); out = {}; props = {}; p = 0x20
    last = names.index('WindPower')
    while p + 10 <= end:
        a, t, mark, size = struct.unpack_from('<HHHI', d, p)
        if mark != 0x1e or a >= len(names) or t >= len(names) or p + 10 + size > end: p += 1; continue
        if names[t] in ('float', 'int'): props[names[a]] = struct.unpack_from('<f' if names[t] == 'float' else '<i', d, p + 6 + size)[0]
        p += 10 + size
        if a != last: continue
        name = names[struct.unpack_from('<H', d, p + 2)[0]]; p += 4; curves = []
        while p + 12 <= end:
            one, size, n = struct.unpack_from('<III', d, p)
            if one != 1 or not n or size not in (8 * n, 20 * n): break
            curves.append([struct.unpack_from('<%df' % (size // n // 4), d, p + 12 + k * size // n) for k in range(n)]); p += 12 + size
        out[name] = (props, curves); props = {}
    return out

def main():
    data, target = sys.argv[1:3]
    lib = {e.path: e for e in risenpak.read_pak(os.path.join(data, 'common/library.pak'))}
    table = risenpak.read_data(lib['WeatherStates.g3ws'])
    states = read_weather(table); environments = read_environments(table)
    projects = {e.path: e for e in risenpak.read_pak(os.path.join(data, 'common/projects.pak'))}
    zones = read_zones(risenpak.read_data(projects['World/Outdoor/OutMain/OutMain_Weather.lrent']))
    local = {}   # pocasi, ktere je jen v zonach
    for name, m, z in zones:
        w = z['WeatherEnvironment']; z['pocasi'] = w = w if w in states else environments[w]
        local[w] = True
    lines = ['# pocasi a denni krivky, pripravil risenpocasi.py; cas 0..1, 0 = pulnoc']
    for w in list(WEATHERS) + sorted(set(local) - set(WEATHERS)):
        props, curves = states[w]
        if not any(any(k[1:4]) for k in curves[6]) and not any(any(k[1:4]) for k in curves[0]):   # jeskyne
            curves = list(curves); curves[6] = curves[8]; curves[7] = [(0.0, 4.0)]
        lines.append('%s %s' % ('pocasi' if w in WEATHERS else 'pocasizony', w))
        lines.append('dest %g' % min(1.0, props.get('ParticlesPerSecond', 0) / 3000.0))
        lines.append('hrom %g' % props.get('ThunderProbability', 0)); lines.append('vitr %g' % props.get('WindPower', 0))
        for i, name in TRACKS.items():
            keys = [(k[0], *(k[1:4] if len(k) == 5 else (k[1] / 100.0 if name in ('dohled', 'zacatek') else k[1],))) for k in curves[i]]
            lines.append('krivka %s %s' % (name, '  '.join(' '.join('%.4g' % v for v in k) for k in sorted(keys))))
    metres = lambda v: ' '.join('%.5g' % (x * 0.01) for x in v)
    for name, m, z in zones:
        line = [z['pocasi'], metres((m[12], m[13], -m[14]))]
        if z['Shape'] == 2: line = ['koule'] + line + [metres((z['InnerRadius'], z['OuterRadius']))]
        else:
            axes = [m[4 * r + c] * (-1 if c == 2 else 1) for r in range(3) for c in range(3)]
            line = ['kvadr'] + line + [' '.join('%.5g' % a for a in axes), metres(z['InnerExtends']), metres(z['OuterExtends'])]
        line.append(metres((z['FogEnd'],)) if z['FogEndrOverwrite'] == 1 else '0')
        lines.append('zona ' + ' '.join(line))
    with open(os.path.join(target, 'pocasi.txt'), 'w', encoding='utf-8') as f: f.write('\n'.join(lines) + '\n')

    images = {os.path.basename(e.path).lower(): e for e in risenpak.read_pak(os.path.join(data, 'compiled/images.pak'))}
    def image(n):
        x = risenpak.read_data(images[n + '._ximg']); off, size = struct.unpack_from('<II', x, 16)
        return np.asarray(Image.open(io.BytesIO(x[off:off + size])).convert('RGB')).astype(np.float32)
    c = image('sky_clouds_01').max(2) / 255                     # hra bere jas jako hustotu
    t = np.clip((c - 0.3) / 0.45, 0, 1); alpha = t * t * (3 - 2 * t); shade = 255 - 70 * alpha   # husty stred je tmavsi
    Image.fromarray(np.dstack([shade, shade, shade, alpha * 235]).astype(np.uint8), 'RGBA').save(os.path.join(target, 'obloha_mraky.png'))
    m = image('sky_moon_01'); Image.fromarray(np.dstack([m, m.max(2)]).clip(0, 255).astype(np.uint8), 'RGBA').save(os.path.join(target, 'obloha_mesic.png'))
    print('%s: %d pocasi, %d zon' % (target, len(WEATHERS), len(zones)))

if __name__ == '__main__': main()
