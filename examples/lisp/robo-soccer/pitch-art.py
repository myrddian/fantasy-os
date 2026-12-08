# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

"""Generate original 4-bit pitch tiles and sprite art for CONS-32."""

WIDTH, HEIGHT = 272, 184
CENTER_X, CENTER_Y = WIDTH // 2, HEIGHT // 2
COLORS = (
    0x101B29, 0x176454, 0x1A725D, 0x9FD8BA,
    0x348572, 0x587CDA, 0xD8AC5F, 0x102431,
    0x58E2B8, 0xC2FBE4, 0xFF8D81, 0xFFE2D3,
    0x315E65, 0xF5F7DF, 0x6C8E9C, 0x2D4052,
)


def pitch(x, y):
    dx, dy = x - CENTER_X, y - CENTER_Y
    ax, ay = abs(dx), abs(dy)
    if 120 <= ax <= 129 and ay <= 30:
        color = 5 if dx < 0 else 6
        return color if ax == 129 or ay == 30 or (x + y) % 4 == 0 else 15
    if ax > 120 or ay > 84 or ax + ay > 187:
        return 0
    if ax == 120 or ay == 84 or ax + ay == 187:
        return 3
    radius = dx * dx + dy * dy
    if 35 * 35 <= radius <= 36 * 36 or dx == 0:
        return 3
    if ((ax - 66) ** 2 + (ay - 30) ** 2 <= 2) or radius <= 3:
        return 7
    return 1 if (x // 12) % 2 else 2


def robot(x, y, body, shine):
    dx, dy = x - 16, y - 16
    squared = dx * dx + dy * dy
    if squared > 13 * 13:
        return 7 if dx * dx + (dy - 2) ** 2 <= 13 * 13 else 0
    if squared > 11 * 11:
        return 7
    if (abs(dx) == 5 and -2 <= dy <= 1) or (dy == 4 and -3 <= dx <= 3):
        return 7
    return shine if dy < -6 or squared < 42 else body


def ball(x, y):
    dx, dy = x - 8, y - 8
    squared = dx * dx + dy * dy
    if squared > 20:
        return 0
    if squared > 13 or squared < 2 or (dx == 2 and dy == -2):
        return 7
    return 13


def nose(x, y):
    squared = (x - 4) ** 2 + (y - 4) ** 2
    if squared > 8:
        return 0
    return 13 if squared < 4 else 7


def tile(draw, left, top):
    return tuple(draw(x, y) | (draw(x + 1, y) << 4)
                 for y in range(top, top + 8) for x in range(left, left + 8, 2))


def emit(name, kind, values, columns):
    print(f"static const {kind} {name}[] = {{")
    for start in range(0, len(values), columns):
        print("    " + ", ".join(str(word) for word in values[start:start + columns]) + ",")
    print("};")


def generate():
    unique = {}
    tilemap = []
    for y in range(0, HEIGHT, 8):
        for x in range(0, WIDTH, 8):
            block = tile(pitch, x, y)
            tilemap.append(unique.setdefault(block, len(unique)))
    tiles = list(unique)
    for name, size, draw in (
        ("MINT", 32, lambda x, y: robot(x, y, 8, 9)),
        ("CORAL", 32, lambda x, y: robot(x, y, 10, 11)),
        ("BALL", 16, ball), ("NOSE", 8, nose),
    ):
        print(f"#define SOCCER_ART_{name} {len(tiles)}u")
        tiles.extend(tile(draw, x, y) for y in range(0, size, 8) for x in range(0, size, 8))
    print(f"#define SOCCER_MAP_WIDTH {WIDTH // 8}u")
    print(f"#define SOCCER_MAP_HEIGHT {HEIGHT // 8}u")
    emit("soccer_palette", "uint32_t", COLORS, 8)
    emit("soccer_tilemap", "uint16_t", tilemap, 16)
    emit("soccer_tiles", "uint8_t", tuple(word for block in tiles for word in block), 16)


if __name__ == "__main__":
    generate()

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
