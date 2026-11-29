# Bakes every node transform of a .glb into its vertices and merges all meshes into ONE mesh on ONE node
# (one primitive per material stays a separate material section), so Unreal imports it as a single static mesh.
# Usage: python flatten_glb.py src/in.glb out.glb
import json
import math
import struct
import sys

COMP = {5120: 'b', 5121: 'B', 5122: 'h', 5123: 'H', 5125: 'I', 5126: 'f'}
NUM = {'SCALAR': 1, 'VEC2': 2, 'VEC3': 3, 'VEC4': 4, 'MAT4': 16}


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
    out = []
    for i in range(a['count']):
        vals = struct.unpack_from('<' + c * n, binc, base + i * stride)
        if a.get('normalized'):
            mx = float((1 << (8 * size - (1 if c.islower() else 0))) - 1)
            vals = tuple(max(v / mx, -1.0) for v in vals)
        out.append(vals)
    return out


def mat_mul(a, b):
    return [[sum(a[i][k] * b[k][jj] for k in range(4)) for jj in range(4)] for i in range(4)]


def node_matrix(n):
    if 'matrix' in n:
        m = n['matrix']
        return [[m[c * 4 + r] for c in range(4)] for r in range(4)]
    t = n.get('translation', [0, 0, 0])
    x, y, z, w = n.get('rotation', [0, 0, 0, 1])
    s = n.get('scale', [1, 1, 1])
    r = [[1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)],
         [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)],
         [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)]]
    return [[r[i][0] * s[0], r[i][1] * s[1], r[i][2] * s[2], t[i]] for i in range(3)] + [[0, 0, 0, 1]]


def det3(m):
    return (m[0][0] * (m[1][1] * m[2][2] - m[1][2] * m[2][1]) - m[0][1] * (m[1][0] * m[2][2] - m[1][2] * m[2][0])
            + m[0][2] * (m[1][0] * m[2][1] - m[1][1] * m[2][0]))


def xf_point(m, p):
    return [m[i][0] * p[0] + m[i][1] * p[1] + m[i][2] * p[2] + m[i][3] for i in range(3)]


def xf_normal(m, nrm):
    # cofactor matrix = inverse-transpose times determinant (sign fixed by normalising with det's sign)
    a = [row[:3] for row in m[:3]]
    cof = [[(a[(r + 1) % 3][(c + 1) % 3] * a[(r + 2) % 3][(c + 2) % 3]
             - a[(r + 1) % 3][(c + 2) % 3] * a[(r + 2) % 3][(c + 1) % 3]) for c in range(3)] for r in range(3)]
    sign = 1.0 if det3(a) >= 0 else -1.0
    v = [sign * sum(cof[i][k] * nrm[k] for k in range(3)) for i in range(3)]
    ln = math.sqrt(sum(x * x for x in v)) or 1.0
    return [x / ln for x in v]


def main(src, dst):
    j, binc = load(src)
    scene = j['scenes'][j.get('scene', 0)]
    per_mat = {}

    def walk(ni, parent):
        n = j['nodes'][ni]
        m = mat_mul(parent, node_matrix(n))
        if 'mesh' in n:
            flip = det3(m) < 0
            for p in j['meshes'][n['mesh']]['primitives']:
                if p.get('mode', 4) != 4:
                    continue
                at = p['attributes']
                pos = read_acc(j, binc, at['POSITION'])
                nrm = read_acc(j, binc, at['NORMAL']) if 'NORMAL' in at else None
                uv = read_acc(j, binc, at['TEXCOORD_0']) if 'TEXCOORD_0' in at else None
                ids = [i[0] for i in read_acc(j, binc, p['indices'])] if 'indices' in p else list(range(len(pos)))
                g = per_mat.setdefault(p.get('material', -1), {'pos': [], 'nrm': [], 'uv': [], 'idx': []})
                base = len(g['pos'])
                g['pos'] += [xf_point(m, v) for v in pos]
                g['nrm'] += [xf_normal(m, v) for v in nrm] if nrm else [[0, 1, 0]] * len(pos)
                g['uv'] += [list(v) for v in uv] if uv else [[0, 0]] * len(pos)
                for k in range(0, len(ids) - 2, 3):
                    t = ids[k:k + 3]
                    if flip:
                        t = [t[0], t[2], t[1]]
                    g['idx'] += [base + i for i in t]
        for c in n.get('children', []):
            walk(c, m)

    ident = [[1, 0, 0, 0], [0, 1, 0, 0], [0, 0, 1, 0], [0, 0, 0, 1]]
    for r in scene['nodes']:
        walk(r, ident)

    out_bin = bytearray()
    views, accs, prims = [], [], []

    def pad():
        while len(out_bin) % 4:
            out_bin.append(0)

    def add(data, fmt, typ, comp, target, minmax=False):
        pad()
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

    for mat, g in per_mat.items():
        p = {'attributes': {'POSITION': add(g['pos'], 'f', 'VEC3', 5126, 34962, True),
                            'NORMAL': add(g['nrm'], 'f', 'VEC3', 5126, 34962),
                            'TEXCOORD_0': add(g['uv'], 'f', 'VEC2', 5126, 34962)},
             'indices': add([[i] for i in g['idx']], 'I', 'SCALAR', 5125, 34963), 'mode': 4}
        if mat >= 0:
            p['material'] = mat
        prims.append(p)

    for img in j.get('images', []):
        if 'bufferView' in img:
            bv = j['bufferViews'][img['bufferView']]
            data = binc[bv.get('byteOffset', 0):bv.get('byteOffset', 0) + bv['byteLength']]
            pad()
            views.append({'buffer': 0, 'byteOffset': len(out_bin), 'byteLength': len(data)})
            out_bin.extend(data)
            img['bufferView'] = len(views) - 1
    pad()

    name = dst.replace('\\', '/').split('/')[-1].split('.')[0]
    nj = {'asset': {'version': '2.0', 'generator': 'LostIsland flatten_glb'}, 'scene': 0,
          'scenes': [{'nodes': [0]}], 'nodes': [{'name': name, 'mesh': 0}],
          'meshes': [{'name': name, 'primitives': prims}], 'accessors': accs, 'bufferViews': views,
          'buffers': [{'byteLength': len(out_bin)}]}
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
    allp = [v for g in per_mat.values() for v in g['pos']]
    print(dst, 'verts', len(allp), 'sections', len(prims),
          'min', [round(min(v[i] for v in allp), 3) for i in range(3)],
          'max', [round(max(v[i] for v in allp), 3) for i in range(3)])


main(sys.argv[1], sys.argv[2])
