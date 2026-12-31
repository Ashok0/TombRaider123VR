"""Re-measure the heavy weapon bore lines in src/HeavyWeaponMesh.h from the
installed HD hand meshes (read only; no assets are changed or distributed).

Usage: python tools/verify_heavy_weapon_mesh.py <game-directory>

For each weapon the bore axis is the direction along which the barrel's
turned rings collapse onto the fewest planes; the muzzle is the centre of the
front ring along that axis. Every measured vertex must be fully weighted to
the right wrist (joint 10), and the BARE and gloved meshes must agree.
"""
import math
import re
import struct
import sys
from pathlib import Path


def vertices(path):
    data = path.read_bytes()
    magic, materials = struct.unpack_from('<II', data)
    assert magic == 0x024D5254, path
    offset = 8 + materials * 44
    tiles, = struct.unpack_from('<I', data, offset)
    offset += 4 + ((tiles + 1) // 2) * 4
    bones, indices, count = struct.unpack_from('<III', data, offset)
    assert bones == 0, 'expected shared Lara skeleton'
    offset += 12 + ((indices + 1) // 2) * 4
    assert offset + count * 24 == len(data), path
    result = {}
    for i in range(count):
        start = offset + i * 24
        result[struct.unpack_from('<3f', data, start)] = (data[start + 16:start + 20], data[start + 20:start + 24])
    return result


def unit(up, side):
    d = (math.tan(math.radians(side)), 1.0, math.tan(math.radians(up)))
    n = math.sqrt(sum(x * x for x in d))
    return tuple(x / n for x in d)


def planes(points, d, tol):
    t = sorted(p[0] * d[0] + p[1] * d[1] + p[2] * d[2] for p in points)
    return 1 + sum(1 for a, b in zip(t, t[1:]) if b - a > tol)


def bore(points):
    best = min(((planes(points, unit(u * .25, s * .25), .02), u * .25, s * .25)
                for u in range(-100, 101) for s in range(-60, 61)))
    _, u0, s0 = best
    fine = min(((planes(points, unit(u0 + u * .02, s0 + s * .02), .01), u0 + u * .02, s0 + s * .02)
                for u in range(-25, 26) for s in range(-25, 26)))
    return unit(fine[1], fine[2])


def front_ring(points, d, ring):
    tp = sorted((p[0] * d[0] + p[1] * d[1] + p[2] * d[2], p) for p in points)
    clusters = [[tp[0][1]]]
    for a, b in zip(tp, tp[1:]):
        if b[0] - a[0] > .05:
            clusters.append([])
        clusters[-1].append(b[1])
    chosen = clusters[ring]
    return tuple(sum(p[i] for p in chosen) / len(chosen) for i in range(3))


# file, barrel section (y range), which ring cluster is the muzzle (-1 = front-most)
SECTIONS = {
    'M16': ('M16', (295, 326), -1),
    'MP5': ('MP5', (230, 242), -1),
    'grenade': ('GRENADE', (140, 176), -1),  # the BARE file is spelt GRANADE
    'harpoon': ('HARPOON', (240, 275), -1),
    'rocket': ('ROCKET', (105, 134), -1),
    'deagle': ('DEAGLE', (118, 149), -1),  # one-handed, but posed like the heavies
    'autos': ('AUTOS', (107, 160), -1),  # TR2 automatic pistols, one row per hand
}

root = Path(sys.argv[1]) / '1' / 'ITEM'
header = (Path(__file__).resolve().parents[1] / 'src' / 'HeavyWeaponMesh.h').read_text()
rows = re.findall(r'\{(\d),(\d),(\d),"(\w+)",\s*\{([^}]+)\},\{([^}]+)\}\}', header)
assert len(rows) == 10, rows
failed = False
for game, weapon, hand, name, front, axis in rows:
    joint = 10 if hand == '1' else 13
    stem, (y0, y1), ring = SECTIONS[name]
    expected_front = [float(v.rstrip('f')) for v in front.split(',')]
    expected_axis = [float(v.rstrip('f')) for v in axis.split(',')]
    norm = math.sqrt(sum(x * x for x in expected_axis))
    expected_axis = [x / norm for x in expected_axis]
    for variant in ('HAND_', 'HAND_BARE_'):
        file = 'GRANADE' if variant == 'HAND_BARE_' and stem == 'GRENADE' else stem
        mesh = vertices(root / f'{variant}{file}.TRM')
        section = sorted({p for p, (j, w) in mesh.items() if j[0] == joint and y0 <= p[1] <= y1})
        for p in section:
            joints, weights = mesh[p]
            assert weights[0] == 255 and weights[1:3] == bytes(2), (name, variant, p)
        d = bore(section)
        f = front_ring(section, d, ring)
        angle = math.degrees(math.acos(min(1, sum(a * b for a, b in zip(d, expected_axis)))))
        offset = math.dist(f, expected_front)
        # Plane-count ties make the search itself ambiguous by ~0.1 degree.
        ok = angle < .25 and offset < .05
        failed |= not ok
        print(f'{"OK" if ok else "FAIL"}: TR{int(game)+1} weapon {weapon} hand {hand} {variant}{file}: '
              f'bore {angle:.3f} deg from header, muzzle {offset:.4f} units; '
              f'tilt up {math.degrees(math.atan2(d[2], d[1])):.2f} right {math.degrees(math.atan2(d[0], d[1])):.2f}')

# MP5 telescopic sight: the rear rim (eyepiece end) and objective ring are
# turned rings on the scope tube, which runs parallel to the bore.
scope = re.search(r'mp5Scope\{\{([^}]+)\},\{([^}]+)\},([\d.]+)f\}', header)
eyepiece, objective = ([float(v.rstrip('f')) for v in g.split(',')] for g in scope.groups()[:2])
radius = float(scope.group(3))
for variant in ('HAND_', 'HAND_BARE_'):
    mesh = vertices(root / f'{variant}MP5.TRM')
    upper = sorted({p for p, (j, w) in mesh.items() if j[0] == 10 and 20 <= p[1] <= 130 and 40 <= p[0] <= 80 and 60 <= p[2] <= 110})
    d = bore(upper)
    tp = sorted((sum(p[i] * d[i] for i in range(3)), p) for p in upper)
    clusters = [[tp[0][1]]]
    for a, b in zip(tp, tp[1:]):
        if b[0] - a[0] > .05:
            clusters.append([])
        clusters[-1].append(b[1])
    rings = [tuple(sum(p[i] for p in c) / len(c) for i in range(3)) for c in clusters if len(c) >= 12]
    near_eye = min(math.dist(r, eyepiece) for r in rings)
    near_obj = min(math.dist(r, objective) for r in rings)
    glass = [c for c in clusters if len(c) == 12 and
             all(abs(math.dist(p, tuple(sum(q[i] for q in c) / 12 for i in range(3))) - radius) < .02 for p in c)]
    length = math.dist(objective, eyepiece)
    header_axis = [(objective[i] - eyepiece[i]) / length for i in range(3)]
    parallel = math.degrees(math.acos(min(1, sum(a * b for a, b in zip(d, header_axis)))))
    ok = near_eye < .05 and near_obj < .05 and len(glass) == 2 and parallel < .25
    failed |= not ok
    print(f'{"OK" if ok else "FAIL"}: {variant}MP5 scope: eyepiece {near_eye:.4f}, objective {near_obj:.4f} units; '
          f'{len(glass)} glass rings of radius {radius}; axis {parallel:.3f} deg from header')
sys.exit(1 if failed else 0)
