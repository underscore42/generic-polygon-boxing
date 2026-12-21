#!/usr/bin/env python3
"""mkboxer.py - KNS : GPB (Generic Polygon Boxing) art and data.

Builds src/gpb_data.c/.h:
  * the boxer: about 30 flat-shaded boxes on a skeleton, posed for every
    animation frame, rendered side-on at sprite size (32 x 48), cut into a
    4 x 6 grid of 8 x 8 tiles. Empty tiles are skipped and repeated tiles
    are shared.
  * per frame: the head and body hurt boxes, and the box of the punching
    glove on active frames. They come from the same model as the picture.
  * animations: frame lists with hold times (in 60ths of a second) and flags.
  * the ring background tiles, the HUD font and bar tiles.

The renderer writes palette indices, not colours:
  1 lit skin, 2 shaded skin, 3 team colour (shorts, gloves, boots).
Skin tone and red/blue are chosen at run time by loading a palette.

Also writes design/frames.png (every frame, every skin tone) for checking.
All art here is original.
"""
import math, os
import numpy as np
from PIL import Image, ImageDraw

HERE = os.path.dirname(os.path.abspath(__file__))
SRC = os.path.join(HERE, '..', 'src')
DESIGN = os.path.join(HERE, '..', 'design')
FW, FH = 32, 48                  # frame size in pixels (4 x 6 tiles)
HIPX = 10                        # where the hip sits across the frame (facing right)
YAW = math.radians(26)           # turn the boxer a little towards the viewer
LIGHT = np.array([0.45, 0.75, 0.5]); LIGHT /= np.linalg.norm(LIGHT)

# ------------------------------------------------------------------ geometry
def rz(a):
    c, s = math.cos(a), math.sin(a)
    return np.array([[c, -s, 0], [s, c, 0], [0, 0, 1]])

def ry(a):
    c, s = math.cos(a), math.sin(a)
    return np.array([[c, 0, s], [0, 1, 0], [-s, 0, c]])

class Part:
    def __init__(self, name, faces): self.name = name; self.faces = faces

def box(center, size, R, col, name):
    hx, hy, hz = [s / 2.0 for s in size]
    v = np.array([[sx * hx, sy * hy, sz * hz] for sx in (-1, 1) for sy in (-1, 1) for sz in (-1, 1)])
    v = v @ R.T + center
    idx = [(0, 1, 3, 2), (4, 6, 7, 5), (0, 4, 5, 1), (2, 3, 7, 6), (0, 2, 6, 4), (1, 5, 7, 3)]
    return Part(name, [(v[list(f)], col) for f in idx])

def limb(p0, ang, length, thick, col, name, depth=None):
    d = np.array([math.cos(ang), math.sin(ang), 0.0])
    c = np.array(p0, float) + d * length / 2
    end = np.array(p0, float) + d * length
    return box(c, (length, thick, depth or thick), rz(ang), col, name), end

BUILD = dict(w=1.0, h=1.0, a=1.0)

