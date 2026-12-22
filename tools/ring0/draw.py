"""Tiny drawing library for the RING 0 art: palette indices on a pixel grid.

The palette is 16 ramps of 16 shades (dark to bright). Lighting an object therefore only
means choosing a shade inside its ramp, and darkening for distance stays in the ramp too.
"""
import math

GRAY, TEAL, AMBER, PURPLE, RED, GREEN, COPPER, STEEL = range(8)
BLUE, PINK, SLATE, YELLOW, OLIVE, ICE, WINE, GLOW = range(8, 16)

# (dark, bright) end points of every ramp, 8 bits per channel
RAMPS = {
    GRAY: ((10, 13, 20), (176, 188, 206)), TEAL: ((2, 20, 24), (96, 240, 218)),
    AMBER: ((32, 14, 2), (255, 190, 72)), PURPLE: ((18, 8, 34), (190, 132, 255)),
    RED: ((34, 6, 8), (255, 104, 88)), GREEN: ((4, 24, 10), (136, 240, 120)),
    COPPER: ((28, 14, 10), (224, 150, 104)), STEEL: ((26, 32, 42), (240, 246, 255)),
    BLUE: ((6, 12, 38), (104, 164, 255)), PINK: ((36, 6, 28), (255, 136, 214)),
    SLATE: ((6, 8, 13), (84, 96, 118)), YELLOW: ((56, 34, 4), (255, 246, 170)),
    OLIVE: ((16, 18, 6), (170, 176, 96)), ICE: ((10, 26, 40), (190, 236, 255)),
    WINE: ((20, 4, 14), (168, 60, 104)),
}
# Self-lit colours, never darkened by distance. 240-247 are animated by the game
LED_TEAL, LED_AMBER = 240, 244
WHITE, G_RED, G_TEAL, G_AMBER, G_PURPLE, G_GREEN, G_BLUE, G_DARK = range(248, 256)
GLOW_RGB = [(90, 255, 225), (24, 110, 100), (12, 50, 48), (24, 110, 100),
            (255, 176, 48), (120, 74, 14), (54, 32, 8), (120, 74, 14),
            (255, 255, 255), (255, 72, 60), (90, 255, 225), (255, 184, 60),
            (206, 130, 255), (130, 255, 120), (110, 170, 255), (20, 26, 36)]


def palette():
    """768 bytes, 6 bits per channel (VGA DAC format)."""
    out = bytearray()
    for ramp in range(15):
        lo, hi = RAMPS[ramp]
        for i in range(16):
            t = (i / 15) ** 1.15
            out += bytes(round(lo[c] + (hi[c] - lo[c]) * t) >> 2 for c in range(3))
    for rgb in GLOW_RGB:
        out += bytes(c >> 2 for c in rgb)
    out[0:3] = b"\0\0\0"  # index 0 is transparent in sprites
    return bytes(out)


def colormap(levels=32):
    """levels x 256: palette index -> darkened palette index. Level 0 is the brightest."""
    out = bytearray()
    for level in range(levels):
        k = 1 - level / (levels - 1) * 0.94
        for i in range(256):
            out.append(i if i >= 240 or i == 0 else (i & 0xF0) | round((i & 15) * k))
    return bytes(out)


def shade(ramp, v):
    """Palette index for brightness v (0..1). Never the transparent index 0."""
    return ramp * 16 + max(1, min(15, round(v * 15)))


