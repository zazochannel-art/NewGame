# Splits a flattened vehicle .glb (one mesh, see flatten_glb.py) into a body mesh and one mesh per wheel, so the
# game can spin and steer the model's own wheels (ALIVehicle::ModelWheelMeshes).
#   python split_wheels.py tractor.glb tractor_parts.glb
# Output: one .glb with nodes/meshes "Body", "Wheel0", "Wheel1", ... (all in the model's original coordinates,
# so they line up exactly; the game finds each wheel's axle from its bounds).
#
# Wheels are found by shape: a connected piece that is round in side view (forward x up), narrow across, in the
# lower half and off the centre line. A piece spanning both sides (a rear axle with both wheels) is cut in two.
# Everything inside a wheel's bounds (rim, hub, valve) goes with that wheel; the rest is the body.
import json
import struct
import sys

COMP = {5120: 'b', 5121: 'B', 5122: 'h', 5123: 'H', 5125: 'I', 5126: 'f'}
NUM = {'SCALAR': 1, 'VEC2': 2, 'VEC3': 3, 'VEC4': 4}
UP = 1  # glTF is Y-up


def load(path):
    d = open(path, 'rb').read()
    off, j, binc = 12, None, b''
    while off < len(d):
        ln, typ = struct.unpack('<II', d[off:off + 8])
        chunk = d[off + 8:off + 8 + ln]
        if typ == 0x4E4F534A:
            j = json.loads(chunk)
        else:
            binc = chunk
        off += 8 + ln
    return j, binc


def read_acc(j, binc, idx):
    a = j['accessors'][idx]
    bv = j['bufferViews'][a['bufferView']]
    n, c = NUM[a['type']], COMP[a['componentType']]
    size = struct.calcsize('<' + c)
    stride = bv.get('byteStride', size * n)
    base = bv.get('byteOffset', 0) + a.get('byteOffset', 0)
    return [struct.unpack_from('<' + c * n, binc, base + i * stride) for i in range(a['count'])]


def bounds(points):
    lo = [min(p[i] for p in points) for i in range(3)]
    hi = [max(p[i] for p in points) for i in range(3)]
    return lo, hi