def boxer(p):
    """p: pose dict (degrees; 0 = forward, 90 = up). Feet at y=0, facing +x.
    BUILD scales the body: w = thickness, h = height, a = arm length."""
    g = lambda k, d=0.0: p.get(k, d)
    W, Hs, A = BUILD['w'], BUILD['h'], BUILD['a']
    parts = []
    hip = np.array([g('hx'), g('hy', 19.0) * Hs, 0.0])
    lean = math.radians(g('lean', 8))
    tw = ry(math.radians(g('twist', 0)))          # upper body turn about the spine
    # legs: back (far) then front (near)
    for z, th, sh, nm in ((-3.2, g('bthigh', -112), g('bshin', -100), 'bleg'), (3.2, g('fthigh', -68), g('fshin', -94), 'fleg')):
        prt, knee = limb(hip + [0, 0, z], math.radians(th), 10.5 * Hs, 4.2 * W, 'skin', nm + '_thigh')
        prt.faces = [(v + [0, 0, 0], c) for v, c in prt.faces]
        parts.append(prt)
        prt, ankle = limb(knee, math.radians(sh), 10 * Hs, 3.2 * W, 'skin', nm + '_shin')
        parts.append(prt)
        parts.append(box(ankle + [1.6, 0.6, 0], (5.2, 2.4, 3.6), rz(math.radians(g('foot', 0))), 'team', nm + '_boot'))
    # the upper body is built about the hip, then turned by the twist
    up = []
    up.append(box(np.array([0.0, 1.2, 0]), (8.5 * W, 7.5, 10.5 * W), rz(-lean), 'team', 'shorts'))
    spine = np.array([math.sin(lean), math.cos(lean), 0.0])     # + lean = forward
    up.append(box(spine * 9.0 * Hs, (7.5 * W, 12.5 * Hs, 10.5 * W), rz(-lean), 'skin', 'body'))
    neck = spine * 15.0 * Hs
    hl = math.radians(g('headlean', 0)) + lean * 0.6
    hspine = np.array([math.sin(hl), math.cos(hl), 0.0])
    up.append(box(neck + hspine * 1.2, (3.2, 2.6, 3.2), rz(-hl), 'skin', 'neck'))
    up.append(box(neck + hspine * 5.4 + [0.8, 0, 0], (7.0, 7.6, 6.6), rz(-hl), 'skin', 'head'))
    sh = spine * 13.2 * Hs
    for z, ua, fa, nm in ((-6.0, g('rupper', -62), g('rfore', 72), 'rarm'), (6.0, g('lupper', -40), g('lfore', 55), 'larm')):
        prt, elbow = limb(sh + [0, 0, z * W], math.radians(ua), 6.6 * A, 3.2 * W, 'skin', nm + '_upper')
        up.append(prt)
        prt, wrist = limb(elbow, math.radians(fa), 6.0 * A, 2.8 * W, 'skin', nm + '_fore')
        up.append(prt)
        up.append(box(wrist + np.array([math.cos(math.radians(fa)), math.sin(math.radians(fa)), 0]) * 1.4,
                      (4.8, 4.8, 4.8), rz(math.radians(fa)), 'team', nm + '_glove'))
    for prt in up:
        prt.faces = [((v @ tw.T) + hip, c) for v, c in prt.faces]
        parts.append(prt)
    return parts

def project(v):
    cy, sy = math.cos(YAW), math.sin(YAW)
    X = v[:, 0] * cy + v[:, 2] * sy
    Z = -v[:, 0] * sy + v[:, 2] * cy
    return X, v[:, 1], Z

def render(parts, ox=0):
    """returns (indices 48x32 uint8, boxes dict name -> (x0,y0,x1,y1))"""
    img = Image.new('P', (FW, FH), 0)
    d = ImageDraw.Draw(img)
    polys = []
    boxes = {}
    for prt in parts:
        for v, col in prt.faces:
            X, Y, Z = project(v)
            sx = HIPX + ox + X; sy = FH - 1 - Y
            # boxes from every face, visible or not
            b = boxes.get(prt.name)
            bb = (sx.min(), sy.min(), sx.max(), sy.max())
            boxes[prt.name] = bb if b is None else (min(b[0], bb[0]), min(b[1], bb[1]), max(b[2], bb[2]), max(b[3], bb[3]))
            p3 = np.stack([X, Y, Z], 1)
            n = np.cross(p3[1] - p3[0], p3[2] - p3[0]); ln = np.linalg.norm(n)
            if ln < 1e-6: continue
            n /= ln
            if n[2] <= 0: continue
            if col == 'team':
                c = 3
            else:
                c = 1 if np.dot(n, LIGHT) > 0.5 else 2
            polys.append((Z.mean(), list(zip(sx, sy)), c))
    for _, pts, c in sorted(polys, key=lambda t: t[0]):
        d.polygon(pts, fill=c)
    return np.array(img, np.uint8), boxes

# ------------------------------------------------------------------ poses
G = dict(fthigh=-68, fshin=-94, bthigh=-112, bshin=-100, rupper=-62, rfore=72, lupper=-40, lfore=55, lean=8)
def P(**k):
    d = dict(G); d.update(k); return d

