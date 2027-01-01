"""Pocasi, obloha a slunce pro scenu Tater (Funkce-105): napise pocasi.json a vlozi ho do scena.json.

  python pocasi_tatry.py <slozka se scena.json>

Krivky zavisi na vysce slunce nad obzorem ("curvesBy": "sun"), takze plati pro kazdy den v
roce. Odstin oblohy, obzoru, zare kolem slunce a slunecniho svetla vychazi z vypoctu rozptylu
svetla ve vzduchu (jednonasobny: molekuly, prach, ozon); jejich jas je zvoleny, protoze
obraz nema rozsah skutecne oblohy. Hvezdy jsou skutecne (hvezdy.csv) a
povrch Mesice take: mesic.jpg a mesic_normaly.jpg jsou privracena strana z map sondy LRO (NASA
Scientific Visualization Studio, CGI Moon Kit, volne dilo), sklony 2,5x zveliceny. Potrebuje numpy a Pillow.
"""
import math
import os
import shutil
import sys

import numpy as np
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, '..'))
import scena    # noqa: E402

SKY_PICTURES = os.path.join(HERE, '..', '..', '..', '..', 'data', 'ukazkovy_svet')
MOON_MAPS = {'texture': 'mesic.jpg', 'normalMap': 'mesic_normaly.jpg'}
ELEVATIONS = (-18, -12, -8, -5, -2.5, 0, 2, 4, 7, 11, 17, 25, 40, 65)   # stupne

# ---- vzduch: metry, rozptyl na metr pro cervenou, zelenou a modrou ----
EARTH, TOP = 6.371e6, 6.471e6
VIEWER = 1500.0
MOLECULES, MOLECULES_HEIGHT = np.array([5.8e-6, 13.5e-6, 33.1e-6]), 8000.0
DUST, DUST_HEIGHT = np.full(3, 4.0e-6), 1200.0
OZONE = np.array([0.65e-6, 1.88e-6, 0.085e-6])      # ve vysce 10 az 40 km


def direction(elevation, azimuth=0.0):
    e, a = math.radians(elevation), math.radians(azimuth)
    return np.array([math.cos(e) * math.cos(a), math.sin(e), math.cos(e) * math.sin(a)])


def way_out(point, toward):
    """jak daleko je z bodu konec vzduchu; None = paprsek narazi do zeme"""
    b, r2 = point @ toward, point @ point
    ground = b * b - r2 + EARTH ** 2
    if b < 0 and ground > 0:
        return None
    return -b + math.sqrt(b * b - r2 + TOP ** 2)


def air_along(point, toward, length, steps=40):
    """(utlum, vysky, body stredu useku, delka useku)"""
    step = length / steps
    points = point + toward * ((np.arange(steps) + 0.5) * step)[:, None]
    heights = np.maximum(np.linalg.norm(points, axis=1) - EARTH, 0)
    ozone = np.clip(1 - np.abs(heights - 25000) / 15000, 0, 1)
    loss = (np.exp(-heights / MOLECULES_HEIGHT)[:, None] * MOLECULES
            + np.exp(-heights / DUST_HEIGHT)[:, None] * DUST * 1.1 + ozone[:, None] * OZONE) * step
    return loss, heights, points, step


def sunlight_at(point, sun):
    length = way_out(point, sun)
    return np.zeros(3) if length is None else np.exp(-air_along(point, sun, length)[0].sum(axis=0))


def sky_light(view, sun):
    """svetlo oblohy ve smeru view"""
    eye = np.array([0.0, EARTH + VIEWER, 0.0])
    loss, heights, points, step = air_along(eye, view, way_out(eye, view), 60)
    passed = np.exp(-(np.cumsum(loss, axis=0) - loss / 2))
    mu, g = float(view @ sun), 0.76
    molecules = 3 / (16 * math.pi) * (1 + mu * mu)
    dust = (1 - g * g) / (4 * math.pi * (1 + g * g - 2 * g * mu) ** 1.5)
    total = np.zeros(3)
    for i, point in enumerate(points):
        scattered = MOLECULES * math.exp(-heights[i] / MOLECULES_HEIGHT) * (molecules + 0.03) \
            + DUST * math.exp(-heights[i] / DUST_HEIGHT) * (dust + 0.03)     # 0.03 = vicenasobny rozptyl
        total += passed[i] * scattered * sunlight_at(point, sun) * step
    return total


