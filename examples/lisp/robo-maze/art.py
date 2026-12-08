# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

"""Pack the factory's 32px metatiles and Star Seeker sprites for the scene engine."""
from pathlib import Path
import math
import runpy

STAR_SEEKER = runpy.run_path(str(Path(__file__).parents[1] / "maze-cute-assets.py"))
rect = STAR_SEEKER["rect"]
blank = STAR_SEEKER["blank"]
COLORS = (
    0x0D1625, 0x182936, 0x1E3543, 0x2D4756, 0x454B68, 0x767D98, 0x383F58, 0x72E7C2,
    0xDFFFE6, 0x101B29, 0x428F80, 0xF88C91, 0xFFE393, 0xD58C58, 0x9BC8BB, 0xA2AAC2,
)


def stamp(tile, x, y, rows, color):
    for dy, row in enumerate(rows):
        for dx, ch in enumerate(row):
            if ch != " ":
                tile[y + dy][x + dx] = color


def deck():
    tile = blank(32)
    rect(tile, 0, 0, 32, 32, 1)
    rect(tile, 1, 1, 30, 30, 2)
    # Countersunk corner screws and two short machining marks.
    for x, y in ((3, 3), (27, 27)):
        rect(tile, x, y, 2, 1, 3)
        rect(tile, x, y + 1, 2, 1, 1)
    rect(tile, 8, 26, 4, 1, 1)
    rect(tile, 9, 25, 3, 1, 3)
    return tile


def bulkhead():
    tile = blank(32)
    rect(tile, 0, 0, 32, 32, 9)
    rect(tile, 1, 3, 30, 27, 6)
    rect(tile, 1, 1, 30, 24, 5)
    rect(tile, 3, 3, 28, 22, 4)
    rect(tile, 4, 22, 26, 1, 6)
    rect(tile, 5, 23, 25, 1, 5)
    for x in (5, 25):
        stamp(tile, x, 5, ["xx ", "xxx", " xx"], 6)
        rect(tile, x, 5, 2, 1, 15)
    for x in (10, 14, 18):
        stamp(tile, x, 15, [" xx", "xx "], 6)
    rect(tile, 2, 26, 28, 1, 4)
    for x in (4, 24):
        rect(tile, x, 27, 3, 2, 9)
    return tile


def pit():
    tile = deck()
    rect(tile, 2, 2, 28, 28, 6)
    rect(tile, 4, 4, 24, 24, 9)
    rect(tile, 5, 5, 22, 2, 1)
    for x in (5, 12, 19, 26):
        stamp(tile, x - 1, 2, [" xx", "xx "], 13)
        stamp(tile, x - 1, 28, [" xx", "xx "], 13)
    for y in (10, 15):
        stamp(tile, 11, y, ["xx      xx", " xx    xx ", "  xx  xx  ", "   xxxx   "], 11)
    return tile


def gear(phase=0):
    tile = deck()
    rect(tile, 3, 3, 26, 26, 1)
    for x, y, w, h in ((12, 4, 8, 24), (4, 12, 24, 8), (7, 7, 5, 5),
                       (20, 7, 5, 5), (7, 20, 5, 5), (20, 20, 5, 5)):
        rect(tile, x, y, w, h, 13)
    for y in range(32):
        for x in range(32):
            r = (2*x-31)**2 + (2*y-31)**2
            if r < 361:
                tile[y][x] = 12 if x+y < 26 else 13
            if r < 196:
                tile[y][x] = 1
    stamp(tile, 11, 10, ["  xxxxx   ", " xx   xx  ", "xx     x x", "xx    xxxx",
                        "xx     xxx", " xx     xx", "  xx      ", "   xxx    "], 12)
    if phase:
        # Sample the metal rotor around its axle. The bolted housing stays still.
        angle = math.tau * phase / 16
        rotor = [row[:] for row in tile]
        for y in range(3, 29):
            for x in range(3, 29):
                dx, dy = x - 15.5, y - 15.5
                sx = round(15.5 + dx * math.cos(angle) + dy * math.sin(angle))
                sy = round(15.5 - dx * math.sin(angle) + dy * math.cos(angle))
                tile[y][x] = rotor[sy][sx] if 3 <= sx <= 28 and 3 <= sy <= 28 else 1
    return tile


