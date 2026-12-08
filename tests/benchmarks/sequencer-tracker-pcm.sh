#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# Run from the repository root with the packaged native kernel and system image built.
set -eu

reference=${1:?Usage: sequencer-tracker-pcm.sh CPU-REFERENCE.wav [OUTPUT-DIR]}
results=${2:-build/tracker-pcm}
mkdir -p "$results"

python3 - "$reference" "$results" <<'PY'
from pathlib import Path
import struct
import sys
import wave

root = Path(sys.argv[2])
with wave.open(sys.argv[1], 'rb') as source:
    params = source.getparams()
    if (params.nchannels, params.sampwidth, params.framerate) != (2, 2, 44100):
        raise SystemExit('Reference must be an uncompressed S16 stereo 44.1 kHz WAV')
    frames = source.readframes(params.nframes)
    if not frames or len(frames) != params.nframes * 4:
        raise SystemExit('Reference has an empty or incomplete WAV payload')

pcm = bytearray(len(frames))
for index, (expected,) in enumerate(struct.iter_unpack('<h', frames)):
    # Mixer uses arithmetic floor after applying 255/256. Inverting its lower bound is exact.
    incoming = (expected * 256 + 254) // 255
    if not -32768 <= incoming <= 32767 or incoming * 255 // 256 != expected:
        raise SystemExit(f'Mixer gain cannot represent reference sample {index}: {expected}')
    struct.pack_into('<h', pcm, 2 * index, incoming)
(root / 'tracker.pcm').write_bytes(pcm)
with wave.open(str(root / 'reference.wav'), 'wb') as normalized:
    normalized.setparams(params)
    normalized.writeframes(frames)
PY

odin build tools/seqbench -collection:cons32=. -o:speed \
    -warnings-as-errors -strict-style -vet-tabs -disallow-do "-out:$results/seqbench"
build/cons32cc --isa=6 -I kernel/include -o "$results/tracker-pcm.o" tests/benchmarks/sequencer-tracker-pcm.c
build/cons32-ld --libc build/libc.o -o "$results/TRKPCM" "$results/tracker-pcm.o"
cp build/system.img "$results/tracker-pcm.img"
build/cons32-disk "$results/tracker-pcm.img" put "$results/TRKPCM" /BIN/TRKPCM
build/cons32-disk "$results/tracker-pcm.img" put "$results/tracker.pcm" /TRACKER.PCM

header='mode\tframes\tpayload_bytes\tring_bytes\tstaging_bytes\tlive_refills\tprep_edges\tprep_retired_microwords\tprep_dispatches\tprep_read_edges\tprep_copy_edges\tplay_edges\tplay_retired_microwords\tplay_dispatches\tplay_read_edges\tplay_copy_edges\tmin_fifo_before_final_256\taccepted_frames'
printf '%b\n' "$header" > "$results/replay.tsv"
for backend in ram disk direct; do
    row=$("$results/seqbench" tracker-pcm build/kernel.c32n "$results/tracker-pcm.img" "$backend" \
        "$results/reference.wav" "$results/$backend.wav")
    cmp "$results/reference.wav" "$results/$backend.wav"
    printf '%s\n' "$row" >> "$results/replay.tsv"
done
cat "$results/replay.tsv"

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
