# Ctecka animovanych objektu Risen ._xmac (obal GR01MA02, uvnitr XAC 1.0 od EMotion FX):
# truhly, paky, sarkofagy, rozbitne dvere... Cte se jen klidova poloha: uzly (blok 11),
# site (blok 1) a jmena materialu (blok 3). Animace a kosti se nectou.
import struct
import numpy as np

class Piece:
    __slots__ = ('material', 'positions', 'uvs', 'triangles')

def _string(d, p):
    n, = struct.unpack_from('<I', d, p)
    return d[p + 4:p + 4 + n].decode('latin-1'), p + 4 + n

def _nodes(d, p):
    """-> [matice 4x4 (sloupcove vektory) uzlu v prostoru modelu]"""
    count, _roots = struct.unpack_from('<II', d, p); p += 8
    world = []
    for _ in range(count):
        x, y, z, w = struct.unpack_from('<4f', d, p)
        px, py, pz, sx, sy, sz = struct.unpack_from('<6f', d, p + 32)
        # 4f natoceni, 4f natoceni meritka, 3f poloha, 3f meritko, 3f + 2i nevyuzito, i rodic, i deti, i obalka, 16f, f
        parent, = struct.unpack_from('<i', d, p + 32 + 24 + 12 + 8)
        p += 32 + 24 + 12 + 8 + 12 + 64 + 4
        _name, p = _string(d, p)
        m = np.eye(4)
        m[:3, :3] = np.array([[1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)],
                              [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)],
                              [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)]]) * np.array([sx, sy, sz])
        m[:3, 3] = px, py, pz
        world.append(world[parent] @ m if 0 <= parent < len(world) else m)
    return world

def _is_mesh(d, p):
    """hlavicka bloku site na p? -> hodnoty, nebo None (blok materialu s vrstvami nema spolehlivou delku)"""
    if p + 12 + 28 > len(d): return None
    kind, size, version = struct.unpack_from('<III', d, p)
    if kind != 1 or version != 1 or p + 12 + size > len(d): return None
    node, _rng, nv, ni, ns, nl, coll = struct.unpack_from('<6IB', d, p + 12)
    if not (0 < nv < 1000000 and 0 < ni < 3000000 and 0 < ns < 1000 and 0 < nl < 32 and ni % 3 == 0): return None
    return node, nv, ns, nl, coll

def read_xmac(d):
    """-> [Piece]; body ve stejnych jednotkach a osach jako ._xmsh"""
    start = d.index(b'XAC ') + 8
    materials, world, pieces = [], [], []
    p = start
    while p + 12 <= len(d):
        kind, size, version = struct.unpack_from('<III', d, p)
        head = _is_mesh(d, p)
        if kind == 11: world = _nodes(d, p + 12); p += 12 + size
        elif kind == 3 and size < 4096:
            # 16f barvy, 4f lesk a pruhlednost, 4 x u8, jmeno; vrstvy za nim preskoci hledani dalsiho bloku
            name, end = _string(d, p + 12 + 84); materials.append(name); p = end
        elif kind in (7, 13) and size < 65536: p += 12 + size
        elif head:
            node, nv, ns, nl, coll = head; q = p + 12 + 28
            pos = uv = None
            for _ in range(nl):
                usage, stride, _flags = struct.unpack_from('<III', d, q); q += 12
                if usage == 0: pos = np.frombuffer(d, '<f4', nv * (stride // 4), q).reshape(nv, -1)[:, :3]
                elif usage == 3 and uv is None: uv = np.frombuffer(d, '<f4', nv * (stride // 4), q).reshape(nv, -1)[:, :2]
                q += nv * stride
            base = 0; skinned = _has_skin(d, p, size, node)
            if pos is not None and not skinned and node < len(world):
                m = world[node]; pos = pos @ m[:3, :3].T + m[:3, 3]
            for _ in range(ns):
                ni, sv, mat, bones = struct.unpack_from('<4I', d, q); q += 16
                tri = np.frombuffer(d, '<u4', ni, q).reshape(-1, 3); q += 4 * ni + 4 * bones
                if pos is not None and not coll:
                    x = Piece(); x.material = materials[mat] if mat < len(materials) else ''
                    x.positions = pos[base:base + sv]; x.uvs = uv[base:base + sv] if uv is not None else None
                    x.triangles = tri; pieces.append(x)
                base += sv
            p += 12 + size
        else: p += 1
    return pieces

def _has_skin(d, p, size, node):
    """za siti lezi blok kosti (2) tehoz uzlu: body jsou uz v prostoru modelu"""
    q = p + 12 + size
    return q + 16 <= len(d) and struct.unpack_from('<I', d, q)[0] == 2 and struct.unpack_from('<I', d, q + 12)[0] == node
