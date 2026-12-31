from trm import *
from multiprocessing import Pool
def locks(m,J):
    c=m.comps();R=[]
    for r in np.unique(c):
        q=np.where(c==r)[0];P=m.p[q];lo,hi=P.min(0),P.max(0)
        rigid=(m.j[q,0]==J).all() and (m.w[q,0]>.97).all()
        # hanging: thin card, tip well below the hairline, in front of the ear
        if rigid and 60<=len(q)<=400 and hi[1]>-292 and lo[1]<-322 and hi[1]-lo[1]>36 and hi[2]>36: R.append((int(q[0]),int(q[-1]),len(q),lo.round(),hi.round()))
    return R
def grid(m,J=None):
    # front surface depth z(x,y) of the face
    S=2;Z=np.full((60,80),-99.)
    T=m.i;P=m.p[T]
    for t in P[::1]:
        lo,hi=t.min(0),t.max(0)
        if hi[2]<0:continue
        for gx in range(int(np.ceil((lo[0]+60)/S)),int((hi[0]+60)/S)+1):
            for gy in range(int(np.ceil((lo[1]+350)/S)),int((hi[1]+350)/S)+1):
                x,y=gx*S-60,gy*S-350;a,b,c=t;d=(b[0]-a[0])*(c[1]-a[1])-(c[0]-a[0])*(b[1]-a[1])
                if abs(d)<1e-6:continue
                u=((x-a[0])*(c[1]-a[1])-(c[0]-a[0])*(y-a[1]))/d;v=((b[0]-a[0])*(y-a[1])-(x-a[0])*(b[1]-a[1]))/d
                if u>=0 and v>=0 and u+v<=1: Z[gx,gy]=max(Z[gx,gy],a[2]+u*(b[2]-a[2])+v*(c[2]-a[2]))
    return Z
def job(f):
    J=4 if 'HEAD' in f else 14
    try:return f,locks(TRM(G+f'4/ITEM/{f}.TRM'),J)
    except Exception as e:return f,str(e)[:40]
if __name__=='__main__':
    fs=sorted(f[:-4] for f in os.listdir(G+'4/ITEM') if f.endswith('.TRM') and ('OUTFIT' in f or 'HEAD' in f))
    with Pool(6) as p:
        for f,r in p.imap(job,fs):
            print(f,len(r) if isinstance(r,list) else r)
            if f in('OUTFIT_CLASSIC','OUTFIT_RUSSIA','LARA_YOUNG_HEAD') or (isinstance(r,list) and len(r) and 'OUTFIT' not in f):
                for x in r:print('   ',x[0],x[1],x[2],x[3],x[4])
    face=TRM(G+'4/ITEM/LARA_HEAD.TRM');face.i=face.i[face.t[face.i[:,0]]<2];Z=grid(face)
    m=TRM(G+'4/ITEM/OUTFIT_CLASSIC.TRM')
    ids=np.concatenate([np.arange(a,b+1) for a,b,*_ in locks(m,14)]);own=[(a,b) for a,b,*_ in locks(m,14)]
    P=m.p[ids];w=np.concatenate([((m.p[a:b+1,1]-m.p[a:b+1,1].min())/np.ptp(m.p[a:b+1,1]))**2 for a,b in own])
    def inside(d):
        q=P+w[:,None]*np.array(d);g=np.round((q[:,0]+60)/2).astype(int),np.round((q[:,1]+350)/2).astype(int);return (q[:,2]-Z[g])
    r=inside((0,0,0));print('rest clearance pct',np.percentile(r[r>-60],[0,1,5,25,50,75]).round(1))
    for d in((0,0,-3),(0,0,-6),(0,0,6),(4,0,0),(8,0,0),(12,0,0),(8,0,3),(12,0,5),(-6,0,0),(-10,0,0),(-10,0,3),(0,-6,0),(0,-6,4)):
        k=inside(d);print(d,'newly inside',int(((k<-.3)&(r>=-.3)).sum()),'of',len(P),'deepest',k[(r>=-.3)].min().round(1) if len(k) else '')