def belt(turns):
    tile = deck()
    rect(tile, 3, 0, 26, 32, 9)
    for x in (3, 27):
        rect(tile, x, 0, 2, 32, 3)
        for y in (3, 12, 21, 30):
            rect(tile, x, y, 2, 2, 5)
    for y in range(0, 32, 4):
        rect(tile, 6, y, 20, 2, 2)
    for y in (4, 15):
        for x in range(7, 25):
            slope = abs(2*x - 31) // 2
            rect(tile, x, y + slope, 1, 3, 10)
            rect(tile, x, y + slope, 1, 1, 7)
    for _ in range(turns):
        tile = [list(row) for row in zip(*reversed(tile))]
    return tile


def dock(lift):
    tile = deck()
    rim = 10 if lift else 13
    lamp = 7 if lift else 12
    for x, y, w, h in ((6, 4, 20, 24), (4, 6, 24, 20)):
        rect(tile, x, y, w, h, rim)
    rect(tile, 6, 6, 20, 20, 9)
    rect(tile, 8, 7, 16, 1, lamp)
    for x in (7, 22):
        for y in (9, 21):
            rect(tile, x, y, 3, 2, lamp)
    if lift:
        for x in (10, 17):
            stamp(tile, x, 12, ["  xx  ", " xxxx ", "xxxxxx", "  xx  ", "  xx  "], lamp)
    else:
        stamp(tile, 12, 9, ["    xxxx", "   xxxx ", "  xxxx  ", " xxxxxx ", "xxxxxx  ",
                            "   xx   ", "  xx    ", " xx     ", " x      "], lamp)
    return tile


def double(pixels):
    return [[color for pixel in row for color in (pixel, pixel)]
            for row in pixels for _ in range(2)]


def rover(blink, facing):
    tile = double(STAR_SEEKER["robot"](blink))
    for x in (6, 21):
        rect(tile, x, 24, 5, 6, 9)
        for y in (25, 28):
            rect(tile, x + 1, y, 3, 1, 5)
    rect(tile, 4, 15, 2, 7, 10)
    rect(tile, 26, 15, 2, 7, 10)
    rect(tile, 8, 11, 2, 2, 8)
    rect(tile, 22, 12, 2, 2, 14)
    rect(tile, 15, 2, 2, 1, 8)
    # The amber pointer orbits the chassis as the robot turns.
    for y, line in enumerate(("  xx  ", " xxxx ", "xxxxxx", "  xx  ")):
        for x, bit in enumerate(line):
            if bit == "x":
                px, py = x + 13, y
                for _ in range(facing):
                    px, py = 31 - py, px
                tile[py][px] = 12
    return tile


def generate():
    art = [deck(), bulkhead(), pit(), gear()] + [belt(i) for i in range(4)]
    art += [dock(False), dock(True), rover(False, 0), rover(True, 0), double(STAR_SEEKER["star"]())]
    art.extend(rover(blink, facing) for facing in (1, 2, 3) for blink in (False, True))
    print("#include <stdint.h>")
    print("static const uint32_t palette[] = {" + ", ".join(map(hex, COLORS)) + "};")
    art.extend(gear(i) for i in range(16))
    print("static const uint8_t pixels[] = {")
    for index, tile in enumerate(art):
        if index == len(art) - 16:
            print("};\nstatic const uint8_t rotor_frames[] = {")
        for y in range(0, 32, 8):
            for x in range(0, 32, 8):
                packed = STAR_SEEKER["tile_bytes"](tile, x, y)
                print("    " + ", ".join(map(str, packed)) + ",")
    print("};")


if __name__ == "__main__":
    generate()

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