POSE = {
    'guard0': P(),
    'guard1': P(hy=18.6, lean=9, lupper=-42, lfore=52, rupper=-63, rfore=70),
    'guard2': P(hy=18.3, lean=10, lupper=-44, lfore=50, rupper=-64, rfore=69),
    'step0': P(fthigh=-62, fshin=-92, bthigh=-114, bshin=-104),
    'step1': P(fthigh=-74, fshin=-96, bthigh=-106, bshin=-98, hy=18.6),
    # jab: the lead (near) hand straight out
    'jab0': P(lupper=-30, lfore=30, lean=10),
    'jab1': P(lupper=-12, lfore=6, lean=13, fthigh=-64),
    'jab2': P(lupper=-6, lfore=0, lean=15, fthigh=-62, twist=-8),
    'jab3': P(lupper=-28, lfore=34, lean=11),
    # hook: lead hand swings round at shoulder height, body turns
    'hook0': P(twist=18, lupper=-50, lfore=70, lean=6),
    'hook1': P(twist=30, lupper=-20, lfore=95, lean=5),
    'hook2': P(twist=-20, lupper=-8, lfore=60, lean=14, headlean=-6),
    'hook3': P(twist=-34, lupper=-14, lfore=88, lean=12),
    'hook4': P(twist=-10, lupper=-36, lfore=64, lean=10),
    # uppercut: rear hand dips, then drives up in front of the chin
    'upp0': P(hy=17.0, fthigh=-56, fshin=-104, bthigh=-122, bshin=-92, rupper=-92, rfore=-20, lean=14, twist=12),
    'upp1': P(hy=16.6, fthigh=-54, fshin=-106, bthigh=-124, bshin=-90, rupper=-70, rfore=-60, lean=16, twist=16),
    'upp2': P(hy=18.4, rupper=-20, rfore=40, lean=6, twist=-6),
    'upp3': P(hy=19.6, rupper=30, rfore=88, lean=-2, twist=-20, headlean=-8),
    'upp4': P(hy=19.2, rupper=10, rfore=90, lean=2, twist=-14),
    'upp5': P(hy=18.8, rupper=-40, rfore=75, lean=6),
    # defence
    'block0': P(lupper=-25, lfore=96, rupper=-32, rfore=98, lean=12, headlean=10),
    'block1': P(lupper=-22, lfore=98, rupper=-28, rfore=100, lean=14, headlean=14),
    'duck0': P(hy=15.5, fthigh=-40, fshin=-112, bthigh=-142, bshin=-82, lean=30, lupper=-20, lfore=75, rupper=-28, rfore=85),
    'duck1': P(hy=13.5, fthigh=-30, fshin=-118, bthigh=-150, bshin=-78, lean=42, lupper=-15, lfore=80, rupper=-22, rfore=90, headlean=10),
    # taking a punch
    'hit0': P(lean=-6, headlean=-22, lupper=-70, lfore=40, rupper=-80, rfore=50),
    'hit1': P(lean=-12, headlean=-30, lupper=-80, lfore=20, rupper=-90, rfore=30, hx=-1.0),
    'hit2': P(lean=-2, headlean=-10, lupper=-55, lfore=50, rupper=-70, rfore=60),
    # knockdown: rocks back, drops onto the seat of the shorts, slumps
    'down0': P(lean=-14, headlean=-24, lupper=-110, lfore=-80, rupper=-120, rfore=-90),
    'down1': P(lean=-22, hy=14, fthigh=-30, fshin=-100, bthigh=-70, bshin=-110, lupper=-120, lfore=-100, rupper=-130, rfore=-110),
    'down2': P(lean=-28, hy=7, hx=2, fthigh=-5, fshin=-80, bthigh=-20, bshin=-90, lupper=-130, lfore=-150, rupper=-135, rfore=-160, headlean=-10),
    'down3': P(lean=-34, hy=4.5, hx=3, fthigh=8, fshin=-70, bthigh=-4, bshin=-80, lupper=-135, lfore=-170, rupper=-140, rfore=-175, headlean=-14),
    'down4': P(lean=-38, hy=4.0, hx=3, fthigh=6, fshin=-60, bthigh=-8, bshin=-70, lupper=-140, lfore=-175, rupper=-145, rfore=-178, headlean=-20),
    'down5': P(lean=-40, hy=3.8, hx=3, fthigh=4, fshin=-50, bthigh=-10, bshin=-60, lupper=-142, lfore=-178, rupper=-146, rfore=-180, headlean=-28),
    # getting up
    'up0': P(lean=-10, hy=5, hx=3, fthigh=20, fshin=-90, bthigh=-30, bshin=-100, lupper=-100, lfore=-90, rupper=-110, rfore=-100),
    'up1': P(lean=20, hy=7, hx=2, fthigh=10, fshin=-110, bthigh=-80, bshin=-130, lupper=-90, lfore=-80, rupper=-100, rfore=-90),
    'up2': P(lean=40, hy=11, hx=1, fthigh=-30, fshin=-110, bthigh=-120, bshin=-70, lupper=-80, lfore=-60, rupper=-90, rfore=-70),
    'up3': P(lean=25, hy=16, fthigh=-55, fshin=-100, bthigh=-125, bshin=-90, lupper=-60, lfore=30, rupper=-70, rfore=40),
    'up4': P(lean=12, hy=18.4),
    # win and lose
    'win0': P(lean=0, lupper=70, lfore=90, rupper=60, rfore=88, headlean=-8),
    'win1': P(lean=0, hy=19.6, lupper=80, lfore=95, rupper=72, rfore=92, headlean=-12),
    'lose0': P(lean=22, headlean=20, lupper=-95, lfore=-90, rupper=-100, rfore=-92, hy=18.4),
    'lose1': P(lean=28, headlean=26, lupper=-98, lfore=-94, rupper=-102, rfore=-95, hy=18.0),
}

