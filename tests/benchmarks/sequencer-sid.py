# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

import argparse
from array import array
from hashlib import sha256
import math
import os
from pathlib import Path
import shutil
import subprocess
import sys
import wave


CASES = ('arp', 'vibrato', 'vibrato-fast', 'vibrato-led', 'glide', 'pwm', 'tremolo', 'tone-noise')
CAPTURE_START = 82_000_000
ORIGIN = 84_000_000
RATE = 44_100
CLOCKS = 16_000_000
BUILD = Path('build')
SUMMARY = ('effect', 'policy', 'events', 'timed_events', 'cpu_events', 'min_late', 'max_late',
           'capture_edges', 'cpu_active_edges', 'retired_microwords', 'catalog_edges', 'schedule_edges',
           'initial_service_edges', 'later_service_edges', 'service_calls', 'list_reads',
           'list_writes', 'frames', 'audible_frames', 'first_gate_ready')
TRANSITION = ('effect', 'policy', 'step', 'address', 'value', 'target', 'ready', 'lateness',
              'source', 'parked_at_target')
AUDIO = ('effect', 'policy', 'first_nonzero_frame', 'last_nonzero_frame', 'peak', 'shape_metric',
         'shape_a', 'shape_b', 'pcm_sha256')


def run(*args, **kwargs):
    return subprocess.run(args, check=True, **kwargs)


def build(output):
    obj = output / 'guest.o'
    program = output / 'SIDBENCH'
    image = output / 'sid.img'
    trace = output / 'trace'
    run(BUILD / 'cons32cc', '--isa=6', '-I', 'kernel/include', '-o', obj,
        'tests/benchmarks/sequencer-sid.c')
    run(BUILD / 'cons32-ld', '--libc', BUILD / 'libc.o', '-o', program, obj, BUILD / 'libsnd.o')
    shutil.copyfile(BUILD / 'system.img', image)
    run(BUILD / 'cons32-disk', image, 'put', program, '/BIN/SIDBENCH')
    run(os.environ.get('ODIN', 'odin'), 'build', 'tools/sidbench', '-collection:cons32=.',
        '-o:speed', '-warnings-as-errors', '-strict-style', '-vet-tabs', '-disallow-do', '-vet',
        f'-out:{trace}')
    return image, trace


def frame(edge):
    return edge * RATE // CLOCKS - CAPTURE_START * RATE // CLOCKS


def frequency(pcm):
    crossings = sum(a < 0 <= b for a, b in zip(pcm, pcm[1:]))
    return round(crossings * RATE / len(pcm))


def rms(pcm):
    return round(math.sqrt(sum(s * s for s in pcm) / len(pcm)))


