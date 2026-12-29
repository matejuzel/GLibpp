# Ctecka archivu Risen .pak (G3V0, verze 1). python -I risenpak.py <pak> [list|extract <outdir> [filtr]]
# Hlavicka 48 B: verze, 'G3V0', revize, sifrovani, komprese, rezerva, data, koren, velikost.
# Polozka adresare: [atributy, jmeno] (koren bez nich), u slozky 3 casy, atributy, pocet a deti;
# u souboru offset (u64), 3 casy, atributy, sifrovani, komprese (0 = nic, jinak zlib), zabaleno, velikost.
import struct, sys, os, zlib

class Entry:
    __slots__ = ('path', 'offset', 'packed', 'size', 'comp', 'pak')

def read_pak(path):
    out = []
    with open(path, 'rb') as f:
        hdr = f.read(48)
        assert hdr[4:8] == b'G3V0', path
        root, = struct.unpack_from('<Q', hdr, 32)
        f.seek(root)
        def s():
            n, = struct.unpack('<I', f.read(4))
            if n == 0: return ''
            return f.read(n + 1)[:-1].decode('latin-1')
        def node(prefix, attr, name):
            if attr & 0x10:
                f.read(24); struct.unpack('<I', f.read(4))
                cnt, = struct.unpack('<I', f.read(4))
                p = prefix + name + ('/' if name else '')
                for _ in range(cnt):
                    a, = struct.unpack('<I', f.read(4))
                    node(p, a, s())
            else:
                e = Entry()
                e.offset, = struct.unpack('<Q', f.read(8))
                f.read(24)
                _a, _enc, e.comp, e.packed, e.size = struct.unpack('<IIIII', f.read(20))
                e.path = prefix + name; e.pak = path
                out.append(e)
        name = s()
        node('', 0x10, name)
    return out

def read_data(e, f=None):
    own = f is None
    if own: f = open(e.pak, 'rb')
    f.seek(e.offset); d = f.read(e.packed)
    if own: f.close()
    if e.comp and e.packed != e.size:
        d = zlib.decompress(d)
    return d

if __name__ == '__main__':
    ents = read_pak(sys.argv[1])
    cmd = sys.argv[2] if len(sys.argv) > 2 else 'list'
    if cmd == 'list':
        for e in ents: print(f'{e.size:10d} {e.packed:10d} {e.comp} {e.path}')
    elif cmd == 'extract':
        out = sys.argv[3]; flt = sys.argv[4].lower() if len(sys.argv) > 4 else ''
        with open(sys.argv[1], 'rb') as f:
            for e in ents:
                if flt in e.path.lower():
                    p = os.path.abspath(os.path.join(out, e.path))
                    if not p.startswith(os.path.abspath(out) + os.sep): raise SystemExit('cesta mimo vystupni slozku: ' + e.path)
                    os.makedirs(os.path.dirname(p) or '.', exist_ok=True)
                    open(p, 'wb').write(read_data(e, f))
