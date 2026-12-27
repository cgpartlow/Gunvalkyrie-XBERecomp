"""Shapes and worn metals for the port's menus, in Blender. One unit is a hundredth of the screen's height; x runs right
and y down as on the screen, z towards the eye."""
import math
import os
import random
import time
import bpy
import bmesh  # after bpy, which brings it
from mathutils import Vector

FONT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'fonts', 'Eden Mills Bd.otf')


def reset(seed=7):
    bpy.ops.wm.read_factory_settings(use_empty=True)
    random.seed(seed)
    MATS.clear()


# ---- node graphs, written as expressions ----
class G:

    def __init__(s, tree):
        s.t = tree
        s.x = 0

    def n(s, kind, **kw):
        n = s.t.nodes.new(kind)
        s.x += 40
        n.location = (s.x, 0)
        for k, v in kw.items():
            setattr(n, k, v)
        return n

    def put(s, sock, v):
        if isinstance(v, bpy.types.NodeSocket):
            s.t.links.new(v, sock)
        elif isinstance(v, (tuple, list)) and hasattr(sock.default_value, '__len__'):
            d = list(v) + [1.0] * (len(sock.default_value) - len(v))
            sock.default_value = d[:len(sock.default_value)]
        else:
            sock.default_value = v

    def math(s, op, a, b=0.0, c=None, clamp=False):
        n = s.n('ShaderNodeMath', operation=op, use_clamp=clamp)
        s.put(n.inputs[0], a)
        s.put(n.inputs[1], b)
        if c is not None:
            s.put(n.inputs[2], c)
        return n.outputs[0]

    def add(s, a, b):
        return s.math('ADD', a, b)

    def sub(s, a, b):
        return s.math('SUBTRACT', a, b)

    def mul(s, a, b):
        return s.math('MULTIPLY', a, b)

    def map(s, v, a, b, c=0.0, d=1.0, smooth=True):
        n = s.n('ShaderNodeMapRange', interpolation_type='SMOOTHSTEP' if smooth else 'LINEAR')
        s.put(n.inputs[0], v)
        for i, q in enumerate((a, b, c, d)):
            s.put(n.inputs[i + 1], q)
        return n.outputs[0]

    def mix(s, a, b, f, mode='MIX'):
        n = s.n('ShaderNodeMix', data_type='RGBA', blend_type=mode)
        s.put(n.inputs[0], f)
        s.put(n.inputs[6], a)
        s.put(n.inputs[7], b)
        return n.outputs[2]

    def noise(s, vec, scale, detail=4.0, rough=.55, distort=0.0):
        n = s.n('ShaderNodeTexNoise')
        s.put(n.inputs['Vector'], vec)
        s.put(n.inputs['Scale'], scale)
        s.put(n.inputs['Detail'], detail)
        s.put(n.inputs['Roughness'], rough)
        s.put(n.inputs['Distortion'], distort)
        return n.outputs[0]

    def voro(s, vec, scale, feature='F1', rand=1.0):
        n = s.n('ShaderNodeTexVoronoi', feature=feature)
        s.put(n.inputs['Vector'], vec)
        s.put(n.inputs['Scale'], scale)
        s.put(n.inputs['Randomness'], rand)
        return n.outputs[0]

    def pos(s):
        return s.n('ShaderNodeNewGeometry').outputs['Position']

    def scale(s, vec, x, y, z, off=(0, 0, 0)):
        n = s.n('ShaderNodeMapping')
        s.put(n.inputs['Vector'], vec)
        n.inputs['Scale'].default_value = (x, y, z)
        n.inputs['Location'].default_value = off
        return n.outputs[0]

    def xyz(s, vec):
        n = s.n('ShaderNodeSeparateXYZ')
        s.put(n.inputs[0], vec)
        return n.outputs

    def ao(s, dist, samples=8):
        n = s.n('ShaderNodeAmbientOcclusion', samples=samples)
        s.put(n.inputs['Distance'], dist)
        return n.outputs['AO']

    def edge(s, radius, samples=4):
        """how far the normal of a rounded edge is from the face's own: 1 on edges"""
        b = s.n('ShaderNodeBevel', samples=samples)
        s.put(b.inputs['Radius'], radius)
        g = s.n('ShaderNodeNewGeometry')
        d = s.n('ShaderNodeVectorMath', operation='DOT_PRODUCT')
        s.put(d.inputs[0], b.outputs[0])
        s.put(d.inputs[1], g.outputs['Normal'])
        return s.sub(1.0, d.outputs['Value'])

    def ramp(s, v, stops):
        n = s.n('ShaderNodeValToRGB')
        e = n.color_ramp.elements
        while len(e) < len(stops):
            e.new(1.0)
        for q, (at, c) in zip(e, stops):
            q.position = at
            q.color = tuple(c) + (1.0, ) * (4 - len(c))
        s.put(n.inputs[0], v)
        return n.outputs[0]

    def bump(s, h, strength, dist=.1, normal=None):
        n = s.n('ShaderNodeBump')
        s.put(n.inputs['Strength'], strength)
        s.put(n.inputs['Distance'], dist)
        s.put(n.inputs['Height'], h)
        if normal is not None:
            s.put(n.inputs['Normal'], normal)
        return n.outputs[0]


