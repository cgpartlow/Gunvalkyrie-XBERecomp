"""The flat pictures in the machines: the screens' blue glass, the boards behind the prompts, the gauges' faces, the light
in the tubes. Painted at S pixels to a unit."""
import math
import os
import random
import cv2
import numpy as np

S = 21.6


def noise(h, w, cell, oct=5, rough=.55, seed=0, stretch=(1, 1)):
    r = np.random.default_rng(seed)
    o = np.zeros((h, w), np.float32)
    a = 1.0
    t = 0
    for k in range(oct):
        ch, cw = max(2, int(h / (cell * stretch[1] / 2**k)) + 3), max(2, int(w / (cell * stretch[0] / 2**k)) + 3)
        o += a * cv2.resize(r.random((ch, cw), np.float32),
                            (w + int(2 * w / cw), h + int(2 * h / ch)), interpolation=cv2.INTER_CUBIC)[:h, :w]
        t += a
        a *= rough
        if cell / 2**(k + 1) < 1.5:
            break
    return o / t


def sm(v, a, b):
    t = np.clip((v - a) / (b - a), 0, 1)
    return t * t * (3 - 2 * t)


def die(w, h, seed=1, dense=1.0, unit=S, fine=9.0):
    """circuits as on a chip, 0 to 1: drawn at `fine` dots to a unit and enlarged, as the game's boards are"""
    rnd = random.Random(seed)
    r = np.random.default_rng(seed)
    W, H = int(w / unit * fine) + 2, int(h / unit * fine) + 2
    im = np.zeros((H, W), np.float32)

    def fill(x0, y0, x1, y1, v):
        k = rnd.random()
        st = rnd.choice((2, 2, 3, 3, 4))
        q = im[y0:y1, x0:x1]
        if q.size == 0:
            return
        hh, ww = q.shape
        if k < .24:
            q[::st] = np.maximum(q[::st], v * r.uniform(.4, 1, (len(q[::st]), 1)))
        elif k < .48:
            q[:, ::st] = np.maximum(q[:, ::st], v * r.uniform(.4, 1, (1, q[:, ::st].shape[1])))
        elif k < .58:
            q[::st, ::st] = v
        elif k < .76:  # broken lines
            for y in range(0, hh, st):
                x = 0
                while x < ww:
                    l = rnd.randint(2, 18)
                    q[y, x:x + l] = np.maximum(q[y, x:x + l], v * rnd.uniform(0, 1))
                    x += l + rnd.randint(1, 3)
        elif k < .88:
            for x in range(0, ww, st):
                y = 0
                while y < hh:
                    l = rnd.randint(2, 12)
                    q[y:y + l, x] = np.maximum(q[y:y + l, x], v * rnd.uniform(0, 1))
                    y += l + rnd.randint(1, 3)
        elif k < .95:
            q[:] = np.maximum(q, v * .25)
            q[0] = q[-1] = v * .8
            q[:, 0] = q[:, -1] = v * .8

    def split(x0, y0, x1, y1, d, lv, v):
        w_, h_ = x1 - x0, y1 - y0
        m = int(fine * lv)
        if d == 0 or (w_ < m * 2 and h_ < m * 2) or (d < 5 and rnd.random() < .10):
            if rnd.random() < dense:
                fill(x0 + 1, y0 + 1, x1 - 1, y1 - 1, v * rnd.choice((.25, .4, .55, .75, 1)))
            return
        if w_ * rnd.uniform(.5, 1.6) > h_:
            c = int(x0 + w_ * rnd.uniform(.2, .8))
            split(x0, y0, c, y1, d - 1, lv, v)
            split(c, y0, x1, y1, d - 1, lv, v)
        else:
            c = int(y0 + h_ * rnd.uniform(.2, .8))
            split(x0, y0, x1, c, d - 1, lv, v)
            split(x0, c, x1, y1, d - 1, lv, v)

    split(0, 0, W, H, 11, .9, .85)
    split(0, 0, W, H, 9, 2.6, .45)
    for _ in range(int(W * H / fine / fine / 9)):  # buses over it all
        n = rnd.randint(1, 4)
        v = rnd.uniform(.4, 1)
        y = rnd.randrange(H)
        x = rnd.randrange(W)
        if rnd.random() < .6:
            l = int(rnd.uniform(3, 24) * fine)
            for i in range(n):
                im[min(y + i * 2, H - 1), x:x + l] = v
        else:
            l = int(rnd.uniform(2, 10) * fine)
            for i in range(n):
                im[y:y + l, min(x + i * 2, W - 1)] = v
    M = np.float32([[unit / fine, 0, 0], [0, unit / fine, 0]])
    return np.clip(cv2.warpAffine(im, M, (w, h), flags=cv2.INTER_CUBIC, borderMode=cv2.BORDER_REPLICATE), 0, 1)


def save(n, a):
    cv2.imwrite(n, np.clip(a[..., ::-1] * 255 + .5, 0, 255).astype(np.uint8))


