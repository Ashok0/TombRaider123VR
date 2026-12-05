"""Check the SoundEffect bindings in src/HeadAudio.cpp against the DLLs.

Each row must be the ONLY function in its DLL that subtracts camera.mike_pos
(camera+0x70/+0x74/+0x78) and camera.actual_angle (camera+0x4A), with the
camera RVA taken from that build's GameDll.cpp row, and start with the hooked
prologue. PDB rows are also checked against the symbol name.

    python tools\\verify_head_audio.py [game-install-dir]
"""
from pathlib import Path
import re, subprocess, sys
import pefile
from capstone import Cs, CS_ARCH_X86, CS_MODE_64
from capstone.x86 import X86_OP_MEM, X86_REG_RIP

root = Path(__file__).resolve().parents[1]
game = Path(sys.argv[1]) if len(sys.argv) > 1 else Path(
    r'C:/Program Files (x86)/Steam/steamapps/common/Tomb Raider I-III Remastered')
src = (root / 'src/HeadAudio.cpp').read_text()
rows = [(int(a, 16), int(b, 16)) for a, b in re.findall(r'\{(0x6[0-9A-F]+),(0x[0-9A-F]+)\}', src)]
assert len(rows) == 9, rows
dll_src = (root / 'src/GameDll.cpp').read_text()
cams = {int(m.group(1), 16): int(m.group(2), 16) for m in re.finditer(
    r'\{ L"tomb\d\.dll", "[^"]+",\s*(0x[0-9A-F]+),\s*/\*\s*lara\s*\*/\s*0x[0-9A-F]+,\s*/\*\s*camera\s*\*/\s*(0x[0-9A-F]+)', dll_src)}
images = {}
for g in '123':
    for p in (root / 'PDB' / f'tomb{g}.dll', game / g / f'tomb{g}.dll', game / 'gold' / f'tomb{g}.dll'):
        if p.exists():
            pe = pefile.PE(str(p)); images[pe.FILE_HEADER.TimeDateStamp] = (p, pe)
md = Cs(CS_ARCH_X86, CS_MODE_64); md.detail = True
checked = 0
for stamp, rva in rows:
    if stamp not in images:
        print(f'SKIP: 0x{stamp:08X} not available'); continue
    path, pe = images[stamp]; img = pe.get_memory_mapped_image(); cam = cams[stamp]
    found = []
    for e in pe.DIRECTORY_ENTRY_EXCEPTION:
        b, en = e.struct.BeginAddress, e.struct.EndAddress
        refs = set()
        for i in md.disasm(img[b:en], b):
            if i.mnemonic != 'sub': continue
            for op in i.operands:
                if op.type == X86_OP_MEM and op.mem.base == X86_REG_RIP:
                    refs.add(i.address + i.size + op.mem.disp - cam)
        if {0x4A, 0x70, 0x74, 0x78} <= refs: found.append(b)
    assert found == [rva], (path, [hex(f) for f in found], hex(rva))
    assert img[rva:rva+5].hex() == '48895c2410', (path, 'prologue')
    if path.parent.name == 'PDB':
        out = subprocess.run([sys.executable, str(root/'tools/pdbdump.py'), str(path), 'SoundEffect'],
                             capture_output=True, text=True).stdout
        assert any(l.startswith(f'0x{rva:08X}') and l.split()[-1] == 'SoundEffect' for l in out.splitlines()), (path, out)
    checked += 1
    print(f'PASS: {path} (0x{stamp:08X}): SoundEffect 0x{rva:X} is the only mike_pos/actual_angle user')
assert checked, 'no DLLs checked'