def lin(r, g=None, b=None):
    if g is None:
        r, g, b = r
    f = lambda v: (v / 255 / 12.92 if v / 255 <= .04045 else ((v / 255 + .055) / 1.055)**2.4)
    return (f(r), f(g), f(b))


MATS = {}


def metal(name, clean, tarnish, dirt=(14, 9, 7), rough=(.24, .48), wear=.5, grime=.6, streak=None, scale=1.0, bump=.25,
          verdigris=0.0, edge=(255, 226, 170), pits=.4, metallic=1.0, seed=0.0, dent=0.0, dents=.28):
    """clean metal under tarnish in clouds and streaks, soot where little light gets in, bright along worn edges"""
    if name in MATS:
        return MATS[name]
    m = bpy.data.materials.new(name)
    m.use_nodes = True
    t = m.node_tree
    t.nodes.clear()
    g = G(t)
    out = g.n('ShaderNodeOutputMaterial')
    p = g.n('ShaderNodeBsdfPrincipled')
    t.links.new(p.outputs[0], out.inputs[0])
    P = g.scale(g.pos(), 1, 1, 1, (seed * 13.7, seed * 7.1, 0))
    big = g.noise(P, .22 * scale, 5, .6, .4)
    mid = g.noise(g.scale(P, 1, 1, 1, (31, 7, 3)), 1.1 * scale, 6, .65, .3)
    fine = g.noise(P, 7 * scale, 4, .7)
    f = g.add(g.mul(big, .55), g.mul(mid, .45))
    if streak:  # drawn or wiped along x or y
        if isinstance(streak, tuple):  # a frame's box: along its top and foot, and down its sides
            q = g.xyz(P)
            x0, y0, x1, y1 = streak
            dx = g.math('MINIMUM', g.sub(q[0], x0), g.sub(x1, q[0]))
            dy = g.math('MINIMUM', g.sub(g.mul(q[1], -1), y0), g.add(g.mul(q[1], 1), y1))
            side = g.map(g.sub(dy, dx), -.4, .4)
            sx = g.noise(g.scale(P, .10, 5, 5), 1.3 * scale, 4, .6)
            sy = g.noise(g.scale(P, 5, .10, 5), 1.3 * scale, 4, .6)
            s = g.add(g.mul(sx, g.sub(1.0, side)), g.mul(sy, side))
        else:
            s = g.noise(g.scale(P, *((.10, 5, 5) if streak == 'x' else (5, .10, 5))), 1.3 * scale, 4, .6)
        f = g.add(g.mul(f, .55), g.mul(s, .45))
    cloud = g.map(f, .36, .62)
    col = g.mix(lin(clean), lin(tarnish), cloud)
    spots = g.map(g.noise(g.scale(P, 1, 1, 1, (5, 55, 9)), 2.6 * scale, 7, .75), .56, .72)
    col = g.mix(col, lin(tuple(v * .45 for v in tarnish)), g.mul(spots, pits))
    occ = g.ao(.9, 6)
    soot = g.math('MULTIPLY', g.map(g.add(occ, g.mul(g.sub(mid, .5), .55)), .80, .30), grime, clamp=True)
    e = g.edge(.16)
    worn = g.math('MULTIPLY', g.map(g.add(e, g.mul(g.sub(mid, .5), .10)), .02, .16), wear, clamp=True)
    scr = g.map(g.voro(g.scale(P, .35, 3.2, 1), 1.4 * scale, 'DISTANCE_TO_EDGE'), .018, .004)
    scr = g.mul(scr, g.map(big, .45, .62))
    col = g.mix(col, lin(edge), g.math('MAXIMUM', worn, g.mul(scr, .25)))
    if verdigris:
        col = g.mix(col, lin((66, 122, 98)),
                    g.math('MULTIPLY', g.mul(soot, g.map(fine, .42, .62)), verdigris, clamp=True))
    col = g.mix(col, lin(dirt), soot)
    r = g.add(g.map(g.add(g.mul(cloud, .6), g.mul(fine, .4)), .15, .85, rough[0], rough[1], False), g.mul(soot, .35))
    r = g.sub(r, g.mul(worn, .10))
    g.put(p.inputs['Base Color'], col)
    g.put(p.inputs['Metallic'], metallic if metallic < 1 else g.sub(1.0, g.mul(soot, .75)))
    g.put(p.inputs['Roughness'], r)
    h = g.add(g.mul(mid, .5), g.add(g.mul(fine, .16), g.mul(scr, -.25)))
    g.put(
        p.inputs['Normal'],
        g.bump(h, bump, .12,
               g.bump(g.noise(g.scale(P, 1, 1, 1, (77, 3, 1)), dents, 2, .4), dent, 2.2) if dent else None))
    MATS[name] = m
    return m


