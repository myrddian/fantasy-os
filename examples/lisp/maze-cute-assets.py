# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

"""Pack original pixel art and a short two-voice synth tune for CONS-32."""

from pathlib import Path
import re


MAZE = re.findall(r'"([#SG ]{17})"', Path(__file__).with_name("maze-gp.lsp").read_text())
COLORS = (
    0x262548, 0x2D2A51, 0x39345D, 0x463D6D,
    0x6A5D9A, 0x9683BE, 0x4E4279, 0x80EED0,
    0xE4FFF1, 0x202641, 0x46A793, 0xFFA2BD,
    0xFFE794, 0xF5AA71, 0xA0DBC9, 0xCAB7ED,
)


def blank(size):
    return [[0] * size for _ in range(size)]


def rect(pixels, x, y, w, h, color):
    for row in pixels[y:y + h]:
        row[x:x + w] = [color] * w


def floor_tile(variant):
    pixels = blank(8)
    rect(pixels, 0, 0, 8, 8, 2 if variant else 1)
    rect(pixels, 0, 7, 8, 1, 3)
    if variant:
        pixels[2][5] = 3
        pixels[4][2] = 3
    return pixels


def wall_tile(bevel):
    pixels = blank(8)
    rect(pixels, 0, 0, 8, 8, 4)
    rect(pixels, 0, 0, 8, 1, 5)
    rect(pixels, 0, 7, 8, 1, 6)
    rect(pixels, bevel, 1, 1, 6, 6)
    pixels[2][(bevel + 2) % 8] = 15
    return pixels


def robot(blink):
    pixels = blank(16)
    rect(pixels, 4, 13, 8, 2, 9)
    rect(pixels, 3, 5, 10, 8, 9)
    rect(pixels, 2, 6, 12, 6, 9)
    rect(pixels, 4, 5, 8, 7, 7)
    rect(pixels, 3, 7, 10, 4, 7)
    rect(pixels, 4, 12, 8, 1, 10)
    rect(pixels, 7, 2, 2, 3, 10)
    rect(pixels, 7, 1, 2, 2, 12)
    rect(pixels, 5, 6, 6, 1, 8)
    for x in (5, 10):
        rect(pixels, x, 8, 1, 1 if blink else 2, 9)
    rect(pixels, 3, 10, 2, 1, 11)
    rect(pixels, 11, 10, 2, 1, 11)
    rect(pixels, 7, 10, 2, 1, 9)
    return pixels


def star():
    pixels = blank(16)
    widths = (2, 2, 4, 4, 12, 10, 8, 6, 8, 8, 4, 2)
    for y, width in enumerate(widths, 2):
        rect(pixels, (16 - width) // 2, y, width, 1, 12 if y < 10 else 13)
    pixels[6][6] = 9
    pixels[6][9] = 9
    pixels[8][7] = 13
    pixels[8][8] = 13
    return pixels


def crumb():
    pixels = blank(8)
    rect(pixels, 3, 3, 2, 2, 14)
    return pixels


def tile_bytes(pixels, x=0, y=0):
    return bytes(pixels[row][col] | (pixels[row][col + 1] << 4)
                 for row in range(y, y + 8) for col in range(x, x + 8, 2))


def sprite_tiles(pixels):
    return [tile_bytes(pixels, x, y) for y in (0, 8) for x in (0, 8)]


def board_rows():
    for y, row in enumerate(MAZE):
        for dy in range(2):
            yield bytes(word for x, mark in enumerate(row)
                        for dx in range(2)
                        for word in ((3 + dx if mark == "#" else 1 + (x + 2*y + dx + dy) % 2), 0))


def frequency(note):
    return round(440 * 2 ** ((note - 69) / 12) * (1 << 24) / 44100) if note else 0


def emit(name, fields):
    print(f"(defparameter {name} #(\n  " + "\n  ".join(map(str, fields)) + "))")


def generate():
    tiles = [tile_bytes(tile) for tile in
             (blank(8), floor_tile(0), floor_tile(1), wall_tile(0), wall_tile(4), crumb())]
    tiles += sprite_tiles(robot(False)) + sprite_tiles(robot(True)) + sprite_tiles(star())

    print("; Scene palette, 4-bpp tiles, map rows, and original synth notes.")
    emit("*maze-cute-palette*", (f"#x{color:06X}" for color in COLORS))
    emit("*maze-cute-tiles*", (f'"{b"".join(tiles[i:i + 3]).hex()}"' for i in range(0, len(tiles), 3)))
    emit("*maze-cute-map*", (f'"{row.hex()}"' for row in board_rows()))
    emit("*maze-cute-art*", (5, 6, 10, 14))
    emit("*maze-cute-melody*", map(frequency, (72, 76, 79, 76, 74, 77, 81, 77,
                                              76, 79, 84, 79, 77, 74, 72, 0)))
    emit("*maze-cute-bass*", map(frequency, (48, 0, 55, 0, 50, 0, 57, 0,
                                            52, 0, 55, 0, 53, 0, 48, 0)))


if __name__ == "__main__":
    generate()

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
