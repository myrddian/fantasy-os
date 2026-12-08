#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# Run from the repository root with the packaged kernel and LIBSND built.
set -eu

profile=${2:-short}
case "$profile" in
    short) fixture=tests/benchmarks/sequencer-synth.c; default_output=build/sequencer-synth ;;
    long) fixture=tests/benchmarks/sequencer-synth-long.c; default_output=build/sequencer-synth-long ;;
    *) exit 2 ;;
esac
output=${1:-$default_output}
mkdir -p "$output"
output=$(cd "$output" && pwd)
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
trap 'exit 1' HUP INT TERM

build/cons32cc --isa=6 -I kernel/include -o "$scratch/guest.o" "$fixture"
build/cons32-ld --libc build/libc.o -o "$scratch/QSYNTH" "$scratch/guest.o" build/libsnd.o
cp build/system.img "$scratch/synth.img"
build/cons32-disk "$scratch/synth.img" put "$scratch/QSYNTH" /BIN/QSYNTH
"${ODIN:-odin}" build tools/synthbench -collection:cons32=. -o:speed \
    -warnings-as-errors -strict-style -vet-tabs -disallow-do -vet -out:"$scratch/trace"

printf '%s\n' '# summary backend load total_edges active_edges retired setup_edges service_edges work_iterations sequence_reads sequence_writes frames nonzero_frames'
printf '%s\n' '# transition backend load step address value target_edge ready_edge lateness_edges source arm_lead_lower_bound park_at_target'
case "$profile" in
    short) printf '%s\n' '# audio backend load eight consecutive pitch_hz:rms bands' ;;
    long) printf '%s\n' '# audio backend load 128 consecutive pitch_hz:rms bands' ;;
esac
for backend in cpu library list; do
    for load in sleep busy; do
        pcm="$scratch/$backend-$load.pcm"
        set -- build/kernel.c32n "$scratch/synth.img" "$backend" "$load" "$pcm"
        if [ "$profile" = long ]; then
            set -- "$@" long
        fi
        "$scratch/trace" "$@"
        python3 - "$pcm" "$output/$backend-$load.wav" "$backend" "$load" "$profile" <<'PY'
import math
import struct
import sys
import wave
from pathlib import Path

pcm = Path(sys.argv[1]).read_bytes()
samples = struct.unpack(f'<{len(pcm) // 2}h', pcm)
motif = (262, 330, 392, 392, 0, 0, 523, 0)
if sys.argv[5] == 'long':
    motif = (motif + (0, 440, 350, 0, 0, 0, 262, 0)) * 8
frames = round(44100 * (0.125 + len(motif) / 10))
if abs(len(samples) // 2 - frames) > 1:
    raise SystemExit(f'Unexpected capture length for {sys.argv[2]}')

bands = []
for index, pitch in enumerate(motif):
    start = round(44100 * (0.165 + index / 10))
    stop = round(44100 * (0.215 + index / 10))
    left = samples[2 * start:2 * stop:2]
    crossings = sum(first < 0 <= second for first, second in zip(left, left[1:]))
    frequency = round(44100 * crossings / len(left))
    rms = round(math.sqrt(sum(sample * sample for sample in left) / len(left)))
    if abs(frequency - pitch) > 20 or (pitch == 0 and rms != 0) or (pitch != 0 and rms < 1000):
        raise SystemExit(f'Unexpected audio in band {index} of {sys.argv[2]}: {frequency} Hz, {rms} RMS')
    bands.append((frequency, rms))

for index in range(0, len(motif), 16):
    if not 0.45 <= bands[index + 3][1] / bands[index + 2][1] <= 0.65:
        raise SystemExit(f'Volume transition out of tolerance in {sys.argv[2]}')
print('audio', sys.argv[3], sys.argv[4], *(f'{hz}:{rms}' for hz, rms in bands), sep='\t')

with wave.open(sys.argv[2], 'wb') as out:
    out.setparams((2, 2, 44100, 0, 'NONE', 'not compressed'))
    out.writeframes(pcm)
PY
    done
done

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
