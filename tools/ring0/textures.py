"""64x64 wall, door, floor and ceiling textures, all generated."""
import random

from draw import *

ORDER = ["panel", "circuit", "vent", "rack", "hazard", "core", "bus", "memory",
         "exit", "door", "door_r", "door_w", "door_x",
         "floor_tile", "floor_grate", "floor_trace", "floor_core",
         "ceil_panel", "ceil_light", "ceil_dark"]


def _base(ramp, v, noise, seed):
    rnd, im = random.Random(seed), Image(64, 64)
    im.px = [shade(ramp, v + rnd.uniform(-noise, noise)) for _ in range(4096)]
    return im, rnd


def _rivet(im, x, y, ramp=STEEL):
    im.rect(x, y, x + 1, y + 1, shade(ramp, 0.3))
    im.set(x, y, shade(ramp, 0.85))


def panel():
    im, _ = _base(GRAY, 0.4, 0.03, 1)
    for x0, y0, x1, y1 in ((0, 0, 41, 30), (42, 0, 63, 30), (0, 31, 21, 63), (22, 31, 63, 63)):
        im.plate(x0, y0, x1, y1, GRAY, 0.44)
        for x, y in ((x0 + 3, y0 + 3), (x1 - 4, y0 + 3), (x0 + 3, y1 - 4), (x1 - 4, y1 - 4)):
            _rivet(im, x, y)
    im.rect(48, 9, 57, 20, shade(SLATE, 0.2))
    for y in range(10, 20, 3):
        im.rect(49, y, 56, y, shade(GRAY, 0.6))
    im.rect(30, 44, 55, 46, shade(SLATE, 0.18))
    im.rect(31, 45, 40, 45, G_TEAL)
    return im


def circuit():
    im, rnd = _base(TEAL, 0.2, 0.025, 2)
    for i in range(11):
        x, y, c = rnd.randrange(64), rnd.randrange(64), shade(TEAL, rnd.uniform(0.42, 0.62))
        for _ in range(rnd.randrange(3, 6)):
            dx, dy = rnd.choice(((1, 0), (-1, 0), (0, 1), (0, -1)))
            for _ in range(rnd.randrange(6, 18)):
                im.set(x % 64, y % 64, c)
                x, y = x + dx, y + dy
        im.rect(x % 64 - 1, y % 64 - 1, x % 64 + 1, y % 64 + 1, shade(AMBER, 0.7))
        im.set(x % 64, y % 64, shade(SLATE, 0.1))
    im.plate(20, 18, 43, 41, SLATE, 0.4)
    for i in range(21, 43, 3):
        for a in (16, 17, 42, 43):
            im.set(i, a, shade(STEEL, 0.75))
            im.set(a + (2 if a < 20 else 0), i - 2, shade(STEEL, 0.75))
    im.rect(27, 28, 36, 31, shade(SLATE, 0.62))
    im.set(23, 21, LED_TEAL)
    im.set(24, 21, LED_TEAL)
    return im


def vent():
    im, _ = _base(STEEL, 0.3, 0.03, 3)
    im.plate(0, 0, 63, 63, STEEL, 0.34)
    for y in range(7, 57, 6):
        im.rect(7, y, 56, y + 2, shade(SLATE, 0.1))
        im.rect(7, y + 3, 56, y + 3, shade(STEEL, 0.62))
        im.rect(7, y + 4, 56, y + 5, shade(STEEL, 0.42))
    for x, y in ((3, 3), (59, 3), (3, 59), (59, 59)):
        _rivet(im, x, y)
    return im