# animations: (name, [(pose, hold frames, flags)], loop)
# flags: 1 = active (the glove can hit), 2 = can't be hit, 4 = lowered head (duck)
ACT = 1
ANIMS = [
    ('STANCE', [('guard0', 10, 0), ('guard1', 8, 0), ('guard2', 10, 0), ('guard1', 8, 0)], 1),
    ('STEP',   [('step0', 6, 0), ('guard0', 5, 0), ('step1', 6, 0), ('guard0', 5, 0)], 1),
    ('JAB',    [('jab0', 2, 0), ('jab1', 2, 0), ('jab2', 2, ACT), ('jab3', 4, 0), ('guard0', 4, 0)], 0),
    ('HOOK',   [('hook0', 4, 0), ('hook1', 4, 0), ('hook2', 3, ACT), ('hook3', 7, 0), ('hook4', 7, 0)], 0),
    ('UPPER',  [('upp0', 4, 0), ('upp1', 4, 0), ('upp2', 4, 0), ('upp3', 3, ACT), ('upp4', 10, 0), ('upp5', 10, 0)], 0),
    ('BLOCK',  [('block0', 2, 0), ('block1', 1, 0)], 0),
    ('DUCK',   [('duck0', 3, 4), ('duck1', 1, 4)], 0),
    ('HIT',    [('hit0', 4, 0), ('hit1', 6, 0), ('hit2', 6, 0)], 0),
    ('DOWN',   [('down0', 5, 2), ('down1', 5, 2), ('down2', 5, 2), ('down3', 5, 2), ('down4', 6, 2), ('down5', 1, 2)], 0),
    ('GETUP',  [('up0', 8, 2), ('up1', 8, 2), ('up2', 8, 2), ('up3', 8, 2), ('up4', 8, 2)], 0),
    ('WIN',    [('win0', 14, 2), ('win1', 14, 2)], 1),
    ('LOSE',   [('lose0', 20, 2), ('lose1', 20, 2)], 1),
]
PUNCH_GLOVE = {'JAB': 'larm_glove', 'HOOK': 'larm_glove', 'UPPER': 'rarm_glove'}

# skin tones (lit, shaded), NGPC 4-bit RGB
TONES = [((15, 13, 11), (13, 10, 8)), ((15, 12, 9), (12, 9, 6)), ((13, 10, 7), (10, 7, 4)),
         ((11, 8, 5), (8, 5, 3)), ((9, 6, 3), (6, 4, 2)), ((6, 4, 2), (4, 2, 1))]
TEAM = {'red': (15, 2, 2), 'blue': (2, 5, 15)}

# ------------------------------------------------------------------ build frames
def cut(idx):
    """4x6 tiles from a 32x48 index image; returns list of 24 tuples (or None if empty)"""
    out = []
    for r in range(6):
        for c in range(4):
            t = idx[r * 8:(r + 1) * 8, c * 8:(c + 1) * 8]
            out.append(None if not t.any() else tuple(int(v) for v in t.flatten()))
    return out

def words(t):
    w = []
    for y in range(8):
        v = 0
        for x in range(8):
            v = (v << 2) | t[y * 8 + x]
        w.append(v)
    return w

def ibox(b):
    if b is None: return (0, 0, 0, 0)
    return tuple(int(round(max(0, min(lim, v)))) for v, lim in zip(b, (FW - 1, FH - 1, FW - 1, FH - 1)))

def union(bs):
    bs = [b for b in bs if b]
    return (min(b[0] for b in bs), min(b[1] for b in bs), max(b[2] for b in bs), max(b[3] for b in bs))

