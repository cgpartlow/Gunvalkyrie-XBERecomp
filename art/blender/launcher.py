"""The Linux launcher's window (the linux folder), from the same parts as the port's other menus:
python launcher.py render|finish folder ../../linux [samples]. One unit is 1/90 of the window's height."""
import os
import sys
import numpy as np
import paint

W, H, PX = 160, 90, 12  # the window is 16:9, its picture 1920 x 1080
BUTTON, BAR, LONG = (-.9, -3.3, 44.9, 3.3), (-.6, -2.3, 60.6, 2.3), (44, 60)


def machine(at, samples):
    from parts import (reset, metals, plate, rect, rrect, pcb, housing, wire, turned, collar, flange, coil, flat, block,
                       picture, screw, rivet, edging, gauge, text)
    from scenes import light_and_shoot
    reset(19)
    M = metals((55, 14, 154, 71.5))
    plate([(3, 2), (157, 2), (158.5, 3.5), (158.5, 87), (157, 88.5), (3, 88.5), (1.5, 87), (1.5, 3.5)], [], -3.6, -2.6,
          M['iron'], .3, 3)

    def frame(x0, y0, x1, y1, tex, name, notches=()):
        """a copper frame round a blue screen, with springs behind slots in its right side"""
        O = [(x0 + 1.2, y0), (x1 - 1.2, y0), (x1, y0 + 1.2)]
        I = [(x1 - 2, y0 + 1.4), (x1 - 1.4, y0 + 2)]
        for a, b in notches:
            O += [(x1, a - 2.4), (x1 + 1.2, a - 1.2), (x1 + 1.2, b + 1.2), (x1, b + 2.4)]
            I += [(x1 - 1.4, a - 2.8), (x1 - 3, a - 1.2), (x1 - 3, b + 1.2), (x1 - 1.4, b + 2.8)]
        O += [(x1, y1 - 1.2), (x1 - 1.2, y1), (x0 + 1.2, y1), (x0, y1 - 1.2), (x0, y0 + 1.2)]
        I += [(x1 - 1.4, y1 - 2), (x1 - 2, y1 - 1.4), (x0 + 2, y1 - 1.4), (x0 + 1.4, y1 - 2), (x0 + 1.4, y0 + 2),
              (x0 + 2, y0 + 1.4)]
        N = [rect(x1 - 1.9, a, x1 + .2, b) for a, b in notches]
        cx, cy = (x0 + x1) / 2, (y0 + y1) / 2
        plate(O, [I] + N, -1.2, .9, M['frame'], .28, 4)
        plate(O, [[(x + (.45 if x < cx else -.45), y + (.45 if y < cy else -.45)) for x, y in I]] + N, -1.6, -1.0,
              M['black'], .02, 1)
        for a, b in notches:
            flat(x1 - 2.1, a - .2, x1 + .4, b + .2, -1.5, M['black'])
            wire([(x1 - .85, a - .2, -.5), (x1 - .85, b + .2, -.5)], .32, M['black'])
            coil((x1 - .85, a + .2, -.5), (x1 - .85, b - .2, -.5), .68, .20, 17, M['sheet'])
        flat(x0 + 1, y0 + 1, x1 - 1, y1 - 1, -1.3,
             picture(name, at(tex), (x0 + 1.4, y0 + 1.2, x1 - 1.4, y1 - 1.2), 1.0, .8, reach=2.2))
        for x in (x0 + .9, x1 - .9):
            for y in (y0 + .8, y1 - .8):
                screw(x, y, .34, .85, M['brass'], M['black'])

    # --- the boards between the machines
    pcb(M, 3.0, 6.2, 45.4, 20.8, -2.0, 21, .8)
    pcb(M, 54.6, 6.2, 99.0, 13.4, -2.0, 31, 1.0)
    pcb(M, 45.0, 21, 48.6, 68, -2.0, 4, 1.0)
    for i in range(5):  # a loom from the nameplate's board to the tabs
        y = 7.6 + .55 * i
        wire([(44.4, 20 - .5 * i, -1.7), (45.6, 20 - .5 * i, -1.2), (47.4 + .3 * i, 20 - .5 * i, -1.2), (47.4 + .3 * i, y, -1.2), (56, y, -1.2)], .12,
             M['copper'], .2)
    # --- the two screens
    frame(4, 21, 44.4, 86.4, 'list', 'list')
    frame(55, 14, 154, 71.5, 'main', 'main', ((23, 35), (50, 62)))
    for y in (17, 19, 41, 43, 45, 66, 68):
        turned([(0, .32), (2.6, .32), (2.7, .25), (2.7, 0)], (153.8, y, -.2), 'x', M['sheet'], 28)
    # --- the pipe down the middle, bending under the screen
    turned([(3, 1.05), (75, 1.05)], (50.6, 0, 0), 'y', M['brass'], 64)
    for y in (12, 44, 66):
        collar(M, 50.6, y, True, 1.5, 2.4)
    turned([(0, .80), (108, .80)], (50.6, 74.6, 0), 'x', M['brass'], 64)
    for x in (61.5, 152):
        collar(M, x, 74.6, False, 1.2, 2.4)
    flange(M, 155.4, 74.6, False, 1.5)
    for a, n in ((78, 9), (118, 14)):
        coil((a, 74.6, 0), (a + n * .72, 74.6, 0), .98, .27, n, M['old'])
    # --- the board the messages are on
    x0, y0, x1, y1 = 59.6, 77.4, 155, 86.4
    flat(x0 + .3, y0 + .3, x1 - .3, y1 - .3, -1.6, picture('board', at('status'), (x0, y0, x1, y1), 1.0, .75))
    edging(M, x0, y0, x1, y1, 'copper', .42, -1.6, 0, 1.1, bev=.12)
    edging(M, x0 + .62, y0 + .62, x1 - .62, y1 - .62, 'old', .14, -1.55, 0, .45, bev=.05)
    for a, n in ((74, 13), (124, 13)):
        coil((a, y1 - .2, -.6), (a + n * .62, y1 - .2, -.6), .48, .17, n, M['brass'])
    for x in (x0 + .05, x1 - .05):
        for y in (y0 + .05, y1 - .05):
            block(x - .75, y - .75, x + .75, y + .75, -1.4, -.35, M['red'], .12)
            rivet(x, y, .34, -.38, M['sheet'])
    # --- the gauge where the pipe bends
    gauge(M, 51.4, 76.6, 5.6, at('dial6'), .9, 10)
    # --- the maker's plate
    plate(rrect(5.4, 7.4, 43.0, 18.6, .8), [], -1.7, -.7, M['old'], .22, 3)
    plate(rrect(6.3, 8.3, 42.1, 17.7, .4), [], -1.0, -.62, M['enamel'], .05, 2)
    edging(M, 6.15, 8.15, 42.25, 17.85, 'brass', .26, -.75, 0, .42, bev=.09)
    text('LAUNCHER', 24.2, 16.2, 6.0, -.52, .20, .07, M['bright'], 'CENTER', 1.06)
    text('GUNVALKYRIE', 24.2, 11.1, 1.9, -.55, .12, .035, M['bright'], 'CENTER', 1.42)
    for x in (7.1, 41.3):
        for y in (9.1, 16.9):
            screw(x, y, .42, -.62, M['brass'], M['black'])
    # --- the beam over it all
    turned([(0, 1.35), (148, 1.35)], (6, 3.4, -.4), 'x', M['wood'], 56)
    for x in (30, 66, 98, 130):
        turned([(-.45, 1.35), (-.4, 1.52), (.4, 1.52), (.45, 1.35)], (x, 3.4, -.4), 'x', M['old'], 56)
    for a, b in ((1.0, 7.0), (153, 159)):
        block(a, 1.0, b, 6.2, -1.8, .8, M['steel'], .3)
        block(a + .5, 1.4, b - .5, 2.9, .6, 1.0, M['old'], .12)
        block(a - .15, 4.6, b + .15, 5.3, -1.6, 1.0, M['bronze'], .1)
    light_and_shoot('l_machine', (0, 0, W, H), PX, samples)


