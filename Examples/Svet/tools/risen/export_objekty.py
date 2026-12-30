"""Objekty a stromy Risenu do pripravene sceny pro Svet.exe (Funkce-36).

Vezme hotovou scenu z priprav_svet.py (teren, stavby, trava) a do NOVE slozky
napise jeji scena.txt doplnenou o modely s dosahem zobrazeni a urovnemi detailu
(radky model / part / place, popis v Examples/Svet/src/main.cpp):
  objekty  vse, co neni teren: nabytek, sudy, kameny, predmety, dvere, brany
           (._xmsh) a animovane truhly, paky, sarkofagy (._xmac, klidova poloha);
           dosah podle velikosti modelu, bez LOD
           ohne (pochodne, svicky, ohniste) dostanou k modelu plamen (risenfire.py)
           a svetlo v barve nejblizsiho svetla hry (radky light)
  povrchy  normalove mapy hry, lesk a stin listi (risenmaterial.py)
  stromy   blizko strom vypestovany z predpisu SpeedTree (risentrees.py), dal dva
           zkrizene obdelniky se siluetou z atlasu hry
Kusy puvodni sceny se nekopiruji, nova scena na ne ukazuje relativni cestou.

Pouziti (z korene repa, python s numpy a Pillow):
  python Examples/Svet/tools/risen/export_objekty.py <Risen/data> <scena> <nova scena>
      [--dosah-stromu 160] [--textury data/risen/world/textures]
Archivy hry se jen ctou. Vystup je z dat hry: jen pro soukrome pouziti, nikdy do gitu.
"""
import argparse, io, math, os, re, struct, sys, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import numpy as np
from PIL import Image
import risenpak, risenmesh, risenlrent, risenxac, risenspt, risentrees, risenfire, risenmaterial

ap = argparse.ArgumentParser(description='objekty a stromy Risenu do sceny pro Svet')
ap.add_argument('data'); ap.add_argument('scena'); ap.add_argument('vystup')
ap.add_argument('--textury', help='slozka PNG textur (vychozi: textures vedle OBJ, z ktereho scena vznikla)')
ap.add_argument('--dosah-stromu', type=float, default=160.0, help='do kolika metru se kresli cely strom')
ap.add_argument('--dosah-stinu-stromu', type=float, default=80.0, help='do kolika metru vrha stin cely strom, nez se to vynasobi prepinacem Sveta --detail-stinu (vychozi 0.5)')
ap.add_argument('--dosah-kere', type=float, default=40.0, help='totez pro kere')
ap.add_argument('--dosah-min', type=float, default=40.0, help='nejmensi dosah objektu v metrech')
ap.add_argument('--dosah-max', type=float, default=400.0, help='nejvetsi dosah objektu v metrech')
ap.add_argument('--dosah-nasobek', type=float, default=60.0, help='dosah objektu = uhlopricka modelu krat tolik')
ap.add_argument('--bez-slozek', default='', help='slozky meshes.pak navic k vynechani, oddelene carkou')
a = ap.parse_args()
if os.path.exists(a.vystup): sys.exit('chyba: %s uz existuje - zvol novou slozku' % a.vystup)
TEXTURES = a.textury or os.path.join(os.path.dirname(os.path.abspath(a.scena)), 'world', 'textures')
t0 = time.time()

def index(pak, cut=''):
    return {os.path.basename(e.path).lower(): e for e in risenpak.read_pak(os.path.join(a.data, pak)) if cut in e.path}

MESH = index('common/meshes.pak'); MAT = index('common/materials.pak'); IMG = index('compiled/images.pak')
XAC = index('compiled/animations.pak', '/Mobsis/Bodys/'); SPT = index('compiled/speedtrees.pak')

# teren a stavby uz ve scene jsou; zbytek jsou pomucky editoru a zkusebni urovne
SKIP = ['levelmesh_', 'edit', 'testkram', 'testlevel', 'special_'] + [x.lower() for x in a.bez_slozek.split(',') if x]
SCALE = 0.01                                     # cm -> m

# ---- textury ----
def blend_mode(d):
    """BlendMode materialu: 1 = maska (alfa test); stejne jako v export_risen.py"""
    i = d.find(b'BlendMode')
    if i < 0: return 0
    j = i + 9; tl, = struct.unpack_from('<H', d, j); j += 2 + tl + 2
    size, = struct.unpack_from('<I', d, j)
    return struct.unpack_from('<I', d, j + 6)[0] if size >= 6 else 0

