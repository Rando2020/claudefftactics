"""Rig the character drawings: turnaround sheet in, posable 2.5D puppet out.

    python Tools/build_puppets.py            # every class
    python Tools/build_puppets.py knight     # just one

RawAssets/Concepts/<class>_turnaround.png holds a front, side and back view. The front and back drawings become the two
halves of a rounded 3D body (thick in the middle, meeting at the outline), bound to a small skeleton: RIGS below, joints in
sheet pixels of the FRONT view. Output, per class:
    RawAssets/Puppets/<class>.png   the drawings at full resolution, front left, back right
    RawAssets/Puppets/<class>.pup   mesh, skin weights, joints and weapon (layout in Source/Splatfall/SFPuppet.cpp)
    RawAssets/Figures/<class>.png   eight idle frames for the status page
The game poses the skeleton itself (SFPuppet.cpp). angles() here is only used for the idle figures.
"""
import os
import struct
import sys
import numpy as np
import cv2
from scipy.spatial import Delaunay

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "RawAssets")
CELL = 560         # status page figures
FOOT = 40
YAW, PITCH = 26.0, 8.0
HEAD, WIDE, DEEP = 1.2, 1.12, 1.0  # head size, breadth and depth against the drawing
STEP = 11          # mesh spacing in drawing pixels

# joints: shoulder, elbow, hand / hip, knee, ankle for the image-left and image-right side; neck; hem = robe bottom (None = no robe)
RIGS = {
    "ranger": dict(armr=[27, 36, 39, 85], h=88, arms=[[(207, 268), (190, 384), (166, 532)], [(405, 268), (424, 384), (446, 532)]],
                   legs=[[(261, 502), (239, 680), (219, 939)], [(352, 502), (365, 680), (380, 939)]], neck=(306, 178), hem=None, skirt=522, weapon="bow"),
    "knight": dict(armr=[26, 30, 36, 90], h=88, arms=[[(196, 290), (190, 430), (165, 590)], [(412, 290), (424, 430), (442, 590)]],
                   legs=[[(240, 660), (232, 800), (215, 965)], [(365, 660), (372, 800), (390, 965)]], neck=(303, 238), hem=None, skirt=700, weapon="sword"),
    "mage": dict(armr=[26, 40, 84, 120], h=92, arms=[[(214, 300), (194, 430), (150, 530)], [(424, 300), (444, 430), (488, 530)]],
                 legs=[[(278, 640), (276, 850), (270, 980)], [(344, 640), (346, 850), (350, 980)]], neck=(320, 205), hem=822, skirt=822, weapon="staff"),
    "cleric": dict(armr=[26, 44, 84, 120], h=86, arms=[[(236, 262), (208, 380), (164, 486)], [(416, 262), (440, 380), (486, 486)]],
                   legs=[[(296, 640), (296, 860), (292, 976)], [(356, 640), (356, 860), (360, 976)]], neck=(324, 185), hem=838, skirt=838, weapon="mace"),
    "goblin": dict(armr=[26, 34, 44, 80], h=72, arms=[[(196, 356), (150, 516), (114, 646)], [(372, 356), (412, 516), (444, 646)]],
                   legs=[[(234, 640), (206, 776), (170, 960)], [(334, 640), (362, 776), (386, 960)]], neck=(280, 290), hem=None, skirt=650, weapon="dagger"),
    "brute": dict(armr=[46, 52, 62, 130], h=104, arms=[[(120, 300), (90, 452), (80, 640)], [(448, 300), (480, 452), (490, 640)]],
                  legs=[[(200, 640), (190, 790), (165, 970)], [(370, 640), (380, 790), (405, 970)]], neck=(284, 172), hem=None, skirt=700, weapon="club"),
    "hexer": dict(armr=[26, 36, 56, 110], h=88, arms=[[(228, 252), (204, 392), (160, 512)], [(400, 252), (424, 392), (464, 512)]],
                  legs=[[(270, 640), (246, 790), (236, 975)], [(352, 640), (372, 790), (392, 975)]], neck=(314, 150), hem=740, skirt=760, weapon="darkstaff"),
}


def cut_views(path):
    """Background to alpha, then the three figures left to right."""
    img = cv2.imread(path)[:, :, ::-1].astype(np.uint8)
    near = (img.min(axis=2) >= 243).astype(np.uint8)
    n, lab, stats, _ = cv2.connectedComponentsWithStats(near, connectivity=4)
    border = set(np.unique(np.concatenate([lab[0], lab[-1], lab[:, 0], lab[:, -1]]))) - {0}
    bg = np.isin(lab, list(border))
    for i in range(1, n):  # gaps enclosed by arms and legs
        if i not in border and stats[i, 4] > 45 and img[lab == i].mean() > 250:
            bg |= lab == i
    alpha = (~bg).astype(np.uint8)
    n, lab, stats, _ = cv2.connectedComponentsWithStats(cv2.dilate(alpha, np.ones((5, 5), np.uint8)))
    big = sorted([i for i in range(1, n) if stats[i, 4] > 20000], key=lambda i: stats[i, 0])[:3]
    return img, [((lab == i) & (alpha > 0)) for i in big]


