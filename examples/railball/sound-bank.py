# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

"""Generate original vowel, breath, and crowd Foley and the arena PA calls."""
from math import cos, exp, pi, sin, tau
from pathlib import Path
from random import Random
import struct
import sys

from announcer import speak
from score import RATE, music


def voice(seconds, pitches, vowels, seed, grit=.12):
    """Glottal pulses excite three moving vowel resonances."""
    rng = Random(seed)
    phase = 0.
    state = [[0., 0.] for _ in range(3)]
    poles = [exp(-pi * bw / RATE) for bw in (85, 115, 170)]
    out = []
    for i in range(round(seconds * RATE)):
        t = i / RATE
        u = t / seconds
        phase += (pitches[0] + u * (pitches[1] - pitches[0])) * (1 + .013 * sin(tau * 9 * t)) / RATE
        pulse = float(phase >= 1)
        phase %= 1
        source = pulse + grit * rng.uniform(-1, 1)
        total = 0.
        for k, (gain, pole) in enumerate(zip((1., .57, .26), poles)):
            f = vowels[0][k] + u * (vowels[1][k] - vowels[0][k])
            a, b = state[k]
            y = source + 2 * pole * cos(tau * f / RATE) * a - pole * pole * b
            state[k] = [y, a]
            total += gain * y * sin(tau * f / RATE)
        out.append(total * min(1, t * 65, (seconds - t) * 19))
    return out


AH, OH, OO = (730, 1160, 2440), (510, 880, 2390), (325, 770, 2210)
EE, UN = (310, 2290, 3010), (330, 1120, 2040)


def breath(seconds, seed, strength):
    rng = Random(seed)
    last = 0.
    out = []
    for i in range(round(seconds * RATE)):
        white = rng.uniform(-1, 1)
        out.append((white - last) * strength * sin(pi * i / (seconds * RATE)))
        last = white
    return out


def cheer():
    rng = Random(188)
    mix = [0.] * (RATE * 2)
    for fan in range(34):
        start = round(rng.uniform(0, .46) * RATE)
        pitch = rng.uniform(110, 315)
        vowels = (rng.choice((AH, OH, OO)), rng.choice((AH, EE, OH)))
        shout = voice(rng.uniform(.48, 1.36), (pitch, pitch * rng.uniform(.84, 1.55)),
                      vowels, fan, .32)
        for i, value in enumerate(shout):
            mix[start + i] += value
    for _ in range(72):
        start = rng.randrange(RATE // 6, len(mix) - RATE // 12)
        for i in range(RATE // 16):
            mix[start + i] += rng.uniform(-4, 4) * exp(-65 * i / RATE)
    return mix


def pcm(wave, echo=False):
    if echo:
        delay = round(.083 * RATE)
        wave = wave + [0.] * (2 * delay)
        for i in range(len(wave) - 1, delay - 1, -1):
            wave[i] += .24 * wave[i-delay] + (.10 * wave[i-2*delay] if i >= 2*delay else 0)
    gain = 119 / max(abs(x) for x in wave)
    return bytes(round(x * gain) & 255 for x in wave)


def build(path):
    effort = voice(.19, (163, 88), (AH, UN), 41, .30)
    oof = breath(.035, 13, 1.) + voice(.31, (132, 64), (OO, OH), 19, .34)
    clips = [music(), pcm(effort), pcm(oof), pcm(cheer(), True)]
    clips.extend(pcm(speak(word)) for word in ("one", "two", "three", "go", "goal"))
    offsets = [0]
    for clip in clips:
        offsets.append(offsets[-1] + len(clip))
    Path(path).write_bytes(struct.pack(f"<{len(offsets)}I", *offsets) + b"".join(clips))


if __name__ == "__main__":
    build(sys.argv[1])

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
