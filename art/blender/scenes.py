"""The machines: python scenes.py menu|ask|work|pieces folder pixels-a-unit samples. The folder has paint.py's pictures."""
import os
import sys
from parts import *

FOLDER = 'work'


def at(name):
    return os.path.join(FOLDER, name + '.png')


def light_and_shoot(name, box, px, samples):
    room()
    sun()
    shoot(at(name), box, px, samples)


# ---- the quick menu's
def menu(px, samples):
    reset(11)
    M = metals()
    # --- the bed everything is bolted to
    bed = [(2, -1.2), (128, -1.2), (130.5, 1.3), (130.5, 82.8), (128, 85.3), (2, 85.3), (-.5, 82.8), (-.5, 1.3)]
    plate(bed, [], -3.6, -2.6, M['iron'], .3, 3)
    # --- left: the pages' column
    pcb(M, .4, 13.2, 6.4, 69.5, -2.0, 21, 1.0)
    pcb(M, 29.6, 13.2, 35.6, 69.5, -2.0, 4, .9)
    pcb(M, 6.6, 13.4, 29.4, 69.4, -2.2, 9, .5)
    housing(M, .7, 14.4, 4.6, 27.6, -.6)
    housing(M, .7, 55.4, 4.6, 68.4, -.6)
    for i, (a, b) in enumerate(((31.2, 2), (34.4, 3), (37.6, 4), (40.8, 4), (44, 5), (47.2, 6))):
        x = 1.2 + .55 * i
        wire([(x, 28.2 + .2 * i, -1.2), (x, a, -1.2), (4.6 + .25 * (5 - i), a, -1.2),
              (4.6 + .25 * (5 - i), 17.2 + 6.8 * b, -1.2), (7, 17.2 + 6.8 * b, -1.2)], .11, M['copper'], .18)
    slots = [17.2 + 6.8 * i for i in range(8)]
    for i, y in enumerate(slots):
        tube(M, 5.2, y, 26.0, glass=picture('dusk%d' % i, at('dusk'), (5.2, y - 2.8, 31.2, y + 2.8), 1.0, .35))
        insulator(M, 31.0, y, k=.96)
    # --- the pipe down the middle, and along over the prompts
    turned([(-2.0, 1.05), (74, 1.05)], (36.8, 0, 0), 'y', M['brass'], 64)
    for y in slots:
        turned([(-.7, 1.05), (-.62, 1.28), (.62, 1.28), (.7, 1.05)], (36.8, y, 0), 'y', M['old'], 64)
        turned([(0, .95), (.5, .95), (.6, .75), (.95, .7), (.95, 0)], (35.95, y, 0), 'x', M['old'], 40, flip=-1)
    collar(M, 36.8, 9.6, True, 1.5, 2.4)
    collar(M, 36.8, 68.6, True, 1.5, 2.2)
    flange(M, 36.8, 1.2, True, 1.9)
    turned([(0, .80), (94, .80)], (37, 75.3, 0), 'x', M['brass'], 64)
    collar(M, 45.6, 75.3, False, 1.2, 2.4)
    collar(M, 126.4, 75.3, False, 1.2, 2.4)
    flange(M, 128.4, 75.3, False, 1.5)
    for a, n in ((60, 9), (96, 14)):
        coil((a, 75.3, 0), (a + n * .72, 75.3, 0), .98, .27, n, M['old'])
    # --- the screen the settings are on
    O = [(40.2, 3.2), (128.2, 3.2), (129.4, 4.4), (129.4, 18), (130.6, 19.2), (130.6, 32.8), (129.4, 34), (129.4, 44),
         (130.6, 45.2), (130.6, 58.8), (129.4, 60), (129.4, 72.4), (128.2, 73.6), (40.2, 73.6), (39.0, 72.4),
         (39.0, 4.4)]
    I = [(41.2, 4.6), (127.4, 4.6), (128.0, 5.2), (128.0, 17.4), (126.4, 19.0), (126.4, 33.0), (128.0, 34.6),
         (128.0, 43.4), (126.4, 45.0), (126.4, 59.0), (128.0, 60.6), (128.0, 71.6), (127.4, 72.2), (41.2, 72.2),
         (40.6, 71.6), (40.6, 5.2)]
    N = [rect(127.5, 20.4, 129.6, 31.6), rect(127.5, 46.4, 129.6, 57.6)]
    plate(O, [I] + N, -1.2, .9, M['frame'], .28, 4)
    plate([(x * 1.0, y) for x, y in O], [[(x + (.45 if x < 84 else -.45), y + (.45 if y < 38 else -.45))
                                          for x, y in I]] + N, -1.6, -1.0, M['black'], .02, 1)
    for y0, y1 in ((20.4, 31.6), (46.4, 57.6)):
        flat(127.3, y0 - .2, 129.8, y1 + .2, -1.5, M['black'])
        wire([(128.55, y0 - .2, -.5), (128.55, y1 + .2, -.5)], .32, M['black'])
        coil((128.55, y0 + .2, -.5), (128.55, y1 - .2, -.5), .68, .20, 17, M['sheet'])
    flat(40.2, 4.2, 128.4, 72.6, -1.3, picture('screen', at('screen'), (40.8, 4.4, 127.8, 72.4), 1.0, .8, reach=2.2))
    for y in (8, 10.6, 13.2, 37, 39.6, 42.2, 64, 66.6, 69.2):
        turned([(0, .32), (2.3, .32), (2.4, .25), (2.4, 0)], (129.2, y, -.2), 'x', M['sheet'], 28)
    for x, y in ((40.0, 4.0), (128.6, 4.0), (40.0, 72.8), (128.6, 72.8), (39.8, 38), (62, 3.9), (106, 3.9), (64, 72.9),
                 (84, 72.9), (104, 72.9)):
        screw(x, y, .34, .85, M['brass'], M['black'])
    # --- the boards the prompts are written on
    def window(x0, y0, x1, y1, tex, name, coils):
        flat(x0 + .3, y0 + .3, x1 - .3, y1 - .3, -1.6, picture(name, at(tex), (x0, y0, x1, y1), 1.25, .75))
        edging(M, x0, y0, x1, y1, 'copper', .42, -1.6, 0, 1.1, bev=.12)
        edging(M, x0 + .62, y0 + .62, x1 - .62, y1 - .62, 'old', .14, -1.55, 0, .45, bev=.05)
        for a, n in coils:
            coil((a, y1 - .2, -.6), (a + n * .62, y1 - .2, -.6), .48, .17, n, M['brass'])
        for x in (x0 + .05, x1 - .05):
            for y in (y0 + .05, y1 - .05):
                block(x - .75, y - .75, x + .75, y + .75, -1.4, -.35, M['red'], .12)
                rivet(x, y, .34, -.38, M['sheet'])

    window(43.4, 77.2, 129.2, 84.4, 'board', 'board', ((56, 13), (98, 13)))
    window(1.0, 77.2, 29.6, 84.4, 'board2', 'board2', ((14, 9), ))
    # --- the gauge where the pipe bends
    gauge(M, 36.8, 75.3, 4.7, at('dial'), .9)
    # --- the maker's plate
    plate(rrect(2.0, 2.0, 33.6, 12.0, .8), [], -1.7, -.7, M['old'], .22, 3)
    plate(rrect(2.9, 2.9, 32.7, 11.1, .4), [], -1.0, -.62, M['enamel'], .05, 2)
    edging(M, 2.75, 2.75, 32.85, 11.25, 'brass', .26, -.75, 0, .42, bev=.09)
    text('QUICK MENU', 17.8, 9.75, 5.5, -.52, .20, .07, M['bright'], 'CENTER', 1.03)
    text('GUNVALKYRIE', 17.8, 5.15, 1.75, -.55, .12, .035, M['bright'], 'CENTER', 1.42)
    for x in (3.7, 31.9):
        for y in (3.7, 10.3):
            screw(x, y, .42, -.62, M['brass'], M['black'])
    # --- under the pages: a feed with its valve, and three lamps
    turned([(0, .80), (31, .80)], (-.4, 75.0, -1.0), 'x', M['brass'], 56)
    collar(M, 24.6, 75.0, False, 1.15, 2.0, -1.0)
    collar(M, 2.4, 75.0, False, 1.15, 2.2, -1.0)
    turned([(-1.5, .8), (-1.4, 1.25), (-.6, 1.55), (.6, 1.55), (1.4, 1.25), (1.5, .8)], (18.6, 75.0, -1.0), 'x',
           M['old'], 56)
    wheel(M, 18.6, 73.6, 2.15, .9)
    for k, (c, gl) in enumerate((((40, 130, 255), .9), ((235, 30, 20), .8), ((255, 150, 30), .8))):
        orb(M, 5.6 + 2.9 * k, 72.2, .86, c, gl, -1.6)
    wire([(5.6, 73.4, -1.9), (5.6, 74.6, -1.9)], .12, M['copper'])
    wire([(8.5, 73.4, -1.9), (8.5, 74.6, -1.9)], .12, M['copper'])
    wire([(11.4, 73.4, -1.9), (11.4, 74.6, -1.9)], .12, M['copper'])
    pcb(M, 39.6, -.9, 59.8, 3.0, -2.0, 31, 1.0)
    pcb(M, 108.4, -.9, 126.4, 3.0, -2.0, 32, 1.0)

    # --- the beam, and the page's name hanging from it
    def beam(x0, x1, ball):
        turned([(0, 1.55), (x1 - x0, 1.55)], (x0, -3.0, -.4), 'x', M['wood'], 56)
        for x in (x0 + (x1 - x0) * .30, x0 + (x1 - x0) * .62):
            turned([(-.45, 1.55), (-.4, 1.72), (.4, 1.72), (.45, 1.55)], (x, -3.0, -.4), 'x', M['old'], 56)
        b = x1 if ball > 0 else x0
        block(b - 2.5, -5.4, b + 2.5, -.4, -1.8, .3, M['steel'], .25)
        turned([(0, 2.05), (.12, 2.1), (.3, 1.95), (.32, 1.75)], (b, -2.9, .3), 'z', M['steel'], 48)
        dome(b, -2.9, 1.72, 1.55, .3, M['steel'], 48, 14)
        for sx in (-2.0, 2.0):
            for sy in (-2.0, 2.0):
                rivet(b + sx, -2.9 + sy, .24, .28, M['brass'])
        wire([(b + ball * .9, -2.1, 1.2), (b + ball * 5.3, 1.5, .4)], .42, M['steel'])
        wire([(b + ball * 1.1, -2.0, 1.6), (b + ball * 5.3, 1.35, .85)], .09, M['chrome'])

    beam(3.0, 57.5, 1)
    beam(110.5, 127.5, -1)

    def corner(x0, x1):
        block(x0, -5.6, x1, 3.2 if x0 > 60 else 1.4, -1.8, .8, M['steel'], .3)
        block(x0 + .5, -5.2, x1 - .5, -3.6, .6, 1.0, M['old'], .12)
        block(x0 - .15, -.6, x1 + .15, .1, -1.6, 1.0, M['bronze'], .1)

    corner(-1.4, 3.6)
    corner(126.6, 131.4)
    tube(M, 62.4, 1.6, 43.2, 7.4, .4, glass=picture('title', at('title'), (66, -1.2, 102, 4.4), 1.0, .5),
         left='collar2', right='collar2', rail=.95, k=1.15)
    # --- rivets along the foot
    for x in (12, 24, 50, 62, 74, 86, 98, 110, 122):
        rivet(x, 84.95, .3, -2.6, M['old'])
    light_and_shoot('r_menu', (-9, -7, 139, 91), px, samples)


