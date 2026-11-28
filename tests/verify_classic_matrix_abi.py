"""Verify the native register contract preserved by ClassicItemMatrixBridge.

Usage: python tests/verify_classic_matrix_abi.py [reference checkout]
Requires the repository's existing pefile and capstone tools dependencies.
"""
import re
import sys
from pathlib import Path

import pefile
from capstone import Cs, CS_ARCH_X86, CS_MODE_64

root = Path(sys.argv[1]) if len(sys.argv) > 1 else Path(__file__).resolve().parents[1]
rows = {int(stamp, 16): int(entry, 16) for stamp, entry in re.findall(
    r"\{0x([0-9A-Fa-f]+),0x([0-9A-Fa-f]+),", (root / "src/ClassicBodyAddresses.inl").read_text())}
decoder = Cs(CS_ARCH_X86, CS_MODE_64)
decoder.detail = True
seen = set()
for directory in [root / "PDB", *sorted((root / "build").glob("current-*-verify"))]:
    for path in directory.glob("tomb?.dll"):
        pe = pefile.PE(str(path))
        stamp = pe.FILE_HEADER.TimeDateStamp
        if stamp not in rows or stamp in seen:
            continue
        image = pe.get_memory_mapped_image()
        start = rows[stamp]
        instructions = []
        for instruction in decoder.disasm(image[start:start + 700], pe.OPTIONAL_HEADER.ImageBase + start):
            instructions.append(instruction)
            if instruction.mnemonic == "ret":
                break
        assert instructions[-1].mnemonic == "ret", (path, "missing return")
        assert not any(i.mnemonic == "call" for i in instructions), (path, "no longer a leaf")
        written = {i.reg_name(r) for i in instructions for r in i.regs_access()[1]}
        preserved = {"r8", "r8d", "r8w", "r8b", *(f"xmm{i}" for i in range(6))}
        assert not written & preserved, (path, written & preserved)
        seen.add(stamp)
        print(f"PASS {stamp:08X} {path.name}: native R8/XMM0-5 preserved")
        if stamp == 0x6AA15696:
            # The reproduced TR2 build carries the pickup object id in R8.
            call = next(decoder.disasm(image[0xA105E:0xA1063], 0xA105E))
            use = next(decoder.disasm(image[0xA1075:0xA107B], 0xA1075))
            assert call.mnemonic == "call" and call.operands[0].imm == start
            assert use.mnemonic == "mov" and use.op_str == "word ptr [rsp + 0x48], r8w"
            print("PASS TR2 pickup caller reuses R8W as inventory object number")
assert seen == set(rows), f"Missing binaries for: {set(rows) - seen}"
print(f"Verified all {len(seen)} supported native matrix functions.")
