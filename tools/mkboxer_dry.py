#!/usr/bin/env python3
"""Dry run of the GPB art pipeline: one middleweight, a few poses, six skin tones.
Renders boxy flat-shaded polygons at 1:1 sprite size (32x48), writing palette
indices 1-3 (1 lit skin, 2 shaded skin, 3 shorts/gloves), then shows each pose
in each skin tone, red and blue."""
import math, numpy as np
from PIL import Image, ImageDraw

W, H = 32, 48
YAW = math.radians(28)            # turn the boxer a little towards us
LIGHT = np.array([0.5, 0.7, 0.6]); LIGHT /= np.linalg.norm(LIGHT)

def rot_z(a):  # rotation in the side plane (x forward, y up)
    c, s = math.cos(a), math.sin(a)
    return np.array([[c, -s, 0], [s, c, 0], [0, 0, 1]])

def box(center, size, R, col):
    hx, hy, hz = [s / 2 for s in size]
    v = np.array([[sx * hx, sy * hy, sz * hz] for sx in (-1, 1) for sy in (-1, 1) for sz in (-1, 1)])
    v = v @ R.T + center
    faces = [(0, 1, 3, 2), (4, 6, 7, 5), (0, 4, 5, 1), (2, 3, 7, 6), (0, 2, 6, 4), (1, 5, 7, 3)]
    return [(v[list(f)], col) for f in faces]

def limb(p0, ang, length, thick, col, z):
    """a box from p0 along angle ang (radians, 0 = forward), returns faces and end point"""
    d = np.array([math.cos(ang), math.sin(ang), 0.0])
    c = np.array(p0) + d * length / 2
    c[2] = z
    R = rot_z(ang)
    end = np.array(p0) + d * length
    return box(c, (length, thick, thick), R, col), end

def boxer(pose):
    """pose: dict of angles in degrees. Model units = pixels, feet at y=0, facing +x."""
    F = []
    hip = np.array([0.0, 19.0, 0.0])
    lean = math.radians(pose.get('lean', 8))
    # legs: front (near, z+) and back (far, z-)
    for z, th, sh in ((3, pose['fthigh'], pose['fshin']), (-3, pose['bthigh'], pose['bshin'])):
        f, knee = limb(hip + [0, 0, z], math.radians(th), 10, 4, 'skin', z)
        F += f
        f, ankle = limb(knee, math.radians(sh), 10, 3.5, 'skin', z)
        F += f
        F += box(ankle + [1.5, 0.5, 0], (5, 2, 3.5), np.eye(3), 'shoe')
    # shorts around the hips
    F += box(hip + [0, 1, 0], (8, 7, 10), rot_z(lean), 'team')
    # torso
    tc = hip + np.array([-math.sin(lean), math.cos(lean), 0]) * 8.5
    F += box(tc, (7, 13, 10), rot_z(lean), 'skin')
    sh = hip + np.array([-math.sin(lean), math.cos(lean), 0]) * 14
    # head
    F += box(sh + [1.0, 4.5, 0], (5.5, 6.5, 5.5), rot_z(lean * 0.5), 'skin')
    # arms: far (rear hand) first, near (lead hand) after
    for z, ua, fa in ((-5.5, pose['rupper'], pose['rfore']), (5.5, pose['lupper'], pose['lfore'])):
        f, elbow = limb(sh + [0, -1, z], math.radians(ua), 6.5, 3, 'skin', z)
        F += f
        f, wrist = limb(elbow, math.radians(fa), 6, 2.6, 'skin', z)
        F += f
        F += box(wrist + [0.8, 0, 0], (4.4, 4.4, 4.4), np.eye(3), 'team')
    return F

def render(F, flip=False):
    img = Image.new('P', (W, H), 0)
    d = ImageDraw.Draw(img)
    cy, sy = math.cos(YAW), math.sin(YAW)
    polys = []
    for v, col in F:
        X = v[:, 0] * cy + v[:, 2] * sy
        Z = -v[:, 0] * sy + v[:, 2] * cy        # depth, +towards camera
        Y = v[:, 1]
        # normal for culling + shading (in view space)
        p = np.stack([X, Y, Z], 1)
        n = np.cross(p[1] - p[0], p[2] - p[0]); ln = np.linalg.norm(n)
        if ln < 1e-6: continue
        n /= ln
        if n[2] <= 0: continue                    # back face
        if col == 'team': c = 3
        elif col == 'shoe': c = 2
        else: c = 1 if np.dot(n, LIGHT) > 0.55 else 2
        polys.append((Z.mean(), [(W / 2 - 2 + x, H - 1 - y) for x, y in zip(X, Y)], c))
    for _, pts, c in sorted(polys, key=lambda t: t[0]):
        d.polygon(pts, fill=c)
    if flip: img = img.transpose(Image.FLIP_LEFT_RIGHT)
    return img

