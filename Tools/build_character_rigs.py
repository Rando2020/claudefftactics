"""Build optional rigid skeletal prototypes from Splatfall's six THREE exports."""
import argparse
import hashlib
import json
from pathlib import Path
import struct

import numpy as np

# Node indices are specific to the original GLBs. Fail closed on revised art.
HASHES = {
    "brute": "ee03729cc0dda77c3593f7f8dde0f140c01e0b13671fa8d9ba9f137efd562511",
    "cleric": "0a10878e720603ef6b427714acbc867958314a05492d5dd2128b2b21c6f62f5f",
    "goblin": "ce2f198603b97625f27d8235eea8621ff224636e73f321f73bb2b64a2c59c495",
    "hexer": "9418e66f672015a1c56f023fdeb1a96530d6a75eba808bc10c66c7b02d59a095",
    "knight": "404258ba3bde1d8aff8a0d26f6800f0ef127addc6ff665edfc30f003289a9368",
    "mage": "05cd4a7e81d0d5b3995632eebb3aa1d050e31a536e8a073f09279af2e78a3c36"
}
# legs, torso, arms, head, weapon, shield
PARTS = {
    'knight': (3, 7, 46, 15, 23, 37, 22, 14),
    'brute': (2, 5, 39, 9, 20, 29, 19, None),
    'cleric': (2, 5, 39, 9, 22, 31, 21, None),
    'mage': (2, 5, 38, 9, 16, 31, 15, None),
    'hexer': (2, 5, 35, 9, 16, 25, 15, None),
    'goblin': (2, 5, 34, 9, 16, 30, 15, None),
}
BONES = ['Root', 'LegNegX', 'LegPosX', 'Torso', 'ArmNegX', 'ArmPosX',
         'Head', 'Weapon', 'Shield']
PARENTS = [-1, 0, 0, 0, 3, 3, 3, 5, 4]


def chunk(data, tag):
    return struct.pack('<I', len(data)) + tag + data


