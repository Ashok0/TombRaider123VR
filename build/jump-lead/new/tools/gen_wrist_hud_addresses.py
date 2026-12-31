# gen_wrist_hud_addresses.py -- the wrist-HUD address table for every supported
# tomb1/2/3.dll, written to src\WristHudAddresses.inl.
#
#   python tools\gen_wrist_hud_addresses.py
#
# The stock build's values come from its PDB by name. The retail (and Gold, same
# DLL timestamps) and October/EGS builds shipped without PDBs, so their values are
# carried across with port_build.py's matcher, exactly as the main tables are. Each
# row also records the first bytes of the three hooked functions; the mod compares
# them at runtime and refuses the row on any mismatch, and this script refuses to
# write a table whose hook prologues differ from the stock build's.
import os, sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
sys.path.insert(0, HERE)
import port_build as pb  # noqa: E402

BUILD = os.path.join(ROOT, 'build')
PORTED = ['current-retail-verify', 'current-gold-verify', 'current-october-verify',
          'current-egs-verify']
# Hooked, in the order of the table's signature columns.
FUNCS = ['S_DrawHealthBar', 'S_CmdBegin', 'S_AddRect', 'T_DrawThisText', 'S_AddQuad']
# Resolved only to check the call chain the hooks rely on.
CHAIN = ['DrawAmmoInfo', 'T_Print', 'S_DrawGlyph', 'S_AddGlyph']
DATA = ['health_bar_timer', 'ammotext']
SIG = 12  # bytes compared at runtime; never fewer than a hook steals


def stolen_len(img, rva):
    """Whole instructions covering >= 5 bytes; refuses RIP-relative or relative
    branch instructions, which a byte-for-byte trampoline copy would break."""
    from capstone import Cs, CS_ARCH_X86, CS_MODE_64
    md = Cs(CS_ARCH_X86, CS_MODE_64)
    n = 0
    for ins in md.disasm(bytes(img.data[rva:rva + 32]), rva):
        if 'rip' in ins.op_str or ins.mnemonic.startswith(('j', 'call', 'loop')):
            raise SystemExit('rva 0x%X: %s %s in the stolen window' % (rva, ins.mnemonic, ins.op_str))
        n += ins.size
        if n >= 5:
            return n
    raise SystemExit('rva 0x%X: could not decode a prologue' % rva)


def chunk_roots(path):
    """pdata begin -> begin of the function it belongs to. MSVC splits a function
    into chained unwind entries; a chained entry's FunctionEntry is its parent."""
    import pefile
    pe = pefile.PE(path)
    parent = {}
    for e in pe.DIRECTORY_ENTRY_EXCEPTION:
        u = e.unwindinfo
        b = e.struct.BeginAddress
        parent[b] = u.FunctionEntry if (u and u.Flags & 4) else b
    def root(b):
        for _ in range(64):
            if parent.get(b, b) == b:
                return b
            b = parent[b]
        raise SystemExit('unwind chain loop at 0x%X' % b)
    return {b: root(b) for b in parent}


def resolve(image, newdir):
    old = pb.Image(os.path.join(pb.PDB, image))
    syms = pb.old_symbols(image)
    if newdir is None:
        return old, {n: syms[n][0] for n in FUNCS + CHAIN + DATA}
    new = pb.Image(os.path.join(newdir, image))
    fmap, fuzzy, dvotes = pb.match(old, new)
    out = {}
    for n in FUNCS + CHAIN + DATA:
        rva = syms[n][0]
        if rva in fmap:
            out[n] = fmap[rva]
        elif rva in dvotes:
            got, votes = dvotes[rva].most_common(1)[0]
            if votes * 2 <= sum(dvotes[rva].values()):
                raise SystemExit('%s %s: split vote %r' % (newdir, n, dvotes[rva]))
            out[n] = got
        else:
            raise SystemExit('%s %s %s: unresolved' % (newdir, image, n))
    return new, out


