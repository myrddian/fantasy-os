# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

"""Eight-bar original arena breakbeat. Render one seamless signed 8-bit loop."""
from math import exp, sin, tau, tanh
from pathlib import Path
import sys

# Reuse the project's original synthesized drum kit.
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "lisp/robo-maze"))
import kit

RATE = 11025
STEP = RATE * 60 / (132 * 4)


def music():
    mix = [0.] * round(128 * STEP)

    def note(row, sound, gain):
        start = round(row * STEP)
        for i, value in enumerate(sound):
            mix[(start + i) % len(mix)] += gain * value

    drums = {}
    for name in ("kick", "snare", "clap", "hat", "openhat"):
        source = kit.sample(name)
        drums[name] = [(source[int(i * kit.RATE / RATE)] + 128) % 256 / 128 - 1
                       for i in range(int(len(source) * RATE / kit.RATE))]

    for bar, root in enumerate((38, 38, 34, 36, 38, 41, 36, 33)):
        start = 16 * bar
        for row in ((0, 6, 10) if bar % 2 == 0 else (0, 3, 8, 11)):
            note(start + row, drums["kick"], .86)
        for row in (4, 12):
            note(start + row, drums["snare"], .52)
            note(start + row + .13, drums["clap"], .27)
        for row in range(0, 16, 2):
            hat = "openhat" if row == 14 and bar % 2 else "hat"
            note(start + row, drums[hat], .22 if row % 4 else .14)
        if bar in (3, 7):
            for row in (13.5, 15):
                note(start + row, drums["snare"], .22)
        for row, semitones in ((0, 0), (3, 0), (6, 7), (8, 0), (11, 12), (14, 7)):
            note(start + row, pluck(root + semitones, .21, True), .67)
        motif = ((2, 12), (7, 19), (10, 15), (14, 17)) if bar % 2 == 0 else ((1, 19), (6, 17), (12, 12))
        for row, interval in motif:
            lead = pluck(root + 12 + interval, .29, False)
            note(start + row, lead, .33)
            note(start + row + 3, lead, .09)
    return bytes(round(118 * tanh(value)) & 255 for value in mix)


def pluck(midi, seconds, bass):
    frequency = 440 * 2 ** ((midi - 69) / 12)
    out = []
    for i in range(round(seconds * RATE)):
        t = i / RATE
        phase = tau * frequency * t
        if bass:
            body = sin(phase) + .42 * sin(2 * phase) + .30 * sin(3 * phase) * exp(-24 * t)
        else:
            body = sin(phase + 1.5 * exp(-16 * t) * sin(2 * phase)) + .3 * sin(phase * 1.009)
        out.append(body * min(1, t * 270, (seconds - t) * 60) * exp(-9 * t))
    return out

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
