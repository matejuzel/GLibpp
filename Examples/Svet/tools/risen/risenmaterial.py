"""Povrchy Risenu pro Svet.exe: normalove mapy hry, lesk a pruchod svetla listim.

Scena o povrchu mluvi podle barevne textury (radky normal / gloss / shadow, popis
v Examples/Svet/src/main.cpp), proto se tu ke kazde barevne texture hleda jeji mapa.
"""
import functools
import io, os, re, struct
import numpy as np
from PIL import Image
import risenpak

# cast jmena textury (malymi) -> (sila lesku 0..1, ostrost 1..1000); plati prvni shoda.
# Hra ma slozky lesku jen u casti materialu, tohle je odhad podle druhu povrchu.
GLOSS = (
    ('water_shore', None), ('water_fall_', None), ('caustics', None),
    ('__vlnky', (0.15, 120)), ('__voda', (0.10, 160)), ('bathtub_water', (0.10, 160)), ('lava', None),
    ('glass', (0.20, 120)), ('window', (0.10, 80)), ('crystal', (0.25, 80)),
    ('gold', (0.25, 50)), ('brass', (0.20, 45)), ('metal', (0.15, 40)), ('swordblades', (0.25, 60)),
    ('axes', (0.15, 45)), ('shields', (0.12, 40)), ('sarkophag', (0.08, 40)),
    ('cavefloor', (0.06, 30)), ('dungeon_stone', (0.06, 30)), ('temple_stone', (0.05, 35)),
    ('monastery_stone_floor', (0.06, 40)), ('ground_river', (0.06, 35)), ('stone_rock', (0.03, 25)),
    ('cobble', (0.04, 30)), ('stone_roof', (0.04, 30)), ('wood_deluxe', (0.06, 40)), ('wood', (0.02, 20)),
)
# listi a trava: kolik svetla zastavi ve stinu
LEAVES = ('__veg', 'st_composite', 'nat_veg', 'vegetation_ivy')
LEAF_SHADOW = 0.67

def gloss_of(texture):
    name = os.path.basename(texture).lower()
    return next((value for part, value in GLOSS if part in name), None)

# zdi, dlazba a drevo: povrchy, na ktere se chodi zblizka a maji rovne plochy
PARALLAX = ('arch_', 'dungeon_', 'monastery_', 'cobble', 'temple_', 'mine_')
RELIEF = 0.25           # cast hloubky odhadnute z normal; plna pusobi na kamennych zdech prehnane (vlastnik)
DEEPEST = 0.01          # cast sirky textury; vic uz se pod ostrym uhlem roztece

@functools.lru_cache(maxsize=None)
def depth_of(normal):
    """hloubka povrchu z PNG normalove mapy (height_of); mapu sdili vic textur"""
    data = np.asarray(Image.open(normal).convert('RGB')).astype(np.float32)
    return height_of((data - 128.0) / 127.0)[1]

def parallax_of(texture, normal):
    """hloubka spar (parallax ve scene) pro barevnou texturu a jeji normalovou mapu, 0 = zadna"""
    name = os.path.basename(texture).lower()
    if is_leaf(texture) or not any(part in name for part in PARALLAX): return 0
    depth = RELIEF * depth_of(normal)
    return round(min(depth, DEEPEST), 4) if depth > 0.0005 else 0

def is_leaf(texture):
    name = os.path.basename(texture).lower()
    return any(part in name for part in LEAVES)

def convert_normal(image):
    """mapa hry (X v alfe, Y v zelene) -> RGB s Y nahoru. Cast map ma Y dolu. Pozna se to samo:
    u skutecneho povrchu maji zmena X po radcich a zmena Y po sloupcich opacna znamenka."""
    data = np.asarray(image.convert('RGBA')).astype(np.float32)
    x = data[..., 3] / 127.5 - 1.0
    y = data[..., 1] / 127.5 - 1.0
    if (np.gradient(x, axis=0) * np.gradient(y, axis=1)).sum() > 0:
        y = -y
    x -= x.mean(); y -= y.mean()                  # stredni sklon mapy by naklanel celou plochu
    z = np.sqrt(np.clip(1.0 - x * x - y * y, 0.01, 1.0))
    normal = np.dstack([x, y, z])
    normal /= np.linalg.norm(normal, axis=2, keepdims=True)
    height, _depth = height_of(normal)
    rgba = np.dstack([128.0 + 127.0 * normal, 255.0 * height])
    return Image.fromarray(np.rint(rgba).clip(1, 255).astype(np.uint8), 'RGBA')

