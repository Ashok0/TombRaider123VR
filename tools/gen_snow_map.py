"""Generate src/SnowMap.inl: where TR1 and TR2 floors are snow.

TR3 and later mark each floor sector with a surface type; TR1 and TR2 level
files do not. Their snow is known only by its floor textures, listed below
(picked by eye from every bright floor texture of every level). Each snowy
floor tile becomes an 8x8 mask, so half-snow tiles work too.

    python tools\\gen_snow_map.py [game-install-dir] [--sheet unlisted.png]
"""
import struct,sys,collections
from pathlib import Path
import numpy as np
ROOT=Path(__file__).resolve().parents[1]
args=[a for a in sys.argv[1:]]
sheet=args.pop(args.index('--sheet')+1) if '--sheet' in args else None
if sheet: args.remove('--sheet')
R=Path(args[0] if args else r'C:/Program Files (x86)/Steam/steamapps/common/Tomb Raider I-III Remastered')
SNOW=[
 (1,'1/DATA/LEVEL1.PHD',[0,10,15,17,18,19,20,25,63,111,113]),
 (2,'2/DATA/SKIDOO.TR2',[1287,1292,1293,1309,1320,1329,1330,1343,1350,1373,1460,1339,1340,1341,1342,1393,1411]),
 (2,'2/DATA/CATACOMB.TR2',[1246,1249,1250,1251,1255,1291,1300,1383,1292,1294,1321,1344,1411,1418]),
 (2,'2/DATA/ICECAVE.TR2',[1341,1344,1347,1355,1461,1495,1356,1357,1377,1406,1408,1409,1426,1502]),
 (2,'2/DATA/GM/LEVEL1.TR2',[1448,1449,1450,1452,1453,1462,1464,1539,1607,1454,1455,1467,1475,1500,1578,1581,1583,1585,1597,1615]),
 (2,'2/DATA/GM/LEVEL2.TR2',[1619,1626,1627,1633,1635,1645,1647,1655,1659,1638,1643,1646,1650,1651,1652,1821]),
 (2,'2/DATA/GM/LEVEL3.TR2',[1668,1670,1674,1675,1719]),
]
class L:
  def __init__(s,g,p):
    s.g=g;s.d=d=Path(p).read_bytes();s.c=0
    def u(f):
      v=struct.unpack_from('<'+f,d,s.c);s.c+=struct.calcsize('<'+f);return v if len(v)>1 else v[0]
    s.u=u;s.ver=u('I')
    if g>1: s.pal=d[s.c:s.c+768];s.c+=768+1024
    s.nt=u('I');s.tiles8=s.c;s.c+=s.nt*65536
    if g>1: s.tiles16=s.c;s.c+=s.nt*131072
    u('I');s.rooms=[]
    for _ in range(u('H')):
      r={};r['x'],r['z'],r['yb'],r['yt']=u('4i');n=u('I');e=s.c+n*2
      vs=8 if g==1 else 12;nv=u('H');r['v']=[struct.unpack_from('<3h',d,s.c+i*vs) for i in range(nv)];s.c+=nv*vs
      nq=u('H');r['q']=[struct.unpack_from('<5H',d,s.c+i*10) for i in range(nq)];s.c+=nq*10
      nr=u('H');r['t']=[struct.unpack_from('<4H',d,s.c+i*8) for i in range(nr)];s.c=e
      n=u('H');s.c+=n*32;r['nz'],r['nx']=u('2H');n=r['nz']*r['nx'];r['s']=[struct.unpack_from('<HHBbBb',d,s.c+i*8) for i in range(n)];s.c+=n*8
      s.c+=[0,2,6,4][g];n=u('H');s.c+=n*(18 if g==1 else 24);n=u('H');s.c+=n*(18 if g==1 else 20)
      r['alt'],r['flags']=u('2h')
      if g==3:s.c+=3
      s.rooms.append(r)
    def sk(z,f='I'): n=u(f);s.c+=n*z;return n
    sk(2);sk(2);sk(4);sk(32);sk(6);sk(8);sk(2);sk(4);sk(2);sk(18);sk(32)
    if g<3: n=u('I');s.ot=s.c;s.not_=n;s.c+=n*20
    sk(16);sk(8);sk(16);sk(16)
    n=u('I');s.c+=n*(20 if g==1 else 8);sk(2);s.c+=n*(12 if g==1 else 20);sk(2)
    if g==3: n=u('I');s.ot=s.c;s.not_=n;s.c+=n*20
    sk(22 if g==1 else 24);s.c+=8192
    if g==1:s.pal=d[s.c:s.c+768]
  def tex(s,i):
    import numpy as np
    f=struct.unpack_from('<HH8H',s.d,s.ot+i*20);p=f[1]&0x7fff
    xy=[(f[2+2*k]>>8,f[3+2*k]>>8) for k in range(4)];
    if (f[1]&0x8000): xy=xy[:3]
    xs=[a for a,b in xy];ys=[b for a,b in xy]
    if s.g==1: a=np.frombuffer(s.d,np.uint8,65536,s.tiles8+p*65536).reshape(256,256);rgb=(np.frombuffer(s.pal,np.uint8).reshape(256,3)[a]*4)
    else:
      a=np.frombuffer(s.d,np.uint16,65536,s.tiles16+p*131072).reshape(256,256);rgb=np.stack([(a>>10&31)*8,(a>>5&31)*8,(a&31)*8],-1).astype(np.uint8)
    return rgb[min(ys):max(ys)+1,min(xs):max(xs)+1]
  def floors(s):
    for ri,r in enumerate(s.rooms):
      for fs in(r['q'],r['t']):
        for f in fs:
          v=[r['v'][k] for k in f[:-1]];a,b,c=v[:3]
          e1=[b[i]-a[i] for i in range(3)];e2=[c[i]-a[i] for i in range(3)]
          ny=e1[2]*e2[0]-e1[0]*e2[2];n=(e1[1]*e2[2]-e1[2]*e2[1],ny,e1[0]*e2[1]-e1[1]*e2[0]);l=sum(x*x for x in n)**.5
          if l and abs(ny)/l>.55: yield ri,r,f[-1]&0x7fff,v,ny/l

  def uv(s,i):
    f=struct.unpack_from('<HH8H',s.d,s.ot+i*20);return [(f[2+2*k]>>8,f[3+2*k]>>8) for k in range(4)]
  def page(s,i):
    p=struct.unpack_from('<H',s.d,s.ot+i*20+2)[0]&0x7fff
    if s.g==1:
      a=np.frombuffer(s.d,np.uint8,65536,s.tiles8+p*65536).reshape(256,256);return np.frombuffer(s.pal,np.uint8).reshape(256,3)[a].astype(float)*4
    a=np.frombuffer(s.d,np.uint16,65536,s.tiles16+p*131072).reshape(256,256);return np.stack([(a>>10&31)*8,(a>>5&31)*8,(a&31)*8],-1).astype(float)