ALPHA = set(); BLEND = set(); textures = {}
def save_image(name):
    """jmeno obrazku bez pripony -> PNG ve slozce textur, nebo None"""
    e = IMG.get(name.lower() + '._ximg')
    if not e: return None
    png = os.path.join(TEXTURES, name + '.png')
    if not os.path.exists(png):
        x = risenpak.read_data(e); off, size = struct.unpack_from('<II', x, 16)
        im = Image.open(io.BytesIO(x[off:off + size]))
        im.convert('RGBA' if im.mode in ('RGBA', 'LA') else 'RGB').save(png)
    return png

def web_texture(png):
    """pavucina: textura je svetla kresba na cernem podkladu bez alfy, alfu dela jas"""
    out = png[:-4] + '__pavucina.png'; BLEND.add(out)
    if not os.path.exists(out):
        rgb = np.asarray(Image.open(png).convert('RGB')).astype(np.float32); glow = rgb.max(2)
        color = rgb / np.maximum(glow, 1)[..., None] * np.maximum(glow, 200)[..., None]
        Image.fromarray(np.dstack([color, glow]).clip(0, 255).astype(np.uint8), 'RGBA').save(out)
    return out

def texture_of(material):
    key = os.path.splitext(material)[0].lower()
    if key in textures: return textures[key]
    found = None; e = MAT.get(key + '._xmat')
    if e:
        d = risenpak.read_data(e)
        names = [m.decode('latin-1') for m in re.findall(rb'[\w.-]+\.(?:tga|dds)', d, re.I)]
        names = [n for n in names if not any(x in n.lower() for x in ('normal', 'specular', 'skydome'))
                 and not re.search(r'_comp_\d', n.lower())]       # _Comp_01 = slozky lesku; Arch_Comp_... je obycejna textura
        # materialy animovanych truhel (ani_...) maji v souboru jen odraz oblohy; barvu ma tyz material bez predpony
        if not names and key.startswith('ani_'):
            textures[key] = texture_of(key[4:])
            return textures[key]
        for n in names:
            try: found = save_image(os.path.splitext(n)[0])
            except Exception as ex: print('textura', n, ex)
            if found: break
        if found and blend_mode(d) == 1: ALPHA.add(found)
        if found and blend_mode(d) == 2 and 'spiderweb' in key: found = web_texture(found)
    textures[key] = found
    return found

FRAMES_OF = {}       # textura plamene -> obrazku za sekundu
def fire_texture(kind, variant):
    """smycka plamene; kopie pro kazdou rychlost, pohyb se v Svetu prirazuje podle textury"""
    out = os.path.join(TEXTURES, 'plamen_%s_%d.png' % (kind, variant))
    if out not in FRAMES_OF:
        if kind == 'ohen': im = risenfire.fire_texture(Image.open(save_image('ParticleFXShapes02')))
        else: im = risenfire.candle_texture(Image.open(save_image('ParticleFXShapes')))
        im.save(out); FRAMES_OF[out] = risenfire.RATES[variant]; BLEND.add(out)
    return out

# ---- modely ----
os.makedirs(a.vystup)
relative = lambda p: os.path.relpath(p, a.vystup).replace('\\', '/') if p else '-'
files = 0
def write_mesh(positions, uvs, triangles, normals=None):
    """._xmsh souradnice (cm, levotocive) -> .glmesh (m, pravotocive: zrcadleni Z)"""
    global files
    used, index_of = np.unique(np.asarray(triangles, np.int64).reshape(-1), return_inverse=True)
    p = np.asarray(positions, np.float32)[used] * np.array([SCALE, SCALE, -SCALE], np.float32)
    uv = np.zeros((len(used), 2), np.float32) if uvs is None else np.asarray(uvs, np.float32)[used]
    if normals is not None:
        n = np.asarray(normals, np.float32)[used] * np.array([1, 1, -1], np.float32)
        length = np.linalg.norm(n, axis=1, keepdims=True)
        normals = np.where(length > 1e-6, n / np.maximum(length, 1e-6), [0, 1, 0])
    name = 'obj_%d.glmesh' % files; files += 1
    with open(os.path.join(a.vystup, name), 'wb') as f:
        f.write(b'GLMESH\0\0' + struct.pack('<IIII', 1, 1 if normals is None else 5, len(p), len(index_of)))
        f.write(p.astype('<f4').tobytes() + uv.astype('<f4').tobytes())
        if normals is not None: f.write(normals.astype('<f4').tobytes())
        f.write(index_of.astype('<u4').tobytes())
    return name, p