def shade(light, strength=1.0):
    """odstin na obrazovce, nejjasnejsi slozka 1; strength < 1 = blize sede"""
    top = light.max()
    if top <= 0:
        return np.array([0.35, 0.45, 1.0])
    tone = (light / top) ** (1 / 2.2)
    return 1 - (1 - tone) * strength


# ---- jas na obrazovce podle vysky slunce ----

def dusk(tone, elevation, blue, most):
    """za soumraku sviti na oblohu uz jen modry zbytek z vicenasobneho rozptylu, ktery se nepocita"""
    part = most * min(max((4 - elevation) / 10, 0), 1)
    tone = tone * (1 - part) + np.array(blue) * part
    night = min(max((-7 - elevation) / 6, 0), 1)
    return tone * (1 - night) + np.array((.42, .55, 1)) * night


def over(table, elevation):
    return float(np.interp(elevation, [k for k, _ in table], [v for _, v in table]))


SKY = ((-18, .075), (-12, .11), (-6, .22), (0, .44), (8, .60), (20, .70), (60, .74))
HORIZON = ((-18, .15), (-12, .18), (-6, .32), (0, .62), (8, .80), (20, .88), (60, .92))
GLOW = ((-14, 0), (-8, .30), (-3, .70), (1, .80), (6, .55), (14, .25), (30, .08), (60, 0))
SUN = ((0, .38), (4, .50), (10, .60), (30, .64))
MOON = ((-12, .20), (-3, .05))
AROUND = ((-18, .15), (-8, .16), (0, .25), (10, .34), (40, .40))
MOONLIGHT = np.array([.62, .75, 1.0])


def unbrightened(shown):
    """opak brightened() z Weather.h"""
    return 1 - (1 - np.clip(shown, 0, .995)) ** (1 / 1.6)


def light_pair(direct, around):
    """barvy na obrazovce -> svetlo pred compressLight() z Weather.h"""
    shown = np.clip(direct + around, 1e-4, .98)
    total = -np.log(1 - shown) / 1.5
    return total * direct / shown, total * around / shown