def white(rgb): return (rgb.mean(-1)>140)&(rgb[...,0]-rgb[...,2]<36)
def signature(rooms):
  # Unchanged by flipmaps, which swap whole room records.
  t=0
  for r in rooms:
    h=2166136261
    for v in(r['x'],r['z'],r['nz'],r['nx']): h=((h^(v&0xffffffff))*16777619)&0xffffffff
    t=(t+h)&0xffffffff
  return t
masks={};levels=[];extra=[]
for g,name,listed in SNOW:
  l=L(g,R/name);tiles=collections.defaultdict(int);pages={};seen=collections.Counter()
  for ri,r,t,v,_ in l.floors():
    seen[t]+=1
    if t not in listed: continue
    if t not in pages: pages[t]=(l.page(t),l.uv(t))
    pg,uv=pages[t]
    X=[r['x']+p[0] for p in v];Y=[p[1] for p in v];Z=[r['z']+p[2] for p in v]
    sx,sz=int(min(X))//1024,int(min(Z))//1024;y=round(sum(Y)/len(Y)/256)
    m=0
    for tri in ([(0,1,2),(0,2,3)] if len(v)==4 else [(0,1,2)]):
      (ax,az),(bx,bz),(cx,cz)=[(X[k],Z[k]) for k in tri];den=(bz-cz)*(ax-cx)+(cx-bx)*(az-cz)
      if not den: continue
      for c in range(64):
        votes=0
        for ox,oz in((32,32),(96,32),(32,96),(96,96),(64,64)):
          px=sx*1024+(c&7)*128+ox;pz=sz*1024+(c>>3)*128+oz
          a=((bz-cz)*(px-cx)+(cx-bx)*(pz-cz))/den;b=((cz-az)*(px-cx)+(ax-cx)*(pz-cz))/den;q=1-a-b
          if min(a,b,q)<-1e-6: continue
          tu=sum(w*uv[k][0] for w,k in zip((a,b,q),tri));tv=sum(w*uv[k][1] for w,k in zip((a,b,q),tri))
          i,j=int(round(tv)),int(round(tu));votes+=white(pg[max(i-2,0):i+3,max(j-2,0):j+3]).mean()>.5
        if votes>=(3 if len(v)==4 else 2): m|=1<<c
    if m: tiles[(sx,sz,y)]|=m
  for t,k in seen.items():
    if t not in listed and k>=2:
      a=l.tex(t).astype(float)
      if a.size and white(a).mean()>.15: extra.append((name,t,k,l.tex(t)))
  rows=[(x,z,y,masks.setdefault(m,len(masks))) for (x,z,y),m in sorted(tiles.items())]
  assert all(0<=x<256 and 0<=z<256 and -128<=y<128 for x,z,y,_ in rows)
  levels.append((name,signature(l.rooms),len(l.rooms),rows));print(name,'rooms',len(l.rooms),'snow tiles',len(rows),hex(levels[-1][1]))
