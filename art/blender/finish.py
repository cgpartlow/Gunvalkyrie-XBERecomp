"""Grades the renders, lays their shadows, lights the tubes and packs the pieces: the pictures the game loads."""
import math
import os
import cv2
import numpy as np
import paint

S = 21.6  # pixels to a unit
LIGHT = ''  # where the light of a tube is painted


def load(p, w, h):
    a = cv2.imread(p, -1)
    a = a.astype(np.float32) / (65535 if a.dtype == np.uint16 else 255)
    a[..., :3] *= a[..., 3:]
    W, H = round(w * S), round(h * S)
    if a.shape[1] != W or a.shape[0] != H:
        a = cv2.resize(a, (W, H), interpolation=cv2.INTER_AREA if a.shape[1] > W else cv2.INTER_CUBIC)
    return np.clip(a, 0, 1)[..., [2, 1, 0, 3]]  # rgb, multiplied by its alpha


def grade(a, contrast=.30, sat=1.10, sharp=.55):
    k = np.maximum(a[..., 3:], 1e-4)
    c = np.clip(a[..., :3] / k, 0, 1)
    l = (c @ np.array([.30, .59, .11], np.float32))[..., None]
    c = l + (c - l) * sat
    c = np.clip(c, 0, 1)
    s = c * c * (3 - 2 * c)
    c = c + (s - c) * contrast
    b = cv2.GaussianBlur(c, (0, 0), max(.5, S * .045))
    c = np.clip(c + (c - b) * sharp, 0, 1)
    return np.dstack([c * k * (a[..., 3:] > 0), a[..., 3]])


def over(top, bottom):
    return top + bottom * (1 - top[..., 3:])


