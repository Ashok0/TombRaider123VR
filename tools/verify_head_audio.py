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
rows = [(int(a, 16), int(b, 16)) for a, b in re.findall(r'\{(0x6[0-9A-F]+),(0x[0-9A-F]+)[,}]', src)]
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

# S_SoundPlay / StopSoundEffect / LaSlot columns.
full = [tuple(int(v, 16) for v in m) for m in re.findall(
    r'\{(0x6[0-9A-F]+),(0x[0-9A-F]+),(0x[0-9A-F]+),(0x[0-9A-F]+),(0x[0-9A-F]+)\}', src)]
assert len(full) == 9, full
for stamp, se, play, stop, laslot in full:
    if stamp not in images: continue
    path, pe = images[stamp]; img = pe.get_memory_mapped_image()
    calls = {}
    for i in md.disasm(img[se:se + 0xA19], se):
        if i.mnemonic == 'call' and i.operands and i.operands[0].type == 2:
            calls[i.operands[0].imm] = calls.get(i.operands[0].imm, 0) + 1
    assert calls.get(play) == 2, (path, 'S_SoundPlay', hex(play))
    assert img[play:play+5].hex() == '48895c2408', (path, 'S_SoundPlay prologue')
    assert img[stop:stop+6].hex() == '40564883ec20', (path, 'StopSoundEffect prologue')
    txt = ' '.join(f'{i.mnemonic} {i.op_str}' for i in md.disasm(img[stop:stop + 0x90], stop))
    assert '0x268' in txt and 'cmp edi, 0x20' in txt, (path, 'StopSoundEffect body')
    assert laslot.to_bytes(4, 'little') in img[se:se + 0xA19], (path, 'LaSlot not used by SoundEffect')
    if path.parent.name == 'PDB':
        out = subprocess.run([sys.executable, str(root/'tools/pdbdump.py'), str(path), 'S'],
                             capture_output=True, text=True).stdout
        names = {int(l.split()[0], 16): l.split()[-1] for l in out.splitlines() if l.startswith('0x')}
        assert names.get(play) == 'S_SoundPlay' and names.get(stop) == 'StopSoundEffect' and names.get(laslot) == 'LaSlot', (path, names.get(play), names.get(stop), names.get(laslot))
    print(f'PASS: {path} (0x{stamp:08X}): S_SoundPlay 0x{play:X}, StopSoundEffect 0x{stop:X}, LaSlot 0x{laslot:X}')