def scan(h, w, pitch, deep):
    y = np.arange(h, dtype=np.float32)[:, None]
    return 1 - deep * (.5 + .5 * np.cos(y / (pitch * S) * 2 * math.pi)) * np.ones((1, w), np.float32)


def screen(w, h, name, seed=3, centre=(19, 15), R=27, sheen=1.0):
    """the in-game menu window's blue under old glass: circuits asleep at its edges, an instrument's scale drawn on it"""
    W, H = int(w * S), int(h * S)
    y, x = np.mgrid[0:H, 0:W].astype(np.float32)
    v = y / H
    col = np.zeros((H, W, 3), np.float32)
    for c, (a, b) in enumerate(((1, 0), (22, 9), (84, 40))):
        col[..., c] = (a + (b - a) * v) / 255
    d = die(W, H, seed, 1.0)
    n = noise(H, W, 15 * S, 5, .5, seed)
    e = np.minimum(np.minimum(x, W - x) / (20 * S), np.minimum(y, H - y) / (15 * S))
    edge = 1 - sm(e, 0, 1)
    col += (d * (.10 + .90 * edge**1.5) *
            (.35 + .65 * sm(n, .30, .62)))[..., None] * np.array([.030, .125, .215], np.float32)
    if R:
        cx, cy = (w - centre[0]) * S, (h - centre[1]) * S
        r = np.hypot(x - cx, y - cy) / S
        a = np.arctan2(y - cy, x - cx)
        L = np.zeros((H, W), np.float32)
        k0 = R / 27
        line = lambda q, t: np.clip((t / 2 - np.abs(r - q * k0)) * S + .5, 0, 1)
        for q, t, k in ((8, .16, .8), (15.8, .16, .8), (17.4, .14, .6), (27, .16, .8)):
            L = np.maximum(L, line(q, t) * k)
        L = np.maximum(L, line(23.2, 2.2 * k0) * .40 * ((np.mod(a + 2.2, 2 * math.pi / 3) < 1.45)))
        sp = np.abs(((a / (math.pi / 4) + .35 + .5) % 1) - .5) * (math.pi / 4) * r
        L = np.maximum(L, np.clip((.08 - sp) * S + .5, 0, 1) * ((r > 8 * k0) & (r < 15.8 * k0)) * .7)
        tk = np.abs(((a / (math.pi / 60) + .5) % 1) - .5) * (math.pi / 60) * r
        L = np.maximum(L, np.clip((.06 - tk) * S + .5, 0, 1) * ((r > 25.2 * k0) & (r < 27 * k0)) * .8)
        col += (L * (.45 + .9 * sm(noise(H, W, 3 * S, 4, .6, seed + 3), .3, .7)))[..., None] * np.array(
            [.030, .105, .170], np.float32)
    col *= scan(H, W, .42, .24)[..., None] * (1 - .55 * sm(1 - e, .30, 1.0))[..., None]
    g = noise(H, W, 3.2 * S, 6, .66, seed + 9)
    f = noise(H, W, .8 * S, 4, .7, seed + 5)
    dirt = sm(g * .75 + edge * .30, .56, .86) * (.35 + .65 * f)
    col = col * (1 - .70 * dirt[..., None]) + np.array([.050, .034, .020], np.float32) * (dirt * .55)[..., None]
    col += (sheen * .020 * sm(1 - np.abs((x + y * .85) / (W * .62) - .42) / .30, 0, 1) *
            (1 - v))[..., None] * np.array([.7, .9, 1.2], np.float32)  # the room on the glass
    save(name, col)


def board(w, h, name, seed=5, bright=1.0):
    """the green black board of the game's message window: circuits everywhere, a few strips lit"""
    W, H = int(w * S), int(h * S)
    d = die(W, H, seed)
    d2 = die(W, H, seed + 50)
    d3 = die(W, H, seed + 90, .7)
    n = noise(H, W, 8 * S, 4, .5, seed)
    m = noise(H, W, 5 * S, 4, .55, seed + 7)
    col = np.zeros((H, W, 3), np.float32) + np.array([.026, .030, .024], np.float32)
    col += (d * sm(n, .25, .70))[..., None] * np.array([.230, .200, .080], np.float32)
    col += (d2 * sm(1 - n, .30, .75))[..., None] * np.array([.070, .150, .105], np.float32)
    col += (d3 * sm(m, .52, .75))[..., None] * np.array([.260, .120, .045], np.float32)
    x = np.arange(W, dtype=np.float32) / S
    strip = np.zeros(W, np.float32)
    for c, b, k in ((w * .045, 1.0, .55), (w * .79, 2.6, .8), (w * .845, .5, .5), (w * .93, .7, .4)):
        strip += k * np.clip((b / 2 - np.abs(x - c)) * 4 + .5, 0, 1)
    col += (strip[None] *
            (.5 + .9 * noise(H, W, 1.2 * S, 3, .7, seed + 2)))[..., None] * np.array([.055, .150, .055], np.float32)
    col *= scan(H, W, .42, .30)[..., None] * bright
    v = np.arange(H, dtype=np.float32) / H
    col *= (1 - .45 * np.abs(v - .5) * 2)[:, None, None]
    save(name, col)