def matte(name, col, rough=.6, spec=.4, noise=.25, emit=None, strength=0.0, dirt=.5, bump=.2):
    if name in MATS:
        return MATS[name]
    m = bpy.data.materials.new(name)
    m.use_nodes = True
    t = m.node_tree
    t.nodes.clear()
    g = G(t)
    out = g.n('ShaderNodeOutputMaterial')
    p = g.n('ShaderNodeBsdfPrincipled')
    t.links.new(p.outputs[0], out.inputs[0])
    P = g.pos()
    n = g.noise(P, 1.3, 6, .65, .3)
    c = g.mix(lin(col), lin(tuple(v * .5 for v in col)), g.mul(g.map(n, .4, .7), noise * 2))
    occ = g.ao(.8, 6)
    c = g.mix(c, lin((8, 6, 6)), g.mul(g.map(occ, .85, .3), dirt))
    g.put(p.inputs['Base Color'], c)
    g.put(p.inputs['Roughness'], rough)
    g.put(p.inputs['Specular IOR Level'], spec)
    g.put(p.inputs['Normal'], g.bump(g.noise(P, 5, 4), bump, .05))
    if emit:
        g.put(p.inputs['Emission Color'], lin(emit))
        g.put(p.inputs['Emission Strength'], strength)
    MATS[name] = m
    return m


def picture(name, path, box, shine=1.0, shade=.75, lit=False, rough=.5, spec=.3, reach=1.4):
    """an image laid over box (x0 y0 x1 y1 on the screen): a screen that shines by itself, or `lit` by the room"""
    if name in MATS:
        return MATS[name]
    m = bpy.data.materials.new(name)
    m.use_nodes = True
    t = m.node_tree
    t.nodes.clear()
    g = G(t)
    out = g.n('ShaderNodeOutputMaterial')
    q = g.xyz(g.pos())
    u = g.math('DIVIDE', g.sub(q[0], box[0]), box[2] - box[0])
    v = g.math('DIVIDE', g.sub(q[1], -box[3]), box[3] - box[1])
    c = g.n('ShaderNodeCombineXYZ')
    g.put(c.inputs[0], u)
    g.put(c.inputs[1], v)
    i = g.n('ShaderNodeTexImage', extension='EXTEND', interpolation='Cubic')
    i.image = bpy.data.images.load(path)
    g.put(i.inputs[0], c.outputs[0])
    occ = g.ao(reach, 12)
    col = g.mix(i.outputs[0], (0, 0, 0), g.mul(g.map(occ, .97, .25), shade))
    if lit:
        p = g.n('ShaderNodeBsdfPrincipled')
        g.put(p.inputs['Base Color'], col)
        g.put(p.inputs['Roughness'], rough)
        g.put(p.inputs['Specular IOR Level'], spec)
    else:
        p = g.n('ShaderNodeEmission')
        g.put(p.inputs[0], col)
        g.put(p.inputs[1], shine)
    t.links.new(p.outputs[0], out.inputs[0])
    MATS[name] = m
    return m


def shine(col, strength, name):
    """light of one colour"""
    m = bpy.data.materials.new(name)
    m.use_nodes = True
    g = G(m.node_tree)
    m.node_tree.nodes.clear()
    out = g.n('ShaderNodeOutputMaterial')
    p = g.n('ShaderNodeEmission')
    g.put(p.inputs[0], lin(col))
    g.put(p.inputs[1], strength)
    m.node_tree.links.new(p.outputs[0], out.inputs[0])
    return m


