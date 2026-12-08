#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# Run from the repository root with both kernel images and system.img built.
set -eu

results=${1:-build/seqwav}
chunk=${2:-32768}
layout=${3:-both}
policy=${4:-both}
mode=${5:-default}
case "$chunk" in 32768|16384|8192) ;; *) exit 2 ;; esac
case "$layout" in aligned|standard|both) ;; *) exit 2 ;; esac
case "$policy" in native|trial|both|prepare) ;; *) exit 2 ;; esac
case "$mode" in default|early|ahead|load) ;; *) exit 2 ;; esac
mkdir -p "$results"

odin build tools/seqbench -collection:cons32=. -o:speed \
    -warnings-as-errors -strict-style -vet-tabs -disallow-do "-out:$results/wavbench"
build/cons32cc --isa=6 -I kernel/include -o "$results/wav.o" tests/benchmarks/sequencer-wav.c
build/cons32cc --isa=6 -I kernel/include -o "$results/wav-load.o" tests/benchmarks/sequencer-wav-load.c
build/cons32-ld --libc build/libc.o -o "$results/SEQWAV" "$results/wav.o" "$results/wav-load.o"
python3 - "$results" <<'PY'
import math
from pathlib import Path
import struct
import sys
import wave

rate = 44100
frames = 12 * rate
notes = (261.626, 329.628, 392.000, 523.251, 440.000, 392.000, 329.628, 293.665)
chords = (130.813, 146.832, 110.000, 98.000)
samples = bytearray(4 * frames)
for frame in range(frames):
    note, local = divmod(frame, rate // 4)
    t = local / rate
    fade = min(1, (local + 2) / 120, (rate // 4 - local) / 400)
    lead = math.sin(math.tau * notes[note % len(notes)] * t + 0.37)
    harmony = math.sin(math.tau * chords[(note // 4) % len(chords)] * t + 0.71)
    overtone = math.sin(2 * math.tau * notes[note % len(notes)] * t + 0.12)
    stereo = (int(fade * (10500 * lead + 1700 * harmony + 1300 * overtone)),
              int(fade * (7600 * harmony + 3800 * lead + 1000 * overtone)))
    struct.pack_into('<hh', samples, 4 * frame, *stereo)
fmt = b'fmt ' + struct.pack('<IHHIIHH', 16, 1, 2, rate, rate * 4, 4, 16)
data = b'data' + struct.pack('<I', len(samples)) + samples
root = Path(sys.argv[1])
for layout in ('aligned', 'standard'):
    pad = b'JUNK' + struct.pack('<I', 460) + bytes(460) if layout == 'aligned' else b''
    body = b'WAVE' + fmt + pad + data
    path = root / f'{layout}.wav'
    path.write_bytes(b'RIFF' + struct.pack('<I', len(body)) + body)
    with wave.open(str(path)) as wav:
        assert (wav.getnchannels(), wav.getsampwidth(), wav.getframerate(), wav.getnframes()) == (2, 2, rate, frames)
        assert wav.readframes(frames) == samples
PY

record() {
    kernel=kernel
    if [ "$1" = trial ]; then
        kernel=kernel-seq-bench
    fi
    prefix="$results/$1-$2-$chunk"
    if [ "$mode" != default ]; then
        prefix="$prefix-$mode"
    fi
    "$results/wavbench" wav "build/$kernel.c32n" "$results/$2.img" "$chunk" "$1" \
        "$results/$2.wav" "$prefix-capture.wav" "$prefix-refills.tsv" "$2" "$mode"
}

printf '%s\n' 'disk_policy	layout	chunk_bytes	ring_bytes	frames	prefill_frames	live_refills	startup_edges	publish_return_edges	guest_elapsed_edges	sample_span_edges	output_fnv	worst_read_edges	worst_service_edges	min_ring_reserve	min_sampled_fifo	min_fifo_before_final_256	disk_done_payload	disk_done_playing	pcm_replies_in_reads	retired_microwords	payload_read_edges	ring_wraps	payload_controller_done	playing_controller_done	mode	staging_bytes	file_reads	work_jobs	work_deadline_misses	work_worst_edges	work_hash'
for file_layout in aligned standard; do
    if [ "$layout" != both ] && [ "$layout" != "$file_layout" ]; then
        continue
    fi
    cp build/system.img "$results/$file_layout.img"
    build/cons32-disk "$results/$file_layout.img" put "$results/SEQWAV" /BIN/SEQWAV
    build/cons32-disk "$results/$file_layout.img" put "$results/$file_layout.wav" /STREAM.WAV
    for disk_policy in native trial; do
        if [ "$policy" = both ] || [ "$policy" = "$disk_policy" ]; then
            record "$disk_policy" "$file_layout"
        fi
    done
done

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
