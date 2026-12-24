"""Turns a rigged, animated 3D character into the file the game reads.

    python Tools/build_models.py knight

Art/Characters/Rigged/<class>.glb becomes RawAssets/Models/<class>.mdl and .png. A class with a model uses it on the board in
place of its painted puppet; delete the .mdl to go back. Needs numpy, Pillow and meshoptimizer, plus gcc for the status page figure.

The model: Y up, facing +Z, soles at 0, one skin, one painting, plain colours for the rest. Its clips are matched by name.
"""
import ctypes
import io
import json
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

import meshoptimizer
import numpy as np
from PIL import Image

ROOT = Path(__file__).resolve().parent.parent
FPS = 30
HEAD = 1.22  # the rest of the cast has storybook proportions, so the head and its hat grow to match
CHIN = 13  # degrees
DETAIL = .3  # share of the triangles to keep; characters are a few hundred pixels tall and skinned on the CPU
# the game's actions, in the order of ESFClip in SFModel.h
CLIPS = ["Breathe", "Run", "Guard", "Cut", "Heal", "Recoil", "Jump", "Weak", "Cheer"]
TYPES = {5121: np.uint8, 5123: np.uint16, 5125: np.uint32, 5126: np.float32}
WIDTH = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4, "MAT4": 16}


class Glb:
    def __init__(self, path):
        raw = path.read_bytes()
        n = struct.unpack("<I", raw[12:16])[0]
        self.j, self.b = json.loads(raw[20:20 + n]), raw[28 + n:]

    def read(self, i):
        a = self.j["accessors"][i]
        v = self.j["bufferViews"][a["bufferView"]]
        w, t = WIDTH[a["type"]], TYPES[a["componentType"]]
        assert v.get("byteStride", w * t().nbytes) == w * t().nbytes, "interleaved buffers aren't supported"
        return np.frombuffer(self.b, t, a["count"] * w, v.get("byteOffset", 0) + a.get("byteOffset", 0)).reshape(a["count"], w)

    def blob(self, view):
        v = self.j["bufferViews"][view]
        return self.b[v.get("byteOffset", 0):v.get("byteOffset", 0) + v["byteLength"]]


def quat(q):
    x, y, z, w = q / np.linalg.norm(q)
    m = np.eye(4)
    m[:3, :3] = [[1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)],
                 [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)],
                 [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)]]
    return m


def turn(axis, deg):
    h = np.radians(deg) / 2
    return np.append(np.eye(3)["xyz".index(axis)] * np.sin(h), np.cos(h))


def qmul(a, b):
    ax, ay, az, aw = a
    bx, by, bz, bw = b
    return np.array([aw * bx + ax * bw + ay * bz - az * by, aw * by - ax * bz + ay * bw + az * bx,
                     aw * bz + ax * by - ay * bx + az * bw, aw * bw - ax * bx - ay * by - az * bz])