def audio_shape(effect, left, transitions):
    end = int(transitions[-1][5])
    span = end - ORIGIN
    early = left[frame(ORIGIN + span // 12):frame(ORIGIN + span // 4)]
    late = left[frame(end - span // 4):frame(end - span // 12)]
    if effect == 'arp':
        crossings, samples = [0, 0, 0], [0, 0, 0]
        for i in range(6, len(transitions)):
            start = ORIGIN + 320_000 * i
            part = left[frame(start + 32_000):frame(start + 288_000)]
            crossings[i % 3] += sum(a < 0 <= b for a, b in zip(part, part[1:]))
            samples[i % 3] += len(part)
        tones = [round(c * RATE / n) for c, n in zip(crossings, samples)]
        assert all(abs(actual - pitch) <= 45 for actual, pitch in zip(tones, (262, 330, 392))), tones
        return 'arpeggio_hz_first_last', tones[0], tones[-1]
    if effect == 'glide':
        before, after = frequency(early), frequency(late)
        assert 250 <= before <= 355 and 400 <= after <= 540 and after > before + 100
        return 'glide_hz_early_late', before, after
    if effect == 'pwm':
        before = 1000 * sum(s > 0 for s in early) // len(early)
        after = 1000 * sum(s > 0 for s in late) // len(late)
        assert abs(after - before) >= 400, (before, after)
        return 'pulse_positive_permille_early_late', before, after
    if effect == 'tremolo':
        volumes = {}
        for this, following in zip(transitions, transitions[1:]):
            begin = frame(int(this[6]) + 24_000)
            finish = frame(int(following[5]) - 24_000)
            level = int(this[4], 16)
            volumes.setdefault(level, []).append(rms(left[begin:finish]))
        low, high = min(volumes), max(volumes)
        before, after = min(volumes[low]), max(volumes[high])
        assert before > 0 and after >= 3 * before, volumes
        return 'tremolo_rms_low_high', before, after
    if effect == 'tone-noise':
        before, after = rms(early), rms(late)
        assert before > 100 and after > 100
        return 'tone_noise_rms', before, after
    pitch = frequency(left[frame(ORIGIN + span // 8):frame(end - span // 8)])
    values = {int(row[4], 16) for row in transitions[:-1]}
    assert len(values) == 3 and 225 <= pitch <= 300, (values, pitch)
    return 'vibrato_hz_and_pitch_values', pitch, len(values)


def verify_audio(effect, policy, pcm, events):
    samples = array('h')
    samples.frombytes(pcm)
    if sys.byteorder != 'little':
        samples.byteswap()
    left, right = samples[::2], samples[1::2]
    nonzero = [i for i, sample in enumerate(left) if sample]
    peak = max(abs(sample) for sample in left)
    assert nonzero and not any(right) and 500 <= peak < 32767
    assert nonzero[0] >= frame(ORIGIN) - 1 and nonzero[-1] < len(left) - RATE // 30
    assert len(nonzero) > (frame(int(events[-1][5])) - frame(ORIGIN)) // 2
    shape, before, after = audio_shape(effect, left, events)
    return (effect, policy, nonzero[0], nonzero[-1], peak, shape, before, after,
            sha256(pcm).hexdigest())


def write_wave(path, pcm):
    with wave.open(str(path), 'wb') as output:
        output.setparams((2, 2, RATE, 0, 'NONE', 'not compressed'))
        output.writeframes(pcm)


def print_row(output, row):
    print(*row, sep='\t', file=output)


def measure(trace, image, output, effect, policy):
    pcm_path = output / f'{effect}-{policy}.pcm'
    result = run(trace, BUILD / 'kernel.c32n', image, effect, policy, pcm_path,
                 stdout=subprocess.PIPE, text=True)
    lines = [line.split('\t') for line in result.stdout.splitlines()]
    assert lines and lines[0][0] == 'summary'
    summary = lines[0][1:]
    events = [line[1:] for line in lines[1:]]
    assert len(summary) == len(SUMMARY) and len(events) == int(summary[2])
    assert all(len(event) == len(TRANSITION) for event in events)
    pcm = pcm_path.read_bytes()
    assert len(pcm) == 4 * int(summary[17])
    audio = verify_audio(effect, policy, pcm, events)
    write_wave(output / f'{effect}-{policy}.wav', pcm)
    return summary, events, audio, pcm


def matrix(output, cases):
    image, trace = build(output)
    montage = bytearray()
    with (output / 'summary.tsv').open('w') as summaries, (output / 'events.tsv').open('w') as events, \
         (output / 'audio.tsv').open('w') as audio:
        print_row(summaries, SUMMARY)
        print_row(events, TRANSITION)
        print_row(audio, AUDIO)
        for effect in cases:
            control = measure(trace, image, output, effect, 'cpu')
            active = measure(trace, image, output, effect, 'seq')
            assert [r[2:6] for r in control[1]] == [r[2:6] for r in active[1]]
            assert control[0][7] == active[0][7]
            if effect == 'vibrato-fast':
                assert int(active[0][3]) == 0 and control[3] == active[3]
            else:
                assert active[0][3] == active[0][2]
            for row, transitions, waveform, pcm in (control, active):
                print_row(summaries, row)
                print_row(audio, waveform)
                for transition in transitions:
                    print_row(events, transition)
                summaries.flush()
            montage.extend(active[3])
            montage.extend(bytes(4 * RATE // 20))
    write_wave(output / 'catalog-sequencer.wav', montage)


def main():
    parser = argparse.ArgumentParser(description='Compare SID-style catalog clips on CONS-32')
    parser.add_argument('output', nargs='?', type=Path, default=BUILD / 'sequencer-sid')
    parser.add_argument('cases', nargs='*')
    args = parser.parse_args()
    cases = args.cases or CASES
    if any(case not in CASES for case in cases):
        parser.error(f'expected case names from {CASES}')
    args.output.mkdir(parents=True, exist_ok=True)
    matrix(args.output, cases)


if __name__ == '__main__':
    main()

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
