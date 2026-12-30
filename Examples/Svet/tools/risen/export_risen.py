# Export modelu sveta Risenu do OBJ/MTL + PNG textur (jen pro soukrome testovani rendereru).
# Pouziti: _venv python -I export_risen.py <Risen\data> <vystupni slozka> [--cely]
# Rozmisteni modelu ze vsech World/**.lrent (risenlrent.py). Bez --cely jen teren a stavby
# (slozky Levelmesh_* v meshes.pak) a vegetace, s --cely i vyzdoba, rostliny a predmety. Objekty
# a stromy s dosahem a LOD pridava do hotove sceny export_objekty.py (postup v README.md).
# Archivy se jen ctou. Souradnice v jednotkach hry (cm), osy beze zmeny (levotocive, Y nahoru),
# poradi vrcholu jako ve hre -> priprav_svet.py --meritko 0.01 --z-ven.
import sys, os, io, re, struct, argparse
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import risenpak, risenmesh, risenlrent, risenveg
from PIL import Image

ap = argparse.ArgumentParser()
ap.add_argument('data'); ap.add_argument('out')
ap.add_argument('--cely', action='store_true')
ap.add_argument('--bez-vegetace', action='store_true')
ap.add_argument('--dosah-vegetace', type=float, default=80.0, help='dosah zobrazeni travy a keru v metrech (0 = bez omezeni)')
ap.add_argument('--bez-barev', action='store_true', help='nezapisovat barvy vrcholu (mereni)')
ap.add_argument('--bez-michani', action='store_true', help='vrstvy terenu nemichat, nechat z kazde skupiny jen jednu (stary zpusob)')
ap.add_argument('--vegetace-kazda', type=int, default=0, help='z vegetace jen kazda N-ta instance (vychozi 1 = vsechny; vykon CUDA staci, vlastnik 2026-12-23)')
a = ap.parse_args()

def index(pak):
    ents = risenpak.read_pak(os.path.join(a.data, pak))
    return {os.path.basename(e.path).lower(): e for e in ents}

MESH = index('common/meshes.pak'); FOLD = {k: e.path.split('/')[0] for k, e in MESH.items()}; MAT = index('common/materials.pak'); IMG = index('compiled/images.pak')
os.makedirs(os.path.join(a.out, 'textures'), exist_ok=True)

def blend_mode(d):
    """BlendMode materialu ._xmat: 0 nepruhledny, 1 maska (alfa test), 2 michani (vrstvy terenu)"""
    i = d.find(b'BlendMode')
    if i < 0: return 0
    j = i + 9; tl, = struct.unpack_from('<H', d, j); j += 2 + tl + 2
    sz, = struct.unpack_from('<I', d, j); j += 4
    return struct.unpack_from('<I', d, j + 2)[0] if sz >= 6 else 0

# ---- voda a lava ----
# Hra je sklada z nekolika pohybujicich se vrstev a odrazu; engine ma jednu texturu na kresleni, proto
# zjednoduseni: (vzor materialu, druh, kryti 0..1, posun UV za sekundu, vrstva michani). Posuny jsou
# smer krat rychlost z eCTexCoordSrcScroller materialu.
WATER = (
    ('special_water_ocean',  'more',  0.82, (0, 0), 1),
    ('special_water_island', 'jezero', 0.72, (0, 0), 1),
    ('special_water_swamp',  'bazina', 0.85, (0, 0), 1),
    ('special_water_river',  'proud', 0.6, (0.02, 0.1), 1),
    ('special_water_fall',   'proud', 0.90, (0.06, -0.3), 2),
    ('special_water_shore_01', 'pena', 1.0, (0.02, 0), 4),
    ('special_water_shore_02', 'pena', 1.0, (0.01, 0), 4),
    ('nat_lava_01_diffuse_01_flow', 'lava', 1.0, (0, -0.05), 0),
)
HELPERS = ('special_fog_', 'special_occluder', 'special_portal')   # mlha a pomocne site hry, nemaji texturu
LEVEL = ('more', 'jezero', 'bazina')      # hladiny: pres ne jede jeste vrstva vlnek
WAVES = '__vlnky'; WAVE_TILE = 1200.0     # delka jednoho opakovani vlnek v cm
WAVE_SCROLL = (0.03, 0.02)

def water_of(matname):
    n = matname.lower()
    return next((w for w in WATER if n.startswith(w[0])), None)

def image_rgba(name):
    x = risenpak.read_data(IMG[name + '._ximg']); off, size = struct.unpack_from('<II', x, 16)
    return Image.open(io.BytesIO(x[off:off + size])).convert('RGBA')

