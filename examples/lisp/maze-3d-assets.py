# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

"""Project the maze's first-person views and verify the recorded robot paths."""

from math import floor, inf
from pathlib import Path
import json
import re
import sys


ROWS = re.findall(r'"([#SG ]{17})"', Path(__file__).with_name("maze-gp.lsp").read_text())
WIDTH = len(ROWS[0])
HEIGHT = len(ROWS)
BOARD = "".join(ROWS)
START = BOARD.index("S")
GOAL = BOARD.index("G")
DELTAS = (-WIDTH, 1, WIDTH, -1)
HEADINGS = ((0, -1), (1, 0), (0, 1), (-1, 0))
RAYS = 24
LIMIT = 64

# Best programs read from CONS-32's recorded generation output. A fresh live run
# uses maze-gp.lsp and passes its own path to the same graphic renderer.
MILESTONES = (
    (0, 0, 64, False, ("-", 1, "VISITS")),
    (3, 1, 50, True, ("-", "BEACON", "VISITS")),
    (4, 5, 34, True, ("-", "STRAIGHT", "VISITS")),
    (5, 3, 32, True, ("-", ("-", "BEACON", "VISITS"), ("+", "VISITS", "VISITS"))),
)


def distance(first, second):
    return abs(first % WIDTH - second % WIDTH) + abs(first // WIDTH - second // WIDTH)


def neighbors(cell):
    return (
        (direction, cell + delta)
        for direction, delta in enumerate(DELTAS)
        if BOARD[cell + delta] != "#"
    )


def evaluate(tree, sensors):
    if isinstance(tree, int):
        return tree
    if isinstance(tree, str):
        return sensors[tree]
    operation, left, right = tree
    a, b = evaluate(left, sensors), evaluate(right, sensors)
    return a + b if operation == "+" else a - b


def replay(tree):
    path = [START]
    visits = {START: 1}
    heading = 1
    for _ in range(LIMIT):
        position = path[-1]
        ranked = []
        for direction, next_cell in neighbors(position):
            sensors = {
                "VISITS": visits.get(next_cell, 0),
                "BEACON": distance(position, GOAL) - distance(next_cell, GOAL),
                "STRAIGHT": int(direction == heading),
            }
            ranked.append((evaluate(tree, sensors), -direction, next_cell))
        _, rank, position = max(ranked)
        heading = -rank
        path.append(position)
        visits[position] = visits.get(position, 0) + 1
        if position == GOAL:
            break
    return path


def cast(x, y, dx, dy):
    """Traverse grid boundaries. Parameter depth is perpendicular to the camera plane."""
    cx, cy = floor(x), floor(y)
    step_x, step_y = (1 if dx > 0 else -1), (1 if dy > 0 else -1)
    delta_x = abs(1 / dx) if dx else inf
    delta_y = abs(1 / dy) if dy else inf
    edge_x = (cx + 1 - x if dx > 0 else x - cx) * delta_x if dx else inf
    edge_y = (cy + 1 - y if dy > 0 else y - cy) * delta_y if dy else inf
    while True:
        vertical = edge_x < edge_y
        if vertical:
            depth = edge_x
            cx += step_x
            edge_x += delta_x
        else:
            depth = edge_y
            cy += step_y
            edge_y += delta_y
        if ROWS[cy][cx] == "#":
            seam = (y + dy * depth if vertical else x + dx * depth) % 1
            return depth, vertical, seam


def project(cell, heading):
    x, y = cell % WIDTH + 0.5, cell // WIDTH + 0.5
    fx, fy = HEADINGS[heading]
    rx, ry = -fy, fx
    goal_x, goal_y = GOAL % WIDTH + 0.5 - x, GOAL // WIDTH + 0.5 - y
    goal_depth = goal_x * fx + goal_y * fy
    goal_side = goal_x * rx + goal_y * ry
    result = []
    for i in range(RAYS):
        slope = 0.72 * (2 * (i + 0.5) / RAYS - 1)
        depth, vertical, seam = cast(x, y, fx + rx * slope, fy + ry * slope)
        shade = max(0, 7 - int(depth * 1.3) - int(seam < 0.075 or seam > 0.925) * 2)
        shade += 8 if vertical else 0
        if 0 < goal_depth < depth and abs(goal_side - slope * goal_depth) < 0.28:
            depth = goal_depth * 1.3
            shade = 17
        extent = min(36, round(34 / depth))
        result.append(chr(65 + extent) + chr(65 + shade))
    return "".join(result)


def wall_runs():
    for y, row in enumerate(ROWS):
        for match in re.finditer(r"#+", row):
            yield vector((match.start(), y, len(match[0])))


def vector(items):
    return "#(" + " ".join(map(str, items)) + ")"


def lisp_tree(tree):
    return "(" + " ".join(map(lisp_tree, tree)) + ")" if isinstance(tree, tuple) else str(tree)


def render():
    edge_rows = []
    views = []
    for cell, tile in enumerate(BOARD):
        if tile == "#":
            edge_rows.append("NIL")
            views.append("NIL")
        else:
            edge_rows.append("(" + " ".join(
                vector((heading, next_cell, distance(cell, GOAL) - distance(next_cell, GOAL)))
                for heading, next_cell in neighbors(cell)
            ) + ")")
            views.append(vector(json.dumps(project(cell, heading)) for heading in range(4)))

    entries = []
    for generation, solved, moves, reached, tree in MILESTONES:
        path = replay(tree)
        if len(path) != moves + 1 or (path[-1] == GOAL) != reached:
            raise ValueError(f"Generation {generation} diverged from the recorded run")
        entries.append(vector((generation, solved, f'"{lisp_tree(tree)}"', vector(path))))

    definitions = (
        ("*mz-edges*", edge_rows),
        ("*mz3-views*", views),
        ("*mz3-map-runs*", wall_runs()),
        ("*mz3-replays*", entries),
    )
    return "; Generated by maze-3d-assets.py from the maze and recorded programs.\n" + "".join(
        f"(defparameter {name} #(\n  " + "\n  ".join(values) + "))\n"
        for name, values in definitions
    )


if __name__ == "__main__":
    Path(sys.argv[1]).write_text(render(), encoding="ascii")

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
