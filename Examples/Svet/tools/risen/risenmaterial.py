"""Povrchy Risenu pro Svet.exe: normalove mapy hry, lesk a pruchod svetla listim.

Scena o povrchu mluvi podle barevne textury (radky normal / gloss / shadow, popis
v Examples/Svet/src/main.cpp), proto se tu ke kazde barevne texture hleda jeji mapa.
"""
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
    return Image.fromarray(np.rint(128.0 + 127.0 * normal).clip(1, 255).astype(np.uint8), 'RGB')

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
        out = os.path.join(self.folder, name + '__n.png')
        if not os.path.exists(out):
            data = risenpak.read_data(self.images[name + '._ximg']); start, size = struct.unpack_from('<II', data, 16)
            convert_normal(Image.open(io.BytesIO(data[start:start + size]))).save(out)
        return out
