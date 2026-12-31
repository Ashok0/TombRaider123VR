from fit import *
def disp():
    b=open('poses.bin.disp','rb').read();o=0;R={}
    while o<len(b):
        n=struct.unpack_from('<I',b,o+72)[0];R[b[o:o+48].split(b'\0')[0].decode(),b[o+48:o+72].split(b'\0')[0].decode()]=np.frombuffer(b,'<f4',n*3,o+76).reshape(-1,3);o+=76+n*12
    return R
def part(a):
    outfit,mv,view=a;m=TRM(G+f'{outfit[0]}/ITEM/{outfit[2:]}.TRM');T=m.i
    if mv is not None:m.p=m.p+mv
    c,s=np.cos(view),np.sin(view);q=m.p.copy();m.p=np.stack([q[:,0]*c+q[:,2]*s,q[:,1],-q[:,0]*s+q[:,2]*c],1)
    return raster(m,T,((0,1),(1,1),(2,-1)),np.array([-52,-345.]),np.array([62,-231.]),420,1)
if __name__=='__main__':
    D=disp();names=['run start','stop','jump','look down'];rows=[('1/HEAD_IDLE',v) for v in(.1,.75,1.3)]
    J=[(f,None if n is None else D[f,n],v) for f,v in rows for n in [None]+names]
    with Pool(6) as p:R=p.map(part,J)
    W=Image.new('RGB',(2100,420*3+20));d=ImageDraw.Draw(W)
    for i,r in enumerate(R):W.paste(r,(i%5*420,20+i//5*420))
    for i,n in enumerate(['rest']+names):d.text((i*420+8,4),n)
    W.resize((W.width*4//5,W.height*4//5)).save('preview.png')
