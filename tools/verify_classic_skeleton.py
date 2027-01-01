"""Check src/ClassicSkeleton.inl's addresses against the game DLLs, and the
Classic barrel lines in src/HeavyWeaponMesh.h against the level files.

Usage: python tools/verify_classic_skeleton.py [game-directory]
Read only. Needs pefile and capstone.
"""
from pathlib import Path
import re, struct, sys, pefile
from capstone import Cs, CS_ARCH_X86, CS_MODE_64
root=Path(__file__).resolve().parents[1]
src=(root/'src/ClassicSkeleton.inl').read_text()
num=lambda t:[int(x,16) for x in re.findall(r'0x([0-9A-Fa-f]+)',t)]
rows={r[0]:r[1:] for r in map(num,re.findall(r'\n    (\{0x.*?\}), // TR',src))}
body={int(t,16):(int(f,16),int(r,16)) for t,f,r in re.findall(r'\{0x([0-9A-Fa-f]+),0x([0-9A-Fa-f]+),\{0x([0-9A-Fa-f]+)\}',(root/'src/ClassicBodyAddresses.inl').read_text())}
assert len(rows)==9 and rows.keys()<=body.keys()
md=Cs(CS_ARCH_X86,CS_MODE_64);seen=set()
def target(i):
    d=re.search(r'\[rip ([+-]) 0x([0-9a-f]+)\]',i.op_str)
    return i.address+i.size+(1 if d[1]=='+' else -1)*int(d[2],16) if d else None
for d in ('PDB','build/current-retail-verify','build/current-egs-verify','build/current-gold-verify'):
    for g in (1,2,3):
        path=root/d/f'tomb{g}.dll';pe=pefile.PE(str(path));m=pe.get_memory_mapped_image();stamp=pe.FILE_HEADER.TimeDateStamp
        interp,norm,view,app,meshes,mesh,first,back=rows[stamp];seen.add(stamp);start=body[stamp][1];name=f'{d}/tomb{g}'
        rel=lambda at:at+struct.unpack_from('<i',m,at-4)[0]
        assert m[start-5]==0xE8 and rel(start)==body[stamp][0],name      # item matrix, where the solver runs
        code=[];at=start
        while at<start+0x400:
            part=list(md.disasm(bytes(m[at:start+0x400]),at));code+=part;at=(part[-1].address+part[-1].size if part else at)+1
        calls=[(i.address+5,int(i.op_str,16)) for i in code if i.mnemonic=='call' and i.op_str.startswith('0x')]
        order=[t for _,t in calls]
        k=order.index(interp);assert order[k:k+3]==[interp,norm,mesh] and calls[k+2][0]==first,name
        sites=[a for a,t in calls if t==mesh and a<start+0x280]
        assert m[first-5]==0xE8 and rel(first)==mesh,name
        assert (back==0)==(g==1) and (not back or (m[back-5]==0xE8 and rel(back)==mesh and sites[:2]==[first,back])),name
        reads={target(i) for i in code}
        assert {view,app}<=reads and view+4 in reads and view+8 in reads,name
        if g>1: assert meshes in reads,name
        else:
            b=bytes(m);hit=re.findall(rb'\x48\x8b\x15(....)\x48\x8d\x04\xc0\x48\xc1\xe0\x08\x48\x8d\x0d',b,re.S)
            at=b.index(b'\x48\x8b\x15'+hit[0]);assert at+7+struct.unpack('<i',hit[0])[0]==meshes,name
        fn=' '.join(i.op_str for i in md.disasm(bytes(m[mesh:mesh+0x400]),mesh))
        assert re.search(r'word ptr \[r\w+ \+ 0xa\]',fn),name             # vertex count
        print('PASS',name)
assert seen==set(rows)

