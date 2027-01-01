"""Check the bullet-hole bindings in src/BulletDecals.cpp against the DLLs.

For every row: the ricochet function and GetCeiling have the expected
prologues, and the wall-hit return address follows a direct call to the
ricochet function inside GetTargetOnLOS (taken from that build's
GameDll.cpp row), on the branch where LOS failed and no object was hit:
the preceding conditional jump tests the LOS result register. PDB rows are
also checked against the symbol names.

    python tools\\verify_bullet_decals.py [game-install-dir]
"""
from pathlib import Path
import re, struct, subprocess, sys
import pefile
from capstone import Cs, CS_ARCH_X86, CS_MODE_64

root = Path(__file__).resolve().parents[1]
game = Path(sys.argv[1]) if len(sys.argv) > 1 else Path(
    r'C:/Program Files (x86)/Steam/steamapps/common/Tomb Raider I-III Remastered')
src = (root / 'src/BulletDecals.cpp').read_text()
src = src[:src.index('struct BloodBuild')] # those rows: verify_enemy_bodies.py
rows = [tuple(int(v, 16) for v in re.findall(r'0x[0-9A-F]+', line))
        for line in src.splitlines() if line.strip().startswith('{0x6')]
assert len(rows) == 9, rows
dll_src = (root / 'src/GameDll.cpp').read_text()
los = {}
for m in re.finditer(r'\{ L"tomb(\d)\.dll", "[^"]+",\s*(0x[0-9A-F]+),(.*?)\}', dll_src, re.S):
    hit = re.search(r'GetTargetOnLOS\s*\*/\s*(0x[0-9A-F]+)', m.group(3))
    if hit: los[int(m.group(2), 16)] = int(hit.group(1), 16)
images = {}
for g in '123':
    for p in (root / 'PDB' / f'tomb{g}.dll', game / g / f'tomb{g}.dll', game / 'gold' / f'tomb{g}.dll'):
        if p.exists():
            pe = pefile.PE(str(p))
            images[pe.FILE_HEADER.TimeDateStamp] = (p, g, pe)
md = Cs(CS_ARCH_X86, CS_MODE_64)
checked = 0
for stamp, ricochet, wall, ceiling in rows:
    if stamp not in images:
        print(f'SKIP: 0x{stamp:08X} not available'); continue
    path, g, pe = images[stamp]; data = pe.get_memory_mapped_image()
    ric = '48895c2418' if g == '3' else '48895c2408'
    ceil = '405355565741544155' if g == '3' else '405355564157'
    assert data[ricochet:ricochet+5].hex() == ric, (path, 'ricochet prologue')
    assert data[ceiling:ceiling+len(ceil)//2].hex() == ceil, (path, 'GetCeiling prologue')
    call = wall - 5
    assert data[call] == 0xe8 and wall + struct.unpack_from('<i', data, call+1)[0] == ricochet, (path, 'wall call')
    start = los[stamp]
    assert start < call < start + 0x400, (path, 'wall call inside GetTargetOnLOS')
    body = list(md.disasm(data[start:call], start))
    ops = [f'{i.mnemonic} {i.op_str}' for i in body]
    # The LOS result is saved from eax right after the call to LOS, and the
    # last conditional before the wall call skips it when LOS was clear.
    first_call = next(i for i, o in enumerate(ops) if o.startswith('call'))
    saved = next((m for o in ops[first_call+1:first_call+7]
                  if (m := re.fullmatch(r'mov (\w+), eax', o))), None)
    assert saved, (path, ops[first_call:first_call+5])
    reg = saved.group(1)
    last_jcc = max(i for i, o in enumerate(ops) if o.startswith('j') and not o.startswith('jmp'))
    assert ops[last_jcc-1] == f'test {reg}, {reg}' and ops[last_jcc].startswith('jne'), (path, ops[last_jcc-1:last_jcc+1])
    assert any(o == 'cmp r8w, ax' for o in ops) and any(o == 'mov eax, 0x3e7' for o in ops), (path, 'NO_ITEM test')
    if path.parent.name == 'PDB':
        out = subprocess.run([sys.executable, str(root/'tools/pdbdump.py'), str(path),
                              'Richochet', 'TriggerRicochetSpark', 'GetCeiling', 'GetTargetOnLOS'],
                             capture_output=True, text=True).stdout
        names = {l.split()[-1]: int(l.split()[0], 16) for l in out.splitlines() if l.startswith('0x')}
        assert names['Richochet' if g != '3' else 'TriggerRicochetSpark'] == ricochet, (path, names)
        assert names['GetCeiling'] == ceiling and names['GetTargetOnLOS'] == start, (path, names)
    checked += 1
    print(f'PASS: {path} (0x{stamp:08X}): wall ricochet site, prologues and GetCeiling verified')
assert checked, 'no DLLs checked'