def matrix(M):
    """radkova matice hry -> 12 cisel 3x4 (sloupcove vektory, metry, zrcadlene Z)"""
    F = (1, 1, -1)
    return ' '.join('%.6g' % v for r in range(3) for v in
                    [F[r] * F[c] * M[4 * c + r] for c in range(3)] + [F[r] * M[12 + r] * SCALE])

flame_at = {}        # klic modelu -> (druh ohne, stred plamene v souradnicich modelu)
models = {}          # klic -> (jmeno, radky part) nebo None
def add_model(key, pieces, reach=None):
    """pieces: [(body, uv, trojuhelniky, textura[, normaly])], uv s v = 0 nahore"""
    parts = []; size = 0
    normals = [x[4] if len(x) > 4 and x[3] not in ALPHA else None for x in pieces]; pieces = [x[:4] for x in pieces]
    for (pos, uv, tri, tex), smooth in zip(pieces, normals):
        if len(tri) == 0: continue
        name, p = write_mesh(pos, uv, tri, smooth)
        parts.append((name, tex)); size = max(size, float(np.linalg.norm(p.max(0) - p.min(0))))
    if not parts: models[key] = None; return
    d = reach or min(max(size * a.dosah_nasobek, a.dosah_min), a.dosah_max)
    flame = risenfire.flame_mesh(os.path.splitext(key.split('#')[0])[0], pieces)
    if flame:
        kind, pos, uv, tri = flame
        flame_at[key] = (kind, np.asarray(pos, float).mean(0))
        parts.append((write_mesh(pos, uv, tri)[0], fire_texture(kind, len(models) % len(risenfire.RATES))))
    models[key] = ('m%d' % len(models), ['%s 0 %g %s %s' % ('partblend' if t in BLEND else 'part', d, n, relative(t)) for n, t in parts])

