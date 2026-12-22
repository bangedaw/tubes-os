"""Build ring0.dat, the asset pack of the game RING 0 (Python standard library only).

Usage: python3 tools/ring0/mkassets.py <output file>

Pack layout (little endian, every lump 4-byte aligned):
    "RNG0", u32 version, u32 lump count, then per lump: char name[12], u32 offset, u32 size
Lumps:
    PALETTE  768 bytes       COLORMAP 32 x 256 bytes     SINE  5120 x i32 (16.16, 4096 = full turn)
    FONT     96 x 7 bytes    TEXTURES n x 64 x 64 bytes, column-major
    S_*      sprite: u16 width, u16 height, column-major pixels (0 = transparent)
    MAP1..3  char name[16], u8 w, h, ring, start x, y, angle/16, floor, ceil, u16 thing count, u16 0,
             w*h walls (0 = open, else texture + 1), w*h floors, w*h ceilings, things (u8 type, x, y, 0)
"""
import math
import os
import struct
import sys
from collections import deque

HERE = os.path.dirname(os.path.abspath(__file__))
sys.dont_write_bytecode = True
sys.path.insert(0, HERE)
import draw      # noqa: E402
import font      # noqa: E402
import sprites   # noqa: E402
import textures  # noqa: E402

VERSION = 1
MAP_MAX = 64
TEX = {name: i for i, name in enumerate(textures.ORDER)}

WALLS = {"#": "panel", "%": "circuit", "=": "vent", "H": "rack", "!": "hazard", "*": "core",
         "~": "bus", "M": "memory", "X": "exit",
         "D": "door", "R": "door_r", "W": "door_w", "E": "door_x"}
LOCKS = {"R": "r", "W": "w", "E": "x"}
# Must match enum ThingType in src/ring0/game.h
THING_TYPES = {"o": 1, "f": 2, "d": 3, "B": 4, "h": 5, "k": 6, "c": 7, "a": 8, "g": 9,
               "r": 10, "w": 11, "x": 12, "l": 13, "b": 14}
FACING = {"east": 0, "south": 1024, "west": 2048, "north": 3072}


class MapError(Exception):
    pass


def parse_map(text, label):
    head, _, body = text.partition("---\n")
    info = dict(line.split(": ", 1) for line in head.strip().splitlines())
    rows = [r for r in body.split("\n") if r.strip()]
    w, h = max(map(len, rows)), len(rows)
    if w > MAP_MAX or h > MAP_MAX:
        raise MapError(f"{label}: larger than {MAP_MAX}x{MAP_MAX}")
    grid = [r.ljust(w) for r in rows]

    walls, floors, ceils, things, start = [], [], [], [], None
    for y, row in enumerate(grid):
        for x, ch in enumerate(row):
            wall = 0
            if ch in WALLS:
                wall = TEX[WALLS[ch]] + 1
            elif ch == " ":
                wall = TEX["panel"] + 1
            elif ch == "P":
                if start:
                    raise MapError(f"{label}: more than one start")
                start = (x, y)
            elif ch in THING_TYPES:
                things.append((THING_TYPES[ch], x, y))
            elif ch not in ".,L":
                raise MapError(f"{label}: unknown character {ch!r} at {x},{y}")
            walls.append(wall)
            floors.append(TEX["floor_grate" if ch == "," else "floor_" + info["floor"]])
            ceils.append(TEX["ceil_light" if ch == "L" else "ceil_" + info["ceil"]])
    if not start:
        raise MapError(f"{label}: no start")
    check_map(grid, w, h, start, label)

    out = struct.pack("<16s8BHH", info["name"].encode(), w, h, int(info["ring"]), *start,
                      FACING[info["facing"]] // 16, TEX["floor_" + info["floor"]], TEX["ceil_" + info["ceil"]],
                      len(things), 0)
    return out + bytes(walls) + bytes(floors) + bytes(ceils) + b"".join(struct.pack("<4B", *t, 0) for t in things)


def check_map(grid, w, h, start, label):
    """Closed by walls, doors between two walls, and everything reachable with the keys found on the way."""
    for y in range(h):
        for x in range(w):
            ch = grid[y][x]
            edge = x in (0, w - 1) or y in (0, h - 1)
            if edge and (ch not in WALLS and ch != " " or ch in "DRWE"):
                raise MapError(f"{label}: open border at {x},{y}")
            if ch in "DRWE":
                solid = [grid[b][a] in WALLS and grid[b][a] not in "DRWE" for a, b in
                         ((x - 1, y), (x + 1, y), (x, y - 1), (x, y + 1))]
                if solid not in ([True, True, False, False], [False, False, True, True]):
                    raise MapError(f"{label}: door at {x},{y} does not sit between two walls")

    keys = set()
    while True:  # flood fill again after every new key
        seen, queue, exits = {start}, deque([start]), set()
        while queue:
            x, y = queue.popleft()
            for a, b in ((x + 1, y), (x - 1, y), (x, y + 1), (x, y - 1)):
                ch = grid[b][a]
                if ch == "X":
                    exits.add((a, b))
                if (a, b) in seen or ch == " " or ch in WALLS and ch not in "DRWE" or LOCKS.get(ch, "") not in keys | {""}:
                    continue
                seen.add((a, b))
                queue.append((a, b))
        found = {grid[y][x] for x, y in seen} & {"r", "w", "x"}
        if found == keys:
            break
        keys = found
    lost = [(x, y) for y in range(h) for x in range(w) if grid[y][x] not in WALLS and grid[y][x] != " "
            and (x, y) not in seen]
    if lost:
        raise MapError(f"{label}: unreachable cells {lost[:5]}")
    if len(exits) != 1:
        raise MapError(f"{label}: needs exactly one reachable exit, found {len(exits)}")


def build():
    lumps = [("PALETTE", draw.palette()), ("COLORMAP", draw.colormap()),
             ("SINE", b"".join(struct.pack("<i", round(65536 * math.sin(i * math.tau / 4096))) for i in range(5120))),
             ("FONT", font.build()),
             ("TEXTURES", b"".join(im.columns() for im in textures.build().values()))]
    for name, im in sprites.build().items():
        lumps.append(("S_" + name, struct.pack("<HH", im.w, im.h) + im.columns()))
    maps = sorted(os.listdir(os.path.join(HERE, "maps")))
    for number, name in enumerate(maps, 1):
        with open(os.path.join(HERE, "maps", name), encoding="ascii") as f:
            lumps.append((f"MAP{number}", parse_map(f.read(), name)))

    offset = 12 + 20 * len(lumps)
    table, data = b"", b""
    for name, content in lumps:
        assert len(name) < 12, name
        table += struct.pack("<12sII", name.encode(), offset + len(data), len(content))
        data += content + bytes(-len(content) % 4)
    return b"RNG0" + struct.pack("<II", VERSION, len(lumps)) + table + data


if __name__ == "__main__":
    try:
        pack = build()
    except MapError as error:
        sys.exit(f"mkassets: {error}")
    with open(sys.argv[1], "wb") as f:
        f.write(pack)
    print(f"mkassets: {sys.argv[1]}, {len(pack)} bytes")
