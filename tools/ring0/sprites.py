"""Creatures, items, effects and first-person tools of RING 0, all drawn by code.

Creatures have six frames: 0-1 walk, 2 attack, 3 hurt, 4 falling, 5 remains.
Sprites stand on the bottom edge of their image.
"""
import math
import random

from draw import *


def _debris(ramp, seed, extra=()):
    """Remains of a creature: a low pile of plates and loose wires."""
    rnd, im = random.Random(seed), Image(64, 64)
    for _ in range(16):
        x = int(rnd.gauss(32, 10))
        y = 62 - int(abs(rnd.gauss(0, 3)))
        im.plate(x - rnd.randrange(2, 6), y - rnd.randrange(2, 5), x + rnd.randrange(2, 5), y,
                 rnd.choice((ramp, SLATE, ramp)), rnd.uniform(0.25, 0.55))
    for _ in range(4):
        x = rnd.randrange(12, 52)
        im.line(x, 61, x + rnd.randrange(-9, 9), 54, shade(rnd.choice((COPPER, TEAL)), 0.6))
    for x, y, c in extra:
        im.rect(x, y, x + 1, y, c)
    return im.outline()


def orphan(frame):
    """A forgotten process: a boxy husk on two thin legs, dragging its cut cables."""
    if frame == 5:
        return _debris(GRAY, 21, ((30, 58, G_DARK),))
    im = Image(64, 64)
    lean = {0: 0, 1: 0, 2: 3, 3: -3, 4: 6}[frame]
    drop = {4: 18, 2: 2}.get(frame, 0)
    step = {0: 4, 1: -4}.get(frame, 2)
    # legs
    for side in (-1, 1):
        fx = 32 + side * 7 + side * step * (1 if side > 0 else -1) // 2
        im.line(32 + side * 6 + lean, 42 + drop // 2, fx + side, 60, shade(GRAY, 0.45), 3)
        im.plate(int(fx + side) - 4, 59, int(fx + side) + 3, 63, STEEL, 0.4)
    # torso: a tilted server case with an empty drive bay
    x, y = 20 + lean, 18 + drop
    im.plate(x, y, x + 24, y + 26, GRAY, 0.46)
    im.rect(x + 4, y + 13, x + 20, y + 22, shade(SLATE, 0.08))
    for i in range(4):
        im.line(x + 6 + i * 4, y + 14, x + 5 + i * 4 + (i % 2) * 2, y + 21, shade((TEAL, COPPER)[i % 2], 0.6))
    # arms are bundles of cable
    reach = {2: (-14, 12), 3: (6, -8)}.get(frame, (3, 16))
    for side in (-1, 1):
        sx = 32 + lean + side * 13
        for k in range(3):
            im.line(sx, y + 5 + k, sx + side * reach[0] * (-0.4 if frame == 2 else 1) + k, y + 6 + reach[1] + k * 2,
                    shade((COPPER, TEAL, WINE)[k], 0.55), 2)
        if frame == 2:
            im.ball(sx + side * 6, y + 19, 4, 4, TEAL, 0.5, 1)
    # head: one dim lens hanging from a crooked neck
    im.line(32 + lean, y, 30 + lean * 2, y - 5, shade(STEEL, 0.5), 3)
    hx, hy = 30 + lean * 2, y - 9
    im.plate(hx - 9, hy - 6, hx + 9, hy + 6, STEEL, 0.5)
    im.disc(hx + 1, hy, 5, 4.4, shade(SLATE, 0.08))
    im.disc(hx + 1, hy, 3, 2.6, {2: G_RED, 3: WHITE, 4: G_DARK}.get(frame, G_AMBER))
    return im.outline()


def forker(frame):
    """A round creature with a zipper-like seam: it splits in two when it dies."""
    if frame == 5:
        return _debris(AMBER, 22, ((26, 59, G_AMBER), (38, 60, G_AMBER)))
    im = Image(64, 64)
    gap = {0: 0, 1: 1, 2: 4, 3: 2, 4: 11}[frame]
    base = 41 + (2 if frame == 1 else 0)
    for side in (-1, 1):
        for i in range(3):  # stubby legs
            lx = 32 + side * (7 + i * 6) + side * gap
            im.line(lx, base + 11, lx + side * 2 + (1 if (i + frame) % 2 else -1), 62, shade(COPPER, 0.5), 3)
        half = Image(64, 64)
        half.ball(32, base, 21, 19, AMBER, 0.16, 0.92)
        for k in range(5):  # segment lines
            half.line(32 + side * (4 + k * 4), base - 18 + k * 2, 32 + side * (5 + k * 4), base + 18 - k * 2,
                      shade(COPPER, 0.42))
        for yy in range(64):
            for xx in range(64):
                if (xx - 31.5) * side < 0:
                    half.set(xx, yy, 0)
        im.paste(half, side * gap, 0)
        ex = 32 + side * (9 + gap)
        im.disc(ex, base - 7, 5, 5, shade(SLATE, 0.08))
        im.disc(ex, base - 7, 3, 3, {3: WHITE, 4: G_DARK}.get(frame, G_TEAL))
        im.line(ex - side * 5, base - 14, ex + side * 5, base - 11, shade(COPPER, 0.25), 2)
    for yy in range(base - 17, base + 18, 4):  # teeth of the seam
        if gap:
            im.line(32 - gap, yy, 32 - gap + 2, yy + 1, shade(STEEL, 0.9))
            im.line(32 + gap, yy + 2, 32 + gap - 2, yy + 3, shade(STEEL, 0.9))
        else:
            im.line(31, yy, 33, yy + 2, shade(STEEL, 0.85))
    return im.outline()


def pointer(frame):
    """Dangling Pointer: a floating arrowhead trailing a chain of freed nodes."""
    if frame == 5:
        return _debris(PURPLE, 23, ((33, 57, G_PURPLE),))
    im = Image(64, 64)
    bob = {0: 0, 1: 3, 2: -1, 3: 4, 4: 18}[frame]
    sway = {0: 3, 1: -3, 3: 7, 4: 12}.get(frame, 0)
    x, y = 32, 36 + bob
    for i in range(4):  # the chain
        nx, ny = x + math.sin(i * 1.2) * sway, y + 5 + i * 5
        if ny > 61:
            break
        im.line(nx, ny - 5, nx, ny, shade(STEEL, 0.4))
        size = 4 - i * 0.7
        im.ball(nx, ny, size, size * 0.8, PINK if i % 2 else PURPLE, 0.25, 0.9)
    tilt = {3: 5, 4: 9}.get(frame, 0)
    im.poly([(x + tilt, y - 32), (x + 20, y - 2), (x + 7, y - 5), (x, y + 6), (x - 7, y - 5), (x - 20, y - 2)],
            lambda px, py: shade(PURPLE, 0.72 - 0.018 * (px - x) - 0.006 * (py - y) - (0.2 if px > x else 0)))
    im.line(x + tilt, y - 30, x, y + 4, shade(PURPLE, 0.98))
    im.disc(x, y - 11, 6, 5, shade(SLATE, 0.06))
    im.disc(x, y - 11, 3.4, 3.2, {2: WHITE, 3: G_RED, 4: G_DARK}.get(frame, G_PURPLE))
    if frame == 2:
        for a in range(0, 360, 45):
            im.line(x + 8 * math.cos(math.radians(a)), y - 11 + 8 * math.sin(math.radians(a)),
                    x + 12 * math.cos(math.radians(a)), y - 11 + 12 * math.sin(math.radians(a)), G_PURPLE)
    return im.outline()


def bloatware(frame):
    """The boss: a heap of windows and toolbars that never stops growing (96x96)."""
    im, rnd = Image(96, 96), random.Random(77)
    if frame == 5:
        for i in range(34):
            x, y = int(rnd.gauss(48, 20)), 94 - int(abs(rnd.gauss(0, 6)))
            im.plate(x - 7, y - 4, x + 7, y, rnd.choice((WINE, BLUE, GRAY, PINK)), rnd.uniform(0.2, 0.5))
        return im.outline()
    squash = 22 if frame == 4 else 0
    jiggle = {0: 0, 1: 2, 3: -3}.get(frame, 0)
    for side in (-1, 1):  # feet
        im.ball(48 + side * (20 + jiggle), 88, 14, 8, WINE, 0.15, 0.7)
    im.ball(48, 58 + squash, 40, 34 - squash // 2, WINE, 0.1, 0.75)
    panes = ((6, 40, 30, 24, BLUE), (56, 34, 34, 26, GRAY), (24, 60, 46, 26, PINK),
             (12, 14, 34, 24, GRAY), (46, 10, 32, 22, BLUE), (28, 34, 38, 24, WINE))
    for i, (px, py, w, h, ramp) in enumerate(panes):
        px += (jiggle if i % 2 else -jiggle)
        py += squash if py < 60 else squash // 2
        im.plate(px, py, px + w, min(94, py + h), ramp, 0.42)
        im.rect(px + 1, py + 1, px + w - 1, py + 4, shade(ramp, 0.78))
        im.rect(px + w - 4, py + 2, px + w - 3, py + 3, G_RED)
        im.rect(px + 3, py + 8, px + w - 3, py + 8, shade(SLATE, 0.3))
        im.rect(px + 3, py + 11, px + w - 9, py + 11, shade(SLATE, 0.3))
        eye = {2: G_RED, 3: WHITE, 4: G_DARK}.get(frame, G_AMBER)
        im.disc(px + w / 2, py + h * 0.62, 4.5, 3.4, shade(SLATE, 0.05))
        im.disc(px + w / 2, py + h * 0.62, 2.2, 2.2, eye)
    mouth = 9 if frame == 2 else 4
    im.disc(47, 76 + squash // 2, 17, mouth, shade(SLATE, 0.05))
    for x in range(33, 62, 5):
        im.poly([(x, 77 - mouth + squash // 2), (x + 4, 77 - mouth + squash // 2), (x + 2, 80 - mouth + squash // 2)],
                shade(STEEL, 0.95))
    if frame == 2:
        im.disc(47, 77, 8, 5, G_RED)
    return im.outline()


# ------------------------------------------------------------------ items and scenery
def ram_stick(big):
    im = Image(32, 32)
    im.plate(3, 16, 28, 28, GREEN, 0.5)
    for x in range(5, 27, 6):
        im.plate(x, 18, x + 4, 23, SLATE, 0.35)
    for x in range(4, 28, 2):
        im.rect(x, 26, x, 28, shade(AMBER, 0.85))
    if big:
        im.plate(3, 8, 28, 15, TEAL, 0.6)
        im.rect(14, 9, 16, 14, WHITE)
        im.rect(12, 11, 18, 12, WHITE)
    return im.outline()


def cache_chip():
    im = Image(32, 32)
    for i in range(8, 26, 4):
        im.rect(i, 8, i + 1, 30, shade(STEEL, 0.8))
        im.rect(4, i + 1, 28, i + 2, shade(STEEL, 0.8))
    im.plate(7, 11, 25, 28, BLUE, 0.5)
    im.disc(16, 19, 4, 4, G_BLUE)
    return im.outline()


def cycle_cell():
    im = Image(32, 32)
    for x in (6, 17):
        im.plate(x, 14, x + 8, 30, AMBER, 0.6)
        im.rect(x + 2, 11, x + 6, 13, shade(STEEL, 0.8))
        im.rect(x + 1, 20, x + 7, 22, shade(SLATE, 0.15))
        im.rect(x + 2, 21, x + 6, 21, G_AMBER)
    return im.outline()


def burst_item():
    im = Image(48, 32)
    for i in range(3):
        im.plate(4, 14 + i * 5, 34, 17 + i * 5, STEEL, 0.6)
        im.rect(2, 15 + i * 5, 4, 16 + i * 5, G_TEAL)
    im.plate(28, 12, 44, 30, TEAL, 0.45)
    return im.outline()


def key_card(light, ramp, letter):
    im = Image(32, 32)
    im.plate(7, 8, 24, 30, ramp, 0.62)
    im.rect(9, 10, 22, 20, shade(SLATE, 0.08))
    for y, row in enumerate(letter):
        for x, ch in enumerate(row):
            if ch == "#":
                im.rect(11 + x * 2, 11 + y * 2, 12 + x * 2, 12 + y * 2, light)
    im.rect(10, 24, 21, 25, shade(STEEL, 0.9))
    im.rect(10, 27, 17, 27, shade(STEEL, 0.7))
    return im.outline()


def lamp():
    im = Image(32, 64)
    im.plate(9, 58, 22, 63, STEEL, 0.45)
    im.plate(14, 18, 17, 58, STEEL, 0.5)
    im.plate(10, 4, 21, 19, STEEL, 0.4)
    im.rect(12, 6, 19, 17, G_TEAL)
    im.rect(14, 7, 17, 16, WHITE)
    return im.outline()


def capacitor(broken):
    im = Image(32, 48)
    if broken:
        im.ball(16, 43, 13, 4, SLATE, 0.05, 0.3)
        im.plate(8, 38, 24, 45, BLUE, 0.2)
        return im.outline()
    for y in range(10, 46):
        for x in range(5, 27):
            t = (x - 5) / 21
            im.set(x, y, shade(BLUE, 0.25 + 0.6 * max(0, 1 - abs(t - 0.32) * 2)))
    im.rect(20, 10, 23, 45, shade(ICE, 0.85))
    for y in range(14, 44, 7):
        im.rect(21, y, 22, y + 2, shade(SLATE, 0.2))
    im.disc(15.5, 10, 10.5, 3.5, shade(STEEL, 0.75))
    im.line(11, 10, 20, 10, shade(SLATE, 0.3))
    im.line(11, 3, 11, 9, shade(STEEL, 0.9))
    im.line(20, 5, 20, 9, shade(STEEL, 0.9))
    return im.outline()


def bolt(frame, core_colour, halo):
    im = Image(24, 24)
    r = 7 + frame
    for a in range(0, 360, 30):
        k = r + (3 if (a // 30 + frame) % 2 else 0)
        im.line(12, 12, 12 + k * math.cos(math.radians(a)), 12 + k * math.sin(math.radians(a)), halo)
    im.disc(12, 12, r - 2, r - 2, halo)
    im.disc(12, 12, r - 4, r - 4, core_colour)
    return im


def spark(frame):
    im, rnd = Image(32, 32), random.Random(40 + frame)
    for _ in range(16):
        a, d = rnd.uniform(0, 6.28), 3 + frame * 4 + rnd.uniform(0, 3)
        x, y = 16 + d * math.cos(a), 16 + d * math.sin(a)
        im.line(16 + (x - 16) * 0.5, 16 + (y - 16) * 0.5, x, y, (WHITE, G_AMBER, shade(AMBER, 0.6))[frame])
    if frame == 0:
        im.disc(16, 16, 4, 4, WHITE)
    return im


def blast(frame):
    im, rnd = Image(64, 64), random.Random(60 + frame)
    radius = (14, 24, 29, 27)[frame]
    for ring, colour in enumerate(((shade(BLUE, 0.6), shade(ICE, 0.9), WHITE), (shade(BLUE, 0.5), G_BLUE, WHITE),
                                   (shade(BLUE, 0.3), shade(BLUE, 0.65), shade(ICE, 0.9)),
                                   (shade(SLATE, 0.3), shade(BLUE, 0.3), shade(BLUE, 0.4)))[frame]):
        for _ in range(12 if frame < 3 else 7):
            a, d = rnd.uniform(0, 6.28), rnd.uniform(0, radius * (0.75 - ring * 0.2))
            r = radius * (0.42 - ring * 0.1)
            im.disc(32 + d * math.cos(a), 34 + d * math.sin(a), r, r, colour)
    return im


# ------------------------------------------------------------------ first-person tools
def _glove(im, x, y, flip=1):
    for i in range(4):
        im.ball(x + flip * (i * 5 - 8), y + abs(i - 1.5) * 1.5, 4.2, 6, OLIVE, 0.2, 0.75)
    im.ball(x, y + 13, 15, 13, OLIVE, 0.15, 0.7)
    im.rect(x - 14, y + 22, x + 14, 71, shade(SLATE, 0.25))
    im.rect(x - 14, y + 22, x + 14, y + 23, shade(TEAL, 0.7))


def poke(frame):
    """A long test probe."""
    im = Image(96, 72)
    up = (0, 16, 8)[frame]
    im.line(58, 50 - up, 42, 22 - up, shade(STEEL, 0.8), 5)
    im.line(57, 50 - up, 41, 22 - up, shade(STEEL, 1.0), 1)
    im.line(42, 22 - up, 38, 15 - up, shade(AMBER, 0.9), 2)
    im.line(64, 62 - up, 56, 47 - up, shade(RED, 0.6), 9)
    if frame == 1:
        im.paste(spark(0), 21, 0)
    _glove(im, 66, 52 - up)
    return im.outline()


def interrupt(frame):
    """A compact pulse emitter with a glass coil."""
    im = Image(96, 72)
    back = (0, 5, 2)[frame]
    if frame == 1:
        im.disc(48, 12, 11, 10, shade(AMBER, 0.75))
        im.disc(48, 12, 7, 7, G_AMBER)
        im.disc(48, 12, 4, 4, WHITE)
    im.plate(42, 16 + back, 54, 44 + back, STEEL, 0.55)
    im.rect(45, 14 + back, 51, 18 + back, shade(SLATE, 0.1))
    im.rect(45, 23 + back, 51, 38 + back, shade(SLATE, 0.1))
    for y in range(24, 38, 3):
        im.rect(45, y + back, 51, y + back, G_AMBER if frame != 2 else shade(AMBER, 0.5))
    im.plate(38, 40 + back, 58, 56 + back, GRAY, 0.5)
    im.rect(40, 43 + back, 43, 44 + back, G_RED if frame else G_GREEN)
    _glove(im, 48, 54 + back)
    return im.outline()


def burst(frame):
    """Three emitters in a fan, one pulse each."""
    im = Image(96, 72)
    back = (0, 7, 3)[frame]
    for side in (-1, 0, 1):
        tx = 48 + side * 17
        if frame == 1:
            im.disc(tx, 11, 9, 9, shade(TEAL, 0.7))
            im.disc(tx, 11, 5, 5, WHITE)
        im.line(48 + side * 9, 50 + back, tx, 18 + back, shade(STEEL, 0.45), 9)
        im.line(47 + side * 9, 50 + back, tx - 1, 18 + back, shade(STEEL, 0.85), 3)
        im.disc(tx, 16 + back, 4.5, 3.5, shade(SLATE, 0.1))
        im.disc(tx, 16 + back, 2.5, 2, G_TEAL)
    im.plate(28, 42 + back, 68, 60 + back, TEAL, 0.42)
    for i in range(5):
        im.rect(33 + i * 7, 47 + back, 36 + i * 7, 49 + back, (LED_TEAL, G_TEAL, G_TEAL)[frame])
    _glove(im, 30, 58 + back)
    _glove(im, 68, 60 + back, -1)
    return im.outline()


def build():
    """name -> Image, in a fixed order."""
    r = ("#.##.", "##..#", "#....", "#....")
    w = ("#...#", "#.#.#", "#.#.#", ".#.#.")
    x = ("#...#", ".#.#.", ".#.#.", "#...#")
    out = {}
    for name, function in (("ORPH", orphan), ("FORK", forker), ("PNTR", pointer), ("BLOT", bloatware)):
        for frame in range(6):
            out[f"{name}{frame}"] = function(frame)
    out.update(RAMS=ram_stick(False), RAML=ram_stick(True), CACHE=cache_chip(), CYCLE=cycle_cell(),
               BURSTI=burst_item(), KEYR=key_card(G_RED, RED, r), KEYW=key_card(G_AMBER, AMBER, w),
               KEYX=key_card(G_BLUE, BLUE, x), LAMP=lamp(), CAPA0=capacitor(False), CAPA1=capacitor(True))
    for frame in range(2):
        out[f"BOLT{frame}"] = bolt(frame, WHITE, G_PURPLE)
        out[f"SPAM{frame}"] = bolt(frame, G_AMBER, G_RED)
    for frame in range(3):
        out[f"SPARK{frame}"] = spark(frame)
    for frame in range(4):
        out[f"BLAST{frame}"] = blast(frame)
    for name, function in (("POKE", poke), ("INTR", interrupt), ("BRST", burst)):
        for frame in range(3):
            out[f"{name}{frame}"] = function(frame)
    return out
