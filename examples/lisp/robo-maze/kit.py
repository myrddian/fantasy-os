# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

"""Original one-shot factory instruments and an eight-lane CONS-32 MOD writer."""
from functools import lru_cache
from math import exp, sin, sqrt, tanh, tau
from pathlib import Path
import struct

# Playing a MOD sample at period 428 reads about 8287 points per second.
RATE = 8287
INSTRUMENTS = (
    ("kick", 32), ("snare", 25), ("clap", 22), ("hat", 12), ("openhat", 16),
    ("metal", 22), ("rim", 19), ("stab", 17), ("major", 17), ("lead", 21),
    ("bell", 16), ("riser", 18), ("crash", 20),
)
SLOTS = {name: i + 1 for i, (name, _) in enumerate(INSTRUMENTS)}
LENGTHS = {"kick": .29, "snare": .24, "clap": .31, "hat": .065, "openhat": .29,
           "metal": .26, "rim": .12, "stab": .56, "major": .62, "lead": .62,
           "bell": .66, "riser": 1.27, "crash": .94}


def drum(name, t, noise, air):
    if name == "kick":
        # Separate the swept membrane from the beater and the case resonances.
        phase = tau * (46.25*t + 2.65*(1-exp(-42*t)) + 1.23*(1-exp(-155*t)))
        body = tanh(1.65*sin(phase)) * exp(-14*t)
        beater = (.55*air + .37*sin(tau*1330*t)) * exp(-380*t)
        return body + beater + .12*sin(tau*154*t)*exp(-55*t)
    if name == "snare":
        body = sin(tau*(167*t + .44*(1-exp(-63*t)))) + .35*sin(tau*296*t)
        return .63*body*exp(-34*t) + (.78*air + .28*noise)*exp(-19*t)
    if name == "clap":
        slaps = sum(exp(-190*(t-onset)) for onset in (0, .012, .026) if t >= onset)
        tail = exp(-17*(t-.036)) if t >= .036 else 0
        return (.68*air + .44*noise) * (slaps + .57*tail) + .1*sin(tau*810*t)*exp(-27*t)
    if name in ("hat", "openhat", "crash"):
        # Inharmonic carriers give the hats a metal edge distinct from the clap.
        metal = sin(tau*1423*t)*sin(tau*1731*t) + .52*sin(tau*2633*t)*sin(tau*417*t)
        decay = {"hat": 84, "openhat": 18, "crash": 7}[name]
        wash = (.17*noise + .68*air + .3*metal) * exp(-decay*t)
        return wash + .13*sin(tau*3119*t)*exp(-5*decay*t)
    if name == "rim":
        return (.69*sin(tau*537*t) + .47*sin(tau*848*t))*exp(-46*t) + .29*air*exp(-170*t)
    if name == "metal":
        return (sin(tau*373*t)*exp(-18*t) + .57*sin(tau*912*t)*exp(-31*t)
                + .37*sin(tau*1321*t)*exp(-47*t) + .27*air*exp(-99*t))
    # Rising band of noise with two converging sweeps. The final sample fades to zero.
    return (air*.51 + noise*.18 + .24*sin(tau*(166*t+657*t*t))
            + .17*sin(tau*(289*t+570*t*t))) * (t/LENGTHS["riser"])**1.55


def pitched(name, t):
    phase = tau * 261.626 * t
    if name == "bell":
        return (sin(phase)*exp(-6*t) + .55*sin(phase*2.71)*exp(-19*t)
                + .24*sin(phase*3.89)*exp(-31*t))
    if name == "lead":
        # A resonant, biting attack settles into a detuned vowel on held notes.
        carrier = sin(phase + .019*sin(tau*5.1*t)) + .36*sin(phase*1.008)
        bite = sum(sin(phase*k + .2*k)*exp(-(7+2.3*k)*t)/sqrt(k) for k in (2, 3, 5, 7, 9))
        return .7*carrier*exp(-5.3*t) + .47*bite
    intervals = (0, 3, 7, 10) if name == "stab" else (0, 4, 7, 11)
    total = 0
    for i, semi in enumerate(intervals):
        angle = phase * 2**(semi/12)
        body = sin(angle + i*.31) + .43*sin(angle*(1.006 if i % 2 else .995))
        edge = sin(angle*2)*.46 + sin(angle*3)*.32 + sin(angle*5)*.17
        total += body*exp(-6.6*t) + edge*exp(-17*t)
    return total