def solidify(img, mask, edge=5):
    """Push interior colour out over the drawn outline, so the outline doesn't smear when the form turns."""
    inner = cv2.erode(mask.astype(np.uint8), cv2.getStructuringElement(cv2.MORPH_ELLIPSE, (2 * edge + 1, 2 * edge + 1)))
    _, lab = cv2.distanceTransformWithLabels((1 - inner).astype(np.uint8), cv2.DIST_L2, 5, labelType=cv2.DIST_LABEL_PIXEL)
    ys, xs = np.nonzero(inner)
    lut = np.zeros((lab.max() + 1, 3), np.uint8)
    lut[lab[ys, xs]] = img[ys, xs]
    out = img.copy()
    hole = mask & (inner == 0)
    out[hole] = lut[lab[hole]]
    return out


def inflate(mask, cap):
    d = cv2.distanceTransform(mask.astype(np.uint8), cv2.DIST_L2, 5)
    d = np.minimum(d, cap)
    z = np.sqrt(np.maximum(2 * d * cap - d * d, 0)) * DEEP
    return cv2.GaussianBlur(z, (0, 0), 4) * mask


def seg_dist(P, a, b):
    ab = b - a
    t = np.clip(((P - a) @ ab) / max(ab @ ab, 1e-6), 0, 1)
    return np.linalg.norm(P - (a + t[:, None] * ab), axis=1)


def smooth(e0, e1, x):
    t = np.clip((x - e0) / (e1 - e0), 0, 1)
    return t * t * (3 - 2 * t)


