# Ctecka Risen ._xmsh (GR01MS02, eCMeshResource2). Rozlozeni podle Rimy3D (Baltram/rmtools,
# mimicry/source/Mimicry/mi_xmshreader.cpp), overene na datech.
import struct

class Sub:
    __slots__ = ('material', 'first_index', 'index_count', 'first_vertex', 'vertex_count')

class Mesh:
    __slots__ = ('subs', 'decl', 'stride', 'vbuf', 'indices', 'vcount')

def _s(d, p):
    n, = struct.unpack_from('<H', d, p)
    return d[p + 2:p + 2 + n].decode('latin-1'), p + 2 + n

def read_xmsh(d):
    assert d[:8] == b'GR01MS02', d[:8]
    po, = struct.unpack_from('<I', d, 8)
    p = po
    assert struct.unpack_from('<HBHB', d, p) == (1, 1, 1, 1); p += 6
    cls, p = _s(d, p); assert cls == 'eCMeshResource2', cls
    p += 3          # U8 1, U16 0
    p += 10
    nprop, = struct.unpack_from('<I', d, p); p += 4
    m = Mesh(); m.subs = []
    for _ in range(nprop):
        name, p = _s(d, p); _t, p = _s(d, p); p += 2
        size, = struct.unpack_from('<I', d, p); p += 4
        end = p + size
        if name == 'SubMeshes':
            q = p + 1      # U8 1, pak pocet
            cnt, = struct.unpack_from('<I', d, q); q += 4
            for _ in range(cnt):
                q += 2; es, = struct.unpack_from('<I', d, q); q += 4; send = q + es
                q += 2; sp, = struct.unpack_from('<I', d, q); q += 4
                s = Sub(); s.material = ''; s.first_index = s.index_count = s.first_vertex = s.vertex_count = 0
                for _ in range(sp):
                    sn, q = _s(d, q); _st, q = _s(d, q); q += 2
                    sz, = struct.unpack_from('<I', d, q); q += 4
                    if sn == 'MaterialName': s.material, _ = _s(d, q)
                    elif sn in ('FirstIndex', 'IndexCount', 'FirstVertex', 'VertexCount'):
                        setattr(s, {'FirstIndex': 'first_index', 'IndexCount': 'index_count',
                                    'FirstVertex': 'first_vertex', 'VertexCount': 'vertex_count'}[sn],
                                struct.unpack_from('<i', d, q)[0])
                    q += sz
                m.subs.append(s); q = send
        p = end
    p += 2
    decl = []
    for i in range(16):
        st, off, typ, meth, usage, ui = struct.unpack_from('<HHBBBB', d, p + 8 * i)
        if typ == 17: break
        decl.append((st, off, typ, meth, usage, ui))
    m.decl = decl
    p += 16 * 8
    ss, = struct.unpack_from('<I', d, p); p += 4 + 12
    m.stride, = struct.unpack_from('<I', d, p); p += 4 + 56
    m.vbuf = d[p:p + ss]; p += ss
    m.vcount = ss // m.stride
    n = sum(s.index_count for s in m.subs)
    m.indices = struct.unpack_from('<%dI' % n, d, p)
    return m

def attr(m, usage, ui=0):
    for st, off, typ, meth, us, u in m.decl:
        if st == 0 and meth == 0 and us == usage and u == ui: return off, typ
    return None