# ---- a question's, and the windows' with a bar
def panel(px, samples, work):
    reset(5)
    M = metals((28.6, 2.0, 90.6, 31.6))
    plate([(1.5, 0), (90.5, 0), (92, 1.5), (92, 41.5), (90.5, 43), (1.5, 43), (0, 41.5), (0, 1.5)], [], -3.6, -2.6,
          M['iron'], .3, 3)
    # --- the gauge's bay
    pcb(M, 1.0, 1.2, 27.2, 32.2, -2.0, 14, .85)
    housing(M, 1.2, 9.4, 4.4, 24.4, -.7)
    for i in range(5):
        x = 22.6 + .55 * i
        wire([(x, 2.2, -1.2), (x, 6.6 + .55 * i, -1.2), (26.9 - .25 * (4 - i), 6.6 + .55 * i, -1.2),
              (26.9 - .25 * (4 - i), 31.6, -1.2)], .12, M['copper'], .2)
    G_ = (14.4, 18.2)
    R = 7.2
    turned([(0, .95), (9, .95)], (G_[0], 24.4, -.2), 'y', M['brass'], 56)
    collar(M, G_[0], 30.6, True, 1.35, 1.7, -.2)
    flange(M, G_[0], 28.6, True, 1.7, -.2)
    turned([(0, .55), (8, .55)], (4.6, G_[1], -1.0), 'x', M['copper'], 32)
    collar(M, 6.0, G_[1], False, .8, 1.0, -1.0)
    gauge(M, G_[0], G_[1], R, at('dial6' if work else 'dial2'), .6, 10)
    plate(rrect(3.6, 1.7, 25.2, 6.1, .6), [], -1.7, -.75, M['old'], .18, 3)
    plate(rrect(4.3, 2.4, 24.5, 5.4, .3), [], -1.0, -.68, M['enamel'], .05, 2)
    edging(M, 4.15, 2.25, 24.65, 5.55, 'brass', .22, -.78, 0, .38, bev=.08)
    text('GUNVALKYRIE', 14.4, 4.72, 2.15, -.60, .12, .04, M['bright'], 'CENTER', 1.30)
    for x in (5.0, 23.8):
        screw(x, 3.9, .34, -.68, M['brass'], M['black'])
    # --- the screen the words are on
    O = [(29.8, 2.0), (89.4, 2.0), (90.6, 3.2), (90.6, 9.4), (91.8, 10.6), (91.8, 22.6), (90.6, 23.8), (90.6, 30.4),
         (89.4, 31.6), (29.8, 31.6), (28.6, 30.4), (28.6, 3.2)]
    I = [(30.7, 3.4), (88.7, 3.4), (89.2, 3.9), (89.2, 9.0), (87.6, 10.6), (87.6, 22.6), (89.2, 24.2), (89.2, 29.7),
         (88.7, 30.2), (30.7, 30.2), (30.2, 29.7), (30.2, 3.9)]
    N = [rect(88.7, 11.8, 90.8, 21.4)]
    plate(O, [I] + N, -1.2, .9, M['frame'], .28, 4)
    plate(O, [[(x + (.45 if x < 60 else -.45), y + (.45 if y < 17 else -.45)) for x, y in I]] + N, -1.6, -1.0,
          M['black'], .02, 1)
    flat(88.5, 11.6, 91, 21.6, -1.5, M['black'])
    wire([(89.75, 11.6, -.5), (89.75, 21.6, -.5)], .32, M['black'])
    coil((89.75, 12.0, -.5), (89.75, 21.2, -.5), .68, .20, 14, M['sheet'])
    flat(29.8, 3.0, 89.6, 30.6, -1.3, picture('screen', at('words'), (30.4, 3.2, 89.2, 30.4), 1.0, .8, reach=2.2))
    for y in (4.6, 6.6, 26, 28):
        turned([(0, .32), (2.2, .32), (2.3, .25), (2.3, 0)], (90.4, y, -.2), 'x', M['sheet'], 28)
    for x, y in ((29.5, 2.8), (89.8, 2.8), (29.5, 30.8), (89.8, 30.8), (50, 2.7), (69, 2.7), (50, 30.9), (69, 30.9),
                 (29.4, 17)):
        screw(x, y, .34, .85, M['brass'], M['black'])
    # --- the pipe along the foot
    turned([(0, .80), (93, .80)], (-.6, 33.4, 0), 'x', M['brass'], 64)
    collar(M, 2.4, 33.4, False, 1.2, 2.2)
    collar(M, 89.4, 33.4, False, 1.2, 2.2)
    collar(M, G_[0], 33.4, False, 1.35, 3.4)
    for a, n in ((36, 9), (66, 14)):
        coil((a, 33.4, 0), (a + n * .72, 33.4, 0), .98, .27, n, M['old'])
    # --- the board the buttons sit on
    x0, y0, x1, y1 = 1.0, 35.0, 91.0, 42.2
    flat(x0 + .3, y0 + .3, x1 - .3, y1 - .3, -1.6, picture('board', at('foot'), (x0, y0, x1, y1), 1.25, .75))
    edging(M, x0, y0, x1, y1, 'copper', .42, -1.6, 0, 1.1, bev=.12)
    edging(M, x0 + .62, y0 + .62, x1 - .62, y1 - .62, 'old', .14, -1.55, 0, .45, bev=.05)
    for a, n in ((8, 13), (34, 9)):
        coil((a, y1 - .2, -.6), (a + n * .62, y1 - .2, -.6), .48, .17, n, M['brass'])
    for x in (x0 + .05, x1 - .05):
        for y in (y0 + .05, y1 - .05):
            block(x - .75, y - .75, x + .75, y + .75, -1.4, -.35, M['red'], .12)
            rivet(x, y, .34, -.38, M['sheet'])
    # --- the beam over it
    turned([(0, 1.05), (84, 1.05)], (4, -.9, -.6), 'x', M['wood'], 56)
    for x in (20, 46, 72):
        turned([(-.4, 1.05), (-.35, 1.2), (.35, 1.2), (.4, 1.05)], (x, -.9, -.6), 'x', M['old'], 56)
    for a, b in ((-1.6, 4.2), (87.8, 93.6)):
        block(a, -2.5, b, 1.5, -1.8, .6, M['steel'], .25)
        block(a + .5, -2.1, b - .5, -.9, .45, .8, M['old'], .1)
        block(a - .12, .2, b + .12, .8, -1.6, .8, M['bronze'], .1)
    if work:  # the bar's tube, and the two buttons that put the window away
        tube(M, 31.6, 22.2, 54.4, 4.6, .2, glass=picture('dusk', at('dusk'), (31.6, 19.9, 86.0, 24.5), 1.0, .35),
             left='collar2', right='collar2', rail=.72, k=.72)
        for i, x in enumerate((82.9, 87.1)):
            turned([(-1.6, 2.0), (.9, 2.0), (1.15, 1.86), (1.2, 1.6), (1.0, 1.45), (.8, 1.4)], (x, 3.3, 0), 'z',
                   M['brass'], 56)
            turned([(.7, 1.42), (1.0, 1.36), (1.05, 1.2), (1.05, 0)], (x, 3.3, 0), 'z', M['enamel'], 48)
            a = .62
            for q in ([((x - a, 3.3 + a * .7), (x + a,
                                                3.3 + a * .7))] if i == 0 else [((x - a, 3.3 - a), (x + a, 3.3 + a)),
                                                                                ((x - a, 3.3 + a), (x + a, 3.3 - a))]):
                wire([(*q[0], 1.08), (*q[1], 1.08)], .15, M['bright'])
    light_and_shoot('r_work' if work else 'r_ask', (-4, -4, 96, 47), px, samples)