class Model:
    def __init__(self, path):
        g = self.g = Glb(path)
        j = g.j
        skin = j["skins"][0]
        self.joints = skin["joints"]
        self.ib = g.read(skin["inverseBindMatrices"]).reshape(-1, 4, 4).transpose(0, 2, 1).astype(float)
        self.name = {n.get("name"): i for i, n in enumerate(j["nodes"])}
        self.parent = {c: i for i, n in enumerate(j["nodes"]) for c in n.get("children", [])}
        self.order = []
        todo = [i for i in self.joints if i not in self.parent]
        while todo:
            i = todo.pop(0)
            self.order.append(i)
            todo += j["nodes"][i].get("children", [])
        head = self.name["head"]
        self.crown = {i for i in self.joints if i == head or self.under(i, head)}
        pos, uv, col, jn, wt, tri = [], [], [], [], [], []
        base = 0
        for node in j["nodes"]:
            if "mesh" not in node:
                continue
            for p in j["meshes"][node["mesh"]]["primitives"]:
                a = p["attributes"]
                v, faces = g.read(a["POSITION"]), g.read(p["indices"]).astype(np.uint32).ravel()
                few = np.zeros_like(faces)
                n = meshoptimizer.simplify(few, faces, v, target_index_count=int(len(faces) * DETAIL) // 3 * 3, target_error=.02)
                faces = few[:n]
                used, faces = np.unique(faces, return_inverse=True)
                v = v[used]
                m = j["materials"][p["material"]]["pbrMetallicRoughness"]
                painted = "baseColorTexture" in m
                pos.append(v)
                uv.append(g.read(a["TEXCOORD_0"])[used] if painted else np.zeros((len(v), 2), np.float32))
                rgb = np.ones(3) if painted else np.array(m["baseColorFactor"][:3])
                col.append(np.tile(np.append(rgb, 1. if painted else 0.), (len(v), 1)))
                jn.append(g.read(a["JOINTS_0"])[used])
                wt.append(g.read(a["WEIGHTS_0"])[used])
                tri.append(faces.reshape(-1, 3).astype(np.int32) + base)
                base += len(v)
        self.pos, self.uv, self.col, self.jn, self.wt, self.tri = (np.concatenate(x) for x in (pos, uv, col, jn, wt, tri))
        self.wt = self.wt / self.wt.sum(1, keepdims=True)
        img = j["images"][j["textures"][0]["source"]]
        self.tex = Image.open(io.BytesIO(g.blob(img["bufferView"]))).convert("RGBA")

    def under(self, i, top):
        while i in self.parent:
            i = self.parent[i]
            if i == top:
                return True
        return False

    def clip(self, name):
        """Per frame, each joint's local (translation, rotation)."""
        a = next(x for x in self.g.j["animations"] if x["name"] == name)
        tracks, end = {}, 0.
        for c in a["channels"]:
            s = a["samplers"][c["sampler"]]
            t = self.g.read(s["input"]).ravel()
            end = max(end, float(t[-1]))
            tracks[c["target"]["node"], c["target"]["path"]] = (t, self.g.read(s["output"]).astype(float))
        out = []
        for f in range(round(end * FPS) + 1):
            pose = {}
            for i in self.joints:
                n = self.g.j["nodes"][i]
                tr, ro = np.array(n.get("translation", [0, 0, 0]), float), np.array(n.get("rotation", [0, 0, 0, 1]), float)
                for path in ("translation", "rotation"):
                    if (i, path) in tracks:
                        t, v = tracks[i, path]
                        k = min(max(np.searchsorted(t, f / FPS) - 1, 0), len(t) - 2)
                        u = np.clip((f / FPS - t[k]) / (t[k + 1] - t[k]), 0, 1)
                        b = v[k + 1] if path == "translation" or v[k] @ v[k + 1] >= 0 else -v[k + 1]
                        val = v[k] * (1 - u) + b * u
                        if path == "translation":
                            tr = val
                        else:
                            ro = val
                pose[i] = (tr, ro)
            out.append(pose)
        return out

    def bend(self, pose, **angles):
        """The pose with some joints turned further: joint='x30' or 'x30 z-10'."""
        pose = dict(pose)
        for joint, spec in angles.items():
            i = self.name[joint]
            t, r = pose[i]
            for s in spec.split():
                r = qmul(r, turn(s[0], float(s[1:])))
            pose[i] = (t, r)
        return pose

    def skin(self, pose):
        """Skinning matrices for a pose, 3 x 4 a joint."""
        world, grow = {}, np.diag([HEAD, HEAD, HEAD, 1.])
        for i in self.order:
            t, r = pose[i]
            m = quat(r)
            m[:3, 3] = t
            if i in self.crown and self.parent[i] not in self.crown:
                m = m @ grow
            world[i] = world[self.parent[i]] @ m if i in self.parent else m
        return np.stack([(world[i] @ self.ib[k])[:3] for k, i in enumerate(self.joints)])

    def clips(self):
        """Every action the game needs, as skinning matrices. Two are made here from the idle clip."""
        out = {}
        breathe = self.clip("Breathe")
        for name in CLIPS:
            if name == "Weak":  # down on one knee, leaning on the shield
                poses = [self.bend(p, hips="x6", spine="x16", chest="x10", neck="x10", thighL="x-84", shinL="x92", footL="x-8", thighR="x8", shinR="x88",
                                   footR="x30", upperR="x-12", foreR="x-14") for p in breathe]
            elif name == "Cheer":  # the sword held high, bobbing
                top = self.clip("Heal")[round(1.1 * FPS)]
                poses = [self.bend(top, upperR=f"x{-7 * np.sin(k / len(breathe) * 4 * np.pi):.2f}", head=f"x{-5 + 3 * np.sin(k / len(breathe) * 4 * np.pi):.2f}")
                         for k in range(len(breathe))]
            else:
                poses = self.clip(name)
            # the camera looks down from above, so the chin comes up to keep the face in view
            out[name] = np.stack([self.skin(self.bend(p, neck=f"x-{CHIN}")) for p in poses]).astype(np.float32)
        return out

    def posed(self, mats):
        v = np.concatenate([self.pos, np.ones((len(self.pos), 1))], 1)
        out = np.zeros((len(v), 3))
        for k in range(4):
            out += np.einsum("nij,nj->ni", mats[self.jn[:, k]], v) * self.wt[:, k:k + 1]
        return out


RASTER = r"""
#include <math.h>
#define E(ax,ay,bx,by,px,py) (((bx)-(ax))*((py)-(ay))-((by)-(ay))*((px)-(ax)))
void draw(int nt,const int*tri,const float*p,const float*uv,const float*col,const float*lit,const unsigned char*tex,int tw,int th,int w,int h,float*z,unsigned char*out,int ink){
 for(int t=0;t<nt;++t){int a=tri[t*3],b=tri[t*3+1],c=tri[t*3+2];float ax=p[a*3],ay=p[a*3+1],bx=p[b*3],by=p[b*3+1],cx=p[c*3],cy=p[c*3+1];
  float ar=E(ax,ay,bx,by,cx,cy);if(fabsf(ar)<1e-6f)continue;
  int x0=floorf(fminf(ax,fminf(bx,cx))),x1=ceilf(fmaxf(ax,fmaxf(bx,cx))),y0=floorf(fminf(ay,fminf(by,cy))),y1=ceilf(fmaxf(ay,fmaxf(by,cy)));
  if(x0<0)x0=0;if(y0<0)y0=0;if(x1>=w)x1=w-1;if(y1>=h)y1=h-1;
  for(int y=y0;y<=y1;++y)for(int x=x0;x<=x1;++x){float px=x+.5f,py=y+.5f,u=E(bx,by,cx,cy,px,py)/ar,v=E(cx,cy,ax,ay,px,py)/ar,q=1-u-v;
   if(u<0||v<0||q<0)continue;float d=u*p[a*3+2]+v*p[b*3+2]+q*p[c*3+2];int o=y*w+x;if(d<=z[o])continue;z[o]=d;float s[3];
   if(ink){s[0]=.09f;s[1]=.05f;s[2]=.05f;}
   else{float l=u*lit[a]+v*lit[b]+q*lit[c];
    if(col[a*4+3]>.5f){int tx=(u*uv[a*2]+v*uv[b*2]+q*uv[c*2])*tw,ty=(u*uv[a*2+1]+v*uv[b*2+1]+q*uv[c*2+1])*th;tx=tx<0?0:tx>=tw?tw-1:tx;ty=ty<0?0:ty>=th?th-1:ty;for(int k=0;k<3;++k)s[k]=tex[(ty*tw+tx)*4+k]/255.f*l;}
    else for(int k=0;k<3;++k)s[k]=powf(col[a*4+k],1/2.2f)*l;}
   for(int k=0;k<3;++k)out[o*4+k]=(unsigned char)(fminf(1,fmaxf(0,s[k]))*255);out[o*4+3]=255;}}}
"""


def raster():
    d = Path(tempfile.mkdtemp())
    (d / "r.c").write_text(RASTER)
    subprocess.run(["gcc", "-O3", "-ffast-math", "-shared", "-fPIC", "-o", str(d / "r.so"), str(d / "r.c"), "-lm"], check=True)
    return ctypes.CDLL(str(d / "r.so")).draw


def render(m, draw, mats, yaw, size, foot, px, pitch=8., scale=2):
    """The way the game draws it: soft light and an ink outline."""
    v = m.posed(mats)
    v[:, 1] -= v[:, 1].min()
    y, p = np.radians(yaw), np.radians(pitch)
    x, z = v[:, 0] * np.cos(y) + v[:, 2] * np.sin(y), v[:, 2] * np.cos(y) - v[:, 0] * np.sin(y)
    s = size * scale
    k = px * scale
    pt = np.stack([s / 2 + x * k, s - foot * scale - (v[:, 1] * np.cos(p) - z * np.sin(p)) * k, (v[:, 1] * np.sin(p) + z * np.cos(p)) * k], 1)
    n = np.zeros_like(pt)
    f = np.cross(pt[m.tri[:, 1]] - pt[m.tri[:, 0]], pt[m.tri[:, 2]] - pt[m.tri[:, 0]])
    for c in range(3):
        np.add.at(n, m.tri[:, c], f)
    n /= np.linalg.norm(n, axis=1, keepdims=True) + 1e-9
    n[n[:, 2] < 0] *= -1
    lit = .72 + .3 * np.clip(n @ (np.array([-.45, -.64, .62]) / 1.0), 0, 1)
    flat = n[:, :2] / (np.linalg.norm(n[:, :2], axis=1, keepdims=True) + 1e-9)
    out, zb = np.zeros((s, s, 4), np.uint8), np.full((s, s), -1e9, np.float32)
    tex = np.asarray(m.tex)
    P = lambda a, t: np.ascontiguousarray(a, t).ctypes.data_as(ctypes.c_void_p)
    keep = [np.ascontiguousarray(a, t) for a, t in ((m.tri, np.int32), (pt, np.float32), (m.uv, np.float32), (m.col, np.float32), (lit, np.float32), (tex, np.uint8))]
    a = [k_.ctypes.data_as(ctypes.c_void_p) for k_ in keep]
    outline = np.ascontiguousarray(np.concatenate([pt[:, :2] + flat * .010 * k, pt[:, 2:] - .035 * k], 1), np.float32)
    zp, op = zb.ctypes.data_as(ctypes.c_void_p), out.ctypes.data_as(ctypes.c_void_p)
    draw(len(m.tri), a[0], outline.ctypes.data_as(ctypes.c_void_p), a[2], a[3], a[4], a[5], tex.shape[1], tex.shape[0], s, s, zp, op, 1)
    draw(len(m.tri), a[0], a[1], a[2], a[3], a[4], a[5], tex.shape[1], tex.shape[0], s, s, zp, op, 0)
    im = Image.fromarray(out).convert("RGBa").resize((size, size), Image.BOX).convert("RGBA")
    return im


def main():
    for cls in sys.argv[1:] or ["knight"]:
        m = Model(ROOT / f"Art/Characters/Rigged/{cls}.glb")
        clips = m.clips()
        top = np.isin(m.jn[:, 0], [m.joints.index(m.name.get("helm", m.name["head"]))])
        m.tall = float(m.posed(clips["Breathe"][0])[top, 1].max())  # soles to crown, without the plume
        out = ROOT / "RawAssets/Models"
        out.mkdir(exist_ok=True)
        with open(out / f"{cls}.mdl", "wb") as f:
            f.write(b"MDL1" + struct.pack("<5if", len(m.pos), len(m.tri), len(m.joints), len(CLIPS), FPS, m.tall))
            f.write(struct.pack(f"<{len(CLIPS)}i", *(len(clips[c]) for c in CLIPS)))
            v = np.zeros(len(m.pos), np.dtype([("p", "<3f4"), ("uv", "<2f4"), ("w", "<4f4"), ("c", "<4f4"), ("j", "u1", 4)]))
            v["p"], v["uv"], v["w"], v["c"], v["j"] = m.pos, m.uv, m.wt, m.col, m.jn
            f.write(v.tobytes() + m.tri.astype("<i4").tobytes())
            for c in CLIPS:
                f.write(clips[c].astype("<f4").tobytes())
        m.tex.convert("RGB").save(out / f"{cls}.png")
        # the status page's breathing figure: 4 x 2 cells of 560, feet 40 from the bottom, a knight 415 tall
        draw, sheet = raster(), Image.new("RGBA", (4 * 560, 2 * 560))
        idle = clips["Breathe"]
        for k in range(8):
            sheet.paste(render(m, draw, idle[k * (len(idle) - 1) // 8], 24, 560, 40, 415 / m.tall), (k % 4 * 560, k // 4 * 560))
        sheet.save(ROOT / f"RawAssets/Figures/{cls}.png")
        print(cls, len(m.pos), "vertices", len(m.tri), "triangles", {c: len(clips[c]) for c in CLIPS}, (out / f"{cls}.mdl").stat().st_size)


if __name__ == "__main__":
    main()
