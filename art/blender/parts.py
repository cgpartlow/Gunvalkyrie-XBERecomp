"""The parts the machines are put together from."""
from kit import *


def metals(frame=(39, 3.2, 129.4, 73.6)):
    """every material; frame is the box whose copper rails are drawn along their length"""
    M = dict(
        copper=metal('copper', (226, 138, 58), (150, 72, 24), wear=.62, streak='x', rough=(.24, .44), grime=.8,
                     edge=(255, 222, 140)), coppery=metal('coppery', (226, 138, 58), (150, 72, 24), wear=.62,
                                                          streak='y', rough=(.24, .44), grime=.8, edge=(255, 222, 140)),
        brass=metal('brass', (226, 180, 96), (150, 104, 44), wear=.6, rough=(.20, .42)), old=metal(
            'old', (176, 134, 74), (104, 72, 36), wear=.55, rough=(.30, .52), verdigris=.7, grime=.8), bronze=metal(
                'bronze', (150, 112, 78), (84, 60, 44), wear=.5, rough=(.3, .5)), red=metal(
                    'red', (170, 72, 32), (92, 32, 16), wear=.4, rough=(.22, .4), streak='y'), steel=metal(
                        'steel', (150, 140, 128), (84, 76, 68), wear=.5, rough=(.30, .5), grime=.8), chrome=metal(
                            'chrome', (214, 216, 220), (120, 124, 130), wear=.2, rough=(.12, .3), grime=.8), iron=metal(
                                'iron', (52, 45, 40), (25, 21, 20), wear=.45, rough=(.42, .66),
                                edge=(140, 116, 90), bump=.4, scale=1.2, grime=.9), trace=metal(
                                    'trace', (118, 90, 62), (56, 42, 32), wear=.35,
                                    rough=(.32, .52), grime=.9, edge=(190, 150, 100)), sheet=metal(
                                        'sheet', (226, 136, 62), (150, 74, 28), wear=.65, rough=(.24, .46), pits=.45,
                                        scale=1.2, bump=.35, dent=.30, dents=.17, grime=.95),
        frame=metal('frame', (228, 138, 60), (160, 82, 31), wear=.70, streak=frame, rough=(.17, .37),
                    grime=.85, edge=(255, 222, 142), pits=.55, bump=.20), enamel=metal(
                        'enamel', (22, 17, 15), (12, 10, 10), wear=.5,
                        rough=(.28, .5), metallic=.15, edge=(150, 104, 60), bump=.3), paint=metal(
                            'paint', (150, 26, 14), (86, 16, 10), wear=.75, rough=(.25, .45),
                            metallic=.05, edge=(176, 150, 120), bump=.3), bright=metal(
                                'bright', (240, 200, 120), (196, 146, 74), wear=.7, rough=(.18, .36),
                                grime=.5), wood=matte('wood', (120, 34, 10), .28, .6, .5, bump=.1), green=metal(
                                    'green', (74, 88, 66), (40, 50, 40), wear=.3, rough=(.35, .55), metallic=.6,
                                    edge=(150, 160, 130)), black=matte('black', (6, 5, 6), .6, .2), pcb=matte(
                                        'pcb', (9, 8, 9), .5, .22, .2), ceramic=matte(
                                            'ceramic', (150, 206, 188), .18, .7, .2, dirt=.8), solder=metal(
                                                'solder', (228, 226, 220), (150, 146, 140), wear=.3,
                                                rough=(.14, .3)), glass=matte('glass', (3, 6, 22), .10, .6, 0, dirt=.2))
    return M


def flat(x0, y0, x1, y1, z, mat):
    return mesh([(x0, y0, z), (x1, y0, z), (x1, y1, z), (x0, y1, z)], [(3, 2, 1, 0)], mat, 0)