def water_texture(matname, water):
    """vlastni PNG materialu vody: pohyb se v Svetu prirazuje podle textury a tutez texturu maji i jine materialy"""
    key, kind, cover, _scroll, _layer = water
    out = 'textures/%s__voda.png' % mat_name(matname); full = os.path.join(a.out, out)
    if os.path.exists(full): return out
    if kind == 'jezero': im = Image.new('RGBA', (8, 8), (38, 74, 78, 255))
    elif kind == 'bazina': im = Image.new('RGBA', (8, 8), (46, 54, 34, 255))
    else: im = Image.open(os.path.join(a.out, texture_for(matname))).convert('RGBA')
    r, g, b, _ = im.split()
    if kind == 'pena':                    # hra penu k obrazu pricita: cerna = nic, kryti dela jas
        from PIL import ImageChops
        alpha = ImageChops.lighter(ImageChops.lighter(r, g), b)
        r = g = b = Image.new('L', im.size, 235)
    else: alpha = Image.new('L', im.size, int(cover * 255))
    if key.endswith('river'):             # pena je v obrazku hry pres celou plochu: ztlumit do barvy vody
        r, g, b = (c.point(lambda v, k=k: int(max(0, v - 70) * k)) for c, k in ((r, 0.95), (g, 1.2), (b, 1.25)))
    Image.merge('RGBA', (r, g, b, alpha)).save(full)
    return out

def waves_texture():
    """vlnky: odlesky ze sklonu normalove mapy more (slozka X je v alfe, Y v zelene)"""
    out = 'textures/voda__vlnky.png'; full = os.path.join(a.out, out)
    if not os.path.exists(full):
        _, g, _, x = image_rgba('special_water_ocean_01_normal_01').split()
        slope = Image.blend(g, x, 0.5)
        lo, hi = slope.getextrema(); mid = (lo + hi) / 2
        alpha = slope.point([int(max(0, min(1, (v - mid) / max(hi - mid, 1))) ** 1.5 * 150) for v in range(256)])
        tint = Image.new('L', slope.size, 0)
        Image.merge('RGBA', (tint.point(lambda _: 176), tint.point(lambda _: 208), tint.point(lambda _: 214), alpha)).save(full)
    return out

alpha_done = {}
def alpha_for(matname):
    key = matname.lower()
    if key not in alpha_done:
        e = MAT.get(key)
        alpha_done[key] = bool(e) and blend_mode(risenpak.read_data(e)) == 1
    return alpha_done[key]

tex_done = {}
def texture_for(matname):
    """material ._xmat -> relativni cesta PNG prvni difuzni textury, nebo None"""
    key = matname.lower()
    if key in tex_done: return tex_done[key]
    rel = None
    e = MAT.get(key)
    if e:
        d = risenpak.read_data(e)
        names = [m.decode('latin-1') for m in re.findall(rb'[\w.-]+\.(?:tga|dds)', d, re.I)]
        diffuse = [n for n in names if 'normal' not in n.lower() and 'specular' not in n.lower()] or names
        # _Comp_01 = slozky lesku, ne barva; material jen s nimi ma barevnou texturu ve svem jmene
        colors = [n for n in diffuse if not re.search(r'_comp_\d', n.lower())]
        own = re.match(r'.*_diffuse_\d+', key)
        diffuse = colors or ([own.group(0) + '.tga'] if own else []) + diffuse
        for n in diffuse:
            ie = IMG.get(os.path.splitext(n)[0].lower() + '._ximg')
            if not ie: continue
            x = risenpak.read_data(ie)
            off, size = struct.unpack_from('<II', x, 16)
            try:
                im = Image.open(io.BytesIO(x[off:off + size]))
                png = os.path.splitext(n)[0] + '.png'
                im.convert('RGBA' if im.mode in ('RGBA', 'LA') else 'RGB').save(os.path.join(a.out, 'textures', png))
                rel = 'textures/' + png
                break
            except Exception as ex:
                print('textura', n, ex)
    tex_done[key] = rel
    return rel

def mat_name(m): return os.path.splitext(m)[0]

