#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# Run from the repository root after building build/libcons32.a.
set -eu

output=${1:-build/sequencer-sample}
mkdir -p "$output"
output=$(cd "$output" && pwd)
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
trap 'exit 1' HUP INT TERM

"${CC:-cc}" -std=c17 -O2 -Wall -Wextra -Werror -pedantic \
    -Ihardware/include -Ihardware/cpu -Ihardware/devices -Itests/components \
    tests/benchmarks/sequencer-sample.c tests/components/cpu_harness.c \
    build/libcons32.a -o "$scratch/trace"
"$scratch/trace" "$scratch" > "$scratch/trace.tsv"

python3 - "$scratch" "$output" <<'PY'
import sys
import wave
from collections import defaultdict
from pathlib import Path

scratch, output = (Path(name) for name in sys.argv[1:])
captures = {file.stem: file.read_bytes() for file in scratch.glob('*.pcm')}
reference = captures['sample-6-alu-cold']
expected_frames = 39699
assert len(captures) == 17 and len(reference) == 4 * expected_frames

def fnv(audio, offset):
    hash_word = 2166136261
    for pair in zip(audio[offset::4], audio[offset + 1::4]):
        for byte in pair:
            hash_word = ((hash_word ^ byte) * 16777619) & 0xffffffff
    return f'{hash_word:08x}'


def check_capture(name, missed, expected_changes):
    audio = captures[name]
    assert len(audio) == len(reference)
    assert audio[2::4] == reference[2::4] and audio[3::4] == reference[3::4], name
    samples = zip(audio[::4], reference[::4], audio[1::4], reference[1::4])
    changed = {index for index, (a, b, c, d) in enumerate(samples) if a != b or c != d}
    assert changed == expected_changes and len(changed) == missed, (name, changed, expected_changes)
    if name.startswith(('sample-6', 'edge-5-calibrated')):
        assert audio == reference, name
    if name.startswith('edge-5-tight-rom'):
        assert changed, name


late = defaultdict(set)
for row in (scratch / 'trace.tsv').read_text().splitlines():
    fields = row.split('\t')
    if fields[0] == 'transition':
        name, step, target, actual = fields[1], int(fields[2]), int(fields[3]), int(fields[7])
        if actual != target:
            late[name].add(step * 4411 - 1)
    if fields[0] == 'summary':
        name, missed = fields[1], int(fields[4])
        check_capture(name, missed, late[name])
        row += f'\t{fnv(captures[name], 0)}\t{fnv(captures[name], 2)}'
    if fields[0] == 'overlap':
        row += f'\t{fnv(captures["overlap-rom-warm"], 0)}\t{fnv(captures["overlap-rom-warm"], 2)}'
    print(row)

assert captures['overlap-rom-warm'] == reference
for name, pcm in captures.items():
    with wave.open(str(output / f'{name}.wav'), 'wb') as out:
        out.setparams((2, 2, 44100, 0, 'NONE', 'not compressed'))
        out.writeframes(pcm)
PY

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