def tube(M, x, y, L, h=5.6, z=-.5, glass=None, left='bullet', right='collar', rail=.95, k=1.0):
    """copper rails round a dark glass: a brass bullet or a ferrule at its left, collars at its right. k scales the ends"""
    r = h / 2
    a = x + 3.0 * k
    b = x + L - 3.6 * k
    y0, y1 = y - r, y + r
    plate(rrect(a - .4, y0, b + .4, y1, .25), [rect(a + .35 * k, y0 + rail, b - .35 * k, y1 - rail)], z - .2, z + 1.7,
          M['copper'], .36, 5)
    flat(a, y0 + .4, b, y1 - .4, z + .1, glass or M['glass'])
    q = r / 2.72
    if left == 'bullet':
        turned([(0, 0), (0, 1.20 * q), (.12 * k, 1.55 * q), (.65 * k, 2.18 * q), (1.4 * k, 2.62 * q),
                (1.95 * k, 2.74 * q), (2.0 * k, 2.62 * q), (2.15 * k, 2.62 * q), (2.2 * k, 2.84 * q),
                (3.15 * k, 2.84 * q), (3.25 * k, 2.66 * q)], (x, y, z), 'x', M['brass'], 72)
    else:
        turned([(0, 0), (0, 2.0 * q), (.1 * k, 2.1 * q), (1.3 * k, 2.1 * q), (1.4 * k, 2.3 * q), (1.7 * k, 2.3 * q),
                (1.8 * k, 2.1 * q), (2.2 * k, 2.1 * q), (2.3 * k, 2.84 * q), (3.15 * k, 2.84 * q),
                (3.25 * k, 2.66 * q)], (x, y, z), 'x', M['brass'], 72)
    e = x + L
    if right == 'collar':
        turned([(-3.75 * k, 2.66 * q), (-3.65 * k, 2.90 * q), (-3.1 * k, 2.90 * q), (-3.0 * k, 2.55 * q),
                (-2.7 * k, 2.55 * q), (-2.6 * k, 2.82 * q), (-2.1 * k, 2.82 * q), (-2.0 * k, 2.3 * q),
                (-1.4 * k, 2.0 * q), (-1.3 * k, 2.2 * q), (-.85 * k, 2.2 * q), (-.75 * k, 1.5 * q), (0, 1.3 * q),
                (0, 0)], (e, y, z), 'x', M['red'], 72)
    else:
        turned([(-3.75 * k, 2.66 * q), (-3.65 * k, 2.84 * q), (-2.4 * k, 2.84 * q), (-2.3 * k, 2.1 * q),
                (-1.9 * k, 2.1 * q), (-1.8 * k, 2.3 * q), (-1.5 * k, 2.3 * q), (-1.4 * k, 2.1 * q), (-.1 * k, 2.1 * q),
                (0, 2.0 * q), (0, 0)], (e, y, z), 'x', M['brass'], 72)


def insulator(M, x, y, z=-.3, flip=1, k=1.0, cer=True):
    """a stack of discs, a ring of porcelain among them; returns nothing, 4.2 k long"""
    f = lambda P: [(t * k, r * k) for t, r in P]
    turned(
        f([(0, 0), (0, 1.4), (.35, 1.5), (.4, 1.15), (.6, 1.15), (.65, 2.0), (1.0, 2.2), (1.3, 2.0), (1.35, 1.3),
           (1.5, 1.3)]), (x, y, z), 'x', M['brass'], 56, flip=flip)
    turned(f([(1.45, 1.3), (1.5, 1.95), (1.72, 1.95), (1.77, 1.3)]), (x, y, z), 'x',
           M['ceramic'] if cer else M['bronze'], 56, flip=flip)
    turned(f([(1.75, 1.4), (1.8, 2.5), (1.92, 2.66), (2.04, 2.5), (2.1, 1.6)]), (x, y, z), 'x', M['old'], 56, flip=flip)
    turned(
        f([(2.1, 1.6), (2.7, 1.6), (2.75, 2.0), (3.1, 2.0), (3.15, 1.0), (3.35, .95), (3.4, 1.4), (3.6, 1.15),
           (3.85, .45), (4.2, .40), (4.2, 0)]), (x, y, z), 'x', M['brass'], 56, flip=flip)


def collar(M, x, y, down, r, l, z=0, mat='old'):
    turned([(-l / 2, r * .8), (-l / 2, r), (-l / 2 + .15, r * 1.10), (-.16, r * 1.10), (-.10, r * .96), (.10, r * .96),
            (.16, r * 1.10), (l / 2 - .15, r * 1.10), (l / 2, r), (l / 2, r * .8)], (x, y, z), 'y' if down else 'x',
           M[mat], 64)


def flange(M, x, y, down, r, z=0, bolts=6, mat='brass'):
    turned([(-.35, r * .7), (-.35, r), (-.25, r * 1.05), (.25, r * 1.05), (.35, r), (.35, r * .7)], (x, y, z),
           'y' if down else 'x', M[mat], 64)


def housing(M, x0, y0, x1, y1, z=0):
    """a chrome spring behind a slot in a green iron case"""
    plate(rrect(x0, y0, x1, y1, .4), [rect(x0 + .75, y0 + 1.1, x1 - .75, y1 - 1.1)], z - .6, z + 1.0, M['green'], .22,
          3)
    flat(x0 + .3, y0 + .3, x1 - .3, y1 - .3, z - .9, M['black'])
    m = (x0 + x1) / 2
    coil((m, y0 + .7, z - .2), (m, y1 - .7, z - .2), (x1 - x0) * .24, .20, (y1 - y0 - 1.4) / .62, M['chrome'])
    wire([(m, y0 + .5, z - .2), (m, y1 - .5, z - .2)], .14, M['steel'])
    for sx in (x0 + .38, x1 - .38):
        for sy in (y0 + .5, y1 - .5):
            rivet(sx, sy, .2, z + .95, M['steel'])