def shadow(a, dx, dy, r, k, r2=0, k2=0):
    al = a[..., 3]
    h, w = al.shape
    q = max(1, int(S / 6))
    small = cv2.resize(al, (max(8, w // q), max(8, h // q)), interpolation=cv2.INTER_AREA)
    s = np.zeros_like(al)
    for rr, kk, f in ((r, k, 1), (r2, k2, .35)):
        if kk:
            b = cv2.resize(cv2.GaussianBlur(small, (0, 0), rr * S / q), (w, h), interpolation=cv2.INTER_CUBIC)
            b = cv2.warpAffine(b, np.float32([[1, 0, dx * S * f], [0, 1, dy * S * f]]), (w, h))
            s = 1 - (1 - s) * (1 - np.clip(b, 0, 1) * kk)
    e = np.zeros_like(a)
    e[..., 3] = s
    e[..., 2] = s * .012
    return over(a, e)


def canvas(box):
    return np.zeros((round((box[3] - box[1]) * S), round((box[2] - box[0]) * S), 4), np.float32)


def glass(box, hole, rad=.12):
    """1 inside the hole, soft at its edge"""
    h, w = round((box[3] - box[1]) * S), round((box[2] - box[0]) * S)
    y, x = np.mgrid[0:h, 0:w].astype(np.float32)
    x = (x + .5) / S + box[0]
    y = (y + .5) / S + box[1]
    d = np.minimum(np.minimum(x - hole[0], hole[2] - x), np.minimum(y - hole[1], hole[3] - y))
    return np.clip(d * S + .5, 0, 1)


def halo(m, col, parts):
    o = np.zeros(m.shape + (4, ), np.float32)
    for r, k in parts:
        b = cv2.GaussianBlur(m, (0, 0), r * S, borderType=cv2.BORDER_CONSTANT) * k
        o = over(np.dstack([b * col[0], b * col[1], b * col[2], b]), o)
    e = np.ones_like(m)
    h, w = m.shape
    n = int(.8 * S)
    f = np.minimum(
        1,
        np.minimum(
            np.minimum(np.arange(w),
                       np.arange(w)[::-1])[None, :] / n,
            np.minimum(np.arange(h),
                       np.arange(h)[::-1])[:, None] / n))
    return o * f[..., None]


def light(box, hole, seed, fade=None, alpha=1.0, parts=((.5, .55), (1.5, .40)), dim=1.0):
    """a tube's window full of light, and its glow on what is round it"""
    m = glass(box, hole)
    w, h = hole[2] - hole[0], hole[3] - hole[1]
    paint.plasma(w, h, LIGHT, seed)
    p = cv2.imread(LIGHT)[..., ::-1].astype(np.float32) / 255 * dim
    o = canvas(box)
    x, y = round((hole[0] - box[0]) * S), round((hole[1] - box[1]) * S)
    hh, ww = min(p.shape[0], o.shape[0] - y), min(p.shape[1], o.shape[1] - x)
    q = np.zeros(o.shape[:2] + (3, ), np.float32)
    q[y:y + hh, x:x + ww] = p[:hh, :ww]
    v = (np.arange(o.shape[0], dtype=np.float32) + .5) / S + box[1]
    r = np.clip((v - hole[1]) / h, 0, 1)
    rim = .55 * np.exp(-((r - .10) / .05)**2) + .25 * np.exp(-((r - .93) / .04)**2)
    q += rim[:, None, None] * np.array([.30, .55, .95], np.float32) * .55
    f = np.ones(o.shape[1], np.float32) if fade is None else fade((np.arange(o.shape[1]) + .5) / S + box[0])
    a = m * alpha * f[None, :]
    o = np.dstack([np.clip(q, 0, 1) * a[..., None], a])
    g = halo(m * f[None, :], (.10, .40, 1.0), parts)
    return over(o, g)


def save(n, a):
    k = np.maximum(a[..., 3:], 1 / 512)
    c = np.clip(a[..., :3] / k, 0, 1)
    o = np.dstack([c[..., 2], c[..., 1], c[..., 0], a[..., 3]])
    d = (np.random.default_rng(1).random(o.shape[:2]) - .5)[..., None] * .6
    o[..., :3] = np.clip(o[..., :3] + d / 255 * (o[..., :3] > 0), 0, 1)
    o = (np.clip(o, 0, 1) * 255 + .5).astype(np.uint8)
    o[o[..., 3] == 0] = 0
    cv2.imwrite(n, o, [cv2.IMWRITE_PNG_COMPRESSION, 9])
    print(n, o.shape[1], o.shape[0], os.path.getsize(n) // 1024, 'KB')


def everything(folder, out, scale):
    """from the renders in folder to the pictures in out"""
    global S, LIGHT
    S = paint.S = scale
    LIGHT = os.path.join(folder, 'light.png')

    def at(n):
        return os.path.join(folder, n + '.png')

    # ---- the three machines
    save(os.path.join(out, 'menu.png'), shadow(grade(load(at('r_menu'), 148, 98)), .5, 1.0, 1.7, .62, .5, .45))
    for n in ('ask', 'work'):
        save(os.path.join(out, n + '.png'), shadow(grade(load(at('r_' + n), 100, 51)), .3, .7, 1.1, .60, .4, .45))
    # ---- the pieces
    P = {}

    def bit(n, box):
        return load(at('b_' + n), box[2] - box[0], box[3] - box[1])

    def put(n, box, a):
        P[n] = (box, a)

    def grow(a, box, new):
        o = canvas(new)
        x, y = round((box[0] - new[0]) * S), round((box[1] - new[1]) * S)
        o[y:y + a.shape[0], x:x + a.shape[1]] = a[:o.shape[0] - y, :o.shape[1] - x]
        return o

    rb = (-3.5, -5.4, 85.5, 5.4)
    hole = (2.345, -2.15, 79.235, 2.15)
    fr = grade(grow(bit('row', (-1.5, -4, 83.5, 4)), (-1.5, -4, 83.5, 4), rb))
    m = glass(rb, hole)
    fr *= (1 - m)[..., None]
    fade = lambda x: np.clip(1.0 - .62 * np.clip((x - 2) / 62, 0, 1)**.8, 0, 1).astype(np.float32)
    put('Row', rb, over(fr, light(rb, hole, 5, fade, .96, ((.5, .40), (1.7, .34)), .80)))
    pb = (5.0, -5.2, 30.8, 5.2)
    put('Page', pb, light(pb, (8.55, -1.85, 27.25, 1.85), 1))
    put('Button', (-1.5, -4, 19.5, 4), shadow(grade(bit('button', (-1.5, -4, 19.5, 4))), .25, .45, .45, .7))
    bb = (-.6, -5, 18.1, 5)
    put('ButtonLit', bb, light(bb, (2.68, -1.85, 14.84, 1.85), 7))
    gb = (-1.2, -3.2, 50.35, 3.2)
    put('Bar', gb, light(gb, (0, -1.58, 49.15, 1.58), 9, None, 1.0, ((.4, .45), (1.0, .30))))
    put('Strip', (-1.5, -2, 19.3, 2), shadow(grade(bit('strip', (-1.5, -2, 19.3, 2))), .15, .30, .30, .6))
    put('LampOff', (-1.2, -1.2, 1.2, 1.2), grade(bit('lampoff', (-1.2, -1.2, 1.2, 1.2))))

    def lit(n, box, new, r, col, parts):
        a = grade(bit(n, box), .2, 1.1)
        a = grow(a, box, new)
        y, x = np.mgrid[0:a.shape[0], 0:a.shape[1]].astype(np.float32)
        d = np.hypot((x + .5) / S + new[0], (y + .5) / S + new[1])
        return over(a, np.zeros_like(a)), halo(np.clip((r - d) * S + .5, 0, 1), col, parts)

    a, h = lit('lampon', (-1.2, -1.2, 1.2, 1.2), (-2.2, -2.2, 2.2, 2.2), .70, (1.0, .50, .10), ((.35, .60), (.8, .45)))
    put('LampOn', (-2.2, -2.2, 2.2, 2.2), over(h * .38, over(a, h)))
    put('Slot', (-1, -2.2, 7.4, 2.2), shadow(grade(bit('slot', (-1, -2.2, 7.4, 2.2))), .15, .30, .30, .6))
    put('KnobOff', (-1.6, -1.6, 1.6, 1.6), shadow(grade(bit('knoboff', (-1.6, -1.6, 1.6, 1.6))), .12, .22, .20, .7))
    a, h = lit('knobon', (-1.6, -1.6, 1.6, 1.6), (-2.8, -2.8, 2.8, 2.8), .64, (1.0, .50, .10), ((.5, .65), (1.1, .45)))
    put('KnobOn', (-2.8, -2.8, 2.8, 2.8), over(h * .42, over(a, h)))
    put('Key', (-.8, -2.2, 8.8, 2.2), shadow(grade(bit('key', (-.8, -2.2, 8.8, 2.2))), .12, .28, .25, .6))
    for q in 'ABXY':
        put('Pad' + q, (-2.2, -2.2, 2.2, 2.2),
            shadow(grade(bit('pad' + q.lower(), (-2.2, -2.2, 2.2, 2.2))), .12, .25, .22, .6))
    put('Needle', (-2.6, -1.6, 7.0, 1.6), shadow(grade(bit('needle', (-2.6, -1.6, 7.0, 1.6))), 0, 0, .14, .35))
    w = grade(bit('well', (-.8, -.8, 12.8, 4.8)))
    put('Well', (-.8, -.8, 12.8, 4.8), shadow(w, .08, .15, .18, .5))
    put('Arrow', (-.7, -1.7, 2.3, 1.7), shadow(grade(bit('arrow', (-.7, -1.7, 2.3, 1.7)), .2), .10, .20, .18, .6))
    # ---- the sheet, in rows, and its table for ui_art.cpp (kPieces), which has to be the same
    W = 90.0
    order = sorted(P, key=lambda n: -(P[n][0][3] - P[n][0][1]))
    x = y = .5
    rh = 0
    at = {}
    for n in order:
        b = P[n][0]
        w, h = b[2] - b[0], b[3] - b[1]
        if x + w > W - .4:
            x = .5
            y += rh + .6
            rh = 0
        at[n] = (x, y)
        x = math.ceil((x + w + .6) * 2) / 2
        rh = max(rh, h)
    H = math.ceil(y + rh + .5)
    sheet = np.zeros((round(H * S), round(W * S), 4), np.float32)
    for n, (b, a) in P.items():
        X, Y = round(at[n][0] * S), round(at[n][1] * S)
        sheet[Y:Y + a.shape[0], X:X + a.shape[1]] = a
    save(os.path.join(out, 'parts.png'), sheet)
    names = 'Page Button ButtonLit Row Bar Strip LampOff LampOn Slot KnobOff KnobOn Key PadA PadB PadX PadY Needle Well Arrow'.split(
    )
    for n in names:
        b = P[n][0]
        print('    {kParts, %gf, %gf, {%gf, %gf, %gf, %gf}},  // %s' % (at[n][0], at[n][1], *b, n))
