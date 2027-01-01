"""Check the addresses behind kept bodies and blood stains against the DLLs.

For every row in src/EnemyBodies.cpp and the blood rows in BulletDecals.cpp:
  - ControlItems is found by its shape (the death timer loop), and the item
    array it reads is the row's `items`;
  - level_items (and body_bag in TR2/3) is what the same named functions use
    when matched byte for byte, addresses aside, from the PDB build;
  - CreateSaveGameInfo and ExtractSaveGameInfo start with the hooked bytes and
    use the row's save pointer, count and start of the level state;
  - DoBloodSplat has the hooked prologue, tests the water flag of the room it
    was given, and is called with six arguments.
PDB rows are also checked against the symbol names.

    python tools/verify_enemy_bodies.py             static checks
    python tools/verify_enemy_bodies.py --native    also builds and runs
        enemy_bodies_native_test.cpp against every DLL (needs MSVC)
"""
from pathlib import Path
from concurrent.futures import ThreadPoolExecutor
import os, re, struct, subprocess, sys, tempfile
import pefile
from capstone import Cs, CS_ARCH_X86, CS_MODE_64
root = Path(__file__).resolve().parents[1]
LATE = (root / 'PDB/tomb4.dll').exists()
md = Cs(CS_ARCH_X86, CS_MODE_64); md.detail = True
ROW = re.compile(r'^    \{(0x6[0-9A-F]{7},[^}]*)\}', re.M)
def rows(path, start):
    text = (root / path).read_text(); text = text[text.index(start):]; text = text[:text.index('\n};')]
    return {int(m.split(',')[0], 16): [int(v, 16) for v in m.split(',')[1:]] for m in ROW.findall(text)}
bodies = rows('src/EnemyBodies.cpp', 'constexpr Build builds[]')
blood = rows('src/BulletDecals.cpp', 'constexpr BloodBuild bloodBuilds[]')
saves = rows('src/BloodSaves.cpp', 'constexpr Build builds[]')
assert saves.keys() == bodies.keys()
assert bodies.keys() == blood.keys() and len(bodies) == (4 if LATE else 9), (bodies, blood)
if LATE: files = [root / d / f'tomb{g}.dll' for g in '45' for d in ('PDB', 'retail')]
else:
    game = Path(r'C:/Program Files (x86)/Steam/steamapps/common/Tomb Raider I-III Remastered')
    files = [d(g) for g in '123' for d in (lambda g: root / f'PDB/tomb{g}.dll',
        lambda g: root / f'build/current-gold-verify/tomb{g}.dll', lambda g: game / g / f'tomb{g}.dll')]
def symbols(path):
    out = subprocess.run([sys.executable, str(root / 'tools/pdbdump.py'), str(path), *NAMES], capture_output=True, text=True).stdout
    return {p[-1]: (int(p[0], 16), int(p[2]) if len(p) > 3 and p[2].isdigit() else 0) for l in out.splitlines() if (p := l.split()) and p[0].startswith('0x')}
USERS = ['KillItem', 'PickupHighlight', 'GetCarriedItems', 'GetAIPickups', 'InitialiseItemArray', 'CreatureDie',
         'InitialiseObelisk', 'InitialiseDemigod', 'InitialiseGuardian', 'InitialiseBurningRoots']