# ---- shapes ----
def link(o, mat=None):
    bpy.context.scene.collection.objects.link(o)
    if mat is not None:
        o.data.materials.append(mat)
    return o


def mesh(verts, faces, mat, smooth=40, bevel=0.0, seg=2):
    m = bpy.data.meshes.new('m')
    m.from_pydata([(x, -y, z) for x, y, z in verts], [], faces)
    m.validate()
    m.update()
    if smooth:
        m.shade_smooth()
        m.set_sharp_from_angle(angle=math.radians(smooth))
    o = link(bpy.data.objects.new('m', m), mat)
    if bevel:
        b = o.modifiers.new('b', 'BEVEL')
        b.width = bevel
        b.segments = seg
        b.limit_method = 'ANGLE'
        b.angle_limit = math.radians(35)
        b.harden_normals = False
    return o


def turned(prof, at, axis, mat, seg=56, bevel=0.0, smooth=32, flip=1, squash=1.0, open=False):
    """a body of revolution: prof is (along, radius) pairs from `at` along x, y (down the screen) or z"""
    V = []
    F = []
    n = len(prof)
    for t, r in prof:
        for k in range(seg):
            a = 2 * math.pi * k / seg
            c, s = r * math.cos(a), r * math.sin(a)
            t2 = t * flip
            V.append((at[0] + t2, at[1] + c,
                      at[2] + s * squash) if axis == 'x' else (at[0] + c, at[1] + t2,
                                                               at[2] + s * squash) if axis == 'y' else (at[0] + c,
                                                                                                        at[1] + s,
                                                                                                        at[2] + t2))
    for i in range(n - 1):
        for k in range(seg):
            a, b = i * seg + k, i * seg + (k + 1) % seg
            F.append((a, b, b + seg, a + seg))
    if prof[0][1] > 1e-4 and not open:
        F.append(tuple(range(seg)))
    if prof[-1][1] > 1e-4 and not open:
        F.append(tuple((n - 1) * seg + k for k in range(seg)))
    o = mesh(V, F, mat, smooth, bevel)
    bpy.context.view_layer.objects.active = o
    b = bmesh.new()
    b.from_mesh(o.data)
    bmesh.ops.remove_doubles(b, verts=b.verts, dist=1e-5)
    bmesh.ops.recalc_face_normals(b, faces=b.faces)
    b.to_mesh(o.data)
    b.free()
    o.data.shade_smooth()
    o.data.set_sharp_from_angle(angle=math.radians(smooth))
    return o


def block(x0, y0, x1, y1, z0, z1, mat, bevel=.08, seg=2):
    V = [(x0, y0, z0), (x1, y0, z0), (x1, y1, z0), (x0, y1, z0), (x0, y0, z1), (x1, y0, z1), (x1, y1, z1), (x0, y1, z1)]
    return mesh(V, [(0, 1, 2, 3), (7, 6, 5, 4), (4, 5, 1, 0), (5, 6, 2, 1), (6, 7, 3, 2), (7, 4, 0, 3)], mat, 40, bevel,
                seg)


def curve(kind='3D', res=12):
    c = bpy.data.curves.new('c', 'CURVE')
    c.dimensions = kind
    c.resolution_u = res
    return c


def plate(outer, holes, z0, z1, mat, bevel=.1, seg=3):
    """a flat piece cut from sheet, its edges rounded over by bevel; polygons in screen points"""
    c = curve('2D')
    c.fill_mode = 'BOTH'
    h = max(0.0, (z1 - z0) / 2 - bevel)
    c.extrude = h
    c.bevel_depth = bevel
    c.bevel_resolution = seg
    c.offset = -bevel
    for poly in [outer] + list(holes):
        s = c.splines.new('POLY')
        s.points.add(len(poly) - 1)
        s.use_cyclic_u = True
        for q, (x, y) in zip(s.points, poly):
            q.co = (x, -y, 0, 1)
    o = link(bpy.data.objects.new('p', c), mat)
    o.location = (0, 0, (z0 + z1) / 2)
    return o


def rect(x0, y0, x1, y1):
    return [(x0, y0), (x1, y0), (x1, y1), (x0, y1)]


