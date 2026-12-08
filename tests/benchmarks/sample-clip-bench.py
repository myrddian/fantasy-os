# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

"""Compare the same LIBSND sample voice clips on the CPU and sequencer."""

import argparse
import csv
from hashlib import sha256
import os
from pathlib import Path
import runpy
import shutil
import subprocess
import tempfile
import wave


BUILD = Path('build')
HERE = Path(__file__).resolve().parent
ORACLE = runpy.run_path(str(HERE / 'tracker-live-oracle.py'))
CLOCK = ORACLE['CLOCK']
SAMPLE_RATE = ORACLE['RATE']
START_DELAY = 1_600_000
FIRST_EVENT = 1_280_000
STEP_EDGES = 320_000
SAMPLE_POINTS = 2048
PITCH = (0x10000, 0x12000, 0x14000, 0x18000, 0x14000, 0x12000, 0xc000, 0x10000)
VOLUME = (224, 208, 188, 164, 144, 128, 104, 80)
PAN = (24, 56, 100, 170, 230, 190, 110, 48)


def run(*command, stdout=None):
    subprocess.run(command, check=True, stdout=stdout)


def build_fixtures(scratch):
    runner = scratch / 'trace'
    obj = scratch / 'guest.o'
    run(BUILD / 'cons32cc', '--isa=6', '-I', 'kernel/include', '-o', obj, HERE / 'sample-clip-guest.c')
    run(os.environ.get('ODIN', 'odin'), 'build', 'tools/trackerbench', '-collection:cons32=.',
        '-o:speed', '-warnings-as-errors', '-strict-style', '-vet-tabs', '-disallow-do', '-vet',
        f'-out:{runner}')
    images = {}
    for policy, library in (('cpu', 'libsnd-sample-cpu.o'), ('list', 'libsnd.o')):
        program = scratch / 'SAMPLECL'
        run(BUILD / 'cons32-ld', '--libc', BUILD / 'libc.o', '-o', program, obj, BUILD / library)
        disk = scratch / f'{policy}.img'
        shutil.copyfile(BUILD / 'system.img', disk)
        run(BUILD / 'cons32-disk', disk, 'put', program, '/BIN/SAMPLECL')
        images[policy] = disk
    return runner, images


def score(origin, steps):
    for step in range(steps):
        i = step % len(PITCH)
        stores = ((0, 4, PITCH[i]), (0, 5, VOLUME[i]), (0, 6, PAN[i]))
        if step % 4 == 0:
            stores += ((0, 7, 1),)
        yield origin + FIRST_EVENT + step * STEP_EDGES, stores
    yield origin + FIRST_EVENT + steps * STEP_EDGES, ((0, 7, 0),)


