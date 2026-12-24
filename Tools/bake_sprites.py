"""Turn the character turnaround sheets into animated pixel-art sprite atlases.

    python Tools/bake_sprites.py            # every class
    python Tools/bake_sprites.py knight     # just one

RawAssets/Concepts/<class>_turnaround.png holds a front, side and back view. Front and back are inflated into a
closed 3D point cloud, bound to a small skeleton (RIGS below, joints in sheet pixels of the FRONT view), posed, and
rendered from the game's three-quarter camera at 4x, then reduced to sprite pixels with a fixed palette and an ink
outline. Output: RawAssets/Sprites/<class>.png, COLS x ROWS cells of CELL pixels. The frame table lives in
Source/Splatfall/SFUnitActor.cpp and must match FRAMES here.
"""
import os
import sys
import numpy as np
import cv2

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "RawAssets")
CELL, COLS, ROWS = 144, 8, 6
FOOT = 14          # sprite pixels between the soles and the bottom of the cell
SS = 4             # supersampling
YAW, PITCH = 34.0, 10.0
HEAD = 1.3         # heads drawn larger than life, so faces survive at sprite size

# frame order: the front view takes cells 0-23, the back view 24-47
FRAMES = [("idle", i / 4) for i in range(4)] + [("walk", i / 6) for i in range(6)] + \
         [("attack", i) for i in range(5)] + [("cast", i) for i in range(4)] + [("hit", 0), ("weak", 0), ("weak", 1), ("guard", 0), ("cheer", 0)]
assert len(FRAMES) == 24