def rrect(x0, y0, x1, y1, r, n=6):
    P = []
    for cx, cy, a0 in ((x1 - r, y0 + r, -90), (x1 - r, y1 - r, 0), (x0 + r, y1 - r, 90), (x0 + r, y0 + r, 180)):
        for k in range(n + 1):
            a = math.radians(a0 + 90 * k / n)
            P.append((cx + r * math.cos(a), cy + r * math.sin(a)))
    return P


def disc(cx, cy, r, n=48, a0=0, a1=360):
    return [(cx + r * math.cos(math.radians(a0 + (a1 - a0) * k / n)),
             cy + r * math.sin(math.radians(a0 + (a1 - a0) * k / n))) for k in range(n + (a1 - a0 < 360))]


def rounded(pts, r, n=8):
    """a path through points, its corners rounded by r"""
    P = [Vector(p) for p in pts]
    out = [P[0]]
    for i in range(1, len(P) - 1):
        a, b, c = P[i - 1], P[i], P[i + 1]
        d = min(r, (a - b).length * .5, (c - b).length * .5)
        p, q = b + (a - b).normalized() * d, b + (c - b).normalized() * d
        for k in range(n + 1):
            t = k / n
            out.append(p * (1 - t)**2 + b * 2 * t * (1 - t) + q * t * t)
    return out + [P[-1]]


def wire(pts, r, mat, corner=0.0, seg=4, cyclic=False):
    P = rounded([(p[0], p[1], p[2] if len(p) > 2 else 0)
                 for p in pts], corner) if corner else [Vector((p[0], p[1], p[2] if len(p) > 2 else 0)) for p in pts]
    c = curve('3D')
    c.bevel_depth = r
    c.bevel_resolution = seg
    c.use_fill_caps = True
    s = c.splines.new('POLY')
    s.points.add(len(P) - 1)
    s.use_cyclic_u = cyclic
    s.use_smooth = True
    for q, p in zip(s.points, P):
        q.co = (p[0], -p[1], p[2], 1)
    return link(bpy.data.objects.new('w', c), mat)


def coil(a, b, R, r, turns, mat, n=20, start=.75):
    """wire wound round the line from a to b (x or y runs along)"""
    down = abs(b[1] - a[1]) > abs(b[0] - a[0])
    P = []
    for i in range(int(turns * n) + 1):
        t = i / (turns * n)
        w = 2 * math.pi * (t * turns + start)
        x = a[0] + (b[0] - a[0]) * t
        y = a[1] + (b[1] - a[1]) * t
        z = a[2]
        P.append((x + R * math.cos(w), y, z + R * math.sin(w)) if down else (x, y + R * math.cos(w),
                                                                             z + R * math.sin(w)))
    return wire(P, r, mat, seg=3)


def dome(x, y, r, h, z, mat, seg=24, rings=6):
    return turned([(h * math.sin(math.pi / 2 * k / rings), r * math.cos(math.pi / 2 * k / rings))
                   for k in range(rings)] + [(h, 0.0)], (x, y, z), 'z', mat, seg, smooth=60)


def screw(x, y, r, z, mat, dark, turn=None):
    turned([(0, r), (.10 * r, r), (.34 * r, r * .86), (.40 * r, r * .6), (.40 * r, 0)], (x, y, z), 'z', mat, 24)
    a = random.random() * math.pi if turn is None else turn
    c, s = math.cos(a), math.sin(a)
    w = .13 * r
    l = .80 * r
    q = [(x + c * l - s * w, y + s * l + c * w), (x - c * l - s * w, y - s * l + c * w),
         (x - c * l + s * w, y - s * l - c * w), (x + c * l + s * w, y + s * l - c * w)]
    plate(q, [], z + .36 * r, z + .43 * r, dark, .005)


def rivet(x, y, r, z, mat):
    turned([(0, r * 1.18), (.10 * r, r * 1.18),
            (.12 * r, r)] + [(.12 * r + .62 * r * math.sin(math.pi / 2 * k / 6), r * math.cos(math.pi / 2 * k / 6))
                             for k in range(1, 6)] + [(.74 * r, 0)], (x, y, z), 'z', mat, 24, smooth=50)


def text(s, x, y, size, z, extrude, bevel, mat, align='LEFT', spacing=1.05, font=FONT):
    c = bpy.data.curves.new('t', 'FONT')
    c.font = bpy.data.fonts.load(font, check_existing=True)
    c.body = s
    c.size = size
    c.align_x = align
    c.align_y = 'TOP_BASELINE'
    c.space_character = spacing
    c.extrude = extrude
    c.bevel_depth = bevel
    c.bevel_resolution = 2
    c.resolution_u = 8
    o = link(bpy.data.objects.new('t', c), mat)
    o.location = (x, -y, z)
    return o