def tubes(at, samples):
    """the empty tubes of a button and of the progress bar, long: the launcher keeps their ends and fits the middle"""
    from parts import reset, metals, tube, picture
    from scenes import light_and_shoot
    for name, box, h, n, k, rail in (('l_button', BUTTON, 5.4, LONG[0], .80, .85), ('l_bar', BAR, 3.6, LONG[1], .55, .55)):
        reset(3)
        tube(metals((-60, -60, 160, 60)), 0, 0, n, h, glass=picture('dusk', at('dusk'), (0, -h / 2, n, h / 2), 1.0, .35),
             left='collar2', right='collar2', rail=rail, k=k)
        light_and_shoot(name, box, PX * 2, samples)


def icon(at, samples):
    """the window's: the gauge by itself, its needle well up"""
    import math
    from parts import reset, metals, gauge, plate, turned, metal
    from scenes import light_and_shoot
    reset(19)
    M = metals((0, 0, 28, 28))
    gauge(M, 14, 14, 9.7, at('dial6'), .9, 8)
    a, k = math.pi * 1.84, 9.7 / 7.2
    c, s = math.cos(a), math.sin(a)
    plate([(14 + (u * c - v * s) * k, 14 + (u * s + v * c) * k)
           for u, v in ((-1.9, -.4), (0, -.3), (5.8, -.12), (6.1, 0), (5.8, .12), (0, .3), (-1.9, .4))], [], 1.3, 1.6,
          metal('nred', (176, 16, 10), (120, 10, 8), wear=.4, rough=(.3, .5), metallic=.05, edge=(230, 120, 90)), .05, 2)
    turned([(.9, 1.3), (1.7, 1.3), (1.9, 1.1), (1.9, 0)], (14, 14, 0), 'z', M['brass'], 48)
    light_and_shoot('l_icon', (0, 0, 28, 28), 18, samples)