def build(path, out):
    name = path.stem
    raw = path.read_bytes()
    if hashlib.sha256(raw).hexdigest() != HASHES[name]:
        raise ValueError(f'{path}: fetch Git LFS originals or review changed node layout')
    end = 20 + struct.unpack_from('<I', raw, 12)[0]
    src = json.loads(raw[20:end])
    blob = raw[end + 8:]
    data = bytearray()
    views, acc, prims, nodes = [], [], [], []
    world, owner = {}, {}
    parts = PARTS[name]
    pivots = {v: i for i, v in enumerate(parts, 1) if v is not None}
    # Shoulder pads are siblings of the arms in the static export.
    pivots_extra = {'brute': [38], 'knight': [42, 43],
                    'mage': [36, 37], 'cleric': [37, 38]}

    def visit(i, parent, joint):
        n = src['nodes'][i]
        mat = np.array(n.get('matrix', np.eye(4))).reshape(4, 4).T
        world[i] = parent @ mat
        owner[i] = pivots.get(i, joint)
        if i in pivots_extra.get(name, []):
            owner[i] = 4 + pivots_extra[name].index(i)
        for child in n.get('children', []):
            visit(child, world[i], owner[i])

    for root in src['scenes'][src['scene']]['nodes']:
        visit(root, np.eye(4), 0)

    def read(index):
        a = src['accessors'][index]
        v = src['bufferViews'][a['bufferView']]
        dt = {5126: '<f4', 5123: '<u2', 5125: '<u4'}[a['componentType']]
        offset = v.get('byteOffset', 0) + a.get('byteOffset', 0)
        width = {'SCALAR': 1, 'VEC2': 2, 'VEC3': 3}[a['type']]
        return np.frombuffer(blob, dt, a['count'] * width,
                             offset).reshape(a['count'], -1)

    def add(values, kind, integer=False):
        arr = np.asarray(values, dtype='<u2' if integer else '<f4')
        if not np.isfinite(arr).all():
            raise ValueError('Invalid geometry')
        views.append(dict(buffer=0, byteOffset=len(data), byteLength=arr.nbytes))
        data.extend(arr.tobytes())
        data.extend(bytes(-len(data) % 4))
        a = dict(bufferView=len(views)-1, componentType=5123 if integer else 5126,
                 count=len(arr), type=kind)
        if kind in ('VEC3', 'SCALAR'):
            a.update(min=arr.min(axis=0).tolist(), max=arr.max(axis=0).tolist())
        acc.append(a)
        return len(acc)-1

    origins = [np.zeros(3)] + [world[i][:3, 3] for i in parts if i is not None]
    inverse = []
    for j, pos in enumerate(origins):
        local = pos if not j else pos - origins[PARENTS[j]]
        nodes.append(dict(name=BONES[j], translation=local.tolist()))
        if j:
            nodes[PARENTS[j]].setdefault('children', []).append(j)
        bind = np.eye(4)
        bind[:3, 3] = -pos
        inverse.append(bind.T.flatten())

    for i, n in enumerate(src['nodes']):
        if 'mesh' not in n:
            continue
        linear = world[i][:3, :3]
        for p in src['meshes'][n['mesh']]['primitives']:
            attrs = p['attributes']
            xyz = read(attrs['POSITION']) @ linear.T + world[i][:3, 3]
            normals = read(attrs['NORMAL']) @ np.linalg.inv(linear)
            normals /= np.linalg.norm(normals, axis=1, keepdims=True)
            indices = read(p['indices']) if 'indices' in p else np.arange(len(xyz))
            tri = indices.reshape(-1, 3)
            if tri.max() >= min(len(xyz), 65536):
                raise ValueError('Bad index')
            if np.linalg.det(linear) < 0:
                tri = tri[:, ::-1]
            weights = np.zeros((len(xyz), 4))
            weights[:, 0] = 1
            attributes = dict(POSITION=add(xyz, 'VEC3'), NORMAL=add(normals, 'VEC3'),
                              TEXCOORD_0=add(read(attrs['TEXCOORD_0']), 'VEC2'),
                              JOINTS_0=add(weights * owner[i], 'VEC4', True),
                              WEIGHTS_0=add(weights, 'VEC4'))
            prims.append(dict(attributes=attributes, material=p['material'],
                              indices=add(tri.reshape(-1, 1), 'SCALAR', True)))

    skin = dict(joints=list(range(len(nodes))), skeleton=0,
                inverseBindMatrices=add(inverse, 'MAT4'))
    nodes.append(dict(name='SK_' + name, mesh=0, skin=0))
    clips = []

    def clip(label, seconds, tracks):
        samplers, channels = [], []
        for joint, axis, degrees in tracks:
            times = np.linspace(0, seconds, len(degrees))[:, None]
            half = np.radians(degrees) / 2
            q = np.zeros((len(times), 4))
            q[:, axis], q[:, 3] = np.sin(half), np.cos(half)
            channels.append(dict(sampler=len(samplers), target=dict(node=joint, path='rotation')))
            samplers.append(dict(input=add(times, 'SCALAR'), output=add(q, 'VEC4')))
        clips.append(dict(name=label, samplers=samplers, channels=channels))

    clip('Idle', 2.4, [(3, 0, [0, -2, 0]), (6, 0, [0, 3, 0]), (5, 0, [0, -4, 0])])
    clip('Walk', .8, [(1, 0, [0, 23, 0, -23, 0]), (2, 0, [0, -23, 0, 23, 0]),
                      (4, 0, [0, -12, 0, 12, 0]), (5, 0, [0, 12, 0, -12, 0])])
    clip('Strike', .6, [(3, 1, [0, 18, -24, -12, 0]), (5, 0, [0, -55, 16, 8, 0]),
                        (7, 0, [0, -15, 66, 48, 0])])
    clip('Cast', 1, [(4, 0, [0, -43, -70, -45, 0]), (5, 0, [0, -30, -47, -30, 0]),
                     (7, 0, [0, 25, 65, 45, 0]), (6, 0, [0, -12, 7, 4, 0])])
    clip('Hit', .4, [(3, 0, [0, -16, -6, 0]), (6, 0, [0, -8, 5, 0])])
    doc = dict(asset=dict(version='2.0'), scene=0, scenes=[dict(nodes=[0, len(nodes)-1])],
               nodes=nodes, meshes=[dict(primitives=prims)], materials=src['materials'],
               skins=[skin], animations=clips, buffers=[dict(byteLength=len(data))],
               bufferViews=views, accessors=acc)
    js = json.dumps(doc, separators=(',', ':')).encode()
    body = chunk(js + b' ' * (-len(js) % 4), b'JSON') + chunk(data, b'BIN\0')
    dest = out / ('SK_' + name + '.glb')
    dest.write_bytes(struct.pack('<4sII', b'glTF', 2, len(body)+12) + body)
    print(dest, len(origins), 'bones', len(prims), 'parts')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--source', type=Path, default=Path('Art/Characters'))
    parser.add_argument('--out', type=Path, default=Path('Saved/RigLab'))
    args = parser.parse_args()
    args.out.mkdir(exist_ok=True, parents=True)
    for cls in PARTS:
        build(args.source / (cls + '.glb'), args.out)