def waveform():
    sram = bytearray(ORACLE['SRAM_BYTES'])
    for i in range(SAMPLE_POINTS):
        phase = i % 128
        level = 4 - i // 512
        height = min(phase, 128 - phase)
        sram[i] = (height * level // 2 - level * 16) % 256
    return sram


def verify_automation(stores, batches, expected, origin, selected):
    first_deadline = expected[0][0]
    initial = [event for event in stores if event[0] < first_deadline]
    later = [event for event in stores if event[0] >= first_deadline]
    assert all(event[0] >= origin for event in initial), initial
    assert tuple(write for _, _, writes in initial for write in writes) == (
        (0, 7, 0), (0, 0, 0), (0, 1, 2048), (0, 2, 256), (0, 3, 1792),
        (0, 4, 0x0e000), (0, 5, 180), (0, 6, 128), (0, 7, 1)), initial
    if selected:
        assert not later, later
        assert [(edge, writes) for edge, _, writes in batches] == expected, batches
        return 0, 0
    assert not batches, batches
    targets = [(edge, write) for edge, writes in expected for write in writes]
    assert len(later) == len(targets), (len(later), len(targets))
    delays = []
    for (observed, _, writes), (due, write) in zip(later, targets):
        delay = observed - due
        assert 0 <= delay < STEP_EDGES and writes == (write,), (due, write, observed, writes)
        delays.append(delay)
    return min(delays), max(delays)


def capture(runner, disk, output, name, policy, steps):
    output.mkdir(parents=True, exist_ok=True)
    with (output / 'cpu-tracker.tsv').open('w') as summary:
        run(runner, BUILD / 'kernel.c32n', disk, output, policy, f'run samplecl {name}', stdout=summary)
    records = ORACLE['records']
    summary, = records(output / 'cpu-tracker.tsv')
    result = {field: int(value, 16 if field == 'voice_mask' else 10) for field, value in summary.items()}
    origin = result['capture_start'] + START_DELAY
    expected = list(score(origin, steps))
    stores = list(ORACLE['bus_writes'](output / 'cpu-tracker-writes.tsv'))
    batch_path = output / 'tracker-list-batches.tsv'
    selected = policy == 'list'
    batches = list(ORACLE['batch_writes'](batch_path)) if selected else records(batch_path)
    low, high = verify_automation(stores, batches, expected, origin, selected)
    assert result['end_phase'] == 3 and result['voice_mask'] == 1 and result['list_faults'] == 0, result
    assert result['list_jobs'] == int(selected), result
    assert result['committed_batches'] == (len(expected) if selected else 0), result
    assert result['batch_writes'] == (sum(len(writes) for _, writes in expected) if selected else 0), result
    assert result['song_end_edge'] >= expected[-1][0], result

    pcm = (output / 'cpu-tracker.pcm').read_bytes()
    frames = (result['capture_start'] + result['window_edges']) * SAMPLE_RATE // CLOCK
    frames -= result['capture_start'] * SAMPLE_RATE // CLOCK
    assert result['frames'] == frames and len(pcm) == frames * 4 and result['nonzero_frames'] > 0, result
    modeled = ORACLE['render'](waveform(), iter(sorted(stores + batches)), result['capture_start'], frames, 160)
    assert pcm == modeled, f'{name}/{policy} PCM differs from independent mixer'
    start_frame = (origin - STEP_EDGES) * SAMPLE_RATE // CLOCK - result['capture_start'] * SAMPLE_RATE // CLOCK
    end_frame = (expected[-1][0] + 3 * STEP_EDGES) * SAMPLE_RATE // CLOCK
    end_frame -= result['capture_start'] * SAMPLE_RATE // CLOCK
    with wave.open(str(output / 'sample-clip.wav'), 'wb') as recording:
        recording.setparams((2, 2, SAMPLE_RATE, 0, 'NONE', 'not compressed'))
        recording.writeframes(pcm[4 * start_frame:4 * end_frame])

    return {
        'clip': name, 'backend': policy, 'automation_writes': sum(len(writes) for _, writes in expected),
        'retired_microwords': result['retired_microwords'], 'active_edges': result['active_edges'],
        'service_calls': result['updates'], 'committed_batches': result['committed_batches'],
        'min_late_edges': low, 'max_late_edges': high,
        'list_start_after_origin': result['first_list_start_edge'] - origin if selected else 0,
        'frames': frames, 'pcm_sha256': sha256(pcm).hexdigest(),
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('output', type=Path, nargs='?', default=BUILD / 'sample-clip-bench')
    args = parser.parse_args()
    results = []
    with tempfile.TemporaryDirectory() as temporary:
        runner, images = build_fixtures(Path(temporary))
        for name, steps in (('short', 1), ('sustained', 64)):
            cpu, selected = (capture(runner, disk, args.output / f'{name}-{policy}', name, policy, steps)
                             for policy, disk in images.items())
            results.extend((cpu, selected))
            delta = 100 * (selected['retired_microwords'] / cpu['retired_microwords'] - 1)
            print(f"{name}: {cpu['retired_microwords']:,} -> {selected['retired_microwords']:,} "
                  f"retired microwords ({delta:+.1f}%), {selected['committed_batches']} exact batches. "
                  f"Both PCM captures match the independent mixer.")
    with (args.output / 'summary.tsv').open('w', newline='') as report:
        writer = csv.DictWriter(report, fieldnames=results[0].keys(), delimiter='\t', lineterminator='\n')
        writer.writeheader()
        writer.writerows(results)


if __name__ == '__main__':
    main()

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