class Puppet:
    def __init__(self, cls):
        self.rig = r = RIGS[cls]
        img, views = cut_views(os.path.join(ROOT, "Concepts", cls + "_turnaround.png"))
        front, side, back = views
        ys = np.nonzero(front.any(axis=1))[0]
        self.top, self.bot = ys[0], ys[-1]
        self.scale = r["h"] / 88 * 415 / (self.bot - self.top)
        legs = r["legs"]
        self.cx = (legs[0][0][0] + legs[1][0][0]) / 2
        bx = np.nonzero(back[int(self.top + (self.bot - self.top) * .45)])[0]
        bcx = (bx[0] + bx[-1]) / 2
        sw = np.nonzero(side.any(axis=0))[0]
        cap = max(30, (sw[-1] - sw[0]) * .24)
        pts, cols, self.sheets = [], [], []
        for view, sgn, c in ((front, 1, self.cx), (back, -1, bcx)):
            z = inflate(view, cap)
            col = solidify(img, view)
            yy, xx = np.nonzero(view)
            pts.append(np.stack([(xx - c) * sgn, self.bot - yy.astype(float), z[yy, xx] * sgn], 1))
            cols.append(col[yy, xx])
            self.sheets.append((view, sgn, c, z, img))
        self.sgn = np.concatenate([np.full(len(q), g) for q, g in zip(pts, (1, -1))])
        self.P = np.concatenate(pts).astype(np.float64)
        self.C = np.concatenate(cols).astype(np.float32)
        self.bind()

    def J(self, p):
        return np.array([p[0] - self.cx, self.bot - p[1], 0.0])

    def bind(self):
        r, P = self.rig, self.P
        flat = P * np.array([1, 1, 0])
        self.w = {}
        neck = self.J(r["neck"])
        body = np.ones(len(P))
        for s in (0, 1):
            sh, el, ha = (self.J(p) for p in r["arms"][s])
            far = ha + (ha - el) * .35
            sgn = -1 if s == 0 else 1
            da = np.minimum(seg_dist(flat, sh, el), seg_dist(flat, el, far))
            # torso side of the arm: distance to the spine line at the hips/shoulder width
            half = abs(sh[0]) * .82
            out = P[:, 0] * sgn
            wa = smooth(half - 6, half + 14, out + smooth(sh[1] - 40, sh[1] - 200, P[:, 1]) * 14) * smooth(sh[1] + 70, sh[1] + 20, P[:, 1])
            low = ha[1] - (el[1] - ha[1]) * .75
            wa *= smooth(low - 40, low, P[:, 1]) * (da < 130)
            # below the hands only what hangs on the arm line counts (robe skirts stay with the body)
            lim = np.interp(P[:, 1], [low, ha[1], el[1], sh[1]], r["armr"])
            wa *= smooth(lim + 8, lim - 4, da)
            # the arm tears cleanly off the clothes beside it; only the shoulder itself blends
            near = smooth(150, 40, sh[1] - P[:, 1])
            wa = np.where(wa > .5, 1.0, 0.0) * (1 - near) + wa * near
            self.w["arm%d" % s] = wa
            self.w["fore%d" % s] = wa * smooth(el[1] + 26, el[1] - 26, P[:, 1])
            body = body * (1 - wa)
        self.w["head"] = smooth(neck[1] - 14, neck[1] + 14, P[:, 1]) * body
        hem = self.bot - r["skirt"]
        legs = smooth(hem + 26, hem - 16, P[:, 1]) * body
        for s in (0, 1):
            side = P[:, 0] < 0 if s == 0 else P[:, 0] >= 0
            kn = self.J(r["legs"][s][1])
            self.w["leg%d" % s] = legs * side
            self.w["shin%d" % s] = legs * side * smooth(kn[1] + 24, kn[1] - 24, P[:, 1])
        self.w["skirt"] = body * smooth(self.J(r["legs"][0][0])[1] + 40, hem, P[:, 1]) * (1 - legs)

    @staticmethod
    def rot(ax, ay, az):
        ax, ay, az = np.radians([ax, ay, az])
        cx, sx, cy, sy, cz, sz = np.cos(ax), np.sin(ax), np.cos(ay), np.sin(ay), np.cos(az), np.sin(az)
        X = np.array([[1, 0, 0], [0, cx, -sx], [0, sx, cx]])
        Y = np.array([[cy, 0, sy], [0, 1, 0], [-sy, 0, cy]])
        Z = np.array([[cz, -sz, 0], [sz, cz, 0], [0, 0, 1]])
        return Y @ Z @ X

    def pose(self, a):
        """a: joint angles in degrees. arm = (swing forward, spread out), fore = bend, leg = swing forward, shin = bend back."""
        P = self.P.copy()
        a = dict(REST, **a)
        W = weapon(self.rig["weapon"], (self.bot - self.top) / 1000.0)
        r = self.rig
        hips = self.J(((r["legs"][0][0][0] + r["legs"][1][0][0]) / 2, r["legs"][0][0][1]))

        def turn(Q, w, R, piv):
            return Q + w[:, None] * ((Q - piv) @ R.T + piv - Q)

        for s in (0, 1):
            hip, kn, an = (self.J(p) for p in r["legs"][s])
            Rl = self.rot(-a["leg"][s], 0, 0)
            Rs = self.rot(a["shin"][s], 0, 0)
            P = turn(P, self.w["shin%d" % s], Rs, kn)
            P = turn(P, self.w["leg%d" % s], Rl, hip)
        if a["sway"]:
            P = turn(P, self.w["skirt"] * .6, self.rot(a["sway"], 0, 0), hips)
        neck = self.J(r["neck"])
        P = P + self.w["head"][:, None] * (P - neck) * (HEAD - 1)
        P = turn(P, self.w["head"], self.rot(a["head"], a["look"], 0), neck)
        Wp, Wc = W
        for s in (0, 1):
            sg = -1 if s == 0 else 1
            sh, el, ha = (self.J(p) for p in r["arms"][s])
            Rf = self.rot(-a["fore"][s], 0, 0)
            Ra = self.rot(0, 0, sg * a["arm"][s][1]) @ self.rot(-a["arm"][s][0], 0, 0)
            if s == 0:  # the weapon sits in the character's right hand (image left)
                up = a["tilt"] + a["arm"][0][0] + a["fore"][0]  # tilt is the weapon's lean in the world: 0 upright, 90 level
                Wp = (Wp @ self.rot(up, 0, a["roll"]).T) + ha + np.array([0, 0, 10])
                Wp = (Wp - el) @ Rf.T + el
                Wp = (Wp - sh) @ Ra.T + sh
            P = turn(P, self.w["fore%d" % s], Rf, el)
            P = turn(P, self.w["arm%d" % s], Ra, sh)
        # torso: everything above the hips leans and twists together
        up = smooth(hips[1] - 30, hips[1] + 60, P[:, 1])
        arms = np.clip(self.w["arm0"] + self.w["arm1"], 0, 1)
        up = np.maximum(up, arms)
        Rb = self.rot(a["lean"], a["twist"], 0)
        P = turn(P, up, Rb, hips)
        Wp = (Wp - hips) @ Rb.T + hips
        Q = np.concatenate([P, Wp])
        Q[:, 0] *= WIDE
        Q[:, 1] += a["dy"]
        if a["sink"]:  # kneeling: drop the hips, feet stay on the ground
            k = smooth(0, hips[1], Q[:, 1])
            Q[:, 1] -= k * a["sink"]
        return Q, np.concatenate([self.C, Wc])


def solid(kind, a, b, r, col, n=40000, flat=1.0, taper=1.0):
    """A shaded capsule/blade between a and b, as coloured points."""
    rng = np.random.default_rng(7)
    t = rng.random(n)
    th = rng.random(n) * 2 * np.pi
    a, b = np.array(a, float), np.array(b, float)
    ax = (b - a) / np.linalg.norm(b - a)
    u = np.cross(ax, [0, 0, 1.0]) if abs(ax[2]) < .9 else np.cross(ax, [1.0, 0, 0])
    u /= np.linalg.norm(u)
    v = np.cross(ax, u)
    rad = r * (1 + (taper - 1) * t)
    N = np.cos(th)[:, None] * u + np.sin(th)[:, None] * v
    P = a + t[:, None] * (b - a) + (np.cos(th) * rad)[:, None] * u + (np.sin(th) * rad * flat)[:, None] * v
    L = np.clip(N @ np.array([-.5, .6, .62]), 0, 1)
    if flat < .5:
        L = np.where(np.cos(th) > 0, .95, .5)
    return P, np.clip(np.array(col, float)[None] * (.5 + .62 * L[:, None]), 0, 255)