class Image:
    def __init__(self, w, h, fill=0):
        self.w, self.h = w, h
        self.px = [fill] * (w * h)

    def get(self, x, y):
        return self.px[y * self.w + x] if 0 <= x < self.w and 0 <= y < self.h else 0

    def set(self, x, y, c):
        x, y = int(x), int(y)
        if 0 <= x < self.w and 0 <= y < self.h:
            self.px[y * self.w + x] = c

    def rect(self, x0, y0, x1, y1, c):
        for y in range(int(y0), int(y1) + 1):
            for x in range(int(x0), int(x1) + 1):
                self.set(x, y, c)

    def plate(self, x0, y0, x1, y1, ramp, v, bevel=0.22):
        """Metal plate: vertical gradient, bright top/left edge, dark bottom/right edge."""
        for y in range(y0, y1 + 1):
            for x in range(x0, x1 + 1):
                b = v + 0.07 - 0.14 * (y - y0) / max(1, y1 - y0)
                if x == x0 or y == y0:
                    b += bevel
                elif x == x1 or y == y1:
                    b -= bevel
                self.set(x, y, shade(ramp, b))

    def ball(self, cx, cy, rx, ry, ramp, lo=0.12, hi=0.95):
        """Ellipsoid lit from the upper left."""
        for y in range(int(cy - ry) - 1, int(cy + ry) + 2):
            for x in range(int(cx - rx) - 1, int(cx + rx) + 2):
                nx, ny = (x - cx) / rx, (y - cy) / ry
                d = nx * nx + ny * ny
                if d <= 1:
                    light = max(0, -0.5 * nx - 0.62 * ny + 0.6 * math.sqrt(1 - d))
                    self.set(x, y, shade(ramp, lo + (hi - lo) * light))

    def disc(self, cx, cy, rx, ry, c):
        for y in range(int(cy - ry) - 1, int(cy + ry) + 2):
            for x in range(int(cx - rx) - 1, int(cx + rx) + 2):
                if ((x - cx) / rx) ** 2 + ((y - cy) / ry) ** 2 <= 1:
                    self.set(x, y, c)

    def line(self, x0, y0, x1, y1, c, thick=1):
        n = int(max(abs(x1 - x0), abs(y1 - y0), 1) * 2)
        for i in range(n + 1):
            x, y = x0 + (x1 - x0) * i / n, y0 + (y1 - y0) * i / n
            for dy in range(thick):
                for dx in range(thick):
                    self.set(x + dx - (thick - 1) / 2 + 0.5, y + dy - (thick - 1) / 2 + 0.5, c)

    def poly(self, points, colour):
        """Filled polygon. colour is an index or a function (x, y) -> index."""
        for y in range(self.h):
            xs = []
            for (ax, ay), (bx, by) in zip(points, points[1:] + points[:1]):
                if (ay <= y + 0.5) != (by <= y + 0.5):
                    xs.append(ax + (y + 0.5 - ay) * (bx - ax) / (by - ay))
            xs.sort()
            for a, b in zip(xs[::2], xs[1::2]):
                for x in range(math.ceil(a - 0.5), math.floor(b - 0.5) + 1):
                    self.set(x, y, colour(x, y) if callable(colour) else colour)

    def outline(self, c=None):
        """Dark contour around everything opaque, keeps sprites readable on any wall."""
        c = shade(SLATE, 0.07) if c is None else c
        edge = [(x, y) for y in range(self.h) for x in range(self.w)
                if self.get(x, y) == 0 and any(self.get(x + a, y + b) for a, b in
                                               ((1, 0), (-1, 0), (0, 1), (0, -1)))]
        for x, y in edge:
            self.set(x, y, c)
        return self

    def paste(self, other, ox, oy):
        for y in range(other.h):
            for x in range(other.w):
                if other.get(x, y):
                    self.set(ox + x, oy + y, other.get(x, y))
        return self

    def scaled(self, w, h):
        out = Image(w, h)
        out.px = [self.get(x * self.w // w, y * self.h // h) for y in range(h) for x in range(w)]
        return out

    def recolour(self, function):
        out = Image(self.w, self.h)
        out.px = [function(c) if c else 0 for c in self.px]
        return out

    def columns(self):
        """Column-major bytes: the renderer draws walls and sprites column by column."""
        return bytes(self.px[y * self.w + x] for x in range(self.w) for y in range(self.h))
