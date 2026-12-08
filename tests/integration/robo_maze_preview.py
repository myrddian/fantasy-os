# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

"""Measure the practice robot in the guest's composed display."""

def preview_pose(machine):
    """Mint pixels relative to the axle on the starting square."""
    pixels = set()
    for top, height in ((0, 48), (48, 48)):
        rows = machine.tool("frame_read", x=824, y=336 + top, w=32, h=height)["rows"]
        for y, row in enumerate(rows, top):
            rgb = bytes.fromhex(row)
            for x in range(32):
                if rgb[x * 3:x * 3 + 3] == b"\x7c\xe9\xcc":
                    pixels.add((x - 16, y - 48))
    return frozenset(pixels)


def check_motion(machine, action, start):
    endpoints = {
        "forward": {(x, y - 32) for x, y in start},
        "back": {(x, y + 32) for x, y in start},
        "left": {(y, -x) for x, y in start},
        "right": {(-y, x) for x, y in start},
        "wait": start,
    }
    assert len(start) > 100
    poses = {preview_pose(machine)}
    for _ in range(12):
        machine.step(1_500_000)
        poses.add(preview_pose(machine))
    assert start in poses and frozenset(endpoints[action]) in poses, action
    if action == "wait":
        assert poses == {start}
    else:
        assert len(poses) > 2, f"{action} skipped its intermediate poses"


def button_style(machine, x, y):
    cell = machine.tool("glyph_read", x=x, y=y, w=1, h=1)["cells"][0][0]
    return (cell >> 12) & 0xffff

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