# ---- the room the metal reflects, the light, the eye ----
def room(level=1.0):
    w = bpy.data.worlds.new('w')
    bpy.context.scene.world = w
    w.use_nodes = True
    t = w.node_tree
    t.nodes.clear()
    g = G(t)
    out = g.n('ShaderNodeOutputWorld')
    bg = g.n('ShaderNodeBackground')
    t.links.new(bg.outputs[0], out.inputs[0])
    d = g.n('ShaderNodeTexCoord').outputs['Generated']
    q = g.xyz(d)

    def lobe(axis, a, b, col, k):
        v = Vector(axis).normalized()
        n = g.n('ShaderNodeVectorMath', operation='DOT_PRODUCT')
        g.put(n.inputs[0], d)
        n.inputs[1].default_value = v
        f = g.mul(g.map(n.outputs['Value'], math.cos(math.radians(a)), math.cos(math.radians(b))), k * level)
        return g.mix((0, 0, 0), lin(col), f)

    s = g.mix(lin((26, 24, 30)), lin((62, 58, 60)), g.map(q[1], -.8, .9))  # the dim room, lighter above
    L = [
        lobe((-.55, .62, .56), 42, 16, (255, 236, 205), 5.5),  # the window, upper left
        lobe((.70, .55, .45), 30, 10, (190, 205, 235), 1.3),  # a cold one, right
        lobe((.25, -.80, .55), 36, 12, (255, 140, 70), 1.1),  # the furnace's glow from below
        lobe((0, .05, 1), 46, 8, (230, 205, 175), .55)
    ]  # what is before the machine
    strip = g.mul(g.mul(g.map(q[1], .48, .60), g.map(q[1], .86, .74)), g.map(q[2], .10, .45))
    L.append(g.mix((0, 0, 0), lin((255, 238, 210)), g.mul(strip, 1.8 * level)))
    for l in L:
        s = g.mix(s, l, 1.0, 'ADD')
    g.put(bg.inputs[0], s)
    bg.inputs[1].default_value = 1.0


def sun(strength=2.2, size=9, direction=(-.62, .86, 1.25), col=(255, 232, 200)):
    l = bpy.data.lights.new('s', 'SUN')
    l.energy = strength
    l.angle = math.radians(size)
    l.color = lin(col)
    o = bpy.data.objects.new('s', l)
    bpy.context.scene.collection.objects.link(o)
    o.rotation_euler = Vector(direction).to_track_quat('Z', 'Y').to_euler()
    return o


def shoot(path, box, px, samples=32):
    """renders box (screen units) at px pixels to the unit"""
    s = bpy.context.scene
    cam = bpy.data.cameras.new('c')
    cam.type = 'ORTHO'
    w, h = box[2] - box[0], box[3] - box[1]
    cam.ortho_scale = max(w, h)
    cam.clip_end = 400
    o = bpy.data.objects.new('c', cam)
    s.collection.objects.link(o)
    o.location = ((box[0] + box[2]) / 2, -(box[1] + box[3]) / 2, 120)
    s.camera = o
    r = s.render
    r.engine = 'CYCLES'
    c = s.cycles
    c.device = 'CPU'
    c.samples = samples
    c.use_adaptive_sampling = True
    c.adaptive_threshold = .02
    c.use_denoising = True
    c.max_bounces = 6
    c.diffuse_bounces = 2
    c.glossy_bounces = 4
    c.transmission_bounces = 4
    c.caustics_reflective = False
    c.caustics_refractive = False
    c.sample_clamp_indirect = 4
    r.resolution_x = round(w * px)
    r.resolution_y = round(h * px)
    r.resolution_percentage = 100
    r.film_transparent = True
    s.view_settings.view_transform = 'Standard'
    s.view_settings.look = 'None'
    r.use_persistent_data = False
    r.image_settings.file_format = 'PNG'
    r.image_settings.color_mode = 'RGBA'
    r.image_settings.color_depth = '16'
    r.image_settings.compression = 15
    r.filepath = path
    r.threads_mode = 'AUTO'
    t = time.time()
    bpy.ops.render.render(write_still=True)
    print('rendered %s %dx%d in %.0f s' % (path, r.resolution_x, r.resolution_y, time.time() - t), flush=True)