def pcb(M, x0, y0, x1, y1, z=-1.0, seed=1, dense=1.0):
    """a black board: raised tracks turning at 45 degrees, rows of solder, chips and small parts"""
    rnd = random.Random(seed)
    block(x0, y0, x1, y1, z - .3, z, M['pcb'], .05)
    w, h = x1 - x0, y1 - y0
    used = []

    def free(a, b, c, d):
        if a < x0 + .2 or b < y0 + .2 or c > x1 - .2 or d > y1 - .2 or any(
                a < q[2] and c > q[0] and b < q[3] and d > q[1] for q in used):
            return False
        used.append((a, b, c, d))
        return True

    for _ in range(int(w * h / 14 * dense) + 1):
        cw, ch = rnd.choice(((1.4, 2.4), (2.4, 1.4), (1.8, 1.8), (1.2, 1.9)))
        a, b = rnd.uniform(x0, x1 - cw), rnd.uniform(y0, y1 - ch)
        if free(a - .3, b - .3, a + cw + .3, b + ch + .3):
            block(a, b, a + cw, b + ch, z, z + .42, M['black'], .06)
            up = cw > ch
            for k in range(int((cw if up else ch) / .38)):
                t = (a if up else b) + .2 + k * .38
                for s in (0, 1):
                    if up:
                        block(t - .08, (b - .22) if s == 0 else b + ch, t + .08, b if s == 0 else b + ch + .22, z + .05,
                              z + .22, M['solder'], .02)
                    else:
                        block((a - .22) if s == 0 else a + cw, t - .08, a if s == 0 else a + cw + .22, t + .08, z + .05,
                              z + .22, M['solder'], .02)
    for _ in range(int(w * h / 9 * dense) + 1):
        n = rnd.randint(3, 6)
        hor = rnd.random() < .6
        a, b = rnd.uniform(x0, x1), rnd.uniform(y0, y1)
        c, d = (a + n * .62, b + .6) if hor else (a + .6, b + n * .62)
        if free(a, b, c, d):
            for k in range(n):
                dome(a + .3 + (k * .62 if hor else 0), b + .3 + (0 if hor else k * .62), .23, .2, z, M['solder'], 16, 4)
    for _ in range(int(w * h / 6 * dense) + 1):
        a, b = rnd.uniform(x0 + .3, x1 - .3), rnd.uniform(y0 + .3, y1 - .3)
        if rnd.random() < .5:
            l = rnd.uniform(.9, 1.5)
            if free(a - .1, b - .35, a + l + .1, b + .35):
                turned([(0, 0), (0, .2), (.12, .27), (l - .12, .27), (l, .2), (l, 0)], (a, b, z + .2), 'x',
                       M[rnd.choice(('wood', 'ceramic', 'old', 'sheet'))], 20)
                wire([(a - .3, b, z + .2), (a + l + .3, b, z + .2)], .05, M['solder'])
        elif free(a - .45, b - .45, a + .45, b + .45):
            turned([(0, .42), (.5, .42), (.58, .34), (.58, 0)], (a, b, z), 'z', M[rnd.choice(
                ('steel', 'sheet', 'green'))], 24)
    for _ in range(int(w * h / 2.6 * dense) + 2):  # tracks
        a, b = rnd.uniform(x0, x1), rnd.uniform(y0, y1)
        n = rnd.randint(1, 4)
        P = [(a, b)]
        dirn = rnd.choice(((1, 0), (0, 1), (-1, 0), (0, -1)))
        for k in range(rnd.randint(1, 4)):
            l = rnd.uniform(.6, 3.2)
            P.append((P[-1][0] + dirn[0] * l, P[-1][1] + dirn[1] * l))
            e = rnd.uniform(.3, .9)
            t = rnd.choice((-1, 1))
            q = (dirn[1] * t, dirn[0] * t)
            P.append((P[-1][0] + (dirn[0] + q[0]) * e, P[-1][1] + (dirn[1] + q[1]) * e))
            dirn = q if rnd.random() < .6 else dirn
        for i in range(n):
            Q = [(min(max(px + i * .26, x0 + .1), x1 - .1), min(max(py + i * .26, y0 + .1), y1 - .1), z + .01)
                 for px, py in P]
            wire(Q, .055, M['trace' if rnd.random() < .8 else 'steel'], seg=2)


