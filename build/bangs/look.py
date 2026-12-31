from fit import *
import collections
from multiprocessing import Pool
def job(a):
    kind,d,f,v=a;m=TRM(G+f'{d}/ITEM/{f}.TRM')
    if kind=='t':
        s='%s %d tex %s bbox %s %s joints %s\n'%(f,len(m.p),m.tex,m.p.min(0).round(),m.p.max(0).round(),collections.Counter(m.j[:,0].tolist()).most_common(8));c=m.comps()
        for r in np.unique(c):
            q=np.where(c==r)[0];P=m.p[q]
            if len(q)>=24:s+='   %d %d n%d %s %s joints %s tex %s w>.97 %.2f\n'%(q[0],q[-1],len(q),P.min(0).round(),P.max(0).round(),collections.Counter(m.j[q,0].tolist()).most_common(3),{m.tex[t] for t in m.t[q]},(m.w[q,0]>.97).mean())
        return s
    c,s=np.cos(v),np.sin(v);q=m.p.copy();m.p=np.stack([q[:,0]*c+q[:,2]*s,q[:,1],-q[:,0]*s+q[:,2]*c],1);P=m.p
    return raster(m,m.i,((0,1),(1,1),(2,-1)),P.min(0)[:2],P.max(0)[:2],380,int(d))
if __name__=='__main__':
    L=[('1','HEAD_IDLE'),('1','OUTFIT_HAIR'),('1','EVIL_LARA'),('3','LARA_CUT1_HEAD')]
    with Pool(8) as p:
        for s in p.map(job,[('t',d,f,0) for d,f in L[:2]]):print(s)
        R=p.map(job,[('r',d,f,v) for v in(0,.75) for d,f in L])
    W=Image.new('RGB',(1520,760))
    for i,r in enumerate(R):W.paste(r,(i%4*380,i//4*380))
    W.save('look.png')