BUILDS = [('LIGHT', dict(w=0.84, h=0.95, a=1.0)), ('MIDDLE', dict(w=1.0, h=1.0, a=1.0)), ('HEAVY', dict(w=1.22, h=1.05, a=1.06))]

def build(tiles, tid, b):
    BUILD.update(b)
    poses = {}
    for name, p in POSE.items():
        idx, boxes = render(boxer(p))
        slots = []
        for t in cut(idx):
            if t is None:
                slots.append(0xFFFF)
            else:
                if t not in tid:
                    tid[t] = len(tiles); tiles.append(t)
                slots.append(tid[t])
        head = ibox(union([boxes['head'], boxes['neck']]))
        body = ibox(union([boxes['body'], boxes['shorts']]))
        poses[name] = dict(idx=idx, slots=slots, head=head, body=body, boxes=boxes)
    frames = []; anims = []
    for aname, seq, loop in ANIMS:
        start = len(frames)
        for pname, hold, flags in seq:
            p = poses[pname]
            hit = (0, 0, 0, 0)
            if flags & ACT:
                hit = ibox(p['boxes'][PUNCH_GLOVE[aname]])
            frames.append(dict(pose=pname, hold=hold, flags=flags, hit=hit, **{k: p[k] for k in ('slots', 'head', 'body', 'idx')}))
        anims.append((aname, start, len(seq), loop))
    return frames, anims, poses

# ------------------------------------------------------------------ ring, font, HUD
def make_bg():
    """ring background: 20x19 tile map for scroll plane 2 plus its tiles"""
    T = []
    def add(rows):
        T.append(tuple(int(c) for r in rows for c in r)); return len(T) - 1
    E = add(['00000000'] * 8)
    crowdA = add(['00000000', '01100110', '12211221', '12211221', '01100110', '02200220', '22222222', '22222222'])
    crowdB = add(['00000000', '00110011', '01221122', '01221122', '00110011', '00220022', '22222222', '22222222'])
    stands = add(['22222222', '22222222', '33333333', '22222222', '22222222', '22222222', '33333333', '22222222'])
    dark = add(['22222222'] * 8)
    rope = add(['00000000', '00000000', '00000000', '11111111', '33333333', '00000000', '00000000', '00000000'])
    post_rope = add(['00022000', '00022000', '00022000', '11122111', '33322333', '00022000', '00022000', '00022000'])
    post = add(['00022000'] * 8)
    post_top = add(['00000000', '00111100', '00122100', '00122100', '00122100', '00111100', '00022000', '00022000'])
    apron = add(['33333333', '11111111', '11111111', '11111111', '11111111', '11111111', '11111111', '11111111'])
    canvas = add(['11111111'] * 8)
    canvas2 = add(['11111111', '11111111', '11111111', '11111111', '11111111', '11111111', '11111111', '11121111'])
    skirt = add(['22222222', '22222222', '23232323', '22222222', '22222222', '22222222', '22222222', '22222222'])
    # palettes for plane 2 (index into BG_PALS)
    PC, PR, PK, PS = 0, 1, 2, 3
    M = [[(E, 0)] * 20 for _ in range(19)]
    for y in range(0, 3): M[y] = [(dark, PS)] * 20
    for y in range(3, 8):
        M[y] = [((crowdA if (x + y) % 2 else crowdB), PC) for x in range(20)]
    M[8] = [(stands, PS)] * 20
    for y in range(9, 14): M[y] = [(E, 0)] * 20
    for y in (9, 11, 13):
        M[y] = [(rope, PR)] * 20
    M[8][1] = (post_top, PR); M[8][18] = (post_top, PR)
    for y in range(9, 14):
        for x in (1, 18):
            M[y][x] = ((post_rope if y in (9, 11, 13) else post), PR)
    M[14] = [(apron, PK)] * 20
    for y in range(15, 17): M[y] = [((canvas2 if (x * 3 + y) % 7 == 0 else canvas), PK) for x in range(20)]
    for y in range(17, 19): M[y] = [(skirt, PS)] * 20
    return T, M, crowdA, crowdB