def gauge(M, x, y, r, face, z=.6, bolts=8):
    """r: the face's radius; the ring round it is 1.28 r"""
    turned([(-1.2, r * 1.34), (-.2, r * 1.34), (-.05, r * 1.31), (-.05, r * 1.1)], (x, y, z), 'z', M['old'], 96)
    for k in range(bolts):
        a = 2 * math.pi * (k + .5) / bolts
        turned([(0, .42), (.34, .42), (.42, .34), (.42, 0)],
               (x + r * 1.25 * math.cos(a), y + r * 1.25 * math.sin(a), z - .05), 'z', M['brass'], 6, smooth=20)
    turned([(-.05, r * 1.17), (.75, r * 1.17), (1.15, r * 1.13), (1.32, r * 1.08), (1.20, r * 1.035), (.95, r * 1.02),
            (.90, r * 1.0), (.25, r * .985), (.2, r * .97)], (x, y, z), 'z', M['brass'], 128)
    return turned([(.22, r * 1.0), (.24, 0)], (x, y, z), 'z',
                  picture('dial', face, (x - r, y - r, x + r, y + r), lit=True, rough=.45, spec=.4), 96)


def edging(M, x0, y0, x1, y1, mat='copper', w=.55, z=0, cut=0.0, z1=.7, holes=None, bev=.16):
    P = rect(x0, y0, x1, y1) if not cut else [(x0 + cut, y0), (x1 - cut, y0), (x1, y0 + cut), (x1, y1 - cut),
                                              (x1 - cut, y1), (x0 + cut, y1), (x0, y1 - cut), (x0, y0 + cut)]
    c = max(0, cut - w * .5)
    Q = rect(x0 + w, y0 + w, x1 - w, y1 - w) if not cut else [(x0 + w + c, y0 + w), (x1 - w - c, y0 + w),
                                                              (x1 - w, y0 + w + c), (x1 - w, y1 - w - c),
                                                              (x1 - w - c, y1 - w), (x0 + w + c, y1 - w),
                                                              (x0 + w, y1 - w - c), (x0 + w, y0 + w + c)]
    return plate(P, [Q] + (holes or []), z, z + z1, M[mat], bev, 3)


def wheel(M, x, y, r, z=.8, spokes=5, mat='paint'):
    """a valve's handwheel"""
    turned([(.26 * math.sin(a), r + .26 * math.cos(a)) for a in [2 * math.pi * k / 14 for k in range(15)]], (x, y, z),
           'z', M[mat], 64, smooth=180)
    for k in range(spokes):
        a = 2 * math.pi * k / spokes + .3
        wire([(x + .3 * math.cos(a), y + .3 * math.sin(a), z - .05), (x + r * math.cos(a), y + r * math.sin(a), z)],
             .17, M[mat])
    turned([(-1.4, .34), (-.1, .34), (-.1, .62), (.22, .62), (.3, .5), (.3, .3)], (x, y, z), 'z', M[mat], 28)
    turned([(.3, .30), (.55, .30), (.6, .24), (.6, 0)], (x, y, z), 'z', M['brass'], 6, smooth=20)


def orb(M, x, y, r, col, glow, z=.1):
    """a jewel lamp in a brass ring"""
    turned([(-.5, r * 1.5), (.05, r * 1.5), (.22, r * 1.38), (.25, r * 1.2), (.12, r * 1.08), (-.1, r * 1.02)],
           (x, y, z), 'z', M['brass'], 40)
    n = 'orb%d%d%d' % tuple(col)
    if n not in MATS:
        m = bpy.data.materials.new(n)
        m.use_nodes = True
        p = m.node_tree.nodes['Principled BSDF']
        g = G(m.node_tree)
        q = g.n('ShaderNodeNewGeometry').outputs['Normal']
        d = g.n('ShaderNodeVectorMath', operation='DOT_PRODUCT')
        g.put(d.inputs[0], q)
        d.inputs[1].default_value = Vector((.25, -.35, .9)).normalized()
        f = g.map(d.outputs['Value'], .45, 1.0)
        g.put(p.inputs['Base Color'], lin(tuple(v * .25 for v in col)))
        g.put(p.inputs['Roughness'], .05)
        g.put(p.inputs['Specular IOR Level'], .9)
        g.put(p.inputs['Emission Color'],
              g.mix(lin(tuple(v * .30 for v in col)), lin(tuple(min(255, v * .8 + 60) for v in col)), f))
        g.put(p.inputs['Emission Strength'], glow)
        MATS[n] = m
    dome(x, y, r * 1.05, r * .8, z - .1, MATS[n], 36, 12)
