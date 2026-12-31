from fit import *
def job(a):
    d,f=a
    try:m=TRM(G+f'{d}/ITEM/{f}.TRM')
    except Exception as e:return f'{d}/{f}',None,None,None
    J=14;c=m.comps();S=[]
    for r in np.unique(c):
        q=np.where(c==r)[0];P=m.p[q];lo,hi=P.min(0),P.max(0)
        if 60<=len(q)<=400 and -345<=lo[1]<=-303 and -292<=hi[1]<=-250 and lo[2]>=.5 and 33<=hi[2]<=56:S.append((int(q[0]),len(q),int(m.j[q[0],0])))
    b=struct.pack('<48sIII',f'{d}/{f}'.encode()[:47],J,len(m.p),m.i.size)+m.p.astype('<f4').tobytes()+m.j.astype('u1').tobytes()+np.round(m.w*255).astype('u1').tobytes()+m.i.astype('<u4').tobytes()
    q=m.j[:,0]==14;bb=(m.p[q].min(0).round().tolist(),m.p[q].max(0).round().tolist()) if q.any() else None
    return f'{d}/{f}',b,len(m.p),(S,bb)
if __name__=='__main__':
    fs=[(d,f[:-4]) for d in '123' for f in sorted(os.listdir(G+d+'/ITEM')) if f.endswith('.TRM') and any(k in f for k in('OUTFIT','HEAD','LARA'))]
    with Pool(8) as p,open('meshes.bin','wb') as o:
        for f,b,n,s in p.imap(job,fs):
            print(f,n,s)
            if b:o.write(b)
