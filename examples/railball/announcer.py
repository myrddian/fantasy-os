# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

"""Original phoneme scores for the rink's sampled radio announcer."""
from math import cos, exp, pi, sin, tanh, tau
from random import Random

from score import RATE

# Three vocal-tract resonances in Hz. Rounding and a low third resonance
# distinguish the initial W and R glides even on a small speaker.
W = (290, 690, 2250)
UH = (660, 1230, 2580)
N = (275, 1480, 2320)
U = (315, 825, 2350)
R = (390, 1120, 1540)
I = (310, 2340, 3080)
O = (535, 1010, 2470)
L = (350, 1030, 2700)
T = (540, 2650, 3620)
TH = (500, 1800, 3600)
G = (370, 1590, 2180)

# Each target gives time in milliseconds, pitch, mouth shape, voicing and
# turbulent airflow. Interpolating across targets keeps the syllable connected.
CALLS = {
    "one": [(0, 138, W, 0, 0), (42, 145, W, .8, 0), (100, 151, UH, 1, 0),
            (198, 145, UH, .93, 0), (256, 128, N, .58, 0), (329, 119, N, 0, 0)],
    "two": [(0, 158, T, 0, 0), (4, 158, T, 0, 1), (35, 158, T, 0, .26),
            (58, 157, O, .83, .10), (117, 153, U, 1, 0), (240, 140, U, .9, 0),
            (306, 131, U, 0, 0)],
    "three": [(0, 169, TH, 0, 0), (14, 169, TH, 0, .56), (82, 169, TH, 0, .49),
              (115, 164, R, .85, .09), (163, 162, I, 1, 0), (268, 151, I, .96, 0),
              (343, 145, I, 0, 0)],
    "go": [(0, 133, G, .14, 0), (28, 133, G, .13, 0), (33, 147, G, .27, .95),
           (54, 172, O, 1, 0), (136, 169, O, 1, 0), (230, 138, U, .94, 0),
           (288, 130, U, 0, 0)],
    "goal": [(0, 137, G, .14, 0), (32, 137, G, .12, 0), (38, 154, G, .26, .95),
             (73, 182, O, 1, 0), (224, 181, O, 1, 0), (340, 149, U, .94, 0),
             (401, 134, L, .76, 0), (495, 115, L, 0, 0)],
}


def speak(word):
    rng = Random(2097)
    phase = previous_noise = 0.
    poles = [exp(-pi * width / RATE) for width in (90, 115, 185)]
    history = [(0., 0.) for _ in poles]
    samples = []
    points = CALLS[word]
    for left, right in zip(points, points[1:]):
        length = round(right[0] * RATE / 1000) - round(left[0] * RATE / 1000)
        for i in range(length):
            u = i / length
            u = u * u * (3 - 2 * u)
            pitch = left[1] + u * (right[1] - left[1])
            phase += pitch / RATE
            pulse = float(phase >= 1)
            phase %= 1
            voiced = left[3] + u * (right[3] - left[3])
            airflow = left[4] + u * (right[4] - left[4])
            noise = rng.uniform(-1, 1)
            hiss = (noise - previous_noise) * airflow
            previous_noise = noise
            sample = .38 * hiss
            for k, (pole, gain) in enumerate(zip(poles, (1., .76, .42))):
                freq = left[2][k] + u * (right[2][k] - left[2][k])
                angle = tau * freq / RATE
                a, b = history[k]
                drive = pulse * voiced + hiss * .42
                y = drive + 2 * pole * cos(angle) * a - pole * pole * b
                history[k] = (y, a)
                sample += gain * y * sin(angle)
            samples.append(sample)
    return radio(samples)


def radio(samples):
    """Narrow the bandwidth, drive the transmitter and add two quiet reflections."""
    bass = treble = 0.
    highpass = 1 - exp(-tau * 265 / RATE)
    lowpass = 1 - exp(-tau * 3350 / RATE)
    dry = []
    for value in samples:
        bass += highpass * (value - bass)
        treble += lowpass * (value - bass - treble)
        dry.append(tanh(1.55 * treble))
    mix = dry + [0.] * round(.106 * RATE)
    for delay, level in ((.018, .23), (.106, .14)):
        offset = round(delay * RATE)
        for i, value in enumerate(dry):
            mix[i + offset] += level * value
    return mix

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