def rack():
    im, rnd = _base(SLATE, 0.16, 0.02, 4)
    for x in (0, 1, 62, 63):
        im.rect(x, 0, x, 63, shade(STEEL, 0.45 if x in (0, 62) else 0.25))
    for u in range(8):
        y = u * 8
        im.plate(3, y, 60, y + 6, GRAY if u % 3 else BLUE, 0.3)
        for x in range(6, 30, 2):
            im.set(x, y + 2, shade(SLATE, 0.05))
            im.set(x, y + 4, shade(SLATE, 0.05))
        for x in range(36, 58, 4):
            c = rnd.choice((LED_TEAL, LED_TEAL + 1, LED_AMBER + 2, LED_TEAL + 2, G_DARK, G_GREEN))
            im.rect(x, y + 3, x + 1, y + 3, c)
    return im


def hazard():
    im, _ = _base(GRAY, 0.36, 0.03, 5)
    im.plate(0, 0, 63, 63, GRAY, 0.38)
    for y in list(range(4, 14)) + list(range(50, 60)):
        for x in range(64):
            im.set(x, y, shade(AMBER, 0.78) if (x + y) // 8 % 2 else shade(SLATE, 0.14))
    im.plate(12, 20, 51, 43, SLATE, 0.42)
    im.poly([(32, 22), (42, 40), (22, 40)], shade(AMBER, 0.85))
    im.rect(31, 28, 32, 34, shade(SLATE, 0.1))
    im.rect(31, 36, 32, 37, shade(SLATE, 0.1))
    return im


def core():
    im, rnd = _base(PURPLE, 0.13, 0.02, 6)
    for row in range(-1, 5):
        for col in range(-1, 5):
            cx, cy = col * 16 + (8 if row % 2 else 0) + 8, row * 16 + 8
            im.poly([(cx, cy - 9), (cx + 7, cy - 4), (cx + 7, cy + 4), (cx, cy + 9), (cx - 7, cy + 4),
                     (cx - 7, cy - 4)],
                    lambda x, y, cx=cx, cy=cy: shade(PURPLE, 0.46 - 0.022 * ((x - cx) + (y - cy))))
            if (row * 3 + col * 5) % 7 == 0:
                im.disc(cx, cy, 2.4, 2.4, G_PURPLE)
    return im


def bus():
    im, _ = _base(SLATE, 0.2, 0.03, 7)
    for i, (y, ramp) in enumerate(((3, COPPER), (15, TEAL), (27, COPPER), (39, AMBER), (51, COPPER))):
        for dy in range(9):
            v = 0.25 + 0.6 * max(0, 1 - abs(dy - 2.5) / 5)
            im.rect(0, y + dy, 63, y + dy, shade(ramp, v))
        for x in (10 + i * 5, 42 + i * 3):
            im.plate(x, y - 1, x + 5, y + 9, STEEL, 0.5)
    im.rect(4, 19, 7, 19, LED_AMBER)
    im.rect(56, 43, 59, 43, LED_AMBER + 2)
    return im


def memory():
    im, _ = _base(GREEN, 0.2, 0.025, 8)
    for y in (3, 35):
        im.plate(1, y, 62, y + 26, GREEN, 0.3)
        for x in range(4, 60, 14):
            im.plate(x, y + 4, x + 10, y + 15, SLATE, 0.36)
            im.rect(x + 2, y + 7, x + 7, y + 7, shade(SLATE, 0.75))
        for x in range(3, 61, 2):
            im.rect(x, y + 21, x, y + 25, shade(AMBER, 0.75))
    return im


def exit_switch():
    im = panel()
    im.plate(12, 8, 51, 55, SLATE, 0.42)
    im.rect(16, 12, 47, 24, shade(SLATE, 0.08))
    for x, rows in ((18, "111100111100111"), (26, "101101010101101"), (34, "010010010010010"), (42, "111010010010010")):
        for i, bit in enumerate(rows):
            if bit == "1":
                im.rect(x + i % 3, 14 + i // 3 * 2, x + i % 3, 15 + i // 3 * 2, G_GREEN)
    im.disc(32, 40, 11, 11, shade(STEEL, 0.4))
    im.disc(32, 40, 9, 9, shade(SLATE, 0.12))
    im.ball(32, 40, 7, 7, GREEN, 0.4, 1)
    im.disc(32, 40, 2, 2, G_GREEN)
    return im


def _door(light, letter=None):
    im, _ = _base(STEEL, 0.36, 0.02, 9)
    im.plate(0, 0, 63, 63, STEEL, 0.4)
    im.plate(5, 5, 58, 27, GRAY, 0.5)
    im.plate(5, 36, 58, 58, GRAY, 0.46)
    im.rect(0, 30, 63, 33, shade(SLATE, 0.15))
    im.rect(0, 31, 63, 32, light)
    for x in range(10, 54, 6):
        im.line(x, 24, x + 4, 9, shade(GRAY, 0.36))
    if letter:
        im.plate(21, 38, 42, 56, SLATE, 0.26)
        for y, row in enumerate(letter):
            for x, ch in enumerate(row):
                if ch == "#":
                    im.rect(24 + x * 3, 40 + y * 3, 26 + x * 3, 42 + y * 3, light)
    return im


def floor_tile():
    im, _ = _base(SLATE, 0.42, 0.045, 10)
    for i in range(64):
        for a in (0, 32):
            im.set(i, a, shade(SLATE, 0.2))
            im.set(a, i, shade(SLATE, 0.2))
            im.set(i, a + 1, shade(SLATE, 0.6))
    return im


def floor_grate():
    im, _ = _base(SLATE, 0.1, 0.03, 11)
    for i in range(0, 64, 8):
        im.rect(0, i, 63, i + 2, shade(GRAY, 0.36))
        im.rect(i, 0, i + 2, 63, shade(GRAY, 0.42))
        im.rect(i, 0, i, 63, shade(GRAY, 0.6))
    return im


def floor_trace():
    im = floor_tile()
    for a, b in ((10, 14), (22, 26), (44, 40)):
        im.rect(0, a, 40, a, shade(TEAL, 0.62))
        im.line(40, a, 40 + abs(b - a), b, shade(TEAL, 0.62))
        im.rect(40 + abs(b - a), b, 63, b, shade(TEAL, 0.62))
    im.rect(14, 43, 16, 45, shade(TEAL, 0.95))
    return im


def floor_core():
    im, _ = _base(PURPLE, 0.2, 0.03, 12)
    for y in range(64):
        for x in range(64):
            if (x + y) % 32 == 0 or (x - y) % 32 == 0:
                im.set(x, y, shade(PURPLE, 0.55))
    return im


def ceil_panel():
    im, _ = _base(SLATE, 0.32, 0.03, 13)
    for i in range(64):
        im.set(i, 0, shade(SLATE, 0.12))
        im.set(0, i, shade(SLATE, 0.12))
    return im


def ceil_light():
    im = ceil_panel()
    im.plate(10, 18, 53, 45, STEEL, 0.5)
    im.rect(13, 21, 50, 42, WHITE)
    for x in range(22, 50, 10):
        im.rect(x, 21, x, 42, shade(STEEL, 0.6))
    return im


def ceil_dark():
    im, rnd = _base(PURPLE, 0.1, 0.02, 14)
    for _ in range(14):
        im.set(rnd.randrange(64), rnd.randrange(64), G_PURPLE)
    return im


def build():
    r = ("#.##.", "##..#", "#....", "#....", "#....")
    w = ("#...#", "#...#", "#.#.#", "#.#.#", ".#.#.")
    x = ("#...#", ".#.#.", "..#..", ".#.#.", "#...#")
    made = [panel(), circuit(), vent(), rack(), hazard(), core(), bus(), memory(), exit_switch(),
            _door(G_TEAL), _door(G_RED, r), _door(G_AMBER, w), _door(G_BLUE, x),
            floor_tile(), floor_grate(), floor_trace(), floor_core(),
            ceil_panel(), ceil_light(), ceil_dark()]
    return dict(zip(ORDER, made))