assert len({s for _,s,_,_ in levels})==len(levels)
out='// Generated by tools/gen_snow_map.py. Do not edit.\n// 8x8 masks over a 1024-unit floor tile: bit (z/128)*8+(x/128).\nconstexpr uint64_t kSnowMasks[]={\n'
ms=list(masks);out+=''.join(','.join(f'0x{m:016x}' for m in ms[i:i+6])+',\n' for i in range(0,len(ms),6))+'};\n'
out+='// x and z tile, height/256, mask; sorted by x then z.\nstruct SnowTile { uint8_t x,z;int8_t y;uint16_t mask; };\nconstexpr SnowTile kSnowTiles[]={\n'
flat=[r for l in levels for r in l[3]]
out+=''.join(''.join(f'{{{a},{b},{c},{d}}},' for a,b,c,d in flat[i:i+10])+'\n' for i in range(0,len(flat),10))+'};\n'
out+='struct SnowLevel { uint32_t signature;int rooms,first,count; };\nconstexpr SnowLevel kSnowLevels[]={\n';at=0
for n,s,k,r in levels: out+=f'    {{0x{s:08x}u,{k},{at},{len(r)}}}, // {n}\n';at+=len(r)
out+='};\n';(ROOT/'src/SnowMap.inl').write_text(out,newline='\n');print(len(masks),'masks',len(flat),'tiles',len(out),'bytes')
if sheet:
  from PIL import Image,ImageDraw
  W=12;im=Image.new('RGB',(W*130,(len(extra)+W-1)//W*146+1));d=ImageDraw.Draw(im)
  for i,(n,t,k,a) in enumerate(extra): x,y=i%W*130,i//W*146;im.paste(Image.fromarray(a).resize((126,118),0),(x,y));d.text((x,y+119),n[7:],fill='white');d.text((x,y+131),f'{t} x{k}',fill='yellow')
  im.save(sheet);print('unlisted partly white:',len(extra))
