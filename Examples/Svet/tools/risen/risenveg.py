# Instance vegetace z Risen .lrent (eCVegetation_PS). Overeny vzor, ne uplna ctecka:
#  - seznam modelu = vlastnosti MeshFilePath (bCMeshResourceString) v poradi souboru;
#    novy seznam zacina prvni MeshFilePath po zaznamech instanci
#  - zaznam instance (44 B): u16 0, u16 index modelu v seznamu, poloha (3f, cm, svet),
#    kvaternion (x, y, z, w), meritko sirky a vysky (2f), barva ARGB (4 B)
import struct, math
import risenlrent

REC = struct.Struct('<HH3f4f2f4B')

def _ok(r, nmesh):
    flag, mi, x, y, z, qx, qy, qz, qw, s1, s2 = r[:11]
    if flag != 0 or mi >= nmesh: return False
    if not all(math.isfinite(v) for v in (x, y, z, qx, qy, qz, qw, s1, s2)): return False
    if max(abs(x), abs(y), abs(z)) > 2e6: return False
    if abs(qx * qx + qy * qy + qz * qz + qw * qw - 1.0) > 1e-3: return False
    return 0.01 < s1 < 50 and 0.01 < s2 < 50

def instances(d):
    """-> [(jmeno ._xmsh, (x, y, z), (qx, qy, qz, qw), sirka, vyska)]"""
    r = risenlrent.strings(d)
    if not r: return []
    st, end = r
    try:
        pat = struct.pack('<HHHI', st.index('MeshFilePath'), st.index('bCMeshResourceString'), 0x1e, 2)
    except ValueError:
        return []
    marks = []
    q = d.find(pat, 0, end)
    while q >= 0:
        v, = struct.unpack_from('<H', d, q + len(pat))
        marks.append((q, risenlrent.compiled_name(st[v]) if v < len(st) else None))
        q = d.find(pat, q + 1, end)
    out = []
    meshes = []; seen_rec = False; mi = 0
    p = marks[0][0] if marks else end
    while p + REC.size <= end:
        while mi < len(marks) and marks[mi][0] <= p:
            if seen_rec: meshes = []; seen_rec = False
            meshes.append(marks[mi][1]); mi += 1
        if meshes:
            rec = REC.unpack_from(d, p)
            if _ok(rec, len(meshes)) and meshes[rec[1]]:
                out.append((meshes[rec[1]], rec[2:5], rec[5:9], rec[9], rec[10]))
                seen_rec = True; p += REC.size; continue
        p += 1
    return out