def main():
    rows, seen = [], set()
    stockSig = {}
    for d in [None] + PORTED:
        for image in ('tomb1.dll', 'tomb2.dll', 'tomb3.dll'):
            img, a = resolve(image, None if d is None else os.path.join(BUILD, d))
            sigs = [bytes(img.data[a[f]:a[f] + SIG]) for f in FUNCS]
            steal = [stolen_len(img, a[f]) for f in FUNCS]
            stolenBytes = [sg[:n] for sg, n in zip(sigs, steal)]
            if d is None:
                stockSig[image] = stolenBytes
            elif stolenBytes != stockSig[image]:
                raise SystemExit('%s %s: hook prologue differs from stock' % (d, image))
            # The health bar must call the two functions this table pairs with it,
            # and the timer must be the one DrawHealthBar's caller-side logic uses
            # (a RIP-relative reference somewhere in the image is the minimum).
            body = img.funcs.get(a['S_DrawHealthBar'])
            calls = {i[2] for i in body['ins']} if body else set()
            if a['S_CmdBegin'] not in calls or a['S_AddRect'] not in calls:
                raise SystemExit('%s %s: S_DrawHealthBar does not call S_CmdBegin/S_AddRect'
                                 % (d, image))
            if not any(i[3] == a['health_bar_timer']
                       for f in img.funcs.values() for i in f['ins']):
                raise SystemExit('%s %s: nothing references health_bar_timer' % (d, image))
            # The ammo counter: DrawAmmoInfo keeps T_Print's string in ammotext,
            # T_DrawThisText draws it through S_DrawGlyph, which opens its item
            # with S_CmdBegin and fills it with S_AddGlyph -> S_AddQuad.
            roots = chunk_roots(os.path.join(pb.PDB if d is None else os.path.join(BUILD, d), image))
            def body_of(name):
                ins = [i for b, f in img.funcs.items() if roots.get(b) == a[name] for i in f['ins']]
                if not ins:
                    raise SystemExit('%s %s: %s not found' % (d, image, name))
                return ins
            chain = [('DrawAmmoInfo', 'T_Print'), ('T_DrawThisText', 'S_DrawGlyph'),
                     ('S_DrawGlyph', 'S_CmdBegin'), ('S_DrawGlyph', 'S_AddGlyph'),
                     ('S_AddGlyph', 'S_AddQuad')]
            for caller, callee in chain:
                if a[callee] not in {i[2] for i in body_of(caller)}:
                    raise SystemExit('%s %s: %s does not call %s' % (d, image, caller, callee))
            if a['ammotext'] not in {i[3] for i in body_of('DrawAmmoInfo')}:
                raise SystemExit('%s %s: DrawAmmoInfo does not use ammotext' % (d, image))
            if img.stamp in seen:
                prev = next(r for r in rows if r[0] == img.stamp)
                if {k: prev[3][k] for k in FUNCS + DATA} != {k: a[k] for k in FUNCS + DATA}:
                    raise SystemExit('%s %s: same timestamp as %s, different addresses'
                                     % (d, image, prev[2]))
                print('  %s %s: same addresses as %s' % (d, image, prev[2]), file=sys.stderr)
                continue
            seen.add(img.stamp)
            rows.append((img.stamp, image, d or 'stock PDB', a, sigs, steal))
            print('  %s %s 0x%08X ok' % (d or 'stock', image, img.stamp), file=sys.stderr)

    def b(s):
        return '{' + ','.join('0x%02X' % x for x in s) + '}'

    lines = ['// Generated by tools/gen_wrist_hud_addresses.py -- do not edit by hand.',
             '// timestamp, then the RVAs of ' + ', '.join(FUNCS + DATA) + ',',
             '// then, per hooked function, the bytes its hook steals and its first %d bytes.' % SIG,
             'constexpr WristHudDll kWristHudDlls[]={']
    for stamp, image, src, a, sigs, steal in rows:
        lines.append('    {0x%08X,{%s},{%s},  // %s, %s'
                     % (stamp, ','.join('0x%X' % a[n] for n in FUNCS),
                        ','.join('0x%X' % a[n] for n in DATA), image, src))
        lines.append('     {%s},{%s}},' % (','.join(str(n) for n in steal),
                                          ','.join(b(s) for s in sigs)))
    lines.append('};')
    path = os.path.join(ROOT, 'src', 'WristHudAddresses.inl')
    with open(path, 'w', newline='\n') as f:
        f.write('\n'.join(lines) + '\n')
    print('wrote %s (%d rows)' % (path, len(rows)))


if __name__ == '__main__':
    main()