def main(src, dst):
    j, binc = load(src)
    if len(j['meshes']) != 1:
        sys.exit('expected a flattened glb with one mesh (run flatten_glb.py first)')

    # Triangles: (primitive index, [3 vertex indices]) with the primitive's vertex arrays.
    prims = []
    tris = []
    for pi, p in enumerate(j['meshes'][0]['primitives']):
        at = p['attributes']
        data = {'pos': read_acc(j, binc, at['POSITION']),
                'nrm': read_acc(j, binc, at['NORMAL']) if 'NORMAL' in at else None,
                'uv': read_acc(j, binc, at['TEXCOORD_0']) if 'TEXCOORD_0' in at else None,
                'material': p.get('material', -1)}
        prims.append(data)
        ids = [i[0] for i in read_acc(j, binc, p['indices'])] if 'indices' in p else list(range(len(data['pos'])))
        for k in range(0, len(ids) - 2, 3):
            tris.append((pi, ids[k:k + 3]))

    def tri_points(t):
        return [prims[t[0]]['pos'][i] for i in t[1]]

    # Connected pieces (vertices welded by position).
    parent = {}

    def find(x):
        while parent.setdefault(x, x) != x:
            parent[x] = parent[parent[x]]
            x = parent[x]
        return x

    key = lambda v: (round(v[0], 4), round(v[1], 4), round(v[2], 4))
    for t in tris:
        a, b, c = [key(v) for v in tri_points(t)]
        ra = find(a)
        parent[find(b)] = ra
        parent[find(c)] = ra
    pieces = {}
    for ti, t in enumerate(tris):
        pieces.setdefault(find(key(tri_points(t)[0])), []).append(ti)
    pieces = list(pieces.values())

    all_lo, all_hi = bounds([v for t in tris for v in tri_points(t)])
    size = [all_hi[i] - all_lo[i] for i in range(3)]
    # Across = the narrower horizontal axis; forward = the other one.
    across = 0 if size[0] < size[2] else 2
    forward = 2 if across == 0 else 0
    mid_up = (all_lo[UP] + all_hi[UP]) * 0.5
    mid_across = (all_lo[across] + all_hi[across]) * 0.5
    half_width = size[across] * 0.5

    def piece_bounds(tri_ids):
        return bounds([v for ti in tri_ids for v in tri_points(tris[ti])])

    def is_wheel(tri_ids):
        lo, hi = piece_bounds(tri_ids)
        d_up, d_fw, d_ac = hi[UP] - lo[UP], hi[forward] - lo[forward], hi[across] - lo[across]
        diameter = max(d_up, d_fw)
        centre = [(lo[i] + hi[i]) * 0.5 for i in range(3)]
        return (diameter >= 0.12 * size[UP]
                and abs(d_up - d_fw) <= 0.15 * diameter          # round from the side
                and d_ac <= 0.75 * diameter                      # narrow across
                and centre[UP] < mid_up                          # low
                and abs(centre[across] - mid_across) > 0.35 * half_width)  # off the centre line

    def split_sides(tri_ids):
        left, right = [], []
        for ti in tri_ids:
            pts = tri_points(tris[ti])
            (left if sum(p[across] for p in pts) / 3.0 < mid_across else right).append(ti)
        return [s for s in (left, right) if s]

    wheels = []
    for piece in pieces:
        lo, hi = piece_bounds(piece)
        if is_wheel(piece):
            wheels.append(piece)
        elif hi[across] - lo[across] > 0.8 * size[across]:
            # e.g. a rear axle cast in one piece with both wheels
            halves = split_sides(piece)
            if len(halves) == 2 and all(is_wheel(h) for h in halves):
                wheels += halves

    # A small round piece inside a bigger wheel (a hub cap) is part of that wheel, not a wheel of its own.
    def inside(small, big, pad_fraction=0.08):
        slo, shi = piece_bounds(small)
        blo, bhi = piece_bounds(big)
        pad = pad_fraction * max(bhi[i] - blo[i] for i in range(3))
        return all(blo[i] - pad <= slo[i] and shi[i] <= bhi[i] + pad for i in range(3))
    wheels.sort(key=len, reverse=True)
    wheels = [w for k, w in enumerate(wheels) if not any(inside(w, big) for big in wheels[:k])]

    # Rims, hubs and caps inside a wheel's bounds go with it.
    wheel_sets = []
    taken = set()
    for w in wheels:
        lo, hi = piece_bounds(w)
        pad = 0.08 * max(hi[i] - lo[i] for i in range(3))
        wheel_sets.append(({'lo': [lo[i] - pad for i in range(3)], 'hi': [hi[i] + pad for i in range(3)]}, set(w)))
        taken |= set(w)
    for piece in pieces:
        rest = [ti for ti in piece if ti not in taken]
        if not rest:
            continue
        lo, hi = piece_bounds(rest)
        for box, members in wheel_sets:
            if all(box['lo'][i] <= lo[i] and hi[i] <= box['hi'][i] for i in range(3)):
                members |= set(rest)
                taken |= set(rest)
                break

    # Stable order: front to back, then left to right.
    def centre_of(members):
        lo, hi = piece_bounds(list(members))
        return [(lo[i] + hi[i]) * 0.5 for i in range(3)]
    wheel_sets.sort(key=lambda s: (round(-centre_of(s[1])[forward], 3), centre_of(s[1])[across]))
    groups = [('Body', [ti for ti in range(len(tris)) if ti not in taken])]
    groups += [('Wheel%d' % i, sorted(members)) for i, (_, members) in enumerate(wheel_sets)]

    # Write: one node + mesh per group, one primitive per material, vertices as in the source.
    out_bin = bytearray()
    views, accs, meshes, nodes = [], [], [], []

    def pad4():
        while len(out_bin) % 4:
            out_bin.append(0)

    def add(data, fmt, typ, comp, target, minmax=False):
        pad4()
        off = len(out_bin)
        for v in data:
            out_bin.extend(struct.pack('<' + fmt * len(v), *v))
        views.append({'buffer': 0, 'byteOffset': off, 'byteLength': len(out_bin) - off, 'target': target})
        acc = {'bufferView': len(views) - 1, 'componentType': comp, 'count': len(data), 'type': typ}
        if minmax:
            acc['min'] = [min(v[i] for v in data) for i in range(len(data[0]))]
            acc['max'] = [max(v[i] for v in data) for i in range(len(data[0]))]
        accs.append(acc)
        return len(accs) - 1

    report = []
    for name, tri_ids in groups:
        per_prim = {}
        for ti in tri_ids:
            per_prim.setdefault(tris[ti][0], []).append(tris[ti][1])
        primitives = []
        for pi, faces in sorted(per_prim.items()):
            src_p = prims[pi]
            remap, pos, nrm, uv, idx = {}, [], [], [], []
            for face in faces:
                for vi in face:
                    if vi not in remap:
                        remap[vi] = len(pos)
                        pos.append(src_p['pos'][vi])
                        nrm.append(src_p['nrm'][vi] if src_p['nrm'] else (0.0, 1.0, 0.0))
                        uv.append(src_p['uv'][vi] if src_p['uv'] else (0.0, 0.0))
                    idx.append(remap[vi])
            p = {'attributes': {'POSITION': add(pos, 'f', 'VEC3', 5126, 34962, True),
                                'NORMAL': add(nrm, 'f', 'VEC3', 5126, 34962),
                                'TEXCOORD_0': add(uv, 'f', 'VEC2', 5126, 34962)},
                 'indices': add([[i] for i in idx], 'I', 'SCALAR', 5125, 34963), 'mode': 4}
            if src_p['material'] >= 0:
                p['material'] = src_p['material']
            primitives.append(p)
        if not primitives:
            continue
        meshes.append({'name': name, 'primitives': primitives})
        nodes.append({'name': name, 'mesh': len(meshes) - 1})
        lo, hi = piece_bounds(tri_ids)
        report.append('%s: %d tris, centre %s, size %s' % (name, len(tri_ids),
                      [round((lo[i] + hi[i]) * 0.5, 2) for i in range(3)], [round(hi[i] - lo[i], 2) for i in range(3)]))

    for img in j.get('images', []):
        if 'bufferView' in img:
            bv = j['bufferViews'][img['bufferView']]
            data = binc[bv.get('byteOffset', 0):bv.get('byteOffset', 0) + bv['byteLength']]
            pad4()
            views.append({'buffer': 0, 'byteOffset': len(out_bin), 'byteLength': len(data)})
            out_bin.extend(data)
            img['bufferView'] = len(views) - 1
    pad4()

    nj = {'asset': {'version': '2.0', 'generator': 'LostIsland split_wheels'}, 'scene': 0,
          'scenes': [{'nodes': list(range(len(nodes)))}], 'nodes': nodes, 'meshes': meshes,
          'accessors': accs, 'bufferViews': views, 'buffers': [{'byteLength': len(out_bin)}]}
    for k in ('materials', 'textures', 'images', 'samplers', 'extensionsUsed'):
        if k in j:
            nj[k] = j[k]
    js = json.dumps(nj, separators=(',', ':')).encode()
    while len(js) % 4:
        js += b' '
    total = 12 + 8 + len(js) + 8 + len(out_bin)
    with open(dst, 'wb') as f:
        f.write(struct.pack('<III', 0x46546C67, 2, total))
        f.write(struct.pack('<II', len(js), 0x4E4F534A))
        f.write(js)
        f.write(struct.pack('<II', len(out_bin), 0x004E4942))
        f.write(out_bin)
    print(dst, '%d wheels' % (len(groups) - 1))
    for line in report:
        print('  ' + line)


main(sys.argv[1], sys.argv[2])