FONT5 = {
 '0': ["###", "#.#", "#.#", "#.#", "#.#", "#.#", "###"], '1': [".#.", "##.", ".#.", ".#.", ".#.", ".#.", "###"],
 '2': ["###", "..#", "..#", "###", "#..", "#..", "###"], '3': ["###", "..#", "..#", "###", "..#", "..#", "###"],
 '4': ["#.#", "#.#", "#.#", "###", "..#", "..#", "..#"], '5': ["###", "#..", "#..", "###", "..#", "..#", "###"],
 '6': ["###", "#..", "#..", "###", "#.#", "#.#", "###"], '7': ["###", "..#", "..#", ".#.", ".#.", ".#.", ".#."],
 '8': ["###", "#.#", "#.#", "###", "#.#", "#.#", "###"], '9': ["###", "#.#", "#.#", "###", "..#", "..#", "###"],
 'A': [".#.", "#.#", "#.#", "###", "#.#", "#.#", "#.#"], 'B': ["##.", "#.#", "#.#", "##.", "#.#", "#.#", "##."],
 'C': ["###", "#..", "#..", "#..", "#..", "#..", "###"], 'D': ["##.", "#.#", "#.#", "#.#", "#.#", "#.#", "##."],
 'E': ["###", "#..", "#..", "##.", "#..", "#..", "###"], 'F': ["###", "#..", "#..", "##.", "#..", "#..", "#.."],
 'G': ["###", "#..", "#..", "#.#", "#.#", "#.#", "###"], 'H': ["#.#", "#.#", "#.#", "###", "#.#", "#.#", "#.#"],
 'I': ["###", ".#.", ".#.", ".#.", ".#.", ".#.", "###"], 'J': ["..#", "..#", "..#", "..#", "#.#", "#.#", "###"],
 'K': ["#.#", "#.#", "##.", "#..", "##.", "#.#", "#.#"], 'L': ["#..", "#..", "#..", "#..", "#..", "#..", "###"],
 'M': ["#...#", "##.##", "#.#.#", "#...#", "#...#", "#...#", "#...#"],
 'N': ["#..#", "##.#", "##.#", "#.##", "#.##", "#..#", "#..#"], 'O': ["###", "#.#", "#.#", "#.#", "#.#", "#.#", "###"],
 'P': ["###", "#.#", "#.#", "###", "#..", "#..", "#.."], 'Q': ["###", "#.#", "#.#", "#.#", "#.#", "###", "..#"],
 'R': ["###", "#.#", "#.#", "##.", "#.#", "#.#", "#.#"], 'S': ["###", "#..", "#..", "###", "..#", "..#", "###"],
 'T': ["###", ".#.", ".#.", ".#.", ".#.", ".#.", ".#."], 'U': ["#.#", "#.#", "#.#", "#.#", "#.#", "#.#", "###"],
 'V': ["#.#", "#.#", "#.#", "#.#", "#.#", ".#.", ".#."], 'W': ["#...#", "#...#", "#...#", "#.#.#", "#.#.#", "##.##", "#...#"],
 'X': ["#.#", "#.#", ".#.", ".#.", ".#.", "#.#", "#.#"], 'Y': ["#.#", "#.#", "#.#", ".#.", ".#.", ".#.", ".#."],
 'Z': ["###", "..#", "..#", ".#.", "#..", "#..", "###"], '/': ["..#", "..#", ".#.", ".#.", ".#.", "#..", "#.."],
 ' ': [], ':': ["...", ".#.", "...", "...", "...", ".#.", "..."], '.': ["...", "...", "...", "...", "...", "...", ".#."],
 '+': ["...", "...", ".#.", "###", ".#.", "...", "..."], '-': ["...", "...", "...", "###", "...", "...", "..."],
 "'": [".#.", ".#.", "...", "...", "...", "...", "..."], '!': [".#.", ".#.", ".#.", ".#.", ".#.", "...", ".#."],
 '<': ["..#", ".#.", "#..", "#..", "#..", ".#.", "..#"], '>': ["#..", ".#.", "..#", "..#", "..#", ".#.", "#.."],
}
FONT_CHARS = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ/ :.+-'!<>"

def glyph(ch):
    g = FONT5[ch]
    t = [[2] * 8 for _ in range(8)]          # colour 2 = the dark panel behind text
    w = len(g[0]) if g else 0
    x0 = (8 - w) // 2
    for y, row in enumerate(g):
        for x, c in enumerate(row):
            if c == '#': t[y][x0 + x] = 1
            elif y < 7 and x0 + x < 7 and False: pass
    # a drop shadow so text reads over the ring
    for y in range(7, -1, -1):
        for x in range(7, -1, -1):
            if t[y][x] == 1 and y + 1 < 8 and x + 1 < 8 and t[y + 1][x + 1] == 2: t[y + 1][x + 1] = 3
    return tuple(v for r in t for v in r)