POSES = {
    'guard':    dict(fthigh=-70, fshin=-95, bthigh=-115, bshin=-100, rupper=-60, rfore=70, lupper=-40, lfore=55),
    'guard2':   dict(fthigh=-72, fshin=-97, bthigh=-113, bshin=-98, rupper=-62, rfore=72, lupper=-38, lfore=50, lean=10),
    'jab':      dict(fthigh=-68, fshin=-95, bthigh=-118, bshin=-100, rupper=-60, rfore=70, lupper=-5, lfore=0, lean=14),
    'hook':     dict(fthigh=-70, fshin=-95, bthigh=-112, bshin=-100, rupper=-60, rfore=70, lupper=-15, lfore=60, lean=16),
    'uppercut': dict(fthigh=-75, fshin=-95, bthigh=-110, bshin=-95, rupper=-20, rfore=75, lupper=-40, lfore=55, lean=2),
    'duck':     dict(fthigh=-40, fshin=-110, bthigh=-145, bshin=-80, rupper=-30, rfore=80, lupper=-20, lfore=80, lean=35),
    'block':    dict(fthigh=-70, fshin=-95, bthigh=-115, bshin=-100, rupper=-30, rfore=95, lupper=-25, lfore=95, lean=10),
}
# six skin tones (lit, shaded), NGPC 4-bit RGB
TONES = [((15, 13, 11), (13, 10, 8)), ((15, 12, 9), (12, 9, 6)), ((13, 10, 7), (10, 7, 4)),
         ((11, 8, 5), (8, 5, 3)), ((8, 5, 3), (6, 3, 2)), ((6, 4, 2), (4, 2, 1))]
TEAM = {'red': (15, 2, 2), 'blue': (2, 5, 15)}

def colourise(img, tone, team):
    pal = [40, 40, 48] + [c * 17 for c in tone[0]] + [c * 17 for c in tone[1]] + [c * 17 for c in TEAM[team]]
    im = img.copy(); im.putpalette(pal + [0] * (768 - len(pal)))
    return im.convert('RGB')

if __name__ == '__main__':
    S = 4
    names = list(POSES)
    frames = {n: render(boxer(POSES[n])) for n in names}
    # sheet: rows = skin tones, columns = poses (red), plus a blue flipped guard
    cols = len(names) + 1
    sheet = Image.new('RGB', (cols * (W + 4) * S, len(TONES) * (H + 4) * S), (20, 20, 26))
    for r, tone in enumerate(TONES):
        for c, n in enumerate(names):
            im = colourise(frames[n], tone, 'red').resize((W * S, H * S), Image.NEAREST)
            sheet.paste(im, (c * (W + 4) * S, r * (H + 4) * S))
        im = colourise(render(boxer(POSES['jab']), flip=True), TONES[(r + 3) % 6], 'blue').resize((W * S, H * S), Image.NEAREST)
        sheet.paste(im, (len(names) * (W + 4) * S, r * (H + 4) * S))
    sheet.save('/home/claude/kns-gpb/design/dryrun_sheet.png')
    # a ring mock-up: red jabs, blue guards, on a 160x152 screen
    scr = Image.new('RGB', (160, 152), (30, 30, 60))
    d = ImageDraw.Draw(scr)
    d.rectangle((0, 0, 159, 18), fill=(10, 10, 20))
    for x in range(0, 160, 4):                       # crowd
        d.rectangle((x, 30 + (x * 7) % 5, x + 2, 50), fill=(60 + (x * 13) % 60, 50, 70))
    d.rectangle((0, 100, 159, 151), fill=(200, 200, 210))   # canvas
    for y in (64, 76, 88): d.line((0, y, 159, y), fill=(220, 40, 40))   # ropes
    d.rectangle((6, 4, 66, 9), fill=(230, 60, 60)); d.rectangle((94, 4, 154, 9), fill=(60, 90, 230))
    d.text((72, 2), "R1", fill=(255, 255, 255))
    def mask(p): return Image.fromarray(((np.array(p) > 0) * 255).astype(np.uint8), 'L')
    scr.paste(colourise(frames['jab'], TONES[2], 'red'), (52, 62), mask(frames['jab']))
    bp = render(boxer(POSES['guard']), flip=True)
    scr.paste(colourise(bp, TONES[4], 'blue'), (80, 62), mask(bp))
    scr.resize((640, 608), Image.NEAREST).save('/home/claude/kns-gpb/design/dryrun_ring.png')
    print('ok')