def ball(c, r, col, n=5000, hot=0.0):
    rng = np.random.default_rng(3)
    N = rng.normal(size=(n, 3))
    N /= np.linalg.norm(N, axis=1)[:, None]
    L = np.clip(N @ np.array([-.45, .65, .6]), 0, 1)[:, None]
    return np.array(c) + N * r, np.clip(np.array(col, float)[None] * (.55 + .55 * L) + hot * 255 * L ** 4, 0, 255)


def bow_segments(wood, gold):
    yield (0, -52, 0), (0, 52, 0), 12, wood
    for sign in (-1, 1):
        start = (0, 52 * sign, 0)
        for height, depth, radius, color in [(76, 0, 16, gold), (150, -14, 12, wood), (230, -56, 10, wood),
                                              (300, -116, 8, wood), (338, -110, 7, gold)]:
            end = (0, height * sign, depth)
            yield start, end, radius, color
            start = end
        yield start, (0, 0, -110), 2, (235, 210, 162)


def weapon(kind, k):
    """Weapons point up (+Y) out of the hand at the origin."""
    steel, gold, wood, dark = (196, 204, 214), (214, 170, 78), (120, 78, 46), (66, 52, 62)
    if kind == "bow":
        parts = [solid("", a, b, r, c, 10000) for a, b, r, c in bow_segments(wood, gold)]
    elif kind == "sword":
        parts = [solid("", (0, 34, 0), (0, 400, 0), 25, steel, 90000, flat=.3), solid("", (0, 395, 0), (0, 440, 0), 25, steel, 5000, flat=.3, taper=.1),
                 solid("", (-62, 28, 0), (62, 28, 0), 13, gold), solid("", (0, -48, 0), (0, 28, 0), 11, wood), ball((0, -58, 0), 17, gold)]
    elif kind == "dagger":
        parts = [solid("", (0, 26, 0), (0, 205, 0), 21, steel, 60000, flat=.3, taper=.35), solid("", (-38, 22, 0), (38, 22, 0), 11, gold), solid("", (0, -36, 0), (0, 22, 0), 12, wood)]
    elif kind == "staff":
        parts = [solid("", (0, -330, 0), (0, 270, 0), 13, wood, 110000), solid("", (0, 240, 0), (0, 285, 0), 22, gold), ball((0, 330, 0), 46, (70, 206, 220), 60000, .6),
                 solid("", (-50, 290, 0), (-32, 385, 0), 9, gold, 4000, taper=.4), solid("", (50, 290, 0), (32, 385, 0), 9, gold, 4000, taper=.4)]
    elif kind == "darkstaff":
        parts = [solid("", (0, -330, 0), (0, 270, 0), 13, dark, 110000), solid("", (0, 240, 0), (0, 280, 0), 20, gold), ball((0, 335, 0), 42, (214, 60, 196), 60000, .6),
                 solid("", (-20, 280, 0), (-74, 375, 0), 11, dark, 4000, taper=.3), solid("", (20, 280, 0), (74, 375, 0), 11, dark, 4000, taper=.3)]
    elif kind == "mace":
        parts = [solid("", (0, -150, 0), (0, 250, 0), 12, gold, 70000), ball((0, 290, 0), 44, (226, 208, 158), 60000, .25), solid("", (0, 330, 0), (0, 385, 0), 13, gold, 4000, taper=.2),
                 solid("", (-66, 290, 0), (66, 290, 0), 11, gold, 6000), solid("", (0, 240, 0), (0, 258, 0), 24, gold)]
    else:  # club
        parts = [solid("", (0, -80, 0), (0, 320, 0), 26, wood, 300000, taper=2.4)]
        for i in range(9):
            t, y = i * 2.4, 170 + (i * 47) % 140
            d = np.array([np.cos(t), 0, np.sin(t)])
            parts.append(solid("", d * 48 + [0, y, 0], d * 96 + [0, y + 10, 0], 14, (206, 198, 178), 9000, taper=.15))
    return np.concatenate([p for p, _ in parts]) * k, np.concatenate([c for _, c in parts]).astype(np.float32)


REST = dict(arm=[(10, 13), (4, 3)], fore=[24, 14], tilt=128, roll=0, leg=[4, -4], shin=[3, 5], head=0, look=0, lean=0, twist=0, dy=0, sink=0, sway=0)


