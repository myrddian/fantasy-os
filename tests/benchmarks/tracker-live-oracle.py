# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

"""Check MOD benchmark PCM with an independent model of the native sample voices."""

import argparse
import csv
from hashlib import sha256
from pathlib import Path
import struct


CLOCK = 16_000_000
RATE = 44_100
SRAM_BYTES = 2 * 1024 * 1024
SAMPLE_BASE = 0xF005B100
CHANNELS = 8
FIELD_MAX = (SRAM_BYTES - 1, SRAM_BYTES, SRAM_BYTES, SRAM_BYTES, 0x80000, 255, 255, 15)


def records(path):
    with path.open(newline='') as stream:
        return list(csv.DictReader(stream, delimiter='\t'))


def load_samples(path):
    module = path.read_bytes()
    channels = {b'M.K.': 4, b'M!K!': 4, b'4CHN': 4, b'8CHN': 8}.get(module[1080:1084])
    if not channels or not 1 <= module[950] <= 128:
        raise ValueError('expected a four- or eight-channel benchmark MOD')
    pattern_count = max(module[952:952 + module[950]]) + 1
    source = 1084 + pattern_count * 64 * channels * 4
    if source > len(module):
        raise ValueError('truncated pattern table')

    # The guest loads instruments in header order into an empty four-byte-aligned arena.
    sram = bytearray(SRAM_BYTES)
    destination = 0
    for instrument in range(31):
        offset = 42 + 30 * instrument
        length = 2 * int.from_bytes(module[offset:offset + 2], 'big')
        if source + length > len(module) or destination + length > SRAM_BYTES:
            raise ValueError(f'instrument {instrument + 1} exceeds the fixture bound')
        sram[destination:destination + length] = module[source:source + length]
        source += length
        destination += (length + 3) & ~3
    return sram


class Channel:
    def __init__(self):
        self.active = [0] * 4
        self.staged = [0] * 4
        self.control = self.rate = self.volume = self.pan = self.position = 0
        self.dirty = False

    def staged_valid(self, control):
        start, length, loop, repeat = self.staged
        width = 2 if control & 2 else 1
        return start % width == 0 and start + width * length <= SRAM_BYTES and (
            repeat == 0 or loop + repeat <= length)

    def write(self, field, value):
        if not 0 <= value <= FIELD_MAX[field] or (field == 3 and 0 < value < 8):
            raise ValueError(f'out-of-range sample field {field}: {value}')
        if field < 4:
            self.staged[field] = value
            if self.control & 1:
                self.dirty = True
            else:
                self.active[field] = value
        elif field == 4:
            self.rate = value
        elif field == 5:
            self.volume = value
        elif field == 6:
            self.pan = value
        else:
            if value & 8:
                raise ValueError('the benchmark oracle expects dry sample voices')
            if value & 1:
                if not self.staged_valid(value):
                    raise ValueError('PLAY with an invalid sample segment')
                self.position = 0
                if self.staged[1] == 0:
                    value &= ~1
            self.active = self.staged.copy()
            self.dirty = False
            self.control = value

    def finish(self, position):
        self.position = position << 16
        self.control &= ~1

    def advance(self, point, fraction):
        _, length, loop, repeat = self.active
        end = loop + repeat if repeat else length
        if point < end:
            self.position = (point << 16) + fraction
            return
        overshoot = point - end
        if self.dirty:
            self.dirty = False
            if self.staged_valid(self.control):
                self.active = self.staged.copy()
                _, length, loop, repeat = self.active
                end = loop + repeat if repeat else length
                if overshoot < end:
                    self.position = (overshoot << 16) + fraction
                else:
                    self.finish(end)
                return
            self.staged = self.active.copy()
        if repeat:
            self.position = ((loop + overshoot % repeat) << 16) + fraction
        else:
            self.finish(length)

    def sample(self, sram):
        point = self.position >> 16
        address = self.active[0] + point * (2 if self.control & 2 else 1)
        if self.control & 2:
            amplitude = struct.unpack_from('<h', sram, address)[0]
        else:
            raw = sram[address]
            amplitude = (raw - 256 if raw >= 128 else raw) * 256
        self.advance(*divmod(self.position + self.rate, 1 << 16))
        scaled = amplitude * self.volume // 256
        return scaled * (255 - self.pan) // 256, scaled * self.pan // 256


