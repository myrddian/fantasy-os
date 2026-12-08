#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# Run from the repository root. Pass an empty MOD path to generate the original score.
set -eu

output=${1:-build/tracker-bench}
module=${2:-}
backend=${3:-cpu}
case "$backend" in
    cpu) library=build/libsnd-mod-cpu.o ;;
    list) library=build/libsnd.o ;;
    *) exit 2 ;;
esac
mkdir -p "$output"
output=$(cd "$output" && pwd)
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
trap 'exit 1' HUP INT TERM

if [ -z "$module" ]; then
    python3 tests/benchmarks/tracker-bench-score.py "$output"
    module="$output/score.mod"
    validate_score=yes
else
    validate_score=no
fi

build/cons32cc --isa=6 -I kernel/include -o "$scratch/guest.o" tests/benchmarks/tracker-bench-guest.c
build/cons32-ld --libc build/libc.o -o "$scratch/MODBENCH" "$scratch/guest.o" "$library"
cp build/system.img "$scratch/tracker.img"
build/cons32-disk "$scratch/tracker.img" put "$scratch/MODBENCH" /BIN/MODBENCH
build/cons32-disk "$scratch/tracker.img" put "$module" /MUSIC/TRACKER.MOD
"${ODIN:-odin}" build tools/trackerbench -collection:cons32=. -o:speed \
    -warnings-as-errors -strict-style -vet-tabs -disallow-do -vet -out:"$scratch/tracker"
"$scratch/tracker" build/kernel.c32n "$scratch/tracker.img" "$output" "$backend" > "$output/cpu-tracker.tsv"

python3 - "$output" "$validate_score" "$backend" <<'PY'
import csv
import sys
import wave
from fractions import Fraction
from pathlib import Path

output = Path(sys.argv[1])
pcm = (output / 'cpu-tracker.pcm').read_bytes()
with (output / 'cpu-tracker.tsv').open() as data:
    summary = next(csv.DictReader(data, delimiter='\t'))
assert len(pcm) == 264600 * 4 and int(summary['frames']) == 264600

if sys.argv[2] == 'yes':
    assert summary['end_phase'] == '3' and int(summary['song_end_edge']) > 96000000
    assert summary['voice_mask'] == '0f'
    assert int(summary['nonzero_frames']) > 200000 and int(summary['peak']) < 24000

if sys.argv[2:] == ['yes', 'cpu']:
    with (output / 'expected-services.tsv').open() as data:
        expected = list(csv.DictReader(data, delimiter='\t'))
    with (output / 'cpu-tracker-updates.tsv').open() as data:
        observed = list(csv.DictReader(data, delimiter='\t'))
    assert len(expected) == len(observed) == int(summary['updates']), (len(expected), len(observed))
    first = int(observed[0]['intended_edge'])
    elapsed = Fraction()
    for wanted, actual in zip(expected, observed):
        assert wanted['update'] == actual['update']
        ideal = -(-elapsed.numerator // elapsed.denominator)
        deadline = int(actual['intended_edge'])
        assert abs(deadline - first - ideal) <= 1, (wanted, actual, ideal)
        delay = int(actual['first_observed_edge']) - deadline
        assert 0 <= delay < 100000, (wanted, actual)
        elapsed += Fraction(40000000, int(wanted['bpm']))

if sys.argv[3] == 'list':
    assert int(summary['committed_batches']) > 0, summary

with wave.open(str(output / 'cpu-tracker.wav'), 'wb') as capture:
    capture.setparams((2, 2, 44100, 0, 'NONE', 'not compressed'))
    capture.writeframes(pcm)
PY
cat "$output/cpu-tracker.tsv"

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
