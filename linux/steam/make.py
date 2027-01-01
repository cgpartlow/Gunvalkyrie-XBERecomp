"""Makes the game's pictures for the Steam library from the player's own copy of the game, on their PC:
python3 make.py OUT PORT [PREFIX [NAME...]]. OUT gets portrait, wide, hero, logo and icon.png, or only those named; PORT
is the folder the port is in, PREFIX its Wine prefix. None of the game's art is in this folder: words.png is this project's own, the name in Eden
Mills (CC0), as the game's own logo is a 3D model. Needs nothing but Python. Ends with 3 when it finds no game."""
import os
import re
import struct
import sys
import zlib

# ---- the game: its files, or a disc image, where the port looks for them (sdk/runtime/app/game_files.cpp)


class Folder:
    def __init__(self, path):
        self.path = path

    def read(self, name):
        p = self.path
        for part in name.split('/'):  # the names' case may differ
            p = os.path.join(p, next(n for n in sorted(os.listdir(p)) if n.lower() == part.lower()))
        with open(p, 'rb') as f:
            return f.read()


class Disc:
    def __init__(self, path):
        self.f = open(path, 'rb')
        for self.base in (0, 0x18300000, 0x0FD90000, 0x02080000):
            head = self.at(32 * 2048, 28)
            if head[:20] == b'MICROSOFT*XBOX*MEDIA':
                self.root = struct.unpack_from('<2I', head, 20)
                return
        raise ValueError('not an Xbox disc image')

    def at(self, where, n):
        self.f.seek(self.base + where)
        return self.f.read(n)

    def read(self, name):
        sector, size = self.root
        for part in name.split('/'):
            table, todo, seen = self.at(sector * 2048, size), [0], set()
            while todo:
                e = todo.pop()
                if e in seen or e + 14 > len(table):
                    continue
                seen.add(e)
                left, right, sector, size, _, n = struct.unpack_from('<2H2I2B', table, e)
                if table[e + 14:e + 14 + n].decode('latin-1').lower() == part.lower():
                    break
                todo += [4 * k for k in (left, right) if k and k != 0xFFFF]
            else:
                raise FileNotFoundError(name)
        return self.at(sector * 2048, size)


def places(port, prefix):
    yield os.path.join(port, 'assets')
    try:
        with open(os.path.join(port, 'settings.toml'), encoding='utf-8') as f:
            m = re.search(r'''^\s*game_path\s*=\s*(?:'([^'\n]*)'|"((?:[^"\\\n]|\\.)*)")''', f.read(), re.M)
    except (OSError, UnicodeDecodeError):
        return
    if not m:
        return
    p = m[1] if m[1] is not None else re.sub(r'\\(.)', r'\1', m[2])
    p = p.replace('\\', '/')
    if re.match('[A-Za-z]:', p):  # as Wine has it: Z: is /, the others are links in the prefix
        drive = p[:2].lower()
        p = p[2:] if drive == 'z:' else os.path.join(prefix, 'dosdevices', drive, p[2:].lstrip('/'))
    yield p


def find(port, prefix):
    for p in places(port, prefix):
        if os.path.isfile(p) and not p.lower().endswith('.iso'):
            p = os.path.dirname(p)
        games = [p] if os.path.isfile(p) else []
        if os.path.isdir(p):
            games = [p] + [os.path.join(p, n) for n in sorted(os.listdir(p)) if n.lower().endswith('.iso')]
        for g in games:
            try:
                game = Folder(g) if os.path.isdir(g) else Disc(g)
                game.read('data/xbox/spr_results_k1.spr')
                return game
            except (OSError, ValueError, StopIteration, struct.error):
                pass
    return None


# ---- pictures: [width, height, red, green, blue, alpha], a list of rows of 0 to 255 for each colour