def bus_writes(path):
    previous_edge = 0
    for row in records(path):
        edge = int(row['ready_edge'])
        address = int(row['address'], 16)
        lane, offset = divmod(address - SAMPLE_BASE, 64)
        if (not 0 <= lane < CHANNELS or offset % 4 or offset >= 32 or edge <= previous_edge
                or int(row['source']) != 1 or int(row['sample_before']) != (edge - 1) * RATE // CLOCK):
            raise ValueError(f'invalid CPU write at edge {edge}')
        previous_edge = edge
        yield edge, -1, ((lane, offset // 4, int(row['value'], 16)),)


def batch_writes(path):
    previous_edge = 0
    progress_at = {}
    batches = records(path)
    if not batches:
        raise ValueError('no sample batches in live playback')
    for row in batches:
        edge, channel, generation, count, step, pc = (int(row[key]) for key in (
            'edge', 'channel', 'generation', 'count', 'progress', 'pc'))
        key = channel, generation
        prior_step, next_pc, last_edge = progress_at.get(key, (0, 0, 0))
        raw = [int(word, 16) for word in row['stores'].split(',')] if row['stores'] else []
        if (not 0 <= channel < 4 or generation == 0 or edge < previous_edge or
                count != len(raw) or count > 128 or step != prior_step + 1 or
                pc != next_pc or edge <= last_edge):
            raise ValueError(f'invalid batch at edge {edge}')
        previous_edge = edge
        progress_at[key] = step, pc + 2 + (count + 1) // 2, edge
        writes = []
        for packed in raw:
            tag = packed >> 28
            if tag == 10:
                writes.append(((packed >> 25) & 7, (packed >> 22) & 7, packed & 0x3fffff))
            elif tag != 11 or packed & 0x1ffffff:
                raise ValueError(f'invalid batch word {packed:08x}')
        # Lane W1C changes sticky IRQ status. It has no effect on the dry mix.
        yield edge, channel, tuple(writes)


def render(sram, events, start, frames, master):
    voices = [Channel() for _ in range(CHANNELS)]
    pcm = bytearray(4 * frames)
    first = start * RATE // CLOCK + 1
    event = next(events, None)
    for frame in range(frames):
        edge = ((first + frame) * CLOCK + RATE - 1) // RATE
        while event is not None and event[0] <= edge:
            for lane, field, value in event[2]:
                voices[lane].write(field, value)
            event = next(events, None)
        left = right = 0
        for voice in voices:
            if voice.control & 1:
                l_value, r_value = voice.sample(sram)
                left += l_value
                right += r_value
        left = max(-32768, min(32767, left * master // 256))
        right = max(-32768, min(32767, right * master // 256))
        struct.pack_into('<hh', pcm, 4 * frame, left, right)
    return pcm


def check(module, capture, master, batches):
    summary, = records(capture / 'cpu-tracker.tsv')
    start, window, frames = (int(summary[key]) for key in ('capture_start', 'window_edges', 'frames'))
    if frames != (start + window) * RATE // CLOCK - start * RATE // CLOCK:
        raise ValueError('incorrect snapshot-to-audio interval')
    observed_events = list(bus_writes(capture / 'cpu-tracker-writes.tsv'))
    if batches:
        observed_events.extend(batch_writes(capture / 'tracker-list-batches.tsv'))
    if any(not start < item[0] <= start + window for item in observed_events):
        raise ValueError('sample write outside capture interval')
    # CPU bus writes commit before local list publication on a shared edge.
    events = iter(sorted(observed_events))
    expected = render(load_samples(module), events, start, frames, master)
    actual = (capture / 'cpu-tracker.pcm').read_bytes()
    if len(actual) != len(expected):
        raise ValueError(f'PCM length mismatch: found {len(actual)}, expected {len(expected)}')
    if actual != expected:
        mismatch = next(i for i, (a, b) in enumerate(zip(actual, expected)) if a != b) // 4
        pair = struct.Struct('<hh')
        raise ValueError(f'PCM mismatch at frame {mismatch}: found {pair.unpack_from(actual, 4 * mismatch)}, '
                         f'expected {pair.unpack_from(expected, 4 * mismatch)}')
    print(f'{frames} stereo frames agree with independent mixer, PCM SHA-256 {sha256(expected).hexdigest()}')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('module', type=Path)
    parser.add_argument('capture', type=Path)
    parser.add_argument('--batches', action='store_true', help='also replay the exact-edge list batch ledger')
    parser.add_argument('--master', type=int, choices=range(256), default=160)
    args = parser.parse_args()
    check(args.module, args.capture, args.master, args.batches)


if __name__ == '__main__':
    main()

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