def static_model(name):
    e = MESH.get(name.lower())
    fold = e.path.split('/')[0].lower() if e and '/' in e.path else ''
    if not fold or fold.startswith(tuple(SKIP)): return []
    m = risenmesh.read_xmsh(risenpak.read_data(e))
    raw = np.frombuffer(m.vbuf, np.uint8)[:m.vcount * m.stride].reshape(m.vcount, m.stride)
    def floats(at, n): return raw[:, at:at + 4 * n].copy().view('<f4').reshape(m.vcount, n)
    pos = floats(risenmesh.attr(m, 0)[0], 3); uv = risenmesh.attr(m, 5, 0)
    uv = floats(uv[0], 2) if uv else None
    normal = risenmesh.attr(m, 3, 0); normal = floats(normal[0], 3) if normal else None
    ix = np.array(m.indices, np.int64)
    return [(pos, uv, ix[s.first_index:s.first_index + s.index_count // 3 * 3].reshape(-1, 3), texture_of(s.material))
            + (() if normal is None else (normal,)) for s in m.subs]

def animated_model(name):
    e = XAC.get(risen_base(name) + '._xmac')
    if not e or not os.path.basename(e.path).startswith('Object_'): return []       # jen veci, ne postavy
    return [(x.positions, x.uvs, x.triangles, texture_of(x.material)) for x in risenxac.read_xmac(risenpak.read_data(e))]

def risen_base(s): return os.path.splitext(s.replace('\\', '/').split('/')[-1])[0].lower()

def tree_model(name):
    e = SPT.get(risen_base(name) + '._xspt')
    if not e: models[name] = None; return
    tree = risenspt.read_xspt(risenpak.read_data(e))
    atlas = save_image('ST_Composite_01_Diffuse_01'); far = save_image('ST_Composite_01_Billboards_01')
    ALPHA.update((atlas, far))
    flip = lambda p: (np.array(p.v), np.array(p.uv) * [1, -1] + [0, 1], np.array(p.t))
    parts = []; detail = []; bush = 'bush' in name.lower() or 'marine' in name.lower()
    near = a.dosah_kere if bush else a.dosah_stromu
    if 'marine' in name.lower() or risen_base(name) in SILHOUETTE_ONLY: near = 0
    if 0 < a.dosah_stinu_stromu < near and not bush: detail = ['shadowdetail %g' % (a.dosah_stinu_stromu / near)]
    if near > 0:
        bark, green = risentrees.build(tree)
        tex = save_image(risen_base(tree.bark)) if tree.bark else None
        for part, t in ((bark, tex), (green, atlas)):
            if part.t: parts.append('part 0 %g %s %s' % (near, write_mesh(*flip(part))[0], relative(t)))
    if tree.one.get(10003): parts.append('part %g 0 %s %s' % (near, write_mesh(*flip(risentrees.billboard(tree)))[0], relative(far)))
    models[name] = ('m%d' % len(models), ['wind'] + detail + parts)

# druhy, ktere generator zatim nevystihne: zustavaji jako silueta z hry i zblizka
SILHOUETTE_ONLY = {'st_tree_s_banyan_01', 'st_tree_s_banyan_02', 'st_tree_s_banyan_03'}

# ---- rozmisteni ----
places = []; counts = {}; seen = set()
fires = []           # (druh ohne, poloha plamene v metrech) kazdeho umisteneho ohne
game_lights = []     # (barva, poloha v metrech)
def put(kind, key, make, M):
    if key not in models:
        try: make()
        except Exception as ex: print('vynechano', key, repr(ex)); models[key] = None
    if models[key] is None: return
    line = 'place %s %s' % (models[key][0], matrix(M))
    if line in seen: return                       # stejna vec ulozena ve vic vrstvach sveta
    if key in flame_at:
        burning, at = flame_at[key]
        x, y, z = (sum(at[r] * M[4 * r + c] for r in range(3)) + M[12 + c] for c in range(3))
        fires.append((burning, (x * SCALE, y * SCALE, -z * SCALE)))
    seen.add(line); places.append(line); counts[kind] = counts.get(kind, 0) + 1

P = os.path.join(a.data, 'common/projects.pak')
with open(P, 'rb') as f:
    for e in risenpak.read_pak(P):
        if not (e.path.startswith('World/') and e.path.endswith('.lrent')) or 'test' in e.path.lower(): continue
        d = risenpak.read_data(e, f)
        for rgb, _reach, (x, y, z) in risenlrent.lights(d): game_lights.append((rgb, (x * SCALE, y * SCALE, -z * SCALE)))
        for _n, mesh, M in risenlrent.meshes(d):
            k = mesh.lower()
            if os.path.splitext(k)[0] in risenfire.FLAMES:     # vic verzi modelu, at ohne nehori stejne
                k += '#%d' % (int(abs(M[12]) + abs(M[14])) % len(risenfire.RATES))
            put('objekty', k, lambda: add_model(k, static_model(mesh)), M)
        for _n, xac, M in risenlrent.placements(d, 'ResourceFilePath', 'bCString', ('.xac',)):
            k = risen_base(xac) + '.xac'; put('animovane', k, lambda: add_model(k, animated_model(xac)), M)
        for _n, spt, M in risenlrent.speedtrees(d): put('stromy', spt, lambda: tree_model(spt), M)

# ---- svetla ohnu ----
# druh -> (nejsilnejsi slozka barvy, dosah v metrech, mihotani, do jake vzdalenosti staci jedno svetlo, vychozi barva)
FIRE_LIGHT = {'ohen': (2.4, 18, 0.45, 1.5, (1.0, 0.52, 0.2)), 'svicka': (1.1, 7, 0.2, 3.0, (1.0, 0.62, 0.28))}

def fire_lights():
    """radky light: poloha je z plamene, odstin z nejblizsiho svetla hry do 5 m (jen teple barvy)"""
    at = np.array([p for _c, p in game_lights]); kept = []; lines = []
    for kind, p in sorted(fires, key=lambda f: f[0] != 'ohen'):       # ohne prvni: svicka vedle ohne svetlo nepotrebuje
        power, reach, flicker, apart, tint = FIRE_LIGHT[kind]
        if any(math.dist(p, q) < apart for q in kept): continue
        kept.append(p)
        near = np.linalg.norm(at - p, axis=1) if len(at) else np.array([9.0])
        r, g, b = game_lights[int(near.argmin())][0] if near.min() < 5 else tint
        if r > g > b and r > 0: tint = (1.0, min(max(g / r, 0.4), 0.7), min(max(b / r, 0.12), 0.4))
        lines.append('light %.2f %.2f %.2f %.3g %.3g %.3g %g %g' % (*p, *(power * c for c in tint), reach, flicker))
    return lines

def hand_torch():
    """stojaci pochoden hry jako pochoden do ruky: model vysoky asi 2 m, pocatek dole"""
    pieces = static_model('Obj_LS_Torch_Ground_01._xmsh')
    if not pieces: return []
    low = min(x[0][:, 1].min() for x in pieces); up = np.array([0, -low, 0], np.float32)
    flame = risenfire.flame_mesh('obj_ls_torch_ground_01', [x[:4] for x in pieces])
    if not flame: return []
    kind, pos, uv, tri = flame
    parts = ['part 0 0 %s %s' % (write_mesh(x[0] + up, x[1], x[2], x[4] if len(x) > 4 else None)[0], relative(x[3])) for x in pieces]
    parts.append('partblend 0 0 %s %s' % (write_mesh(np.asarray(pos) + up, uv, tri)[0], relative(fire_texture(kind, 0))))
    models['#ruka'] = ('pochoden', parts)
    return ['hand pochoden %.2f 1.5 0.8 0.32 20 0.4' % ((np.asarray(pos)[:, 1].mean() - low) * SCALE)]

# ---- nova scena ----
with open(os.path.join(a.scena, 'scena.txt'), encoding='utf-8') as f: old = f.read().splitlines()
def moved(name): return name if name == '-' else relative(os.path.normpath(os.path.join(a.scena, name)))
head, body, known = [], [], set()
for line in old:
    w = line.split(None, 2)
    if 'ST_Billboards' in line: continue          # nahradni stromy starsich scen
    if w and w[0] == 'alpha': known.add(moved(line.split(None, 1)[1])); continue
    if w and w[0] == 'range': head.append('range %s %s' % (w[1], moved(w[2])))
    elif w and w[0] == 'scroll': u, v, tex = w[1], *w[2].split(None, 1); head.append('scroll %s %s %s' % (u, v, moved(tex)))
    elif w and w[0] in ('mesh', 'meshblend'): body.append('%s %s %s' % (w[0], moved(w[1]), moved(w[2])))
    else: head.append(line)
unlit = {relative(t) for t in FRAMES_OF} | {l.split(None, 2)[2] for l in body if 'nat_lava' in l.lower()}
known |= {relative(t) for t in ALPHA}
lights = fire_lights() + hand_torch()
def surfaces():
    """radky normal, gloss a shadow ke vsem texturam sceny"""
    used = {l.split(None, 2)[2] for l in body} | {l.split(None, 4)[4] for m in models.values() if m for l in m[1] if l.startswith('part')}
    maps = risenmaterial.NormalMaps(MAT, IMG, TEXTURES); lines = []
    for t in sorted(used - unlit - {'-'}):
        normal = maps.of(t)
        if normal: lines.append('normal 1 %s %s' % (relative(normal), t))
        gloss = risenmaterial.gloss_of(t)
        if gloss: lines.append('gloss %g %g %s' % (*gloss, t))
        if risenmaterial.is_leaf(t): lines.append('shadow %g %s' % (risenmaterial.LEAF_SHADOW, t))
    return lines
with open(os.path.join(a.vystup, 'scena.txt'), 'w', encoding='utf-8') as f:
    f.write('\n'.join(head + lights + surfaces() + ['alpha ' + t for t in sorted(known)] + ['unlit ' + t for t in sorted(unlit)]
                      + ['frames %d %d %g %s' % (risenfire.COLUMNS, risenfire.ROWS, r, relative(t)) for t, r in FRAMES_OF.items()] + body) + '\n')
    for m in models.values():
        if m: f.write('model %s\n%s\n' % (m[0], '\n'.join(m[1])))
    f.write('\n'.join(places) + '\n')
print('%s: %s; %d modelu, %d siti (%.0f s)' % (a.vystup, ', '.join('%s %d' % kv for kv in counts.items()),
                                               sum(1 for m in models.values() if m), files, time.time() - t0))
