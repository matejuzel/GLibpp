"""Nahled generovanych stromu vedle siluet ze hry - kresli procesorem, okno netreba.

Pouziti: python nahled_stromu.py <Risen/data> <vystup.png> [cast jmena druhu ...]
Kazdy druh: vlevo strom z risentrees.build, vpravo silueta z atlasu hry ve stejnem
meritku. Slouzi k ladeni konstant v risentrees.py (ohyb vetvi, tloustky).
"""
import io, math, os, struct, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import numpy as np
from PIL import Image, ImageDraw
import risenpak, risenspt, risentrees

TEX = {}; IMG = {}
def tex(n):
    if n not in TEX:
        x = risenpak.read_data(IMG[n.lower() + '._ximg']); off, size = struct.unpack_from('<II', x, 16)
        TEX[n] = np.asarray(Image.open(io.BytesIO(x[off:off + size])).convert('RGBA')).astype(np.float32)
    return TEX[n]

def draw(parts,S,scale,cx,ang=0):
    img=np.zeros((S,S,3),np.float32)+np.array([150,180,215]); zb=np.full((S,S),-1e9)
    ca,sa=math.cos(ang),math.sin(ang)
    for part,tn in parts:
        if not part.v: continue
        T=tex(tn); H,W=T.shape[:2]; v=np.array(part.v); uv=np.array(part.uv)
        X=v[:,0]*ca+v[:,2]*sa; Z=-v[:,0]*sa+v[:,2]*ca
        x=X*scale+cx; y=S-8-v[:,1]*scale; 
        for a,b,c in part.t:
            x0,x1,x2,y0,y1,y2=x[a],x[b],x[c],y[a],y[b],y[c]
            mx0,mx1=int(max(0,min(x0,x1,x2))),int(min(S-1,max(x0,x1,x2)))+1; my0,my1=int(max(0,min(y0,y1,y2))),int(min(S-1,max(y0,y1,y2)))+1
            if mx0>=mx1 or my0>=my1: continue
            D=(y1-y2)*(x0-x2)+(x2-x1)*(y0-y2)
            if abs(D)<1e-6: continue
            py,px=np.mgrid[my0:my1,mx0:mx1]+.5
            w0=((y1-y2)*(px-x2)+(x2-x1)*(py-y2))/D; w1=((y2-y0)*(px-x2)+(x0-x2)*(py-y2))/D; w2=1-w0-w1
            m=(w0>=0)&(w1>=0)&(w2>=0)
            if not m.any(): continue
            z=w0*Z[a]+w1*Z[b]+w2*Z[c]; u=w0*uv[a,0]+w1*uv[b,0]+w2*uv[c,0]; q=1-(w0*uv[a,1]+w1*uv[b,1]+w2*uv[c,1])
            t=T[(np.floor(q*H).astype(int))%H,(np.floor(u*W).astype(int))%W]
            m&=(t[...,3]>127)&(z>zb[my0:my1,mx0:mx1])
            e1=np.array([X[b]-X[a],v[b,1]-v[a,1],Z[b]-Z[a]]);e2=np.array([X[c]-X[a],v[c,1]-v[a,1],Z[c]-Z[a]]);n=np.cross(e1,e2);n/=np.linalg.norm(n)+1e-9
            l=.55+.45*abs(n@np.array([-.35,.85,.4]))
            img[my0:my1,mx0:mx1][m]=t[...,:3][m]*l; zb[my0:my1,mx0:mx1][m]=z[m]
    return Image.fromarray(img.clip(0,255).astype(np.uint8))
if __name__ == '__main__':
    index = lambda pak: {os.path.basename(e.path).lower(): e for e in risenpak.read_pak(os.path.join(sys.argv[1], pak))}
    IMG.update(index('compiled/images.pak')); S = 230; COLS = 3
    trees = [(n, e) for n, e in sorted(index('compiled/speedtrees.pak').items())
             if n.endswith('._xspt') and (len(sys.argv) < 4 or any(p.lower() in n for p in sys.argv[3:]))]
    out = Image.new('RGB', (COLS * 2 * S, (len(trees) + COLS - 1) // COLS * (S + 14)), (255, 255, 255)); pen = ImageDraw.Draw(out)
    for i, (name, e) in enumerate(trees):
        t = risenspt.read_xspt(risenpak.read_data(e)); bark, green = risentrees.build(t); far = risentrees.billboard(t, (0,)); b = t.box
        scale = (S - 20) / max(b[4], 2 * max(-b[0], b[3], -b[2], b[5])); x, y = i % COLS * 2 * S, i // COLS * (S + 14)
        kind = os.path.splitext((t.bark or '').replace('\\', '/').split('/')[-1])[0]
        if kind.lower() + '._ximg' not in IMG: kind = 'ST_Bark_05_Diffuse_01'
        out.paste(draw([(bark, kind), (green, 'ST_Composite_01_Diffuse_01')], S, scale, S / 2), (x, y))
        out.paste(draw([(far, 'ST_Composite_01_Billboards_01')], S, scale, S / 2), (x + S, y))
        pen.text((x + 2, y + S + 1), '%s kura %d listi %d' % (name[:-6], len(bark.t), len(green.t)), fill=(0, 0, 0))
    out.save(sys.argv[2])