# ---- the pieces that move or come more than once, one picture each
def pieces(px, samples):

    def piece(name, box, build):
        reset(3)
        build(metals((-60, -60, 160, 60)))
        light_and_shoot('b_' + name, box, px, samples)

    def button(M):
        tube(M, 0, 0, 18, 5.4, glass=picture('dusk', at('dusk'), (0, -2.7, 18, 2.7), 1.0, .35), left='collar2',
             right='collar2', rail=.85, k=.80)

    piece('button', (-1.5, -4, 19.5, 4), button)

    def row(M):
        tube(M, 0, 0, 82, 5.3, glass=picture('dusk', at('dusk'), (0, -2.65, 82, 2.65), 1.0, .35), left='bullet',
             right='collar2', rail=.50, k=.70)

    piece('row', (-1.5, -4, 83.5, 4), row)
    LS = 1.78

    def strip(M):
        n = 10
        w = LS * n
        h = 1.30
        holes = [disc(LS * (i + .5), 0, .66, 40) for i in range(n)]
        plate(rrect(-.55, -h, w + .55, h, .2), holes, -.6, .15, M['copper'], .09, 3)
        flat(-.3, -h + .1, w + .3, h - .1, -1.1, M['black'])
        for i in range(n):
            turned([(.10, .86), (.30, .82), (.34, .74), (.22, .66), (-.2, .62)], (LS * (i + .5), 0, .05), 'z',
                   M['brass'], 40, open=True)
        for k in range(int((w + .6) / .34)):
            for y in (-h + .17, h - .17):
                dome(-.25 + .34 * k, y, .12, .11, .13, M['bright'], 10, 3)
        for x in (-.55, w + .55):
            block(x - .28, -h - .12, x + .28, h + .12, -.5, .35, M['red'], .1)

    piece('strip', (-1.5, -2, LS * 10 + 1.5, 2), strip)

    def bulb(col, glow, name):

        def f(M):
            m = bpy.data.materials.new(name)
            m.use_nodes = True
            p = m.node_tree.nodes['Principled BSDF']
            g = G(m.node_tree)
            q = g.n('ShaderNodeNewGeometry').outputs['Normal']
            d = g.n('ShaderNodeVectorMath', operation='DOT_PRODUCT')
            g.put(d.inputs[0], q)
            d.inputs[1].default_value = Vector((.15, -.2, .95)).normalized()
            k = g.map(d.outputs['Value'], .35, 1.0)
            g.put(p.inputs['Base Color'], lin(col[0]))
            g.put(p.inputs['Roughness'], .10)
            g.put(p.inputs['Specular IOR Level'], .8)
            g.put(p.inputs['Emission Color'], g.mix(lin(col[1]), lin(col[2]), k))
            g.put(p.inputs['Emission Strength'], glow)
            dome(0, 0, .70, .52, -.1, m, 40, 14)

        return f

    piece('lampoff', (-1.2, -1.2, 1.2, 1.2), bulb(((96, 92, 88), (20, 18, 18), (52, 50, 48)), .6, 'b0'))
    piece('lampon', (-1.2, -1.2, 1.2, 1.2), bulb(((120, 40, 8), (214, 64, 6), (255, 226, 150)), 1.25, 'b1'))

    def slot(M):
        w, h = 6.4, 2.9
        plate(rrect(0, -h / 2, w, h / 2, h / 2 - .01, 12),
              [rrect(.62, -h / 2 + .62, w - .62, h / 2 - .62, h / 2 - .63, 12)], -.6, .35, M['copper'], .20, 4)
        flat(.3, -1.2, w - .3, 1.2, -1.0, M['black'])

    piece('slot', (-1, -2.2, 7.4, 2.2), slot)

    def knob(col, glow, name):

        def f(M):
            turned([(-.4, 1.02), (.35, 1.02), (.55, .94), (.6, .80), (.45, .68), (.3, .64)], (0, 0, 0), 'z', M['brass'],
                   56, open=True)
            o = bulb(col, glow, name)
            o(M)
            bpy.context.scene.collection.objects[-1].scale = (.92, .92, 1)
            bpy.context.scene.collection.objects[-1].location = (0, 0, .30)

        return f

    piece('knoboff', (-1.6, -1.6, 1.6, 1.6), knob(((70, 78, 86), (16, 20, 26), (60, 74, 88)), .5, 'k0'))
    piece('knobon', (-1.6, -1.6, 1.6, 1.6), knob(((120, 40, 8), (214, 64, 6), (255, 226, 150)), 1.25, 'k1'))

    def key(M):
        w, h = 8.0, 3.1
        plate(rrect(0, -h / 2, w, h / 2, h / 2 - .01, 14),
              [rrect(.42, -h / 2 + .42, w - .42, h / 2 - .42, h / 2 - .43, 14)], -.5, .35, M['brass'], .16, 4)
        plate(rrect(.36, -h / 2 + .36, w - .36, h / 2 - .36, h / 2 - .37, 14), [], -.5, .06, M['enamel'], .12, 3)

    piece('key', (-.8, -2.2, 8.8, 2.2), key)
    for n, c in (('a', (40, 120, 20)), ('b', (170, 24, 12)), ('x', (16, 64, 190)), ('y', (196, 130, 0))):

        def pad(M, c=c, n=n):
            turned([(-.5, 1.55), (.1, 1.55), (.35, 1.46), (.40, 1.32), (.28, 1.20), (-.1, 1.16)], (0, 0, 0), 'z',
                   M['brass'], 56)
            m = matte('g' + n, c, .12, .7, .1, emit=c, strength=.55, dirt=.7, bump=.05)
            dome(0, 0, 1.2, .5, -.1, m, 44, 12)

        piece('pad' + n, (-2.2, -2.2, 2.2, 2.2), pad)

    def needle(M):
        r = 7.2
        plate([(-r * .26, -.30), (-r * .20, -.16), (0, -.17), (r * .80, -.055), (r * .84, 0), (r * .80, .055), (0, .17),
               (-r * .20, .16), (-r * .26, .30)], [], .55, .75,
              metal('nred', (176, 16, 10), (120, 10, 8), wear=.4, rough=(.3, .5), metallic=.05, edge=(230, 120, 90)),
              .05, 2)
        turned([(.4, .98), (.78, .98), (.92, .86), (.95, .62), (.90, .5), (1.05, .42), (1.12, .3), (1.12, 0)],
               (0, 0, 0), 'z', M['brass'], 48)

    piece('needle', (-2.6, -1.6, 7.0, 1.6), needle)

    def well(M):
        plate(rrect(0, 0, 12, 4.0, .3), [rrect(.42, .42, 11.58, 3.58, .12)], -.5, .30, M['copper'], .13, 3)
        flat(.2, .2, 11.8, 3.8, -.45, picture('duskw', at('dusk'), (0, -.3, 12, 4.3), .8, .5))

    piece('well', (-.8, -.8, 12.8, 4.8), well)

    def arrow(M):
        plate([(0, -1.05), (1.55, 0), (0, 1.05)], [[(.30, -.52), (1.02, 0), (.30, .52)]], -.4, .3, M['brass'], .11, 3)
        plate([(.22, -.66), (1.18, 0), (.22, .66)], [], -.4, .0, shine((255, 206, 96), 1.0, 'am'), .02, 1)

    piece('arrow', (-.7, -1.7, 2.3, 1.7), arrow)


if __name__ == '__main__':
    what, FOLDER, px, samples = sys.argv[1], os.path.abspath(sys.argv[2]), float(sys.argv[3]), int(sys.argv[4])
    if what == 'menu':
        menu(px, samples)
    elif what == 'pieces':
        pieces(px, samples)
    else:
        panel(px, samples, what == 'work')