NAMES = ['CreateSaveGameInfo', 'ExtractSaveGameInfo', 'SGpoint', 'SGcount', 'savegame', 'items', 'level_items', 'body_bag', 'DoBloodSplat', 'ControlItems', 'wibble', 'InitialiseLaraInventory'] + USERS
class Image:
    def __init__(self, path):
        pe = pefile.PE(str(path)); self.m = bytes(pe.get_memory_mapped_image()); self.stamp = pe.FILE_HEADER.TimeDateStamp
        s = next(s for s in pe.sections if s.Name.startswith(b'.pdata'))
        self.f = [f[:2] for f in struct.iter_unpack('<III', self.m[s.VirtualAddress:s.VirtualAddress + s.Misc_VirtualSize // 12 * 12]) if f[0]]
    def dis(self, a, n): return list(md.disasm(self.m[a:a + n], a))
def target(i): return i.address + i.size + i.disp
def shape(img, a, n):
    """A regex for the function with every address left open, and where they are."""
    out, slots = b'', []
    for i in img.dis(a, n):
        b = bytes(i.bytes); o = i.disp_offset if 'rip' in i.op_str else i.imm_offset if i.mnemonic in ('call', 'jmp') and i.size == 5 else 0
        if not o and i.mnemonic[0] == 'j' and i.size == 6: o = 2
        if o:
            if 'rip' in i.op_str: slots.append((i.address - a + o, i.address - a + i.size, target(i)))
            out += re.escape(b[:o]) + b'.{4}' + re.escape(b[o + 4:])
        elif i.disp_offset and i.disp_size == 4: out += re.escape(b[:i.disp_offset]) + b'.{4}' + re.escape(b[i.disp_offset + 4:])
        else: out += re.escape(b)
    return re.compile(out, re.S), slots
def control_items(img):
    """ControlItems, and the globals it reads in order."""
    found = []
    for a, b in img.f:
        c = img.m[a:a + 800]
        if LATE:
            if b - a > 900 or img.m[a:b].count(b'\xc8\x24\x00\x00') < 2: continue
        elif b'\xbf\x10\x04\x08\x84' not in c and b'\xbc\x10\x04\x08\x84' not in c: continue
        ins = img.dis(a, 800); end = next((k for k, i in enumerate(ins) if i.mnemonic == 'ret' or (i.mnemonic == 'jmp' and i.size == 5 and not a <= i.operands[0].imm < a + 800)), len(ins))
        ins = ins[:end]; t = '\n'.join(f'{i.mnemonic} {i.op_str}' for i in ins)
        if re.search(r'mov byte ptr \[rip \+ 0x\w+\], 1', t) and 'call rax' in t and re.search(r'\+ 0x34\]', t): found.append((a, ins))
    assert len(found) == 1, [hex(a) for a, _ in found]
    a, ins = found[0]; g = [(f'{i.mnemonic} {i.op_str}', target(i)) for i in ins if 'rip +' in i.op_str]
    pick = lambda pat, n=0: [t for o, t in g if re.match(pat, o)][n]
    counts = [t for o, t in g if re.search(r'^(movzx|movsx|cmp) \w+, word ptr', o)]
    rooms = counts[0]; active = next(t for o, t in g if re.match(r'mov[sz]x \w+, word ptr', o) and t != rooms)
    flag = pick(r'mov byte ptr \[rip')
    arrays = [t for o, t in g if re.match(r'mov \w+, qword ptr', o)]
    items = next(t for k, (o, t) in enumerate(g) if re.match(r'mov (r9|rdi), qword ptr', o))
    room = next(t for o, t in g if re.match(r'mov r8, qword ptr', o))
    app = next((t for t in arrays if t not in (items, room)), 0)
    return dict(control=a, rooms=rooms, active=active, flag=flag, items=items, room=room, app=app)
pdb, native = {}, []
for path in files:
    img = Image(path); g = path.stem[-1]; row = bodies[img.stamp]; splat = blood[img.stamp][0]
    c = control_items(img)
    assert c['items'] == row[0], (path, 'items', hex(c['items']))
    want = [('items', row[0]), ('level_items', row[1])] + ([('body_bag', row[2])] if not LATE and g != '1' else [])
    if path.parent.name == 'PDB':
        pdb[g] = img, (names := symbols(path))
        for n, v in want: assert names[n][0] == v, (path, n, names[n])
        assert names['DoBloodSplat'][0] == splat and names['ControlItems'][0] == c['control'], path
        seen = {n: 1 for n, _ in want}
    else:
        src, names = pdb[g][:2]; seen = {}
        for f in USERS:
            if f not in names or not names[f][1]: continue
            rx, slots = shape(src, names[f][0], min(names[f][1], 900)); hits = [m.start() for m in rx.finditer(img.m)]
            if len(hits) != 1: continue
            for off, end, t in slots:
                for n, v in want:
                    if t == names[n][0]:
                        got = hits[0] + end + struct.unpack_from('<i', img.m, hits[0] + off)[0]
                        assert got == v, (path, f, n, hex(got)); seen[n] = seen.get(n, 0) + 1
        assert all(n in seen for n, _ in want), (path, seen)
    # The save functions: whole functions that start with the hooked bytes, and
    # in the `demo == 0` branch use the row's pointer, count and start offset.
    create, extract, point, count, start = saves[img.stamp]; text = (root / 'src/BloodSaves.cpp').read_text()
    for name, at, mark in (('kCreate', create, rb'\xc7[\x00-\x07]DEMO'), ('kExtract', extract, rb'\x41\x81[\x38-\x3f]DEMO')):
        size, raw = re.findall(r'\{(\d+),\{([^}]*)\}\}', text[text.index(f'constexpr Prologue {name}'):].split(';')[0])[int(g) - 1]
        want_bytes = bytes(int(x, 0) for x in raw.split(',')); size = int(size)
        assert len(want_bytes) == size and img.m[at:at + size] == want_bytes and img.m[at - 1] == 0xcc, (path, name)
        n = 0
        for i in img.dis(at, 20):
            assert 'rip' not in i.op_str; n += i.size
            if n >= size: break
        assert n == size, (path, name, 'hook splits an instruction')
        hit = [h.start() for h in re.finditer(mark, img.m)]; assert len(hit) == 1 and 0 < hit[0] - at < 0x180, (path, name)
        ins = img.dis(at, 0x200); uses = [target(i) for i in ins if 'rip' in i.op_str]
        assert point in uses and any(re.search(rf', {start:#x}$', i.op_str) for i in ins), (path, name)
    assert count in uses, (path, 'SGcount')   # `uses`: ExtractSaveGameInfo
    if path.parent.name == 'PDB':
        for n, v in zip(['CreateSaveGameInfo', 'ExtractSaveGameInfo', 'SGpoint', 'SGcount'], [create, extract, point, count]): assert names[n][0] == v, (path, n)
        assert names['savegame'][1] - start == 0x6800, path
    pro = {'1': '48895c2408', '2': '48895c2408', '3': '40534883ec30', '4': '40554883ec50', '5': '405355574156'}[g]
    assert img.m[splat:splat + len(pro) // 2].hex() == pro, (path, 'DoBloodSplat prologue')
    ins = img.dis(splat, 200); text = [f'{i.mnemonic} {i.op_str}' for i in ins]; n = 0
    for i in ins:
        n += i.size
        if n >= len(pro) // 2: break
    assert n == len(pro) // 2, (path, 'hook splits an instruction')
    flood = '0x6c' if LATE else '0x66'
    assert any(re.fullmatch(rf'test byte ptr \[\w+ \+ \w+ \+ {flood}\], 1', o) for o in text), (path, text)
    assert any(('0x130' if LATE else '0xa8') in o and o.startswith('imul') for o in text), path
    print(f'PASS: {path} (0x{img.stamp:08X}): item list, {", ".join(n for n, _ in want[1:])} and DoBloodSplat verified {seen}')
    src = (root / 'src/GameDll.cpp').read_text(); block = src[src.index(f'0x{img.stamp:08X}', src.index('namespace')):]
    lara = int(re.search(r'lara_item\s*\*/\s*(0x[0-9A-F]+)', block).group(1), 16); objects = int(re.search(r'/\*\s*objects\s*\*/\s*(0x[0-9A-F]+)', block).group(1), 16)
    # TR4 counts every tick; TR5 every fourth, by `wibble` (read just before the room loop).
    wib = next((target(i) for i in img.dis(c['control'], 800) if re.match(r'mov (edi|esi), dword ptr \[rip', f'{i.mnemonic} {i.op_str}')), 0) if g == '5' else 0
    # InitialiseLaraInventory, for the native test to leave out: the same early call in every build.
    calls = [(i.address - extract, i.operands[0].imm) for i in img.dis(extract, 0x400) if i.mnemonic == 'call' and i.size == 5]
    if path.parent.name == 'PDB':
        k = next(k for k, (_, to) in enumerate(calls) if to == names['InitialiseLaraInventory'][0]); pdb[g] += ([at for at, _ in calls[:k + 1]],)
    early = pdb[g][2]; assert [at for at, _ in calls[:len(early)]] == early, (path, 'ExtractSaveGameInfo calls')
    native.append([str(path)] + [f'{v:x}' for v in (img.stamp, c['control'], c['rooms'], c['room'], c['active'], c['app'] or c['flag'] + 0x40, objects, lara)] + [g, f'{wib:x}', f'{calls[len(early) - 1][1]:x}'])
if '--native' in sys.argv:
    vc = next(Path('C:/Program Files/Microsoft Visual Studio').glob('*/*/VC/Auxiliary/Build/vcvars64.bat')); tmp = tempfile.mkdtemp()
    (Path(tmp) / 'b.cmd').write_text(f'@call "{vc}" >nul\n@cl /nologo /std:c++17 /O2 /EHsc /DNOMINMAX /DWIN32_LEAN_AND_MEAN {"" if LATE else "/DTR123"} "{root}\\tools\\enemy_bodies_native_test.cpp" "{root}\\src\\InlineHook.cpp" /Fe"{tmp}\\t.exe" /Fo"{tmp}/"\n')
    r = subprocess.run(['cmd', '/c', str(Path(tmp) / 'b.cmd')], capture_output=True, text=True); assert r.returncode == 0, r.stdout + r.stderr
    def go(a):
        r = subprocess.run([tmp + '\\t.exe'] + a, capture_output=True, text=True, timeout=60); return a[0], r
    ok = True
    with ThreadPoolExecutor(4) as pool:
        for p, r in pool.map(go, native): ok &= r.returncode == 0; print(p, '\n ', '\n  '.join(l for l in r.stdout.splitlines() if 'FAIL' in l or 'PASS' in l or 'crash' in l or 'cannot' in l) or r.returncode)
    assert ok