def ui_tiles():
    U = [glyph(c) for c in FONT_CHARS]
    # bar tiles: 0..8 pixels filled (colour 2 = fill, colour 3 = frame)
    bars = []
    for rev in (0, 1):                        # filled from the left, then from the right
        for n in range(9):
            t = [[0] * 8 for _ in range(8)]
            for x in range(8):
                t[1][x] = 3; t[6][x] = 3
                filled = x < n if not rev else x >= 8 - n
                for y in range(2, 6): t[y][x] = 1 if filled else 2
            bars.append(len(U)); U.append(tuple(v for r in t for v in r))
    blank = len(U); U.append(tuple([0] * 64))
    return U, bars, blank

def shadow_tiles():
    t = []
    for half in (0, 1):
        rows = [[0] * 8 for _ in range(8)]
        for y in range(2, 6):
            for x in range(8):
                gx = x if half == 0 else x + 8
                dx = (gx - 7.5) / 8.0; dy = (y - 3.5) / 2.2
                if dx * dx + dy * dy < 1: rows[y][x] = 1
        t.append(tuple(v for r in rows for v in r))
    spark = [[0] * 8 for _ in range(8)]
    for i in range(8):
        spark[i][i] = 1; spark[i][7 - i] = 1; spark[3][i] = 2; spark[i][3] = 2
    spark[3][3] = 3; spark[4][4] = 3; spark[3][4] = 3; spark[4][3] = 3
    t.append(tuple(v for r in spark for v in r))
    return t

# ------------------------------------------------------------------ emit
def emit(tiles, allframes, anims, bgT, bgM, crowdA, crowdB, U, bars, blank, SH):
    frames = allframes[0]
    L = ['/* gpb_data.c - generated by tools/mkboxer.py. Do not edit. */', '#include "gpb_data.h"', '']
    L.append('const u16 boxer_tiles[%d][8] = {' % len(tiles))
    for t in tiles: L.append('    {%s},' % ','.join('0x%04X' % w for w in words(t)))
    L.append('};')
    for (bname, _), frs in zip(BUILDS, allframes):
        L.append('const FRAME frames_%s[%d] = {' % (bname.lower(), len(frs)))
        for f in frs:
            L.append('    {{%s}, %d, %d, {%d,%d,%d,%d}, {%d,%d,%d,%d}, {%d,%d,%d,%d}},  /* %s */' % (
                ','.join(str(s) for s in f['slots']), f['hold'], f['flags'],
                *f['head'], *f['body'], *f['hit'], f['pose']))
        L.append('};')
    L.append('const FRAME * const build_frames[%d] = {%s};' % (len(BUILDS), ','.join('frames_%s' % b.lower() for b, _ in BUILDS)))
    L.append('const ANIM anims[%d] = {%s};' % (len(anims), ','.join('{%d,%d,%d}' % (s, n, lp) for _, s, n, lp in anims)))
    L.append('const u16 bg_tiles[%d][8] = {%s};' % (len(bgT), ','.join('{%s}' % ','.join('0x%04X' % w for w in words(t)) for t in bgT)))
    L.append('const u16 bg_map[19][20] = {')
    for row in bgM:
        L.append('    {%s},' % ','.join('0x%04X' % ((BG_BASE + t) | (p << 9)) for t, p in row))
    L.append('};')
    L.append('const u16 ui_tiles[%d][8] = {%s};' % (len(U), ','.join('{%s}' % ','.join('0x%04X' % w for w in words(t)) for t in U)))
    L.append('const u16 fx_tiles[%d][8] = {%s};' % (len(SH), ','.join('{%s}' % ','.join('0x%04X' % w for w in words(t)) for t in SH)))
    def ng(c): return c[0] | (c[1] << 4) | (c[2] << 8)
    L.append('const u16 skin_tones[%d][2] = {%s};' % (len(TONES), ','.join('{0x%04X,0x%04X}' % (ng(a), ng(b)) for a, b in TONES)))
    open(os.path.join(SRC, 'gpb_data.c'), 'w').write('\n'.join(L) + '\n')

    H = ['/* gpb_data.h - generated by tools/mkboxer.py. Do not edit. */', '#ifndef GPB_DATA_H', '#define GPB_DATA_H', '#include "ngpc.h"', '']
    H.append('#define FRAME_W %d\n#define FRAME_H %d\n#define N_SLOTS 24\n#define SLOT_EMPTY 0xFFFF' % (FW, FH))
    H.append('#define F_ACTIVE 1\n#define F_NOHIT 2\n#define F_LOW 4')
    H.append('typedef struct { u16 slot[24]; u8 hold; u8 flags; u8 head[4]; u8 body[4]; u8 hit[4]; } FRAME;')
    H.append('typedef struct { u8 start; u8 n; u8 loop; } ANIM;')
    for i, (n, s, c, lp) in enumerate(anims): H.append('#define A_%s %d' % (n, i))
    H.append('#define N_ANIM %d\n#define N_FRAMES %d\n#define N_BOXER_TILES %d' % (len(anims), len(frames), len(tiles)))
    H.append('#define BG_BASE %d\n#define N_BG %d\n#define BG_CROWD_A %d\n#define BG_CROWD_B %d' % (BG_BASE, len(bgT), crowdA, crowdB))
    H.append('#define N_UI %d\n#define T_BAR0 %d\n#define T_BARR0 %d\n#define T_BLANK %d' % (len(U), bars[0], bars[9], blank))
    H.append('#define N_FX %d\n#define FX_SHADOW_L 0\n#define FX_SHADOW_R 1\n#define FX_SPARK 2' % len(SH))
    H.append('#define N_TONES %d' % len(TONES))
    H.append('#define FONT_CHARS "%s"' % FONT_CHARS)
    for d in ['const u16 boxer_tiles[][8]', 'const FRAME * const build_frames[]', 'const ANIM anims[]', 'const u16 bg_tiles[][8]',
              'const u16 bg_map[19][20]', 'const u16 ui_tiles[][8]', 'const u16 fx_tiles[][8]', 'const u16 skin_tones[][2]']:
        H.append('extern %s;' % d)
    H.append('#endif')
    open(os.path.join(SRC, 'gpb_data.h'), 'w').write('\n'.join(H) + '\n')