def dial(r, marks, name, minor=2, seed=2):
    """the gauge's cream face: its scale, its age"""
    N = int(r * 2 * S * 1.6)
    q = N / (2 * r)
    y, x = np.mgrid[0:N, 0:N].astype(np.float32)
    x = (x + .5) / q - r
    y = (y + .5) / q - r
    R = np.hypot(x, y)
    a = np.arctan2(y, x)
    col = np.zeros((N, N, 3), np.float32) + np.array([.850, .780, .615], np.float32)
    n = noise(N, N, 2.6 * q, 6, .6, seed)
    m = noise(N, N, .42 * q, 4, .62, seed + 1)
    st = np.clip(sm(R / r, .60, 1.05) * .62 + sm(n, .56, .80) * .30, 0, 1)
    col = col * (1 - st[..., None]) + col * np.array([.70, .52, .32], np.float32) * st[..., None]
    col *= (1 - .26 * sm(m + .13 * sm(R / r, .50, 1), .72, .90))[..., None]
    ink = np.zeros((N, N), np.float32)
    A0, A1 = math.pi * .80, math.pi * 2.20
    steps = (marks - 1) * minor
    for k in range(steps + 1):
        t = A0 + (A1 - A0) * k / steps
        big = k % minor == 0
        dx, dy = math.cos(t), math.sin(t)
        along = x * dx + y * dy
        off = np.abs(-x * dy + y * dx)
        l0, l1, wd = (.66, .90, .055) if big else (.79, .90, .030)
        ink = np.maximum(
            ink,
            np.clip((wd * r / 2 - off) * q + .5, 0, 1) * ((along > l0 * r) & (along < l1 * r)) * (1 if big else .8))
    on = ((np.mod(a, 2 * math.pi) >= A0) | (np.mod(a, 2 * math.pi) <= A1 - 2 * math.pi))
    ink = np.maximum(ink, np.clip((.018 * r - np.abs(R - .90 * r)) * q + .5, 0, 1) * on * .9)
    red = np.clip((.05 * r - np.abs(R - .955 * r)) * q + .5, 0, 1) * ((np.mod(a - A0, 2 * math.pi) > (A1 - A0) * .86) &
                                                                      (np.mod(a - A0, 2 * math.pi) < (A1 - A0) * 1.0))
    wear = .75 + .25 * sm(m, .3, .6)
    ink *= wear
    col = col * (1 - ink[..., None] * .92) + np.array([.07, .05, .04], np.float32) * ink[..., None] * .92
    col = col * (1 - red[..., None] * .8) + np.array([.55, .06, .03], np.float32) * red[..., None] * .8
    save(name, col)


def plasma(w, h, name, seed=1, warm=False):
    """light in a tube: streaks along it, brightest in the middle"""
    W, H = int(w * S), int(h * S)
    v = (np.arange(H, dtype=np.float32) + .5) / H
    mid = np.exp(-((v - .5) / .23)**2)[:, None]
    n = noise(H, W, 2.2 * S, 5, .6, seed, (9, .6))
    m = noise(H, W, 1.0 * S, 4, .6, seed + 4, (16, .35))
    f = np.clip(.25 + .95 * mid * (.45 + 1.0 * sm(n, .3, .7)), 0, 1.3)
    a, b, c = ((np.array([.00, .05, .30]), np.array([.00, .26, .86]), np.array([.36, .80, 1.0])) if not warm else
               (np.array([.01, .04, .24]), np.array([.01, .24, .42]), np.array([.14, .62, .62])))
    t = f[..., None]
    col = np.where(t < .6, a + (b - a) * t / .6, b + (c - b) * (t - .6) / .7 * .8)
    col += (sm(m, .62, .80) * mid)[..., None] * np.array([.25, .45, .45]) * .6
    col *= scan(H, W, .42, .12)[..., None]
    col *= (1 - .5 * np.abs(v - .5) * 2)[:, None, None]
    save(name, col.astype(np.float32))


def dusk(w, h, name):
    """what an unlit tube holds: black, a little blue low down"""
    W, H = int(w * S), int(h * S)
    v = (np.arange(H, dtype=np.float32) + .5) / H
    k = np.exp(-((v - .62) / .20)**2)
    col = np.zeros((H, W, 3), np.float32) + k[:, None, None] * np.array([.004, .040, .170], np.float32)
    col *= (.8 + .4 * noise(H, W, 2 * S, 3, .5, 4, (8, .7)))[..., None]
    save(name, col)


def everything(folder):
    f = lambda n: os.path.join(folder, n + '.png')
    screen(87, 68, f('screen'))
    board(86, 7.2, f('board'))
    board(29, 7.2, f('board2'), 8)
    dial(4.7, 8, f('dial'), 2, 31)
    plasma(36, 5.6, f('title'), 2, True)
    dusk(26, 5.6, f('dusk'))
    screen(58.8, 27.2, f('words'), 12, (10, 7.5), 18)
    board(90, 7.2, f('foot'), 17)
    dial(7.2, 2, f('dial2'), 10, 23)
    dial(7.2, 6, f('dial6'), 5, 23)