def level(path,game):
    d=path.read_bytes();p=4+768+1024;u=lambda f,o:struct.unpack_from('<'+f,d,o)
    p+=4+u('I',p)[0]*(65536+131072)+4;rooms,=u('H',p);p+=2
    for _ in range(rooms):
        p+=16;p+=4+u('I',p)[0]*2;p+=2+u('H',p)[0]*32;z,x=u('HH',p);p+=4+z*x*8+(6 if game==2 else 4)
        p+=2+u('H',p)[0]*24;p+=2+u('H',p)[0]*20;p+=4+(3 if game==3 else 0)
    p+=4+u('I',p)[0]*2;n,=u('I',p);data=p+4;p=data+n*2;n,=u('I',p);ptr=u(f'{n}I',p+4);p+=4+n*4
    for size in (32,6,8,2,4,2): p+=4+u('I',p)[0]*size
    n,=u('I',p);models={o:(c,s) for o,c,s in (u('IHH',p+4+i*18) for i in range(n))}
    def vertices(o,j):
        a=data+ptr[models[o][1]+j];return [u('3h',a+12+i*6) for i in range(u('h',a+10)[0])]
    return models,vertices
header=(root/'src/HeavyWeaponMesh.h').read_text();table=header[header.index('classicModels[]={'):header.index('classicMp5Scope')]
value=lambda t:[float(x.strip().rstrip('f')) for x in t.split(',')]
guns=[(int(g)+1,int(w),13-3*int(h),n,value(f),value(a)) for g,w,h,n,f,a in re.findall(r'\{(\d),(\d),(\d),"(.*?)",\s*\{(.*?)\},\{(.*?)\}\}',table)]
assert len(guns)==10
rows3=re.search(r'int ClassicGunObject.*?=\{\{(.*?)\}\};',src,re.S)[1].split('},{')
objects={g:[int(x) for x in t.split(',')] for g,t in zip((1,2,3),rows3)}
# y ranges of the muzzle face and of the barrel's back end, and the back end's other limit
ends={'autos':((144,148),(3.5,7.5),lambda v:v[2]>20),'M16':((320,323),(256,260),lambda v:-9<v[0]<4 and v[2]>75),'grenade':((152,164),(38,45),None),
      'harpoon':((245,254),(-13,-2.5),None),'deagle':((146,151),(3.5,12.5),lambda v:v[2]>13 and v[0] in(6,-12)),'rocket':((92,100),(-63,-54),None)}
centre=lambda p:[(min(v[i] for v in p)+max(v[i] for v in p))/2 for i in range(3)]
game=Path(sys.argv[1] if len(sys.argv)>1 else r'C:/Program Files (x86)/Steam/steamapps/common/Tomb Raider I-III Remastered');count=0
for g in (2,3):
    for path in sorted({p for p in (game/str(g)/'DATA').rglob('*') if p.suffix.upper()=='.TR2' and p.stem.upper()!='TITLE'}):
        models,vertices=level(path,g)
        for gg,w,j,n,front,axis in guns:
            o=objects[g][w]
            if gg!=g or o not in models or models[o][0]!=15: continue
            v=vertices(o,j);where=(path.name,n,j);count+=1
            if n=='MP5':                                                    # parallel to its sight
                face=[q for q in v if 225<=q[1]<=231];tube=[centre([q for q in v if q[1] in ys and q[2] in zs]) for ys,zs in (((14,17),(86,101)),((109,112),(103,118)))]
                want=[b-a for a,b in zip(*tube)];scope=[value(x) for x in re.search(r'classicMp5Scope\{\{(.*?)\},\{(.*?)\}',header).groups()]
                assert scope==tube,(where,tube)
            else:
                face,back=([q for q in v if lo<=q[1]<=hi] for lo,hi in ends[n][:2])
                if ends[n][2]: back=[q for q in back if ends[n][2](q)]
                want=[a-b for a,b in zip(centre(face),centre(back))]
            size=lambda a:sum(x*x for x in a)**.5
            assert centre(face)==front,(where,centre(face));dot=sum(a*b for a,b in zip(want,axis))/size(want)/size(axis)
            assert dot>.9998,(where,want,axis,dot)
print(f'PASS {count} Classic gun meshes match the barrel lines')
