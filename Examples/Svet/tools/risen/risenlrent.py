# Rozmisteni modelu ze souboru Risen .lrent (GENOMFLE): entity s tridou eCMesh_PS.
# Neni to uplna ctecka formatu, ale overeny vzor:
#  - entita = u16 index jmena (do tabulky retezcu) a hned za nim svetova matice 4x4
#    (16 floatu, radkove vektory jako DirectX, posun v [12:15], posledni sloupec 0 0 0 1);
#  - model = vlastnost MeshFileName typu bCString (u16 jmeno, u16 typ, 1e 00, velikost 2, u16 hodnota);
#    patri posledni entite pred nim.
import struct, math

def strings(d):
    if d[:8] != b'GENOMFLE': return None
    off, = struct.unpack_from('<I', d, 10)
    p = off + 4 + 1
    n, = struct.unpack_from('<I', d, p); p += 4
    st = []
    for _ in range(n):
        l, = struct.unpack_from('<H', d, p); st.append(d[p + 2:p + 2 + l].decode('latin-1')); p += 2 + l
    return st, off

def _matrix_ok(M):
    if not all(math.isfinite(v) for v in M): return False
    if abs(M[15] - 1) > 1e-4 or any(abs(M[i]) > 1e-4 for i in (3, 7, 11)): return False
    for r in range(3):
        n = math.sqrt(M[4 * r] ** 2 + M[4 * r + 1] ** 2 + M[4 * r + 2] ** 2)
        if not 0.01 < n < 100: return False
    return all(abs(M[i]) < 1e7 for i in (12, 13, 14))

def meshes(d):
    """-> [(jmeno entity, jmeno ._xmsh, matice 16 floatu)]"""
    return [(en, compiled_name(v), M) for en, v, M in placements(d, 'MeshFileName', 'bCString', ('.xmsh', '._xmsh'))]

def speedtrees(d):
    """stromy SpeedTree -> [(jmeno entity, jmeno .spt, matice 16 floatu)]"""
    return placements(d, 'ResourceFilePath', 'bCSpeedTreeResourceString', ('.spt',))

def placements(d, prop, typ, suffixes):
    """entity s retezcovou vlastnosti prop typu typ, jejiz hodnota konci jednou z suffixes
    -> [(jmeno entity, hodnota, matice 16 floatu)]"""
    r = strings(d)
    if not r: return []
    st, end = r
    try:
        i_mf = st.index(prop); i_str = st.index(typ)
    except ValueError:
        return []
    pat = struct.pack('<HHHI', i_mf, i_str, 0x1e, 2)
    # entity: index jmena + platna matice
    ents = []
    p = 0
    while p + 66 <= end:
        idx, = struct.unpack_from('<H', d, p)
        if idx < len(st):
            M = struct.unpack_from('<16f', d, p + 2)
            if _matrix_ok(M):
                ents.append((p, st[idx], M)); p += 66; continue
        p += 1
    out = []
    j = 0; last = None
    q = d.find(pat, 0, end)
    while q >= 0:
        while j < len(ents) and ents[j][0] < q: last = ents[j]; j += 1
        v, = struct.unpack_from('<H', d, q + len(pat))
        if last and v < len(st) and st[v].lower().endswith(suffixes):
            mn = st[v]
            if not out or out[-1][0] is not last or compiled_name(out[-1][1]) != compiled_name(mn):   # tataz entita jen jednou
                out.append((last, mn))
        q = d.find(pat, q + 1, end)
    return [(e[1], mn, e[2]) for e, mn in out]

def compiled_name(s):
    """'#G3:/data/raw/meshes/Objects//Obj_X.xmsh' i 'Obj_X.xmsh' -> 'Obj_X._xmsh' (jmeno v meshes.pak)"""
    b = s.replace('\\', '/').split('/')[-1]
    if b.lower().endswith('._xmsh'): return b
    return b[:-5] + '._xmsh'

def lights(d):
    """bodova svetla vrstvy: [((r, g, b), dosah v cm, (x, y, z))]; barva uz vynasobena silou"""
    found = strings(d)
    if not found: return []
    st, end = found
    if not all(s in st for s in ('Color', 'bCFloatColor', 'Intensity', 'float', 'Range')): return []
    at = {s: st.index(s) for s in ('Color', 'bCFloatColor', 'Intensity', 'float', 'Range')}
    head = lambda name, kind, size: struct.pack('<HHHI', at[name], at[kind], 0x1e, size)
    color, power, reach = head('Color', 'bCFloatColor', 16), head('Intensity', 'float', 4), head('Range', 'float', 4)
    out = []; q = d.find(color, 0, end)
    while q >= 0:
        # Color (hodnota za 4 bajty tridy), Intensity, Range, CastShadows, Offset, poloha ve svete
        if d[q + 26:q + 36] == power and d[q + 40:q + 50] == reach:
            rgb = struct.unpack_from('<3f', d, q + 14)
            strength, = struct.unpack_from('<f', d, q + 36); far, = struct.unpack_from('<f', d, q + 50)
            out.append((tuple(c * strength for c in rgb), far, struct.unpack_from('<3f', d, q + 89)))
        q = d.find(color, q + 1, end)
    return out