# Tvary sirsi nez tahle cast textury se z vysky vyradi: sklon je v mape zaokrouhleny
# a soucet drobnych chyb pres celou texturu by z rovne zdi udelal kopce.
WIDEST_SHAPE = 1 / 3

def height_of(normal):
    """normalova mapa (radky, sloupce, 3; Y nahoru) -> (vyska 0..1, hloubka). Vyska 1 = nejvys,
    hloubka = rozdil mezi 1 a 0 jako cast sirky textury, tatez jednotka jako bumpDepth ve scene.
    Hleda se povrch, jehoz sklony jsou mape nejblizsi (Frankot a Chellappa); textura se opakuje,
    takze to jde presne pres Fourierovu transformaci."""
    rows, columns = normal.shape[:2]
    z = np.maximum(normal[..., 2], 0.1)
    slope_u = -normal[..., 0] / z                 # zmena vysky na sirku textury
    slope_v = normal[..., 1] / z * rows / columns # na vysku textury; v roste dolu, Y mapy nahoru
    u = 2j * np.pi * np.fft.fftfreq(columns) * columns
    v = 2j * np.pi * np.fft.fftfreq(rows)[:, None] * rows
    frequency = np.abs(u) ** 2 + np.abs(v) ** 2
    frequency[0, 0] = 1.0
    spectrum = (np.conj(u) * np.fft.fft2(slope_u) + np.conj(v) * np.fft.fft2(slope_v)) / frequency
    spectrum *= 1.0 - np.exp(-frequency * (WIDEST_SHAPE / (2.0 * np.pi)) ** 2)
    spectrum[0, 0] = 0.0
    height = np.fft.ifft2(spectrum).real
    low, high = np.percentile(height, (1.0, 99.0))      # par ojedinelych bodu nesmi urcit rozsah
    depth = float(high - low)
    if depth < 1e-5: return np.ones((rows, columns), np.float32), 0.0
    return ((height - low) / depth).clip(0.0, 1.0).astype(np.float32), depth

class NormalMaps:
    def __init__(self, materials, images, folder):
        """materials, images: jmeno souboru malymi -> polozka archivu; folder: slozka PNG textur"""
        self.images = images; self.folder = folder; self.listed = {}
        for entry in materials.values():
            names = re.findall(rb'([\w-]+)\.(?:tga|dds)', risenpak.read_data(entry), re.I)
            names = [n.decode('latin-1').lower() for n in names]
            normal = next((n for n in names if 'normal' in n), None)
            if normal:
                for n in names:
                    if 'diffuse' in n: self.listed.setdefault(n, normal)

    def of(self, texture):
        """barevna textura (cesta) -> PNG normalove mapy, nebo None"""
        base = os.path.splitext(os.path.basename(texture))[0].lower()
        if 'water' in base or base.startswith('voda__'): base = 'special_water_ocean_01'
        base = base.split('__')[0]
        named = base.replace('diffuse', 'normal')
        candidates = [self.listed.get(base), named, re.sub(r'\d+$', '01', named), base + '_normal_01']
        for name in candidates:
            if name and 'normal' in name and name + '._ximg' in self.images: return self._png(name)
        return None

    def _png(self, name):
        out = os.path.join(self.folder, name + '__nv.png')     # v alfe vyska
        if not os.path.exists(out):
            data = risenpak.read_data(self.images[name + '._ximg']); start, size = struct.unpack_from('<II', data, 16)
            convert_normal(Image.open(io.BytesIO(data[start:start + size]))).save(out)
        return out