def layer_groups(m):
    """skupiny shodnych trojuhelniku (vicevrstvy povrch) v poradi dilcich siti:
    [[(index dilci site, index trojuhelniku, pocet nepruhlednych vrcholu, soucet vah), ...], ...]"""
    col = risenmesh.attr(m, 10, 0)
    po, _ = risenmesh.attr(m, 0)
    if not col: return []
    vb, st = m.vbuf, m.stride
    def key(i): return tuple(round(v, 1) for v in struct.unpack_from('<3f', vb, i * st + po))
    def weight(i): return vb[i * st + col[0] + 3]
    groups = {}
    for si, sub in enumerate(m.subs):
        ix = m.indices[sub.first_index:sub.first_index + sub.index_count]
        for t in range(len(ix) // 3):
            a_, b_, c_ = ix[3 * t], ix[3 * t + 1], ix[3 * t + 2]
            w = (weight(a_) >= 128) + (weight(b_) >= 128) + (weight(c_) >= 128)
            groups.setdefault(frozenset((key(a_), key(b_), key(c_))), []).append((si, t, w, weight(a_) + weight(b_) + weight(c_)))
    return [g for g in groups.values() if len(g) > 1]

def layer_overlays(m):
    """Michani jako ve hre: v kazde skupine shodnych trojuhelniku je prvni vrstva (v poradi
    dilcich siti) zaklad, dalsi se michaji pres ni podle vahy (alfa prvni barvy vrcholu).
    -> mnozina (index dilci site, index trojuhelniku) prekryvnych vrstev."""
    over = set()
    for g in layer_groups(m):
        over.update((x[0], x[1]) for x in g[1:])
    return over

# Podzemi ma predpocitane stineni 0 - ve hre na nej sviti jen pochodne. Svet kresli jen nekolik nejblizsich
# svetel a stineni ztlumi i je, proto je nejtmavsi stin jen takhle tmavy, jinak by jeskyne byly cerne. Plati pro cely svet: zmirni to
# i zapecene stiny venku (podzemi se v datech nijak nepozna).
MIN_SHADE = 0.45

def vertex_color(m, i):
    """barva vrcholu pro michani: RGB = predpocitane stinovani (alfa druhe barvy), A = vaha vrstvy (alfa prvni)"""
    c0 = risenmesh.attr(m, 10, 0); c1 = risenmesh.attr(m, 10, 1)
    w = m.vbuf[i * m.stride + c0[0] + 3] / 255.0 if c0 else 1.0
    ao = m.vbuf[i * m.stride + c1[0] + 3] / 255.0 if c1 else 1.0
    ao = MIN_SHADE + (1.0 - MIN_SHADE) * ao
    return ao, w

def layer_keep(m):
    """Vicevrstvy povrch (teren): tytez trojuhelniky v nekolika dilcich sitich, kazda jina
    textura, ve hre michane podle vahy vrstvy (alfa prvni barvy vrcholu). Engine michat neumi
    a vrstvy by se pretahovaly o hloubku (blikani) - z kazde skupiny shodnych trojuhelniku
    zustane jeden: nejvyssi vrstva, ktera je videt aspon ve dvou vrcholech, jinak ta
    s nejvetsi vahou. -> mnozina (index dilci site, index trojuhelniku v ni), ktere vypadnou."""
    col = risenmesh.attr(m, 10, 0)
    po, _ = risenmesh.attr(m, 0)
    if not col: return set()
    vb, st = m.vbuf, m.stride
    def key(i): return struct.unpack_from('<3f', vb, i * st + po)
    def weight(i): return vb[i * st + col[0] + 3]
    groups = {}
    for si, sub in enumerate(m.subs):
        ix = m.indices[sub.first_index:sub.first_index + sub.index_count]
        for t in range(len(ix) // 3):
            a_, b_, c_ = ix[3 * t], ix[3 * t + 1], ix[3 * t + 2]
            k = frozenset((tuple(round(v, 1) for v in key(a_)), tuple(round(v, 1) for v in key(b_)),
                           tuple(round(v, 1) for v in key(c_))))
            w = (weight(a_) >= 128) + (weight(b_) >= 128) + (weight(c_) >= 128)
            groups.setdefault(k, []).append((si, t, w, weight(a_) + weight(b_) + weight(c_)))
    drop = set()
    for g in groups.values():
        if len(g) < 2: continue
        win = next((x for x in reversed(g) if x[2] >= 2), None) or max(g, key=lambda x: x[3])
        drop.update((x[0], x[1]) for x in g if x is not win)
    return drop

def export(items, objname):
    """items: [(jmeno ._xmsh, matice 4x4 radkove (DirectX) nebo None)]"""
    objp = os.path.join(a.out, objname + '.obj'); mtlp = os.path.join(a.out, objname + '.mtl')
    used = {}
    base = 1; normals = 0
    with open(objp, 'w', encoding='utf-8') as o:
        o.write('mtllib %s.mtl\n' % objname)
        cache = {}; drops = {}; overs = {}; dropped = 0; blended = 0
        for name, M in items:
            e = MESH.get(name.lower())
            if not e: print('chybi mesh', name); continue
            m = cache.get(name.lower())
            if m is None:
                m = risenmesh.read_xmsh(risenpak.read_data(e))
                cache[name.lower()] = m
                drops[name.lower()] = layer_keep(m) if a.bez_michani else set()
                overs[name.lower()] = set() if a.bez_michani else layer_overlays(m)
            drop = drops[name.lower()]
            over = overs[name.lower()]
            water = water_of(m.subs[0].material) if m.subs else None
            shaded = bool(water) and water[1] in ('proud', 'pena')     # alfa vrcholu = mizeni vody u okraje
            colored = (bool(over) or shaded) and not a.bez_barev   # barvy vrcholu jen u vicevrstvych siti (jinak TexturedLit bez barev)
            po, _ = risenmesh.attr(m, 0)
            uv = risenmesh.attr(m, 5, 0)
            # hladke stinovani; trava a kere ne, jejich listky jsou ploche
            no = None if name.lower().startswith('special_brushes_') or not uv else risenmesh.attr(m, 3, 0)
            vb, st = m.vbuf, m.stride
            for i in range(m.vcount):
                x, y, z = struct.unpack_from('<3f', vb, i * st + po)
                if M:
                    x, y, z = (x * M[0] + y * M[4] + z * M[8] + M[12], x * M[1] + y * M[5] + z * M[9] + M[13],
                               x * M[2] + y * M[6] + z * M[10] + M[14])
                if colored:
                    ao, w = vertex_color(m, i)
                    o.write('v %.2f %.2f %.2f %.3f %.3f %.3f %.3f\n' % (x, y, z, ao, ao, ao, w))
                else:
                    o.write('v %.2f %.2f %.2f\n' % (x, y, z))
            if uv:
                for i in range(m.vcount):
                    u, v = struct.unpack_from('<2f', vb, i * st + uv[0])
                    o.write('vt %.5f %.5f\n' % (u, 1.0 - v))
            if no:
                for i in range(m.vcount):
                    x, y, z = struct.unpack_from('<3f', vb, i * st + no[0])
                    if M:
                        x, y, z = (x * M[0] + y * M[4] + z * M[8], x * M[1] + y * M[5] + z * M[9],
                                   x * M[2] + y * M[6] + z * M[10])
                    o.write('vn %.3f %.3f %.3f\n' % (x, y, z))
                normal_shift = normals + 1 - base; normals += m.vcount
            for si, s in enumerate(m.subs):
                if s.material.lower().startswith(HELPERS): continue
                mn = mat_name(s.material); used[mn] = s.material
                ix = m.indices[s.first_index:s.first_index + s.index_count]
                current = None
                for k in range(0, len(ix) - 2, 3):
                    if (si, k // 3) in drop: dropped += 1; continue
                    layer = (si, k // 3) in over
                    want = mn + '__blend' if layer else mn
                    if layer: used[want] = s.material; blended += 1
                    if want != current: o.write('usemtl %s\n' % want); current = want
                    A, B, C = ix[k] + base, ix[k + 1] + base, ix[k + 2] + base
                    if no: o.write('f %d/%d/%d %d/%d/%d %d/%d/%d\n' % (A, A, A + normal_shift, B, B, B + normal_shift, C, C, C + normal_shift))
                    elif uv: o.write('f %d/%d %d/%d %d/%d\n' % (A, A, B, B, C, C))
                    else: o.write('f %d %d %d\n' % (A, B, C))
            base += m.vcount
            if water and water[1] in LEVEL and uv:      # druha vrstva hladiny: vlnky v osach sveta
                pts = []
                for i in range(m.vcount):
                    x, y, z = struct.unpack_from('<3f', vb, i * st + po)
                    if M:
                        x, y, z = (x * M[0] + y * M[4] + z * M[8] + M[12], x * M[1] + y * M[5] + z * M[9] + M[13],
                                   x * M[2] + y * M[6] + z * M[10] + M[14])
                    pts.append((x, y + 1.0, z))
                for x, y, z in pts: o.write('v %.2f %.2f %.2f\n' % (x, y, z))
                for x, y, z in pts: o.write('vt %.5f %.5f\n' % (x / WAVE_TILE, 1.0 - z / WAVE_TILE))
                used[WAVES] = None; o.write('usemtl %s\n' % WAVES)
                for k in range(0, len(m.indices) - 2, 3):
                    A, B, C = (m.indices[k + c] + base for c in range(3))
                    o.write('f %d/%d %d/%d %d/%d\n' % (A, A, B, B, C, C))
                base += m.vcount
    with open(mtlp, 'w', encoding='utf-8') as f:
        for mn, full in sorted(used.items()):
            f.write('newmtl %s\n' % mn)
            if mn == WAVES:
                f.write('map_Kd %s\nd 0.5\nscroll %g %g\nvrstva 3\n' % (waves_texture(), *WAVE_SCROLL)); continue
            water = water_of(full)
            if water and (water[1] in ('jezero', 'bazina') or texture_for(full)):
                f.write('map_Kd %s\n' % water_texture(full, water))
                if water[1] != 'lava': f.write('d 0.5\nvrstva %d\n' % water[4])
                if any(water[3]): f.write('scroll %g %g\n' % water[3])
                continue
            t = texture_for(full)
            veg = a.dosah_vegetace > 0 and mn.lower().startswith('special_brushes_')
            if t and veg:
                # vlastni kopie textury: dosah zobrazeni se v Svetu prirazuje podle textury
                # a stejnou texturu pouzivaji i stavby (ty maji zustat videt do dalky)
                tv = t[:-4] + '__veg.png'
                if not os.path.exists(os.path.join(a.out, tv)):
                    import shutil; shutil.copyfile(os.path.join(a.out, t), os.path.join(a.out, tv))
                t = tv
            if t:
                f.write('map_Kd %s\n' % t)
                if alpha_for(full): f.write('map_d %s\n' % t)   # maska: alfa test v enginu
            if mn.endswith('__blend'): f.write('d 0.5\n')       # prekryvna vrstva: michani v enginu
            if veg:
                f.write('range %g\n' % a.dosah_vegetace)          # trava a kere jen do dosahu
    print(objname, ':', base - 1, 'vrcholu,', len(used), 'materialu,', blended, 'trojuhelniku prekryvnych vrstev,',
          dropped, 'vynechano')

SKIP_FOLD = ('levelmesh_portaloccluders', 'levelmesh_landscape_shadowbox', 'levelmesh_waitingroom',
             'levelmesh_weatherzones', 'levelmesh_mapmarker', 'editor', 'editsupporter', 'testkram')
STRUCT_FOLD = ('levelmesh_',)

def wanted(mesh):
    fold = FOLD.get(mesh.lower(), '').lower()
    if not fold or fold.endswith('._xmsh') or fold.startswith(SKIP_FOLD): return False   # predlohy (billboardy) v koreni
    return a.cely or fold.startswith(STRUCT_FOLD)

items = []
P = os.path.join(a.data, 'common/projects.pak')
with open(P, 'rb') as f:
    for e in risenpak.read_pak(P):
        if not (e.path.startswith('World/') and e.path.endswith('.lrent')): continue
        for _ent, mn, M in risenlrent.meshes(risenpak.read_data(e, f)):
            if mn.lower() in MESH and wanted(mn): items.append((mn, M))
print('umisteni', len(items))

def quat_matrix(q, sw, sh, pos):
    """radkova matice (DirectX) z kvaternionu (x, y, z, w), meritka sirky/vysky a polohy"""
    x, y, z, w = q
    r0 = (1 - 2 * (y * y + z * z), 2 * (x * y + z * w), 2 * (x * z - y * w))
    r1 = (2 * (x * y - z * w), 1 - 2 * (x * x + z * z), 2 * (y * z + x * w))
    r2 = (2 * (x * z + y * w), 2 * (y * z - x * w), 1 - 2 * (x * x + y * y))
    return (r0[0] * sw, r0[1] * sw, r0[2] * sw, 0, r1[0] * sh, r1[1] * sh, r1[2] * sh, 0,
            r2[0] * sw, r2[1] * sw, r2[2] * sw, 0, pos[0], pos[1], pos[2], 1)

if not a.bez_vegetace:
    every = a.vegetace_kazda or 1
    n = 0
    with open(P, 'rb') as f:
        for e in risenpak.read_pak(P):
            if not (e.path.startswith('World/') and e.path.endswith('_Vegetation.lrent')): continue
            for i, (mn, pos, q, sw, sh) in enumerate(risenveg.instances(risenpak.read_data(e, f))):
                if i % every or mn.lower() not in MESH: continue
                items.append((mn, quat_matrix(q, sw, sh, pos))); n += 1
    print('vegetace', n, '(kazda %d.)' % every)
export(items, 'svet_cely' if a.cely else 'svet')
