# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

"""Render the demo's original two-oscillator score for the looping PCM channel."""

from pathlib import Path
import math
import sys
import wave


RATE = 11025
BEAT = round(RATE * 0.154)
LEAD = (
    72, 76, 79, 0, 79, 81, 79, 76, 74, 77, 81, 0, 84, 81, 77, 74,
    72, 76, 79, 84, 83, 79, 76, 0, 77, 76, 74, 77, 76, 74, 72, 0,
)
BASS = (48, 55, 50, 57, 48, 55, 53, 55)


def voice(note, index, length, pulse):
    if not note:
        return 0
    hz = 440 * 2 ** ((note - 69) / 12)
    phase = (index * hz / RATE) % 1
    oscillator = (1 if phase < 0.32 else -0.47) if pulse else 1 - 4 * abs(phase - 0.5)
    envelope = min(1, index / 48, (length - index - 1) / 250)
    decay = 0.65 + 0.35 * math.exp(-3 * index / length)
    return oscillator * envelope * decay


def render():
    pcm = []
    for beat, note in enumerate(LEAD):
        for index in range(BEAT):
            melody = 68 * voice(note, index, BEAT, False)
            bass = 34 * voice(BASS[beat // 4], index + (beat % 2) * BEAT, 2 * BEAT, True)
            pcm.append(round(melody + bass))
    return pcm


if __name__ == "__main__":
    samples = render()
    print(f"#define SOCCER_SCORE_RATE {RATE}u")
    print("static const uint8_t soccer_score[] = {")
    for offset in range(0, len(samples), 20):
        print("    " + ", ".join(str(value & 255) for value in samples[offset:offset + 20]) + ",")
    print("};")
    if len(sys.argv) == 2:
        with wave.open(str(Path(sys.argv[1])), "wb") as wav:
            wav.setparams((1, 1, RATE, 0, "NONE", "not compressed"))
            wav.writeframes(bytes(value + 128 for value in samples))

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
