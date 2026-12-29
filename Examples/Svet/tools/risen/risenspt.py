# Ctecka predpisu stromu Risen ._xspt (obal GR01ST01, uvnitr SpeedTreeRT 4 "__IdvSpt_02_").
# Predpis = proud znacek u32, kazda s pevnym typem hodnoty. Typy a vyznam jsou odvozene z dat
# (44 souboru); co neni potreba (vitr, svetla, stiny za znackou 15001), se necte.
import struct

STR, BYTE, W4, GRP = 's', 'b', 'w', '-'
T = {1000: STR, 2000: STR, 2002: BYTE, 6015: BYTE, 6016: BYTE, 6017: STR, 3003: BYTE, 3006: BYTE, 3009: BYTE,
     4000: BYTE, 4001: 3, 4003: STR, 4004: 3, 4005: 3, 4006: 3, 5000: 3, 5001: 3, 5002: 3, 5003: 3, 5004: 3, 5006: BYTE,
     8003: 13, 8005: 13, 8009: 13, 12002: 4, 12003: 5, 13005: STR, 13007: BYTE, 14002: STR, 15002: BYTE,
     10002: 'uv', 10003: 'uv', 10004: 'uv'}
T.update({k: STR for k in range(6000, 6008)})
T.update({k: GRP for k in (1001, 1002, 1003, 1004, 1005, 1007, 1008, 1009, 1010, 1011, 1012, 1015, 1016, 1017, 8000, 8001,
                           9000, 9001, 9005, 9006, 10000, 10001, 11000, 11001, 12000, 12001, 13000, 13001, 14000, 14001, 15000, 15001)})
INT = {1006, 1014, 2001, 2005, 3001, 3008, 6008, 6009, 13002, 13004, 13006, 13008, 13009, 14007, 14008, 9002, 9007, 9011, 8007}

def tokens(d):
    """-> [(znacka, hodnota)] po konec popisu geometrie"""
    p = d.index(b'__IdvSpt_02_') - 8
    out = []
    while True:
        t, = struct.unpack_from('<I', d, p); p += 4
        k = T.get(t, W4)
        if not 1000 <= t < 30000: raise ValueError('znacka %d na %d po %s' % (t, p - 4, out[-3:]))
        if k == STR:
            n, = struct.unpack_from('<I', d, p); v = d[p + 4:p + 4 + n].decode('latin-1'); p += 4 + n
        elif k == BYTE: v = d[p]; p += 1
        elif k == GRP: v = None
        elif k == 'uv':
            n, = struct.unpack_from('<I', d, p); p += 4
            v = [struct.unpack_from('<8f', d, p + 32 * i) for i in range(n)]; p += 32 * n
        elif k == W4: v, = struct.unpack_from('<i' if t in INT else '<f', d, p); p += 4
        else: v = struct.unpack_from('<%df' % k, d, p); p += 4 * k
        out.append((t, v))
        if t == 15001: return out

class Curve:
    """BezierSpline min max odchylka { n; x y tx ty delka }: krivka 0..1 -> min..max"""
    def __init__(self, s):
        w = s.replace('{', ' ').replace('}', ' ').split()
        self.lo, self.hi, self.var = map(float, w[1:4])
        n = int(w[4]); f = list(map(float, w[5:5 + 5 * n]))
        self.pts = [f[5 * i:5 * i + 5] for i in range(n)]
        self.table = []                 # (x, y) hustou lomenou carou
        for a, b in zip(self.pts, self.pts[1:]):
            c1 = (a[0] + a[2] * a[4], a[1] + a[3] * a[4]); c2 = (b[0] - b[2] * b[4], b[1] - b[3] * b[4])
            for i in range(17):
                t = i / 16; u = 1 - t
                self.table.append(tuple(u ** 3 * a[k] + 3 * u * u * t * c1[k] + 3 * u * t * t * c2[k] + t ** 3 * b[k] for k in (0, 1)))
    def shape(self, x):
        """hodnota krivky 0..1 bez rozsahu"""
        tb = self.table
        if x <= tb[0][0]: return tb[0][1]
        for a, b in zip(tb, tb[1:]):
            if x <= b[0]: return a[1] + (b[1] - a[1]) * ((x - a[0]) / (b[0] - a[0]) if b[0] > a[0] else 0)
        return tb[-1][1]
    def at(self, x, rnd=None):
        """hodnota s rozsahem a nahodnou odchylkou"""
        v = self.lo + (self.hi - self.lo) * self.shape(x)
        return v + (rnd.uniform(-self.var, self.var) if rnd else 0)

class Tree: pass

def read_xspt(d):
    t = Tree(); tk = tokens(d)
    i = d.index(b'bCBox'); t.box = struct.unpack_from('<6f', d, i + 5 + 2 + 4)   # hranice stromu ve hre, cm, Y nahoru
    one = {}
    t.levels = []; t.leaves = []
    cur = None
    for k, v in tk:
        if k == 1016: cur = {}; t.levels.append(cur)
        elif k == 1007: cur = {}; t.leaves.append(cur)
        elif k in (1017, 1008): cur = None
        elif cur is not None: cur[k] = Curve(v) if isinstance(v, str) and v.startswith('Bezier') else v
        else: one.setdefault(k, Curve(v) if isinstance(v, str) and v.startswith('Bezier') else v)
    t.one = one
    t.bark = one[2000]; t.seed = one[2005]; t.size = one[2006]; t.size_var = one[2007]
    t.frond_on = [v for k, v in tk if k == 15002]; t.tokens = tk
    return t
