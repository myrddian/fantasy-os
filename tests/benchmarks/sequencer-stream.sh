#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# Run from the repository root with kernel.c32n, kernel-seq-bench.c32n and system.img built.
set -eu

results=${1:-build/seqstreambench}
mkdir -p "$results"
odin build tools/seqbench -collection:cons32=. -o:speed \
    -warnings-as-errors -strict-style -vet-tabs -disallow-do "-out:$results/streambench"
build/cons32cc --isa=6 -I kernel/include -o "$results/stream.o" tests/benchmarks/sequencer-stream.c
build/cons32-ld --libc build/libc.o -o "$results/SEQSTRM" "$results/stream.o"
python3 - "$results/STREAM.BIN" <<'PY'
import struct
import sys

with open(sys.argv[1], 'wb') as data:
    for i in range(8192):
        value = i * 0x49cf13 ^ (i >> 4) * 0x85e99b ^ 0x32664a32
        data.write(struct.pack('<I', value & 0xffffffff))
PY
cp build/system.img "$results/stream.img"
build/cons32-disk "$results/stream.img" put "$results/SEQSTRM" /BIN/SEQSTRM
build/cons32-disk "$results/stream.img" put "$results/STREAM.BIN" /STREAM.BIN

record() {
    kernel=kernel
    if [ "$1" = trial ]; then
        kernel=kernel-seq-bench
    fi
    "$results/streambench" stream "build/$kernel.c32n" "$results/stream.img" "$2" "$3" "$1" "$4"
}

matrix() {
    printf '%s\n' 'policy	topology	chunk_bytes	target_timer_phase	actual_timer_phase	buffer_bytes	read_calls	elapsed_edges	first_read_return_edges	max_read_edges	wait_probe_edges	empty_yields	fnv32	retired_microwords	consumer_window_retired	controller_completes	controller_lba_fnv	seq_done	seq_words_each_way	seq_lba_fnv	words_during_pending_read	words_during_admitted_disk_job	seq_replies_during_consumer	seq_replies_with_consumer_retire'
    for policy in native trial; do
        record "$policy" full 4096 16000
        for chunk in 4096 1024 8192; do
            record "$policy" serial "$chunk" 16000
            record "$policy" pipeline "$chunk" 16000
        done
        for phase in 80000 144000; do
            record "$policy" serial 4096 "$phase"
            record "$policy" pipeline 4096 "$phase"
        done
    done
}
matrix > "$results/results.tsv"

# Policy pairs must traverse the same physical sectors in the same order.
awk -F '\t' '
    NR == 1 { next }
    {
        key = $2 SUBSEP $3 SUBSEP $4
        controller = $7 SUBSEP $13 SUBSEP $16 SUBSEP $17
        if ($1 == "native") {
            expected[key] = controller
        } else if (expected[key] != controller) {
            print "Mismatched native/trial reads for " $2 ", chunk " $3 ", timer phase " $4
            error = 1
        }
    }
    END { exit error }
' "$results/results.tsv" >&2
cat "$results/results.tsv"

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