def render(folder, samples):
    import scenes
    at = lambda n: os.path.join(folder, n + '.png')
    paint.S = PX * 1.8
    paint.everything(folder)
    paint.screen(37.6, 63, at('list'), 6, (14, 12), 21)
    paint.screen(96.2, 55.1, at('main'), 3, (21, 15), 25)
    paint.board(95.4, 9, at('status'), 17, .62)  # darker than the prompts' boards: sentences are read on it
    scenes.FOLDER = folder
    machine(at, samples)
    tubes(at, samples)
    icon(at, samples)


def finish(folder, out):
    import finish as f
    at = lambda n: os.path.join(folder, n + '.png')

    def scale(s):
        f.S = paint.S = s

    f.LIGHT = at('light')
    scale(PX)
    a = f.shadow(f.grade(f.load(at('l_machine'), W, H)), .4, .8, 1.4, .6, .4, .45)
    under = np.zeros_like(a)
    under[...] = (11 / 255, 10 / 255, 8 / 255, 1)  # theme.ini's background: the window is not see-through
    f.save(os.path.join(out, 'launcher.png'), f.over(a, under))
    scale(PX * 1.5)
    size = lambda b: (b[2] - b[0], b[3] - b[1])
    for name, box, hole, seed in (('button', BUTTON, (2.68, -1.85, LONG[0] - 3.16, 1.85), 7),
                                  ('bar', BAR, (1.84, -1.25, LONG[1] - 2.17, 1.25), 9)):
        tube = f.grade(f.load(at('l_' + name), *size(box)))
        f.save(os.path.join(out, name + '.png'), tube)
        lit = f.light(box, hole, seed, parts=((.35, .45), (.8, .30)))
        f.save(os.path.join(out, name + '_lit.png'), f.over(lit, tube))
    scale(256 / 28)
    f.save(os.path.join(out, 'icon.png'), f.grade(f.load(at('l_icon'), 28, 28)))
    # what the art folder's sheet has already: the lamps, the gauge's needle and a well to type in, at its 21.6 pixels a unit
    import cv2
    sheet = cv2.imread(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'parts.png'), -1)
    for name, x, y, w, h, wide in (('field', 60.3, 23.7, 12.0, 4.0, 12.0), ('lamp', 56.5, 29.9, 3.2, 3.2, 3.2), ('lamp_lit', 53.0 + 1.2, 22.9 + 1.2, 3.2, 3.2, 3.2),
                                   ('needle', 60.5, 29.9, 9.6, 3.2, 14.0)):  # the needle's picture has its pin in the middle
        x, y, w, h, wide = (round(v * 21.6) for v in (x, y, w, h, wide))
        o = np.zeros((h, wide, 4), np.uint8)
        o[:, wide - w:] = sheet[y:y + h, x:x + w]
        o = cv2.resize(o, (round(wide * .67), round(h * .67)), interpolation=cv2.INTER_AREA)  # near the size they are shown
        cv2.imwrite(os.path.join(out, name + '.png'), o, [cv2.IMWRITE_PNG_COMPRESSION, 9])


if __name__ == '__main__':
    what, folder, out = sys.argv[1], os.path.abspath(sys.argv[2]), os.path.abspath(sys.argv[3])
    os.makedirs(folder, exist_ok=True)
    os.makedirs(out, exist_ok=True)
    if what == 'render':
        render(folder, int(sys.argv[4]) if len(sys.argv) > 4 else 64)
    else:
        finish(folder, out)