def kinds():
    hours = []
    for elevation in ELEVATIONS:
        sun = direction(elevation)
        eye = np.array([0.0, EARTH + VIEWER, 0.0])
        hours.append({
            'elevation': elevation,
            'sky': dusk(shade(sky_light(direction(65, 90), sun), 1.3) * (.95, .97, 1), elevation, (.42, .56, 1), .85),
            'horizon': dusk(shade(sky_light(direction(3, 90), sun), .75) * (1, .97, 1), elevation, (.78, .72, 1), .55),
            'glow': shade(sky_light(direction(3), sun)),
            'sun': shade(sunlight_at(eye, direction(max(elevation, 0.3))), .8),
        })

    def kind(name, clouds, sight, falloff, base=700, sun=1.0, around=1.0, gray=0.0, dark=1.0, rain=0.0, thunder=0.0,
             wind=0.2):
        """gray = jak moc oblohu zakryva sedy mrak, dark = jas oblohy pod nim, sight = m, kde zbude 37 % barvy"""
        keys = {n: [] for n in ('sun', 'sunPower', 'ambient', 'ambientPower', 'sky', 'haze', 'fog', 'glow',
                                'glowPower', 'cloudColor')}
        for hour in hours:
            e = hour['elevation']
            day = over(HORIZON, e)
            cover = np.array([.90, .95, 1.0]) * day * dark
            sky = hour['sky'] * over(SKY, e) * (1 - gray) + cover * .8 * gray
            haze = hour['horizon'] * day * (1 - gray) + cover * gray
            if e > -1:
                direct = hour['sun'] * over(SUN, e) * sun
            else:
                direct = MOONLIGHT * over(MOON, e) * sun
            tone = shade(hour['sky'], .45) * (1 - gray) + np.array([.93, .96, 1.0]) * gray
            direct, soft = light_pair(direct, tone * over(AROUND, e) * around)
            power, soft_power = float(direct.max()), float(soft.max())
            cloud = (hour['sun'] * .6 + hour['horizon'] * .4) * min(1, day * 1.15) * (.99 * (1 - gray) + .85 * dark * gray)
            keys['sun'].append((e, *direct / power))
            keys['sunPower'].append((e, power))
            keys['ambient'].append((e, *soft / soft_power))
            keys['ambientPower'].append((e, soft_power))
            keys['sky'].append((e, *unbrightened(sky)))
            keys['haze'].append((e, *unbrightened(haze)))
            keys['fog'].append((e, *unbrightened(haze * .98)))
            keys['glow'].append((e, *unbrightened(hour['glow'] * min(1, day * 1.15))))
            keys['glowPower'].append((e, over(GLOW, e) * (1 - gray) ** 2))
            keys['cloudColor'].append((e, *np.maximum(unbrightened(cloud) - direct * .07, 0)))
        curves = {n: [scena.numbers(k, 4) for k in v] for n, v in keys.items()}
        # Weather.h: hustota = 0.75 * fogPower / (fogEnd - fogStart)
        curves.update(clouds=clouds, fogPower=1, fogStart=0, fogEnd=scena.number(.75 * sight, 0),
                      fogBase=base, fogFalloff=falloff)
        return {'name': name, 'curvesBy': 'sun', 'rain': rain, 'thunder': thunder, 'wind': wind, 'curves': curves}

    return [
        kind('Jasno', .12, 32000, 1700),
        kind('Polojasno', .45, 24000, 1700, sun=.95, wind=.3),
        kind('Zatazeno', .85, 15000, 1800, sun=.25, around=1.2, gray=.75, dark=.85, wind=.35),
        kind('Inverze', .15, 650, 170, base=900, wind=.05),
        kind('Dest', .95, 4500, 2500, sun=.08, around=1.05, gray=.95, dark=.66, rain=.6, wind=.5),
        kind('Bourka', 1.0, 3000, 2500, sun=.04, around=.8, gray=1.0, dark=.42, rain=1.0, thunder=.008, wind=.9),
    ]


def clouds(path, n=1024):
    """kupovita vrstva, ktera na sebe navazuje; okraje prosvitaji, tlusty stred je sedsi"""
    rng = np.random.default_rng(1905)
    f = np.hypot(np.fft.fftfreq(n)[:, None], np.fft.fftfreq(n)[None, :]) * n

    def noise(power, low):
        with np.errstate(divide='ignore'):
            a = np.where(f >= low, f ** -power, 0.0)
        v = np.fft.ifft2(np.fft.fft2(rng.standard_normal((n, n))) * a).real
        low_end, high_end = np.quantile(v, (.005, .995))
        return np.clip((v - low_end) / (high_end - low_end), 0, 1)

    thick = np.clip((.8 * noise(1.75, 3) + .2 * noise(1.0, 24) - .46) / .3, 0, 1)
    alpha = 1 - (1 - thick) ** 2.2
    shade = 255 - 48 * thick ** 1.5 * (.6 + .4 * noise(1.5, 6))
    Image.fromarray(np.dstack([shade, shade, shade + 2, alpha * 245]).clip(0, 255).astype(np.uint8)).save(path)


def stars():
    with open(os.path.join(HERE, 'hvezdy.csv'), encoding='ascii') as f:
        return [scena.numbers(line.split(','), 3) for line in f if line[0] != '#']


def main():
    if len(sys.argv) != 2 or not os.path.exists(os.path.join(sys.argv[1], 'scena.json')):
        sys.exit(__doc__)
    target = sys.argv[1]
    shutil.copy(os.path.join(SKY_PICTURES, 'obloha_mesic.png'), target)
    for name in MOON_MAPS.values():
        shutil.copy(os.path.join(HERE, name), target)
    clouds(os.path.join(target, 'obloha_mraky.png'))
    scena.write(os.path.join(target, 'pocasi.json'), {'version': 1, 'weather': kinds(), 'moon': MOON_MAPS, 'stars': stars()},
                'Vypocital Examples/Svet/tools/tatry/pocasi_tatry.py')
    scena.add_include(target, 'pocasi.json')
    print('%s/pocasi.json' % target)


if __name__ == '__main__':
    main()
