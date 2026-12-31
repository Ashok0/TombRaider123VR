import struct,numpy as np,os,sys
from PIL import Image,ImageDraw
G='C:/Program Files (x86)/Steam/steamapps/common/Tomb Raider I-III Remastered/'
class TRM:
    def __init__(s,p):
        b=open(p,'rb').read();n=struct.unpack_from('<I',b,4)[0]
        # shaders, then textures, animation table, counts, indices, vertices (24 bytes)
        for at in range(8+n*40,min(8+n*40+400,len(b)-16),2):
            t=struct.unpack_from('<I',b,at)[0]
            if not 0<t<64: continue
            q=at+4+t*2;q=(q+3)&~3
            A=np.frombuffer(b,'<u4',(len(b)-q)//4,q).astype(np.int64);d=len(b)-(q+4*np.arange(len(A)-1)+8+A[:-1]*2+A[1:]*24)
            for z in q+4*np.where((d>=0)&(d<4)&(A[:-1]>300)&(A[1:]>100))[0]:
                z=int(z);ni,nv=struct.unpack_from('<II',b,z)
                if ni and nv and z+8+ni*2+nv*24 in range(len(b)-3,len(b)+1):
                    s.tex=struct.unpack_from('<%dH'%t,b,at+4)
                    if min(s.tex)==0 or np.frombuffer(b,'u1',nv*24,len(b)-nv*24).reshape(-1,24)[:,15].max()>t: continue
                    s.ok=True;s.i=np.frombuffer(b,'<u2',ni,z+8).reshape(-1,3).astype(int)
                    o=len(b)-nv*24;s.p=np.frombuffer(b,'<f4',nv*6,o).reshape(-1,6)[:,:3].copy();r=np.frombuffer(b,'u1',nv*24,o).reshape(-1,24)
                    s.n=r[:,12:15].astype(float)/127.5-1;s.t=np.maximum(r[:,15].astype(int)-1,0);s.j=r[:,16:19].astype(int);s.u=r[:,19]/255.;s.w=r[:,20:23]/255.;s.v=r[:,23]/255.;s.head=b[:at];return
        raise ValueError('unparsed '+p+' '+b[:96].hex())
    def comps(s):
        nv=len(s.p);par=np.arange(nv)
        def f(a):
            while par[a]!=a: par[a]=par[par[a]];a=par[a]
            return a
        key={}
        for k in range(nv):
            q=tuple(np.round(s.p[k],3));a=key.setdefault(q,k);a,b=f(a),f(k);par[max(a,b)]=min(a,b)
        for a,b,c in s.i:
            for x,y in((a,b),(b,c)):
                x,y=f(x),f(y)
                if x!=y:par[max(x,y)]=min(x,y)
        return np.array([f(k) for k in range(nv)])
def raster(m,tris,axes,lo,hi,S,g,cols=None,cull=False):
    """axes=(right,up(down),depth) index/sign"""
    img=np.zeros((S,S,3));zb=np.full((S,S),1e9);tx={}
    P=np.stack([m.p[:,a]*sg for a,sg in axes],1);sc=S/(hi-lo).max()
    X=(P[:,0]-lo[0])*sc;Y=(P[:,1]-lo[1])*sc;Z=P[:,2]
    for a,b,c in tris:
        x=X[[a,b,c]];y=Y[[a,b,c]];d=(x[1]-x[0])*(y[2]-y[0])-(x[2]-x[0])*(y[1]-y[0])
        if abs(d)<1e-6:continue
        x0,x1=int(max(x.min(),0)),int(min(x.max()+1,S-1));y0,y1=int(max(y.min(),0)),int(min(y.max()+1,S-1))
        if x1<x0 or y1<y0:continue
        gx,gy=np.meshgrid(np.arange(x0,x1+1),np.arange(y0,y1+1))
        w1=((gx-x[0])*(y[2]-y[0])-(x[2]-x[0])*(gy-y[0]))/d;w2=((x[1]-x[0])*(gy-y[0])-(gx-x[0])*(y[1]-y[0]))/d;w0=1-w1-w2
        k=(w0>=-1e-3)&(w1>=-1e-3)&(w2>=-1e-3)
        z=w0*Z[a]+w1*Z[b]+w2*Z[c];k&=z<zb[y0:y1+1,x0:x1+1]
        if not k.any():continue
        if cols is not None: col=np.broadcast_to(cols[a],k.shape+(3,));al=np.ones(k.shape)
        else:
            t=m.t[a]
            if t not in tx:
                try: tx[t]=np.asarray(Image.open(G+f'{g}/TEX/{m.tex[t]}.DDS').convert('RGBA')).astype(float)
                except Exception as e: tx[t]=np.full((4,4,4),255.)
            T=tx[t];h,w=T.shape[:2];u=w0*m.u[a]+w1*m.u[b]+w2*m.u[c];v=w0*m.v[a]+w1*m.v[b]+w2*m.v[c]
            q=T[np.clip((v*h).astype(int),0,h-1),np.clip((u*w).astype(int),0,w-1)];col=q[...,:3];al=q[...,3]/255
        k&=al>.35
        img[y0:y1+1,x0:x1+1][k]=col[k];zb[y0:y1+1,x0:x1+1][k]=z[k]
    return Image.fromarray(np.clip(img,0,255).astype('u1'))
