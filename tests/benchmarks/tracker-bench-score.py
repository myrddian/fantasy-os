# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

"""Generate the original four-voice score and its expected tracker-service sequence."""

import argparse
import struct
from pathlib import Path

from tracker_music import harbour_lights


def triangle(index):
    phase = index % 32
    return 12 * (phase if phase < 16 else 31 - phase) - 90


def drum_data():
    state = 0x0317314D
    for point in range(1024):
        state = (1664525 * state + 1013904223) & 0xFFFFFFFF
        shape = (state >> 25) - 64 + (48 if point % 31 < 15 else -48)
        yield shape * (1024 - point) // 1024


def make_instruments(listening):
    if listening:
        drum = []
        level = 0
        for index, point in enumerate(drum_data()):
            level = (3 * level + point) // 4
            drum.append(level * min(index, 16) // 16)
        return (
            (b'Copper Triangle', 36, 0, 512, [triangle(i) for i in range(512)]),
            (b'Round Bass', 30, 0, 512, [triangle(i // 2) for i in range(512)]),
            (b'Soft Harmony', 17, 0, 512,
             [(3 * triangle(i) + triangle(2 * i)) // 4 for i in range(512)]),
            (b'Soft Percussion', 29, 0, 0, drum),
        )
    return (
        (b'Copper Triangle', 46, 0, 512, [triangle(i) for i in range(512)]),
        (b'Low Pulse', 39, 0, 512, [84 if i % 64 < 22 else -52 for i in range(512)]),
        (b'Soft Ramp', 27, 0, 512, [5 * (i % 32) - 78 for i in range(512)]),
        (b'Noise Percussion', 51, 0, 0, list(drum_data())),
    )


def event(score, pattern, row, channel, instrument=None, period=None, effect=0, param=0):
    previous = score[pattern][row][channel]
    score[pattern][row][channel] = (
        previous[0] if instrument is None else instrument,
        previous[1] if period is None else period,
        effect,
        param,
    )


def opening(score, listening):
    melody = (428, 381, 339, 320, 286, 339)
    harmony = (339, 320, 286, 254, 240, 286)
    bass = (428, 428, 381, 381, 339, 428)
    if listening:
        harmony = (286, 254, 226, 214, 190, 226)
        bass = melody
    for row in range(24):
        phrase = row // 4
        if row % 4 == 0:
            event(score, 0, row, 0, 1, melody[phrase])
            event(score, 0, row, 1, 2, bass[phrase])
            event(score, 0, row, 2, 3, harmony[phrase])
        if row % 2 == 0:
            event(score, 0, row, 3, 4, 428 if row % 4 == 0 else 381)

    event(score, 0, 1, 0, effect=0, param=0x37)  # Arpeggio.
    event(score, 0, 2, 0, effect=1, param=3)     # Upward period slide.
    event(score, 0, 2, 2, effect=2, param=2)     # Downward period slide.
    event(score, 0, 3, 0, period=320, effect=3, param=8)
    event(score, 0, 4, 0, effect=4, param=0x47)
    event(score, 0, 5, 0, period=286, effect=5, param=2)
    event(score, 0, 6, 0, effect=6, param=0x10)
    event(score, 0, 6, 3, effect=9, param=1)     # Start past the first 256 drum points.
    event(score, 0, 7, 3, effect=0xE, param=0x92)
    event(score, 0, 8, 1, effect=0xF, param=144)
    event(score, 0, 9, 3, 4, 381, 0xE, 0xD2)
    event(score, 0, 10, 3, effect=0xE, param=0xC3)
    event(score, 0, 11, 2, effect=0xA, param=0x03)
    event(score, 0, 12, 1, effect=0xF, param=5)
    event(score, 0, 13, 1, effect=0xE, param=0x60)
    event(score, 0, 14, 2, effect=0xE, param=0xA4)
    event(score, 0, 15, 1, effect=0xE, param=0x62)
    event(score, 0, 16, 2, effect=0xC, param=22)
    event(score, 0, 17, 2, effect=0xC, param=36)
    event(score, 0, 18, 2, effect=0xE, param=0xE1)
    event(score, 0, 19, 2, effect=0xC, param=22)
    event(score, 0, 22, 0, effect=0xE, param=0x11)
    event(score, 0, 23, 1, effect=0xB, param=1)
    event(score, 0, 23, 3, effect=0xD, param=0x08)


def ending(score, listening):
    melody = (286, 320, 339, 381, 428, 339, 428)
    harmony = (226, 254, 286, 320, 339, 286, 339)
    if listening:
        harmony = (226, 214, 226, 254, 286, 226, 286)
    for row in range(8, 33):
        phrase = (row - 8) // 4
        if row % 4 == 0:
            event(score, 1, row, 0, 1, melody[phrase])
            bass = melody[phrase] if listening else (428 if phrase % 2 == 0 else 381)
            event(score, 1, row, 1, 2, bass)
            event(score, 1, row, 2, 3, harmony[phrase])
        if row % 2 == 0:
            event(score, 1, row, 3, 4, 428 if row % 4 == 0 else 320)

    event(score, 1, 8, 0, effect=0xF, param=6)
    event(score, 1, 8, 1, effect=0xF, param=132)
    event(score, 1, 9, 0, effect=0, param=0x47)
    event(score, 1, 10, 2, effect=4, param=0x56)
    event(score, 1, 11, 3, 4, 381, 0xE, 0xD3)
    event(score, 1, 13, 0, period=339, effect=3, param=6)
    event(score, 1, 14, 3, effect=0xE, param=0x92)
    event(score, 1, 15, 2, effect=0xA, param=0x30)
    event(score, 1, 17, 2, effect=0xC, param=32)
    event(score, 1, 18, 3, effect=9, param=2)
    event(score, 1, 19, 2, effect=0xC, param=18)
    event(score, 1, 20, 1, effect=0xF, param=150)
    event(score, 1, 21, 2, effect=0xC, param=32)
    event(score, 1, 23, 2, effect=0xC, param=18)
    event(score, 1, 27, 3, effect=0xE, param=0xC2)
    event(score, 1, 29, 0, effect=0xA, param=0x02)
    event(score, 1, 31, 2, effect=0xE, param=0xB4)
    event(score, 1, 33, 0, effect=0xF, param=0)


def balance_listening_mix(score):
    for pattern in score:
        for row in pattern:
            instrument, period, effect, param = row[2]
            if effect == 0xC:
                row[2] = (instrument, period, effect, param // 2)
    for channel in range(3):
        event(score, 1, 32, channel, effect=0xC, param=6)


def packed_pattern(pattern):
    for row in pattern:
        for instrument, period, effect, param in row:
            yield (instrument & 0xF0) | (period >> 8)
            yield period & 255
            yield ((instrument & 15) << 4) | effect
            yield param


def expected_services(score, output):
    itinerary = [(0, row) for row in range(16)]
    itinerary += [(0, row) for row in range(13, 16)] * 2
    itinerary += [(0, row) for row in range(16, 24)]
    itinerary += [(1, row) for row in range(8, 34)]
    speed, bpm, serial = 6, 125, 0
    with output.open('w') as stream:
        print('update\torder\trow\ttick\tpass\tspeed\tbpm', file=stream)
        for order, row in itinerary:
            for _, _, effect, param in score[order][row]:
                if effect == 15 and 0 < param < 32:
                    speed = param
                if effect == 15 and param >= 32:
                    bpm = param
            stop = (order, row) == (1, 33)
            for period in range(2 if (order, row) == (0, 18) else 1):
                for tick in range(1 if stop else speed):
                    serial += 1
                    print(serial, order, row, tick, period, speed, bpm, sep='\t', file=stream)


def write_mod(output, title, score, instruments):
    header = bytearray(title.ljust(20, b'\0'))
    for name, volume, loop_start, loop_length, samples in instruments:
        header += struct.pack('>22sHBBHH', name, len(samples) // 2, 0, volume,
                              loop_start // 2, loop_length // 2)
    header += bytes((31 - len(instruments)) * 30)
    header += bytes((len(score), 0)) + bytes(range(len(score))) + bytes(128 - len(score)) + b'M.K.'
    assert len(header) == 1084
    patterns = b''.join(bytes(packed_pattern(pattern)) for pattern in score)
    samples = bytes(value & 255 for _, _, _, _, data in instruments for value in data)
    output.mkdir(parents=True, exist_ok=True)
    (output / 'score.mod').write_bytes(header + patterns + samples)


def main(output, listening, harbour):
    if harbour:
        write_mod(output, *harbour_lights())
        return

    score = [[[(0, 0, 0, 0) for _ in range(4)] for _ in range(64)] for _ in range(2)]
    opening(score, listening)
    ending(score, listening)
    if listening:
        balance_listening_mix(score)
    title = b'Latch & Lantern Mix' if listening else b'Latch and Lantern'
    write_mod(output, title, score, make_instruments(listening))
    expected_services(score, output / 'expected-services.tsv')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('output', type=Path)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument('--listening', action='store_true', help='produce the softer listening mix')
    mode.add_argument('--harbour-lights', action='store_true', help='produce the Harbour Lights cue')
    args = parser.parse_args()
    main(args.output, args.listening, args.harbour_lights)

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
