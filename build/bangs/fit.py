from clear import *
def full(m,J,print_=True,sel=None):
    c=m.comps()
    for r in np.unique(c):
        q=np.where(c==r)[0];P=m.p[q];lo,hi=P.min(0),P.max(0)
        if hi[1]<-215 and hi[2]>20 and len(q)>=20: print('   ',q[0],q[-1],len(q),'contig',q[-1]-q[0]+1==len(q),'rigid',(m.j[q,0]==J).mean().round(2),(m.w[q,0]>.97).mean().round(2),lo.round(1),hi.round(1),'tex',{m.tex[t] for t in m.t[q]})
def pick(m,J):
    c=m.comps();R=[]
    for r in np.unique(c):
        q=np.where(c==r)[0];P=m.p[q];lo,hi=P.min(0),P.max(0)
        if (m.j[q,0]==J).all() and (m.w[q,0]>.97).all() and q[-1]-q[0]+1==len(q) and 60<=len(q)<=400 and hi[1]>-292 and hi[1]<-255 and lo[1]<-322 and hi[2]>36 and lo[2]>.5:R.append((int(q[0]),int(q[-1])))
    return R
if __name__=='__main__':
    print('RUSSIA');full(TRM(G+'4/ITEM/OUTFIT_RUSSIA.TRM'),14)
    print('XRAY');full(TRM(G+'4/ITEM/OUTFIT_XRAY.TRM'),14)
    face=TRM(G+'4/ITEM/LARA_HEAD.TRM');T=face.i[face.t[face.i[:,0]]<2]
    A=face.p[T];cen=A.mean(1);N=np.cross(A[:,1]-A[:,0],A[:,2]-A[:,0]);N/=np.linalg.norm(N,axis=1)[:,None]+1e-9
    # keep temple/forehead/cheek region; orient outward from the head axis
    k=(cen[:,1]<-250)&(cen[:,2]>-5)&(abs(cen[:,0])<36);cen,N=cen[k],N[k];s=np.sign((N*(cen-[-1,-285,8])).sum(1));N*=s[:,None]
    def depth(P):
        d=P[:,None]-cen[None];n=(d**2).sum(2).argmin(1);return (d[np.arange(len(P)),n]*N[n]).sum(1)
    for f,J in(('OUTFIT_CLASSIC',14),('LARA_YOUNG_HEAD',4)):
        m=TRM(G+f'4/ITEM/{f}.TRM')
        for a,b in pick(m,J):
            P=m.p[a:b+1];tip=P[P[:,1]>P[:,1].max()-6].mean(0);w=np.clip((P[:,1]+318)/(P[:,1].max()+318),0,1)**2
            n=np.array([(tip[0]+1)/36**2,0,(tip[2]-8)/42**2]);n/=np.linalg.norm(n);t=np.array([n[2],0,-n[0]])
            r=depth(P);use=P[:,1]>-312;out=[]
            for dn,dt,dy in((0,5,0),(0,-5,0),(0,8,0),(0,-8,0),(-1.5,0,0),(-3,0,0),(6,0,0),(1,8,0),(1,-8,0),(2,8,0),(2,-8,0),(3,0,-6)):
                q=depth(P+w[:,None]*(n*dn+t*dt+np.array([0,dy,0])));bad=use&(q<-.4)&(q<r-.2);out.append((int(bad.sum()),round(float((r-q)[bad].max()),1) if bad.any() else 0))
            print(f,a,b,'tip',tip.round(1),'n',n.round(2),'rest min',r[use].min().round(1),out)
