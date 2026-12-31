from preview import *
def job(a):
    f,D=a;m=TRM(G+f'{f[0]}/ITEM/{f[2:]}.TRM');face=TRM(G+f'{f[0]}/ITEM/{f[2:]}.TRM');T=face.i[face.t[face.i[:,0]]<2];A=face.p[T];cen=A.mean(1);N=np.cross(A[:,1]-A[:,0],A[:,2]-A[:,0]);N/=np.linalg.norm(N,axis=1)[:,None]+1e-9
    k=(cen[:,1]<-250)&(cen[:,2]>-5)&(abs(cen[:,0])<36);cen,N=cen[k],N[k];N*=np.sign((N*(cen-[-1,-285,8])).sum(1))[:,None]
    def depth(P):
        d=P[:,None]-cen[None];n=(d**2).sum(2).argmin(1);return (d[np.arange(len(P)),n]*N[n]).sum(1)
    q=np.where((np.abs(D).max(0).sum(1)>.05)&(m.p[:,1]>-312))[0];r=depth(m.p[q]);c=0;w=[]
    # stretching: no moved triangle edge may tear
    E=np.concatenate([m.i[:,:2],m.i[:,1:]]);l0=np.linalg.norm(m.p[E[:,0]]-m.p[E[:,1]],axis=1);st=0
    for d in D:
        z=depth(m.p[q]+d[q]);b=(z<-.4)&(z<r-.2);c+=b.mean();w+=list((r-z)[b]);p=m.p+d;st=max(st,np.abs(np.linalg.norm(p[E[:,0]]-p[E[:,1]],axis=1)-l0).max())
    return f,len(q),round(100*c/len(D),2),np.percentile(w,[50,95]).round(1).tolist() if w else [],round(float(st),2)
if __name__=='__main__':
    D=disp()
    with Pool(3) as p:
        for x in p.imap(job,[(f,np.array([v for (n,l),v in D.items() if n==f and l.startswith('random')])) for f in('1/HEAD_IDLE',)]):print('%s moving %d, inside face %.2f%% depth p50/p95 %s, max edge change %.2f'%x)
