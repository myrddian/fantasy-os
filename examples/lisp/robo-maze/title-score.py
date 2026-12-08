# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

"""Raster Bloom. An eight-channel 132 BPM factory techno title in F-sharp minor."""
import sys

from kit import Pattern, write_mod


# A four-bar question and answer. The sixteenth before beat four pushes into
# the following downbeat, where the bass and kick answer in the center.
HOOK = (
    ((2, 66), (5, 73), (10, 69), (13, 68)),
    ((0, 66), (6, 61), (9, 66), (14, 76)),
    ((2, 73), (5, 69), (8, 68), (11, 66), (15, 61)),
    ((2, 64), (6, 69), (10, 68), (13, 66)),
)


def kick(p, bar, beats, strength):
    for beat in beats:
        level = strength - (3 if beat == 8 else 0)
        for lane in (0, 1):
            p.hit(16*bar + beat, lane, "kick", 60, level)


def backbeat(p, bar, beats, strength):
    for beat in beats:
        row = 16*bar + beat
        p.hit(row, 2, "snare", 59, strength)
        p.hit(row, 3, "clap", 62, strength-4)


def hats(p, bar, intensity):
    start = 16*bar
    for beat in (2, 6, 10, 14):
        p.hit(start+beat, 5, "openhat", 60 + (beat == 14), 7+intensity)
    for beat in (1, 3, 5, 9, 11, 15):
        if intensity < 6 and beat % 4 != 3:
            continue
        p.hit(start+beat, 4, "hat", 62 + (beat//2) % 3, 4+intensity + (beat == 3)*2)


def machinery(p, bar, strong):
    start = bar*16
    for beat, note in ((3, 55), (9, 62), (15, 59)):
        if bar % 2 == 0 and beat == 15:
            continue
        p.hit(start+beat, 3, "metal" if beat == 9 else "rim", note, 14 if strong else 8)
    if strong and bar in (1, 3):
        p.hit(start+7, 2, "snare", 70, 10)
        p.hit(start+14, 4, "rim", 66, 12)


def hook(p, bar, strength, echo=0, octave=0):
    start = bar*16
    for beat, note in HOOK[bar]:
        p.hit(start+beat, 6, "lead", note+octave, strength + (2 if beat in (2, 13) else 0))
        if echo and beat+3 < 16:
            p.hit(start+beat+3, 4, "bell", note+octave, echo)
    if bar == 3:
        p.fx(start+14, 6, 4, 0x33)


def stabs(p, bar, strength, echo):
    # Open and close upper chord voicings over a fixed F# bass pedal.
    names = ("stab", "major", "stab", "major")
    pitches = (66, 62, 59, 64)
    start = bar*16
    beats = (1, 7, 12) if bar in (0, 2) else (3, 10)
    for beat in beats:
        p.hit(start+beat, 7, names[bar], pitches[bar], strength)
        if echo:
            p.hit(start+beat+3, 5, names[bar], pitches[bar], echo)


def turn_fill(p, level):
    for row, note, volume in ((57, 57, 10), (59, 60, 12), (61, 63, 15), (62, 66, 18)):
        p.hit(row, 2, "snare", note, volume+level)
    p.hit(63, 3, "metal", 72, 12+level)


def section(which):
    p = Pattern()
    for bar in range(4):
        if which == "ignition":
            kick(p, bar, (0, 4, 8, 12), 19+bar)
            hats(p, bar, 3+bar)
            backbeat(p, bar, (12,) if bar < 2 else (4, 12), 15+bar)
            stabs(p, bar, 12+bar, 4)
            if bar % 2:
                hook(p, bar, 14, 5)
        elif which == "break":
            start = 16*bar
            p.hit(start, 7, "stab", 66, 20)
            p.hit(start+3, 5, "stab", 66, 9)
            p.hit(start+6, 4, "stab", 66, 4)
            for beat, note in ((4, 73), (12, 69-bar%2)):
                p.hit(start+beat, 6, "bell", note, 17)
            if bar >= 2:
                p.hit(start+7, 3, "metal", 54, 12)
                p.hit(start+14, 5, "openhat", 53, 13)
            if bar == 3:
                p.hit(start+13, 0, "kick", 65, 13)
        elif which == "build":
            kick(p, bar, (0, 8) if bar == 0 else (0, 4, 8, 12), 16+bar)
            hats(p, bar, 4+bar)
            stabs(p, bar, 12+2*bar, 5)
            for step in range(0, 16, (8, 4, 2, 1)[bar]):
                row = bar*16 + step
                if row < 62:
                    p.hit(row, 2, "snare", 56+row//4, 8+row//4)
            if bar == 3:
                p.hit(52, 6, "riser", 60, 28)
        else:
            strong = which in ("drop", "refract", "turnaround")
            kick(p, bar, (0, 4, 8, 12), 24 if strong else 21)
            backbeat(p, bar, (4, 12), 25 if strong else 21)
            hats(p, bar, 9 if strong else 6)
            machinery(p, bar, strong)
            stabs(p, bar, 18 if strong else 13, 6 if strong else 4)
            if which != "groove" or bar % 2 == 0:
                hook(p, bar, 20 if strong else 16, 8 if strong else 5,
                     5 if which == "refract" and bar in (1, 3) else 0)
            if which == "lift" and bar == 3:
                p.hit(52, 4, "riser", 58, 21)
    if which in ("drop", "refract"):
        p.hit(0, 4, "crash", 58, 24)
    if which == "break":
        p.hit(0, 4, "crash", 53, 15)
    if which in ("ignition", "lift", "refract", "turnaround"):
        turn_fill(p, 4 if which == "turnaround" else 0)
    return p


def write_title(path):
    sections = ("ignition", "groove", "lift", "break", "build", "drop", "refract", "turnaround")
    patterns = [section(name) for name in sections]
    write_mod(path, "Raster Bloom", patterns, tuple(range(len(patterns))), bpm=132)


if __name__ == "__main__":
    write_title(sys.argv[1])

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