# joints: shoulder, elbow, hand / hip, knee, ankle for the image-left and image-right side; neck; hem = robe bottom (None = no robe)
RIGS = {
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
        if i not in border and stats[i, 4] > 260 and img[lab == i].mean() > 250:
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
    z = np.sqrt(np.maximum(2 * d * cap - d * d, 0)) * .8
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
        self.scale = r["h"] / (self.bot - self.top)
        legs = r["legs"]
        self.cx = (legs[0][0][0] + legs[1][0][0]) / 2
        bx = np.nonzero(back[int(self.top + (self.bot - self.top) * .45)])[0]
        bcx = (bx[0] + bx[-1]) / 2
        sw = np.nonzero(side.any(axis=0))[0]
        cap = max(24, (sw[-1] - sw[0]) * .2)
        pts, cols = [], []
        for view, sgn, c in ((front, 1, self.cx), (back, -1, bcx)):
            z = inflate(view, cap)
            col = solidify(img, view)
            yy, xx = np.nonzero(view)
            pts.append(np.stack([(xx - c) * sgn, self.bot - yy.astype(float), z[yy, xx] * sgn], 1))
            cols.append(col[yy, xx])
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
        Q[:, 1] += a["dy"]
        if a["sink"]:  # kneeling: drop the hips, feet stay on the ground
            k = smooth(0, hips[1], Q[:, 1])
            Q[:, 1] -= k * a["sink"]
        return Q, np.concatenate([self.C, Wc])


def solid(kind, a, b, r, col, n=9000, flat=1.0, taper=1.0):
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


def weapon(kind, k):
    """Weapons point up (+Y) out of the hand at the origin."""
    steel, gold, wood, dark = (196, 204, 214), (214, 170, 78), (120, 78, 46), (66, 52, 62)
    if kind == "sword":
        parts = [solid("", (0, 34, 0), (0, 400, 0), 25, steel, 26000, flat=.3), solid("", (0, 395, 0), (0, 440, 0), 25, steel, 5000, flat=.3, taper=.1),
                 solid("", (-62, 28, 0), (62, 28, 0), 13, gold), solid("", (0, -48, 0), (0, 28, 0), 11, wood), ball((0, -58, 0), 17, gold)]
    elif kind == "dagger":
        parts = [solid("", (0, 26, 0), (0, 205, 0), 21, steel, 16000, flat=.3, taper=.35), solid("", (-38, 22, 0), (38, 22, 0), 11, gold), solid("", (0, -36, 0), (0, 22, 0), 12, wood)]
    elif kind == "staff":
        parts = [solid("", (0, -330, 0), (0, 270, 0), 13, wood, 30000), solid("", (0, 240, 0), (0, 285, 0), 22, gold), ball((0, 330, 0), 46, (70, 206, 220), 9000, .6),
                 solid("", (-50, 290, 0), (-32, 385, 0), 9, gold, 4000, taper=.4), solid("", (50, 290, 0), (32, 385, 0), 9, gold, 4000, taper=.4)]
    elif kind == "darkstaff":
        parts = [solid("", (0, -330, 0), (0, 270, 0), 13, dark, 30000), solid("", (0, 240, 0), (0, 280, 0), 20, gold), ball((0, 335, 0), 42, (214, 60, 196), 9000, .6),
                 solid("", (-20, 280, 0), (-74, 375, 0), 11, dark, 4000, taper=.3), solid("", (20, 280, 0), (74, 375, 0), 11, dark, 4000, taper=.3)]
    elif kind == "mace":
        parts = [solid("", (0, -150, 0), (0, 250, 0), 12, gold, 18000), ball((0, 290, 0), 44, (226, 208, 158), 9000, .25), solid("", (0, 330, 0), (0, 385, 0), 13, gold, 4000, taper=.2),
                 solid("", (-66, 290, 0), (66, 290, 0), 11, gold, 6000), solid("", (0, 240, 0), (0, 258, 0), 24, gold)]
    else:  # club
        parts = [solid("", (0, -80, 0), (0, 320, 0), 26, wood, 40000, taper=2.4)]
        for i in range(9):
            t, y = i * 2.4, 170 + (i * 47) % 140
            d = np.array([np.cos(t), 0, np.sin(t)])
            parts.append(solid("", d * 48 + [0, y, 0], d * 96 + [0, y + 10, 0], 14, (206, 198, 178), 2200, taper=.15))
    return np.concatenate([p for p, _ in parts]) * k, np.concatenate([c for _, c in parts]).astype(np.float32)


REST = dict(arm=[(10, 13), (4, 3)], fore=[24, 14], tilt=128, roll=0, leg=[4, -4], shin=[3, 5], head=0, look=0, lean=0, twist=0, dy=0, sink=0, sway=0)


def angles(cls, name, t):
    a = {k: (list(v) if isinstance(v, list) else v) for k, v in REST.items()}
    kind = RIGS[cls]["weapon"]
    robe = RIGS[cls]["hem"] is not None
    pole = kind in ("staff", "darkstaff")
    if pole:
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


def render(Q, C, yaw, scale):
    R = Puppet.rot(0, yaw, 0)
    V = Q @ R.T
    cp, sp = np.cos(np.radians(PITCH)), np.sin(np.radians(PITCH))
    x, y, z = V[:, 0], V[:, 1] * cp - V[:, 2] * sp, V[:, 1] * sp + V[:, 2] * cp
    n = CELL * SS
    px = np.round(x * scale * SS + n / 2).astype(int)
    py = np.round(n - FOOT * SS - y * scale * SS).astype(int)
    ok = (px >= 0) & (px < n) & (py >= 0) & (py < n)
    px, py, z, C = px[ok], py[ok], z[ok], C[ok]
    o = np.argsort(z, kind="stable")
    img = np.zeros((n, n, 3), np.float32)
    dep = np.full((n, n), -1e9, np.float32)
    img[py[o], px[o]] = C[o]
    dep[py[o], px[o]] = z[o]
    a = (dep > -1e8).astype(np.uint8)
    # close pinholes where the surface was stretched, or where a point behind shows through a gap in the front surface
    k = np.ones((3, 3), np.uint8)
    for _ in range(2):
        big = cv2.dilate(dep, k)
        leak = (big - dep > 34) & (cv2.erode(big, k) - dep > 30)
        ys, xs = np.nonzero(leak)
        P = np.pad(dep, 1, constant_values=-1e9)
        Pi = np.pad(img, ((1, 1), (1, 1), (0, 0)))
        best = np.stack([P[ys + 1 + dy, xs + 1 + dx] for dy in (-1, 0, 1) for dx in (-1, 0, 1)])
        j = best.argmax(0)
        dy, dx = j // 3 - 1, j % 3 - 1
        img[ys, xs] = Pi[ys + 1 + dy, xs + 1 + dx]
        dep[ys, xs] = best[j, np.arange(len(j))]
        a = (dep > -1e8).astype(np.uint8)
    a = cv2.morphologyEx(a, cv2.MORPH_OPEN, k)
    # soft top-left light from the depth, so the form reads at sprite size
    d = np.where(a > 0, dep, 0)
    m = cv2.GaussianBlur(a.astype(np.float32), (0, 0), 5) + 1e-4
    ds = cv2.GaussianBlur(d.astype(np.float32), (0, 0), 5) / m
    gx, gy = cv2.Sobel(ds, cv2.CV_32F, 1, 0) / 8, cv2.Sobel(ds, cv2.CV_32F, 0, 1) / 8
    sh = np.clip(1.0 + (gx * .55 + gy * .5) * .055 / max(scale, 1e-3) * .1, .74, 1.2)
    img = np.clip(img * sh[..., None], 0, 255)
    af = a.astype(np.float32)
    small = cv2.resize(img * af[..., None], (CELL, CELL), interpolation=cv2.INTER_AREA)
    sa = cv2.resize(af, (CELL, CELL), interpolation=cv2.INTER_AREA)
    small = small / np.maximum(sa, 1e-4)[..., None]
    return small, sa


def pixelize(frames, colors=40):
    """One palette for the whole atlas, a touch more contrast, and a coloured ink outline."""
    lab = [cv2.cvtColor((np.clip(f, 0, 255) / 255).astype(np.float32), cv2.COLOR_RGB2Lab) for f, _ in frames]
    keep = []
    for _, a in frames:
        k = (a >= .5).astype(np.uint8)
        n, cc, st, _ = cv2.connectedComponentsWithStats(k, connectivity=8)
        for i in range(1, n):  # crumbs torn off the clothes
            if st[i, 4] < 40:
                k[cc == i] = 0
        keep.append(k > 0)
    for L, k in zip(lab, keep):  # sharpen inside the sprite: small features survive the reduction
        l = L[..., 0]
        w = cv2.GaussianBlur(k.astype(np.float32), (0, 0), 1.0) + 1e-4
        b = cv2.GaussianBlur(l * k, (0, 0), 1.0) / w
        L[..., 0] = np.clip((l + (l - b) * .7 - 50) * 1.1 + 51, 0, 100)
        L[..., 1:] *= 1.12
    samp = np.concatenate([L[k] for L, k in zip(lab, keep)])
    rng = np.random.default_rng(1)
    s = samp[rng.choice(len(samp), min(40000, len(samp)), replace=False)].astype(np.float32)
    cv2.setRNGSeed(5)
    _, _, cen = cv2.kmeans(s, colors, None, (3, 40, .1), 3, cv2.KMEANS_PP_CENTERS)
    crgb = np.clip(cv2.cvtColor(cen[None].astype(np.float32), cv2.COLOR_Lab2RGB)[0] * 255, 0, 255)
    out = []
    for L, k in zip(lab, keep):
        d = ((L[:, :, None, :] - cen[None, None]) ** 2).sum(-1)
        rgb = crgb[d.argmin(-1)]
        img = np.zeros((CELL, CELL, 4), np.uint8)
        img[k, :3] = rgb[k]
        img[k, 3] = 255
        ring = (cv2.dilate(k.astype(np.uint8), np.array([[0, 1, 0], [1, 1, 1], [0, 1, 0]], np.uint8)) > 0) & ~k
        nb = cv2.blur((rgb * k[..., None]).astype(np.float32), (3, 3)) / np.maximum(cv2.blur(k.astype(np.float32), (3, 3)), 1e-3)[..., None]
        img[ring, :3] = np.clip(nb[ring] * .22 + np.array([20, 11, 12]), 0, 255)
        img[ring, 3] = 255
        out.append(img)
    return out


def bake(cls):
    pup = Puppet(cls)
    frames = []
    for yaw in (YAW, 180 - YAW):
        for name, t in FRAMES:
            a = angles(cls, name, t)
            a["look"] = -14 if yaw < 90 else 8  # the face turns a little towards the camera
            Q, C = pup.pose(a)
            frames.append(render(Q, C, yaw, pup.scale))
    cells = pixelize(frames)
    atlas = np.zeros((ROWS * CELL, COLS * CELL, 4), np.uint8)
    for i, c in enumerate(cells):
        y, x = divmod(i, COLS)
        atlas[y * CELL:(y + 1) * CELL, x * CELL:(x + 1) * CELL] = c
    os.makedirs(os.path.join(ROOT, "Sprites"), exist_ok=True)
    cv2.imwrite(os.path.join(ROOT, "Sprites", cls + ".png"), cv2.cvtColor(atlas, cv2.COLOR_RGBA2BGRA))
    print(cls, "ok")


if __name__ == "__main__":
    for c in sys.argv[1:] or RIGS:
        bake(c)