def angles(cls, name, t):
    a = {k: (list(v) if isinstance(v, list) else v) for k, v in REST.items()}
    kind = RIGS[cls]["weapon"]
    robe = RIGS[cls]["hem"] is not None
    pole = kind in ("staff", "darkstaff")
    if kind == "bow":
        a.update(arm=[(18, 26), (6, 3)], fore=[42, 14], tilt=4, roll=14)
    elif pole:
        a.update(arm=[(22, 26), (6, 3)], fore=[34, 14], tilt=-16, roll=46)
    elif kind == "mace":
        a.update(arm=[(10, 24), (6, 3)], fore=[58, 14], tilt=-8, roll=56)
    elif kind == "club":
        a.update(arm=[(14, 10), (6, 2)], fore=[40, 16], tilt=-16, roll=4)
    elif kind == "dagger":
        a.update(arm=[(18, 14), (10, 6)], fore=[50, 40], tilt=64, roll=8)
    if name == "idle":
        b = np.sin(t * 2 * np.pi)
        a["dy"] = b * 5
        a["head"] = -b * 2
        a["arm"] = [(a["arm"][0][0] + b * 3, a["arm"][0][1]), (a["arm"][1][0] - b * 3, a["arm"][1][1] + b * 1.5)]
    elif name == "walk":
        p = t * 2 * np.pi
        s = np.sin(p)
        amp = 24 if robe else 34
        a["leg"] = [amp * s, -amp * s]
        a["shin"] = [max(0, np.cos(p)) * 46 + 4, max(0, -np.cos(p)) * 46 + 4]
        a["arm"] = [(a["arm"][0][0] - s * (8 if pole else 18), a["arm"][0][1]), (s * 30, 4)]
        a["dy"] = abs(np.cos(p)) * 14 - 8
        a["lean"], a["twist"], a["sway"] = 6, s * 8, 8 * s
    elif name == "attack":
        k = int(t)
        a["arm"] = [[(95, 24), (160, 26), (104, 12), (52, 2), (26, 10)][k], [(20, 8), (34, 14), (-14, 14), (-24, 12), (0, 4)][k]]
        a["fore"] = [[60, 60, 18, 8, 24][k], [30, 40, 26, 20, 16][k]]
        a["tilt"] = [-20, -58, 42, 104, 112][k]
        a["roll"] = 0
        a["lean"] = [-6, -13, 17, 22, 9][k]
        a["twist"] = [16, 26, -14, -24, -8][k]
        a["leg"] = [[-6, -10, 10, 14, 6][k], [6, 12, -20, -24, -8][k]] if not robe else [[-4, -6, 6, 8, 3][k], [4, 8, -12, -14, -5][k]]
        a["shin"] = [[6, 8, 4, 4, 4][k], [4, 6, 18, 20, 8][k]]
        a["dy"] = [0, 6, -4, -10, -3][k]
        a["head"] = [0, -6, 2, 4, 2][k]
    elif name == "cast":
        k = int(t)
        a["arm"] = [[(50, 22), (112, 30), (138, 30), (84, 10)][k], [(40, 14), (100, 34), (128, 38), (88, 12)][k]]
        a["fore"] = [[60, 40, 22, 12][k], [66, 46, 24, 10][k]]
        a["tilt"] = [0, -8, -4, 48][k]
        a["roll"] = [30, -58, -54, 0][k]
        a["lean"] = [6, -5, -9, 13][k]
        a["head"] = [8, -6, -12, 4][k]
        a["dy"] = [-4, 4, 10, -2][k]
        a["sway"] = [0, -4, -7, 6][k]
    elif name == "hit":
        a.update(arm=[(44, 30), (36, 30)], fore=[40, 44], tilt=-30, roll=14, lean=-17, twist=12, head=-12, leg=[14, -12], shin=[8, 14], dy=-4)
    elif name == "weak":
        b = t * 3
        a.update(arm=[(40, 16), (30, 4)], fore=[24, 34], tilt=-14 if pole else 164, roll=44 if pole else 6, lean=24 + b, head=14 + b, leg=[36, -22], shin=[58, 62], sink=118 if not robe else 90)
    elif name == "guard":
        a.update(arm=[(62, 4), (58, -4)], fore=[60, 84], tilt=-4, roll=-34, lean=-4, leg=[12, -12], shin=[8, 10], sink=26)
    elif name == "cheer":
        a.update(arm=[(160, 20), (20, 14)], fore=[12, 40], tilt=-4, roll=6, lean=-5, head=-8, dy=6)
    return a


