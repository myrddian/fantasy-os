# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

"""An original four-channel MOD cue with a melody, chord stabs, bass, and drums."""

from math import exp, sin, tau


LOW_C, LOW_F, LOW_G, LOW_A = 856, 640, 570, 508
C, E, G, A, B = 428, 339, 285, 254, 226
HIGH_C, HIGH_D, HIGH_E, HIGH_F = 214, 190, 170, 160


def envelope(point, length, attack, decay):
    return min(1, point / attack, (length - point - 1) / 160) * exp(-point / decay)


def lead(point):
    phase = tau * point / 32
    wave = sin(phase) + 0.23 * sin(phase * 2) + 0.09 * sin(phase * 3)
    return round(93 * wave * envelope(point, 6400, 58, 2050))


def bass(point):
    phase = tau * point / 64
    wave = sin(phase) + 0.22 * sin(phase * 2) + 0.12 * sin(phase * 3)
    return round(98 * wave * envelope(point, 4704, 35, 1480))


def chord(point, third):
    phase = tau * point / 32
    triad = sin(phase) + 0.62 * sin(phase * 2 ** (third / 12)) + 0.55 * sin(phase * 2 ** (7 / 12))
    shimmer = 0.12 * exp(-point / 1450) * (sin(2 * phase) + sin(3 * phase))
    return round(54 * (triad + shimmer) * envelope(point, 7104, 72, 2750))


def kick(point):
    # A brief pitch sweep settles into the low fundamental.
    phase = tau * (point / 123 + 0.72 * (1 - exp(-point / 102)))
    return round(120 * sin(phase) * envelope(point, 1664, 12, 405))


def percussion(length, seed, body):
    state = seed
    previous = 0
    points = []
    for point in range(length):
        state = (1664525 * state + 1013904223) & 0xFFFFFFFF
        white = (state >> 24) - 128
        bright = (white - previous) / 2
        previous = white
        signal = 0.71 * bright + body * sin(tau * point / 44) * exp(-point / 105)
        points.append(round(signal * envelope(point, length, 10, length / 3.8)))
    return points


def instrument(name, volume, points):
    assert len(points) % 4 == 0 and all(-128 <= point <= 127 for point in points)
    return name, volume, 0, 0, points


def instruments():
    return (
        instrument(b'Glass lead', 49, [lead(i) for i in range(6400)]),
        instrument(b'Round bass', 49, [bass(i) for i in range(4704)]),
        instrument(b'Minor keys', 38, [chord(i, 3) for i in range(7104)]),
        instrument(b'Major keys', 38, [chord(i, 4) for i in range(7104)]),
        instrument(b'Kick', 49, [kick(i) for i in range(1664)]),
        instrument(b'Snare', 42, percussion(1088, 0xCAF74281, 40)),
        instrument(b'Closed hat', 25, percussion(512, 0x82F13652, 0)),
    )


def melody(pattern):
    hook = (
        (0, E), (3, A), (10, HIGH_C), (13, A),
        (16, A), (19, HIGH_C), (22, HIGH_F), (26, HIGH_E), (29, HIGH_C),
        (32, G), (35, E), (38, G), (40, HIGH_C), (44, G),
        (48, G), (51, HIGH_D), (54, B), (56, HIGH_E), (58, HIGH_D), (60, HIGH_C),
    )
    for row, note in hook:
        pattern[row][0] = (1, note, 0, 0)
    pattern[6][0] = (0, HIGH_C, 3, 14)
    pattern[8][0] = (0, 0, 4, 0x32)
    pattern[23][0] = (0, 0, 4, 0x43)
    pattern[40][0] = (1, HIGH_C, 0, 0x47)
    pattern[62][0] = (0, 0, 0xA, 5)
    pattern[63][0] = (0, 0, 0xF, 0)


def rhythm(pattern):
    # Sixteenth-note grid with a snare backbeat and a syncopated kick on beat three's offbeat.
    chords = ((LOW_A, 3), (LOW_F, 4), (C, 4), (LOW_G, 4))
    for bar, (root, keys) in enumerate(chords):
        start = bar * 16
        for step in (0, 6, 10, 14):
            note = LOW_C if bar == 2 or (bar == 3 and step >= 8) else root
            pattern[start + step][1] = (2, note, 0, 0)
        for step in (2, 8, 12):
            note = C if bar == 3 and step >= 8 else root
            pattern[start + step][2] = (keys, note, 0, 0)
        for step, drum in ((0, 5), (2, 7), (4, 6), (6, 7), (8, 5), (10, 5), (12, 6), (14, 7)):
            pattern[start + step][3] = (drum, C, 0, 0)
    pattern[0][3] = (5, C, 0xF, 4)
    pattern[30][3] = (7, C, 9, 1)
    pattern[47][3] = (7, C, 0xE, 0xD2)
    pattern[55][3] = (6, C, 0xE, 0x93)
    pattern[56][2] = (4, C, 0xC, 35)
    pattern[60][2] = (4, C, 0xC, 22)


def harbour_lights():
    pattern = [[(0, 0, 0, 0) for _ in range(4)] for _ in range(64)]
    melody(pattern)
    rhythm(pattern)
    return b'Harbour Lights', [pattern], instruments()

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