def dxt(d, n, alpha):
    """DXT1, or DXT3 with alpha"""
    out, p = [[bytearray(n) for _ in range(n)] for _ in range(4)], 0
    R, G, B, A = out
    for by in range(0, n, 4):
        for bx in range(0, n, 4):
            al = None
            if alpha:
                al = int.from_bytes(d[p:p + 8], 'little')
                p += 8
            c0, c1, bits = struct.unpack_from('<2HI', d, p)
            p += 8
            a, b = (((c >> 11) * 255 // 31, (c >> 5 & 63) * 255 // 63, (c & 31) * 255 // 31, 255) for c in (c0, c1))
            if alpha or c0 > c1:
                C = a, b, tuple((2 * x + y) // 3 for x, y in zip(a, b)), tuple((x + 2 * y) // 3 for x, y in zip(a, b))
            else:
                C = a, b, tuple((x + y) // 2 for x, y in zip(a, b)), (0, 0, 0, 0)
            for i in range(16):
                y, x = by + (i >> 2), bx + (i & 3)
                R[y][x], G[y][x], B[y][x], A[y][x] = C[bits >> 2 * i & 3]
                if alpha:
                    A[y][x] = (al >> 4 * i & 15) * 17
    return out


def texture(b, number):
    """one of a file's textures (src/common/ui_textures.h says how they are stored)"""
    at = struct.unpack_from('<I', b, 8)[0] if b[:4] == b'SPR\0' else 0
    if b[at:at + 4] != b'TXRB':
        raise ValueError('no textures')
    at += 16
    for i in range(number + 1):
        n, word, levels = struct.unpack_from('<4xIII', b, at)
        f, packed = word & 63, word & 0x100
        at += 16
        px = 4 if f in (5, 6) else 2
        size = (n * n if f in (4, 6) else n * n // 2) if packed else n * n * px
        if i == number:
            break
        at += size
        for _ in range(1, levels if word & 0x400 else 1):
            size >>= 2
            if packed and size < 4:
                break
            at += size
    d = b[at:at + size]
    if packed:
        return [n, n, *dxt(d, n, f in (4, 6))]
    spread = [sum((i >> k & 1) << 2 * k for k in range(12)) for i in range(n)]
    order = [[s | spread[y] << 1 for s in spread] for y in range(n)] if word & 0x10000 else [range(y * n, y * n + n) for y in range(n)]
    if px == 4:
        planes = [d[2::4], d[1::4], d[0::4], d[3::4] if f == 6 else b'\xff' * (n * n)]
    else:
        v = struct.unpack('<%dH' % (n * n), d)
        shape = {1: (10, 31, 5, 31, 0, 31, 0, 0), 2: (11, 31, 5, 63, 0, 31, 0, 0), 3: (10, 31, 5, 31, 0, 31, 15, 1),
                 4: (8, 15, 4, 15, 0, 15, 12, 15)}[f]
        planes = [bytes((q >> s & m) * 255 // m for q in v) if m else b'\xff' * (n * n) for s, m in zip(shape[::2], shape[1::2])]
    return [n, n, *([[p[i] for i in row] for row in order] for p in planes)]


def crop(a, x0, y0, x1, y1):
    return [x1 - x0, y1 - y0, *([row[x0:x1] for row in p[y0:y1]] for p in a[2:])]


def fitted(rows, n):
    """a plane with n rows in place of its own: Catmull-Rom, widened when there are fewer"""
    m, out = len(rows), []
    step = m / n
    wide = max(1.0, step)
    for i in range(n):
        mid = (i + .5) * step - .5
        taps = []
        for k in range(int(mid - 2 * wide) - 1, int(mid + 2 * wide) + 2):
            x = abs(k - mid) / wide
            w = 1 + x * x * (1.5 * x - 2.5) if x < 1 else 2 + x * (-4 + x * (2.5 - .5 * x)) if x < 2 else 0
            if w:
                taps.append((w, rows[min(max(k, 0), m - 1)]))
        total = sum(w for w, _ in taps)
        row = [0.0] * len(rows[0])
        for w, r in taps:
            w /= total
            row = [q + v * w for q, v in zip(row, r)]
        out.append(row)
    return out


def resize(a, w, h):
    """colours are weighed by the alpha, so what is clear leaves no edge"""
    al = a[5]
    planes = [[[v * t / 255 for v, t in zip(r, s)] for r, s in zip(p, al)] for p in a[2:5]] + [al]
    planes = [fitted(p, h) for p in planes]
    planes = [list(zip(*fitted(list(zip(*p)), w))) for p in planes]
    al = [[min(max(v, 0), 255) for v in r] for r in planes[3]]
    back = [[[min(max(v * 255 / t, 0), 255) if t > .5 else 0 for v, t in zip(r, s)] for r, s in zip(p, al)] for p in planes[:3]]
    return [w, h, *back, al]


def lay(a, b, x, y):
    """b over a, its corner at x, y"""
    for j in range(max(0, -y), min(b[1], a[1] - y)):
        i0, i1 = max(0, -x), min(b[0], a[0] - x)
        t = [v / 255 for v in b[5][j][i0:i1]]
        s = slice(x + i0, x + i1)
        under = [v / 255 for v in a[5][y + j][s]]
        al = [p + q * (1 - p) for p, q in zip(t, under)]
        for k in (2, 3, 4):
            row = list(a[k][y + j])
            row[s] = [(c * p + d * q * (1 - p)) / r if r else 0 for c, d, p, q, r in zip(b[k][j][i0:i1], row[s], t, under, al)]
            a[k][y + j] = row
        row = list(a[5][y + j])
        row[s] = [v * 255 for v in al]
        a[5][y + j] = row


def dim(a, y0, y1, k):
    """darker from y0 down, to k of its light at y1"""
    for j in range(y0, a[1]):
        t = min(1, (j - y0) / (y1 - y0))
        t = 1 - (1 - k) * t * t * (3 - 2 * t)
        for p in a[2:5]:
            p[j] = [v * t for v in p[j]]


def plain(w, h, alpha):
    return [w, h, *([[0] * w for _ in range(h)] for _ in range(3)), [[alpha] * w for _ in range(h)]]


def read_png(path):
    """8 bits a colour with alpha, not interlaced"""
    with open(path, 'rb') as f:
        b = f.read()
    at, data = 8, b''
    w, h = struct.unpack_from('>2I', b, 16)
    while at < len(b):
        n, kind = struct.unpack_from('>I4s', b, at)
        if kind == b'IDAT':
            data += b[at + 8:at + 8 + n]
        at += n + 12
    data, line, planes = zlib.decompress(data), bytearray(w * 4), [[], [], [], []]
    for y in range(h):
        kind, up = data[y * (w * 4 + 1)], line
        line = bytearray(data[y * (w * 4 + 1) + 1:(y + 1) * (w * 4 + 1)])
        for i in range(w * 4 if kind else 0):
            a, c = (line[i - 4], up[i - 4]) if i > 3 else (0, 0)
            u = up[i]
            if kind == 4:
                p = a + u - c
                a = min((abs(p - a), 0, a), (abs(p - u), 1, u), (abs(p - c), 2, c))[2]
            line[i] = line[i] + (u if kind == 2 else (a + u) // 2 if kind == 3 else a) & 255
        for k in range(4):
            planes[k].append(line[k::4])
    return [w, h, *planes]


def write_png(path, a):
    w, h = a[:2]
    lines = []
    for y in range(h):
        line = bytearray(w * 4)
        for k in range(4):
            line[k::4] = bytes(int(min(max(v, 0), 255) + .5) for v in a[2 + k][y])
        lines.append(b'\0' + bytes(line))
    part = lambda kind, d: struct.pack('>I', len(d)) + kind + d + struct.pack('>I', zlib.crc32(kind + d))
    with open(path, 'wb') as f:
        f.write(b'\x89PNG\r\n\x1a\n' + part(b'IHDR', struct.pack('>2I5B', w, h, 8, 6, 0, 0, 0)) +
                part(b'IDAT', zlib.compress(b''.join(lines), 9)) + part(b'IEND', b''))


# ---- the five


def screen(game, name):
    """a whole screen: two layers, 640 x 480, one under the other in the texture"""
    t = texture(game.read('data/xbox/spr_%s.spr' % name), 0)
    a = crop(t, 0, 0, 640, 480)
    lay(a, crop(t, 0, 480, 640, 960), 0, 0)
    return a


def spread(v, w, r):
    """each place's sum with those up to r away, across and down"""
    def runs(row):
        s, out, n = [0.0], [], len(row)
        for q in row:
            s.append(s[-1] + q)
        return [s[min(i + r + 1, n)] - s[max(i - r, 0)] for i in range(n)]
    rows = [runs(v[i:i + w]) for i in range(0, len(v), w)]
    return [q for row in zip(*map(runs, zip(*rows))) for q in row]


def grown(m, w, r):
    return [q > .5 for q in spread(m, w, r)]


def filled(planes, gaps, w):
    """the gaps from what is round them: averages of ever larger squares, then smoothed"""
    out = []
    for p in planes:
        levels = [([0.0 if g else q for q, g in zip(p, gaps)], [0.0 if g else 1.0 for g in gaps], w, len(p) // w)]
        while min(levels[-1][2:]) > 2:
            c, k, lw, lh = levels[-1]
            nw, nh = (lw + 1) // 2, (lh + 1) // 2
            c2, k2 = [0.0] * (nw * nh), [0.0] * (nw * nh)
            for i, (q, n) in enumerate(zip(c, k)):
                j = i // lw // 2 * nw + i % lw // 2
                c2[j] += q
                k2[j] += n
            levels.append((c2, k2, nw, nh))
        up, uw = [0.0], 0
        for c, k, lw, lh in reversed(levels):
            up = [q / n if n else up[i // lw // 2 * uw + i % lw // 2] if uw else 0.0 for i, (q, n) in enumerate(zip(c, k))]
            uw = lw
        todo = [i for i, g in enumerate(gaps) if g]
        for _ in range(40):
            for i in todo:
                up[i] = (up[i - 1] + up[i + 1] + up[i - w] + up[i + w]) / 4
        out.append(up)
    return out


def without_words(a):
    """The words MISSION CLEAR!! off their screen. They are see-through: the letters tint what is under them and their
    outline halves it, so most of the painting can be worked out, and only the edges between are filled in."""
    X, Y, W, H = 48, 100, 346, 88
    c = [[v for row in p[Y:Y + H] for v in row[X:X + W]] for p in a[2:5]]
    light = lambda p: [.3 * r + .59 * g + .11 * b for r, g, b in zip(*p)]
    n = range(W * H)
    let = [r > 150 and r - g > 85 and 18 <= i % W < 328 and 16 <= i // W < 71 for i, (r, g) in enumerate(zip(c[0], c[1]))]
    edge = grown([not q for q in let], W, 1)
    inner = [p and not q for p, q in zip(let, edge)]
    near, zone, wide = (grown(let, W, r) for r in (2, 3, 4))
    ones = spread([1] * len(let), W, 3)
    dark = light(c)
    base = filled(c, wide, W)
    for _ in range(2):
        tint = [[q / o for q, o in zip(spread([v / max(g, 4) for v, g in zip(p, base[1])], W, 3), ones)] for p in base]
        lit = light(base)
        out, gaps = [list(p) for p in c], [False] * len(let)
        for i in n:
            if inner[i]:
                g = min(max(12 + (c[1][i] - 44) * 1.262, 2), 255)
                for k in range(3):
                    out[k][i] = tint[k][i] * g
            elif zone[i]:
                gaps[i] = let[i] or c[0][i] - c[1][i] > 1.35 * (tint[0][i] - 1) * c[1][i] + 10
                s = min(max(lit[i] / max(dark[i], 1), 1), 2)
                if near[i] and s > 1.6:
                    s = 2
                for k in range(3):
                    out[k][i] = c[k][i] * s
        # the letters brought to the level of what is known beside them
        for r in (10, 4):
            twice = lambda v: spread(spread(v, W, r), W, r)
            known = [not (p or q) for p, q in zip(inner, gaps)]
            ni, nk = twice(inner), twice(known)
            for p in out:
                mi, mk = twice([v * q for v, q in zip(p, inner)]), twice([v * q for v, q in zip(p, known)])
                for i in n:
                    if inner[i]:
                        f = (mk[i] / max(nk[i], 1e-3) + 4) / (mi[i] / max(ni[i], 1e-3) + 4)
                        p[i] = min(p[i] * min(max(f, .6), 1.9), 255)
        base = filled(out, gaps, W)
    # the colour of what is round each place, its own light
    lit = light(base)
    soft = [spread(spread(p, W, 5), W, 5) for p in base]
    mean = light(soft)
    for p, s, plane in zip(base, soft, a[2:5]):
        for y in range(H):
            row = list(plane[Y + y])
            row[X:X + W] = [min(lit[i] * s[i] / max(mean[i], 1), 255) if wide[i] else p[i] for i in range(y * W, y * W + W)]
            plane[Y + y] = row
    return a


def main(out, port, prefix='', *only):
    game = find(port, prefix)
    if not game:
        print('Steam artwork: the game was not found')
        return 3
    os.makedirs(out, exist_ok=True)
    words = read_png(os.path.join(os.path.dirname(os.path.abspath(__file__)), 'words.png'))
    emblem = crop(texture(game.read('data/xbox/spr_gamefix.spr'), 1), 416, 233, 505, 312)
    name = lambda w: resize(words, w, round(w * words[1] / words[0]))

    def portrait():
        """the painting on the game's box, from the MISSION CLEAR screen, its top mirrored and darkened under the name"""
        b = resize(crop(without_words(screen(game, 'missionclear')), 205, 0, 625, 480), 600, 686)
        a = [600, 900, *([list(r) for r in p[213::-1] + p] for p in b[2:])]
        for j in range(290):
            t = max(0, (j - 60) / 230)
            t *= t * (3 - 2 * t)
            for p in a[2:5]:
                p[j] = [v * t for v in p[j]]
        lay(a, name(560), 20, 62)
        return a

    def wide():
        """Kelly and Saburouta, from a stage's loading screen, between its words"""
        a = resize(crop(screen(game, 'load_st1'), 40, 118, 630, 394), 920, 430)
        dim(a, 220, 430, .25)
        lay(a, name(500), 390, 322)
        return a

    def hero():
        """the same two, to the right out of the black: Steam lays the logo at the left and its own icons at the top right"""
        a = plain(1280, 413, 255)
        b = resize(crop(screen(game, 'load_st1'), 0, 124, 515, 330), 1030, 413)
        for p in b[2:5]:
            for row in p:
                row[:200] = [v * (t := i / 200) * t * (3 - 2 * t) for i, v in enumerate(row[:200])]
        lay(a, b, 250, 0)
        return a

    def logo():
        a = plain(960, 200, 0)
        lay(a, resize(emblem, 214, 190), 0, 5)
        lay(a, name(735), 222, 40)
        return a

    def icon():
        a = plain(256, 256, 0)
        lay(a, resize(emblem, 256, 227), 0, 14)
        return a

    for make in (portrait, wide, hero, logo, icon):
        if not only or make.__name__ in only:
            write_png(os.path.join(out, make.__name__ + '.png'), make())
    print('Steam artwork: made from the game')
    return 0


if __name__ == '__main__':
    sys.exit(main(*sys.argv[1:]))