@lru_cache(maxsize=None)
def sample(name):
    length = 2 * round(RATE * LENGTHS[name] / 2)
    state = 0xC32A000 + SLOTS[name]
    previous = 0.0
    values = []
    for i in range(length):
        state = (1664525 * state + 1013904223) & 0xffffffff
        white = (state >> 16) / 32768 - 1
        air = (white - previous) * .7
        previous = white
        t = i/RATE
        if name in ("stab", "major", "lead", "bell"):
            value = pitched(name, t)
        else:
            value = drum(name, t, white, air)
        edge = min(1, i/(28 if name in ("stab", "major") else 5), (length-1-i)/48)
        values.append(value * edge)
    gain = 118 / max(abs(value) for value in values)
    return bytes(round(value * gain) & 255 for value in values)


class Pattern:
    """64 sixteenth-note rows and eight sampler lanes, zero based."""
    def __init__(self):
        self.data = bytearray(64 * 8 * 4)

    def copy(self):
        other = Pattern()
        other.data[:] = self.data
        return other

    @staticmethod
    def offset(row, lane):
        if not 0 <= row < 64 or not 0 <= lane < 8:
            raise ValueError(f"invalid tracker position {row}, {lane}")
        return 4 * (8 * row + lane)

    def hit(self, row, lane, sound, midi=60, volume=None):
        at = self.offset(row, lane)
        if not 48 <= midi <= 83 or (volume is not None and not 0 <= volume <= 64):
            raise ValueError(f"invalid pitch or volume {midi}, {volume}")
        period = round(428 * 2**((60-midi)/12))
        slot = SLOTS[sound]
        self.data[at:at+4] = bytes(((slot & 16) | (period >> 8), period & 255,
                                    ((slot & 15) << 4) | (12 if volume is not None else 0), volume or 0))

    def fx(self, row, lane, code, param):
        at = self.offset(row, lane)
        if not 0 <= code <= 15 or not 0 <= param <= 255:
            raise ValueError("invalid tracker effect")
        self.data[at+2] = (self.data[at+2] & 0xf0) | code
        self.data[at+3] = param


def write_mod(path, title, patterns, orders, bpm=132):
    if not 1 <= len(orders) <= 128 or not all(0 <= i < len(patterns) for i in orders):
        raise ValueError("invalid order table")
    if max(orders) != len(patterns)-1 or not 32 <= bpm <= 255:
        raise ValueError("invalid final pattern or tempo")
    # A pattern can appear several times. Keep the end jump on the last
    # appearance and leave the composer's patterns available for reuse.
    patterns = [pattern.copy() for pattern in patterns]
    orders = list(orders)
    if orders[-1] in orders[:-1]:
        patterns.append(patterns[orders[-1]].copy())
        orders[-1] = len(patterns) - 1
    if len(patterns) > 128:
        raise ValueError("too many patterns")
    mod = bytearray(1084)
    mod[:20] = title.encode("ascii")[:20].ljust(20, b"\0")
    samples = []
    for index, (name, volume) in enumerate(INSTRUMENTS):
        pcm = sample(name)
        struct.pack_into(">22sHBBHH", mod, 20+30*index, name.encode(), len(pcm)//2, 0, volume, 0, 0)
        samples.append(pcm)
    mod[950] = len(orders)
    mod[952:952+len(orders)] = bytes(orders)
    mod[1080:1084] = b"8CHN"
    patterns[orders[0]].fx(0, 0, 0xf, 6)
    patterns[orders[0]].fx(0, 1, 0xf, bpm)
    patterns[orders[-1]].fx(63, 7, 0xb, 0)
    mod.extend(b"".join(p.data for p in patterns))
    mod.extend(b"".join(samples))
    Path(path).write_bytes(mod)

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