BG_BASE = 72

def sheet(frames, path):
    S = 3
    cols = 10
    n = len(frames)
    rows = (n + cols - 1) // cols
    img = Image.new('RGB', (cols * (FW + 2) * S, rows * (FH + 2) * S), (26, 26, 34))
    for i, f in enumerate(frames):
        tone = TONES[i % len(TONES)]
        pal = [(40, 40, 52)] + [tuple(c * 17 for c in tone[0]), tuple(c * 17 for c in tone[1]), tuple(c * 17 for c in TEAM['red' if (i // cols) % 2 == 0 else 'blue'])]
        a = np.zeros((FH, FW, 3), np.uint8)
        for k in range(4): a[f['idx'] == k] = pal[k]
        for key, col in (('head', (255, 255, 0)), ('body', (0, 255, 0)), ('hit', (255, 0, 255))):
            b = f[key]
            if b[2] > b[0]:
                for x in range(b[0], b[2] + 1):
                    for y in (b[1], b[3]): a[y, x] = col
                for y in range(b[1], b[3] + 1):
                    for x in (b[0], b[2]): a[y, x] = col
        im = Image.fromarray(a).resize((FW * S, FH * S), Image.NEAREST)
        img.paste(im, ((i % cols) * (FW + 2) * S, (i // cols) * (FH + 2) * S))
    img.save(path)

if __name__ == '__main__':
    tiles = []; tid = {}
    allframes = []
    for bname, b in BUILDS:
        frames, anims, poses = build(tiles, tid, b)
        allframes.append(frames)
        sheet(frames, os.path.join(DESIGN, 'frames_%s.png' % bname.lower()))
    frames = allframes[1]
    bgT, bgM, ca, cb = make_bg()
    U, bars, blank = ui_tiles()
    SH = shadow_tiles()
    emit(tiles, allframes, anims, bgT, bgM, ca, cb, U, bars, blank, SH)
    os.makedirs(DESIGN, exist_ok=True)
    used = sum(1 for f in frames for s in f['slots'] if s != 0xFFFF)
    print('poses %d, frames %d, unique boxer tiles %d (%d bytes), slots used %d of %d' % (
        len(poses), len(frames), len(tiles), len(tiles) * 16, used, len(frames) * 24))
    print('max sprites in one frame: %d' % max(sum(1 for s in f['slots'] if s != 0xFFFF) for f in frames))
