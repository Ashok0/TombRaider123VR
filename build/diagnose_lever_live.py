import ctypes as C, struct, re, json, math
from pathlib import Path
root=Path.cwd()
k=C.WinDLL('kernel32',use_last_error=True)
k.OpenProcess.argtypes=[C.c_ulong,C.c_bool,C.c_ulong];k.OpenProcess.restype=C.c_void_p
k.ReadProcessMemory.argtypes=[C.c_void_p,C.c_void_p,C.c_void_p,C.c_size_t,C.c_void_p]
h=k.OpenProcess(0x10,False,109704)
if not h: raise OSError(C.get_last_error())
def read(a,n):
 b=C.create_string_buffer(n)
 if not k.ReadProcessMemory(h,a,b,n,None): raise OSError(C.get_last_error(),hex(a))
 return b.raw
def v(a,f):return struct.unpack(f,read(a,struct.calcsize(f)))[0]
def u(a,f):return struct.unpack(f,read(a,struct.calcsize(f)))
fields=re.findall(r'uint32_t\s+(\w+)\s*;', (root/'src/GameDll.h').read_text().split('struct GameDllLayout {')[1].split('};')[0])[1:]
for game,base in [(1,140714807001088),(2,140714762043392),(3,140714756079616)]:
 stamp=v(base+v(base+0x3c,'<I')+8,'<I')
 for m in re.finditer(r'\{\s*L"(tomb[123]\.dll)",\s*"[^"]*",\s*(0x[0-9A-Fa-f]+),(.*?)\}',(root/'src/GameDll.cpp').read_text(),re.S):
  if m[1]==f'tomb{game}.dll' and int(m[2],16)==stamp:
   values=[int(x,0) for x in re.findall(r'0x[0-9A-Fa-f]+|\b\d+\b',re.sub(r'/\*.*?\*/','',m[3],flags=re.S))]; layout=dict(zip(fields,values));break
 item=v(base+layout['laraItem'],'<Q')
 print('GAME',game,'lara',hex(item),'stamp',hex(stamp))
 if not item:continue
 pos=u(item+88,'<iiihhh')
 print('LARA',json.dumps(dict(pos=pos,state=v(item+18,'<h'),anim=v(item+24,'<h'),flags=v(item+484,'<H'),water=v(base+layout['lara']+12,'<h'),gun=v(base+layout['lara']+2,'<h'))))
 row=next([int(x,16) for x in re.findall(r'0x[0-9a-fA-F]+',line)] for line in (root/'src/SwitchAddresses.inl').read_text().splitlines() if f'{stamp:08X}' in line)
 items=v(base+row[6],'<Q');count=v(base+row[7],'<i')
 print('items',count)
 for i in range(count):
  at=items+i*0xe50;tp=u(at+88,'<iiihhh');dist=math.dist(pos[:3],tp[:3])
  if dist>2200:continue
  obj=v(at+16,'<h');definition=base+layout['objects']+obj*2304
  if obj==55:
   anims=v(base+layout['anims'],'<Q'); anim=anims+v(at+24,'<h')*40; frames=v(anim,'<Q');print('LEVER BOUNDS',u(frames,'<6h'),'REACH',u(base+row[4],'<12h'))
  nameptr=v(definition+88,'<Q');name=read(nameptr,100).split(b'\0')[0].decode(errors='replace') if nameptr else ''
  print(json.dumps(dict(i=i,obj=obj,name=name,dist=round(dist),pos=tp,state=v(at+18,'<h'),anim=v(at+24,'<h'),frame=v(at+26,'<h'),flags=v(at+484,'<H'),status=v(at+44,'<H'),extraBones=v(definition+116,'<i'),joints=v(definition,'<h'),collision=hex(v(definition+64,'<Q')-base),control=hex(v(definition+24,'<Q')-base))))