def render(Q, C, yaw, scale, n):
    """The idle figures: the point cloud drawn at full size with an ink outline."""
    V = Q @ Puppet.rot(0, yaw, 0).T
    cp, sp = np.cos(np.radians(PITCH)), np.sin(np.radians(PITCH))
    ss = 2
    x, y, z = V[:, 0], V[:, 1] * cp - V[:, 2] * sp, V[:, 1] * sp + V[:, 2] * cp
    m = n * ss
    k = scale * ss
    img = np.zeros((m, m, 3), np.float32)
    dep = np.full((m, m), -1e9, np.float32)
    o = np.argsort(z, kind="stable")
    for ox in (0, .5):          # the cloud is about as dense as the picture: splat each point twice
        for oy in (0, .5):
            px = np.floor(x[o] * k + m / 2 + ox).astype(int)
            py = np.floor(m - FOOT * ss - y[o] * k + oy).astype(int)
            ok = (px >= 0) & (px < m) & (py >= 0) & (py < m)
            zz = z[o][ok]
            better = zz >= dep[py[ok], px[ok]]
            img[py[ok][better], px[ok][better]] = C[o][ok][better]
            dep[py[ok][better], px[ok][better]] = zz[better]
    k3 = np.ones((3, 3), np.uint8)
    for _ in range(4):
        big = cv2.dilate(dep, k3)
        solid_ = (dep > -1e8).astype(np.uint8)
        hole = ((cv2.morphologyEx(solid_, cv2.MORPH_CLOSE, np.ones((7, 7), np.uint8)) > 0) & (solid_ == 0)) | ((big - dep > 30) & (cv2.erode(big, k3) - dep > 26) & (solid_ > 0))
        ys, xs = np.nonzero(hole)
        P, Pi = np.pad(dep, 1, constant_values=-1e9), np.pad(img, ((1, 1), (1, 1), (0, 0)))
        best = np.stack([P[ys + 1 + dy, xs + 1 + dx] for dy in (-1, 0, 1) for dx in (-1, 0, 1)])
        j = best.argmax(0)
        img[ys, xs] = Pi[ys + j // 3, xs + j % 3]
        dep[ys, xs] = best[j, np.arange(len(j))]
    a = (dep > -1e8).astype(np.uint8)
    cnt, cc, st, _ = cv2.connectedComponentsWithStats(a)
    for i in range(1, cnt):
        if st[i, 4] < 600:
            a[cc == i] = 0
    img = cv2.medianBlur(np.clip(img, 0, 255).astype(np.uint8), 3).astype(np.float32)
    ring = cv2.dilate(a, cv2.getStructuringElement(cv2.MORPH_ELLIPSE, (7, 7)))
    out = np.where(a[..., None] > 0, img, np.array([44, 28, 26], np.float32))
    al = cv2.GaussianBlur(ring.astype(np.float32), (0, 0), .8)
    out = cv2.resize(out * al[..., None], (n, n), interpolation=cv2.INTER_AREA)
    al = cv2.resize(al, (n, n), interpolation=cv2.INTER_AREA)
    return np.dstack([np.clip(out / np.maximum(al, 1e-3)[..., None], 0, 255), al * 255]).astype(np.uint8)


# ---------------------------------------------------------------------------------------------- the mesh for the game
WEIGHTS = ["arm0", "fore0", "arm1", "fore1", "head", "leg0", "shin0", "leg1", "shin1", "skirt"]


def half_mesh(view):
    """Triangles over one drawing: a hexagonal grid inside, points along the outline."""
    m = view.astype(np.uint8)
    pts = []
    cons, _ = cv2.findContours(m, cv2.RETR_CCOMP, cv2.CHAIN_APPROX_NONE)
    for c in cons:
        c = c[:, 0, :].astype(float)
        if len(c) < 30:
            continue
        n = max(8, int(len(c) / (STEP * .72)))
        pts.append(c[np.linspace(0, len(c), n, endpoint=False).astype(int)])
    inner = cv2.erode(m, cv2.getStructuringElement(cv2.MORPH_ELLIPSE, (11, 11)))
    h, w = m.shape
    rows = np.arange(0, h, STEP * .866)
    grid = np.array([(x + (STEP / 2 if i % 2 else 0), y) for i, y in enumerate(rows) for x in np.arange(0, w - STEP, STEP)])
    gi = grid.astype(int)
    pts.append(grid[inner[np.clip(gi[:, 1], 0, h - 1), np.clip(gi[:, 0], 0, w - 1)] > 0])
    V = np.concatenate(pts)
    T = Delaunay(V).simplices
    keep = np.ones(len(T), bool)
    for f in ((1 / 3, 1 / 3, 1 / 3), (.5, .5, 0), (0, .5, .5), (.5, 0, .5)):
        q = (V[T] * np.array(f)[None, :, None]).sum(1).round().astype(int)
        near = cv2.dilate(m, np.ones((3, 3), np.uint8))
        keep &= near[np.clip(q[:, 1], 0, h - 1), np.clip(q[:, 0], 0, w - 1)] > 0
    return V, T[keep]


def tube(a, b, r0, r1, col, flat=1.0, n=10, cap=True):
    a, b = np.array(a, float), np.array(b, float)
    ax = (b - a) / np.linalg.norm(b - a)
    u = np.cross(ax, [0, 0, 1.0]) if abs(ax[2]) < .9 else np.cross(ax, [1.0, 0, 0])
    u /= np.linalg.norm(u)
    v = np.cross(ax, u)
    V, C, T = [], [], []
    stations = [(0, r0 * .55), (0.0, r0), (1.0, r1), (1, r1 * .55)] if cap else [(0, r0), (1, r1)]
    for si, (t, r) in enumerate(stations):
        off = (-r0 * .3 if si == 0 else r1 * .3 if si == len(stations) - 1 else 0) if cap else 0
        for i in range(n):
            th = i * 2 * np.pi / n
            N = np.cos(th) * u + np.sin(th) * v
            V.append(a + (b - a) * t + ax * off + np.cos(th) * r * u + np.sin(th) * r * flat * v)
            L = max(0, N @ np.array([-.5, .6, .62])) if flat > .5 else (.95 if np.cos(th) > 0 else .45)
            C.append(np.clip(np.array(col) * (.56 + .56 * L), 0, 255))
    for si in range(len(stations) - 1):
        for i in range(n):
            p, q = si * n + i, si * n + (i + 1) % n
            T += [(p, q, p + n), (q, q + n, p + n)]
    for base in (0, (len(stations) - 1) * n):
        for i in range(1, n - 1):
            T.append((base, base + i, base + i + 1))
    return np.array(V), np.array(C), np.array(T)


def orb(c, r, col, hot=0.0, n=14):
    V, C, T = [], [], []
    for i in range(n // 2 + 1):
        for j in range(n):
            f, th = np.pi * i / (n // 2), 2 * np.pi * j / n
            N = np.array([np.sin(f) * np.cos(th), np.cos(f), np.sin(f) * np.sin(th)])
            V.append(np.array(c) + N * r)
            L = max(0, N @ np.array([-.45, .65, .6]))
            C.append(np.clip(np.array(col) * (.6 + .5 * L) + hot * 255 * L ** 4, 0, 255))
    for i in range(n // 2):
        for j in range(n):
            p, q = i * n + j, i * n + (j + 1) % n
            T += [(p, q, p + n), (q, q + n, p + n)]
    return np.array(V), np.array(C), np.array(T)


def weapon_mesh(kind, k):
    """The same shapes as weapon(), as surfaces."""
    steel, gold, wood, dark = (206, 214, 226), (222, 178, 84), (126, 82, 48), (70, 56, 68)
    if kind == "bow":
        parts = [tube(a, b, r, r, c) for a, b, r, c in bow_segments(wood, gold)]
    elif kind == "sword":
        parts = [tube((0, 34, 0), (0, 390, 0), 27, 22, steel, .3), tube((0, 390, 0), (0, 440, 0), 22, 2, steel, .3, cap=False), tube((-66, 28, 0), (66, 28, 0), 13, 13, gold),
                 tube((0, -48, 0), (0, 28, 0), 11, 11, wood), orb((0, -58, 0), 18, gold)]
    elif kind == "dagger":
        parts = [tube((0, 26, 0), (0, 160, 0), 22, 18, steel, .3), tube((0, 160, 0), (0, 210, 0), 18, 2, steel, .3, cap=False), tube((-40, 22, 0), (40, 22, 0), 11, 11, gold), tube((0, -36, 0), (0, 22, 0), 12, 12, wood)]
    elif kind in ("staff", "darkstaff"):
        d = kind == "darkstaff"
        w, c = (dark, (222, 70, 204)) if d else (wood, (80, 212, 226))
        s = 1 if d else -1
        parts = [tube((0, -330, 0), (0, 270, 0), 13, 13, w), tube((0, 240, 0), (0, 285, 0), 22, 22, gold), orb((0, 330, 0), 46, c, .55)]
        for g in (-1, 1):
            parts.append(tube((g * 24, 278, 0), (g * (72 if d else 58), 330, 0), 11, 9, w if d else gold))
            parts.append(tube((g * (72 if d else 58), 330, 0), (g * (62 if d else 34), 395, 0), 9, 2, w if d else gold, cap=False))
    elif kind == "mace":
        parts = [tube((0, -150, 0), (0, 250, 0), 12, 12, gold), orb((0, 290, 0), 46, (232, 214, 164), .25), tube((0, 330, 0), (0, 390, 0), 14, 2, gold, cap=False),
                 tube((-70, 290, 0), (70, 290, 0), 11, 11, gold), tube((0, 240, 0), (0, 258, 0), 24, 24, gold)]
    else:
        parts = [tube((0, -80, 0), (0, 320, 0), 26, 62, wood, n=14)]
        for i in range(9):
            t, y = i * 2.4, 170 + (i * 47) % 140
            d = np.array([np.cos(t), 0, np.sin(t)])
            parts.append(tube(d * 46 + [0, y, 0], d * 96 + [0, y + 10, 0], 14, 2, (214, 206, 186), cap=False, n=7))
    V, C, T, b = [], [], [], 0
    for v, c, t in parts:
        n = np.cross(v[t[:, 1]] - v[t[:, 0]], v[t[:, 2]] - v[t[:, 0]])
        out = (n * (v[t].mean(1) - v.mean(0))).sum(1) > 0
        t = np.where(out[:, None], t[:, ::-1], t)  # wound the same way as the body
        V.append(v); C.append(c); T.append(t + b)
        b += len(v)
    return np.concatenate(V) * k, np.concatenate(C), np.concatenate(T)


def export(pup, cls):
    r = pup.rig
    out = os.path.join(ROOT, "Puppets")
    os.makedirs(out, exist_ok=True)
    # the texture: each drawing with its colour pushed outwards past the edge, so nothing white bleeds in
    crops = []
    for view, sgn, c, z, img in pup.sheets:
        xs = np.nonzero(view.any(axis=0))[0]
        x0 = max(0, xs[0] - 12)
        w = min(xs[-1] + 13, img.shape[1]) - x0
        solid_ = solidify(img, view, 3)
        _, lab = cv2.distanceTransformWithLabels((~view).astype(np.uint8), cv2.DIST_L2, 5, labelType=cv2.DIST_LABEL_PIXEL)
        ys, xx = np.nonzero(view)
        lut = np.zeros((lab.max() + 1, 3), np.uint8)
        lut[lab[ys, xx]] = solid_[ys, xx]
        full = np.where(view[..., None], solid_, lut[lab])
        crops.append((full[:, x0:x0 + w], x0, w))
    H, Wt = crops[0][0].shape[0], sum(c[2] for c in crops)
    tex = np.concatenate([c[0] for c in crops], axis=1)
    cv2.imwrite(os.path.join(out, cls + ".png"), tex[:, :, ::-1], [cv2.IMWRITE_PNG_COMPRESSION, 9])

    allP, allC = pup.P, pup.C
    verts, uvs, ws, tris, base, at = [], [], [], [], 0, 0
    for (view, sgn, c, z, img), (crop, x0, w) in zip(pup.sheets, crops):
        V, T = half_mesh(view)
        q = V.round().astype(int)
        q[:, 0] = np.clip(q[:, 0], 0, view.shape[1] - 1)
        q[:, 1] = np.clip(q[:, 1], 0, view.shape[0] - 1)
        pos = np.stack([(V[:, 0] - c) * sgn, pup.bot - V[:, 1], z[q[:, 1], q[:, 0]] * sgn], 1)
        pup.P = pos
        pup.bind()
        W = np.stack([np.asarray(pup.w[k], float) for k in WEIGHTS], 1)
        # cut the arms free of whatever hangs beside them, except at the shoulder
        cut = np.zeros(len(T), bool)
        for s in (0, 1):
            a = W[:, s * 2][T]
            sh = pup.J(r["arms"][s][0])
            low = pos[T][:, :, 1].mean(1) < sh[1] - 60
            cut |= low & (a.max(1) - a.min(1) > .6)
        for a, b in (("leg0", "leg1"),):  # and the legs from each other
            la, lb = pup.w[a][T], pup.w[b][T]
            cut |= (np.minimum(la.max(1), lb.max(1)) > .6)
        T = T[~cut]
        verts.append(pos); ws.append(W); tris.append(T + base)
        uvs.append(np.stack([(V[:, 0] - x0 + at + .5) / Wt, (V[:, 1] + .5) / H], 1))
        base += len(V)
        at += w
    pup.P, pup.C = allP, allC
    pup.bind()
    for v, t, g in zip(verts, (tris[0], tris[1] - len(verts[0])), (1, -1)):
        n = np.cross(v[t[:, 1]] - v[t[:, 0]], v[t[:, 2]] - v[t[:, 0]])[:, 2]
        assert (n * g < 0).mean() > .97, "winding"
    P, UV, Wg, T = np.concatenate(verts), np.concatenate(uvs), np.concatenate(ws), np.concatenate(tris)
    Wp, Wc, Wtri = weapon_mesh(r["weapon"], (pup.bot - pup.top) / 1000.0)
    kinds = ["sword", "dagger", "staff", "darkstaff", "mace", "club", "bow"]
    hips = pup.J(((r["legs"][0][0][0] + r["legs"][1][0][0]) / 2, r["legs"][0][0][1]))
    J = [pup.J(p) for s in (0, 1) for p in r["arms"][s]] + [pup.J(p) for s in (0, 1) for p in r["legs"][s]] + [pup.J(r["neck"]), hips]
    with open(os.path.join(out, cls + ".pup"), "wb") as f:
        f.write(b"PUP1")
        f.write(struct.pack("<6i", len(P), len(T), len(Wp), len(Wtri), kinds.index(r["weapon"]), int(r["hem"] is not None)))
        f.write(struct.pack("<2f", pup.bot - pup.top, r["h"] / 88))
        f.write(np.array(J, "<f4").tobytes())
        f.write(np.concatenate([P, UV, Wg], 1).astype("<f4").tobytes())
        f.write(T.astype("<i4").tobytes())
        f.write(np.concatenate([Wp, Wc / 255], 1).astype("<f4").tobytes())
        f.write(Wtri.astype("<i4").tobytes())
    return len(P), len(T)


def build(cls):
    pup = Puppet(cls)
    n = export(pup, cls)
    os.makedirs(os.path.join(ROOT, "Figures"), exist_ok=True)
    strip = []
    for i in range(8):
        a = angles(cls, "idle", i / 8)
        a["look"] = -8
        Q, C = pup.pose(a)
        strip.append(render(Q, C, YAW, pup.scale, CELL))
    sheet = np.concatenate([np.concatenate(strip[:4], 1), np.concatenate(strip[4:], 1)], 0)
    cv2.imwrite(os.path.join(ROOT, "Figures", cls + ".png"), cv2.cvtColor(sheet, cv2.COLOR_RGBA2BGRA))
    print(cls, "verts %d, triangles %d" % n)


if __name__ == "__main__":
    for c in sys.argv[1:] or RIGS:
        build(c)
