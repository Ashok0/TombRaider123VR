"""Check the shoe-print bindings in src/BulletDecals.cpp against the DLLs: the
AddFootprint prologue, that it reads the FootPrint array named there, and that a
new entry gets 0x200 in the field the mod clears."""
from pathlib import Path
import re,struct,pefile
from capstone import Cs,CS_ARCH_X86,CS_MODE_64
root=Path(__file__).resolve().parents[1]
src=(root/'src/BulletDecals.cpp').read_text();part=src[src.index('PrintBuild printBuilds'):];part=part[:part.index('constexpr size_t kPrintSteal')+80]
rows=[tuple(int(x,16) for x in re.findall(r'0x[0-9A-F]+',l)) for l in part.splitlines() if l.strip().startswith('{0x6')]
active=int(re.search(r'kPrintActive=(\d+)',part).group(1));prologue=bytes(int(x,16) for x in re.findall(r'0x([0-9A-F]{2})\b',part[part.index('kPrintPrologue'):]))
md=Cs(CS_ARCH_X86,CS_MODE_64);md.detail=True;images={}
for p in [*root.glob('PDB/tomb?.dll'),*root.glob('retail/tomb?.dll'),*root.glob('build/current-*-verify/tomb?.dll'),
          *Path(r'C:/Program Files (x86)/Steam/steamapps/common').glob('Tomb Raider I*Remastered/?/tomb?.dll')]:
    images.setdefault(pefile.PE(str(p),fast_load=True).FILE_HEADER.TimeDateStamp,p)
for stamp,fn,prints in rows:
    p=images[stamp];d=pefile.PE(str(p)).get_memory_mapped_image()
    assert d[fn:fn+len(prologue)]==prologue,(p,'prologue')
    code=list(md.disasm(d[fn:fn+1000],fn))
    assert any(i.mnemonic=='lea' and 'rip' in i.op_str and i.address+i.size+i.operands[1].mem.disp==prints for i in code),(p,'array')
    assert any(i.mnemonic=='mov' and re.fullmatch(rf'word ptr \[r\w+ \+ {active:#x}\], 0x200',i.op_str) for i in code),(p,'active')
    assert code[[i.address-fn for i in code].index(int(re.search(r'kPrintSteal=(\d+)',part).group(1)))],(p,'stolen bytes')
    print('PASS:',p.parent.name,p.name,hex(stamp))
assert len(rows)==3
