#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# Run from the repository root. The archived baseline and the current build need libcons32.a,
# cons32cc, cons32-ld, cons32-disk, libc.o, kernel.c32n and system.img. The current
# worktree also needs kernel-seq-bench.c32n for the private active disk policy trial.
set -eu

if [ "$#" -lt 1 ] || [ "$#" -gt 3 ]; then
    printf 'Usage: %s BASELINE_ROOT [OUTPUT_DIR] [trace|batch|av|snd]\n' "$0" >&2
    exit 2
fi
baseline=$(cd "$1" && pwd)
repo=$(pwd)
results=${2:-build/seqbench}
measure=${3:-trace}
case "$measure" in trace|batch|av|snd) ;; *) exit 2 ;; esac
mkdir -p "$results"
results=$(cd "$results" && pwd)

compile() {
    odin build "$repo/tools/seqbench" "-collection:cons32=$1" -o:speed \
        -warnings-as-errors -strict-style -vet-tabs -disallow-do "-out:$2"
}

compile_av() {
    "${CC:-cc}" -std=c17 -O2 -Wall -Wextra -Werror \
        -I"$1/hardware/include" -I"$1/hardware/cpu" -I"$1/hardware/devices" \
        -I"$1/tests/components" tests/benchmarks/sequencer-av.c \
        tests/benchmarks/sequencer-av-data.c tests/benchmarks/sequencer-av-trace.c \
        "$1/tests/components/cpu_harness.c" \
        "$1/build/libcons32.a" -o "$2"
}

if [ "$measure" = av ]; then
    compile_av "$baseline" "$results/av-pre"
    compile_av "$repo" "$results/av-post"
    printf 'workload\tABI\tcase\tframes\tedges\tuseful\taudio_cpu_slice\tvideo_cpu_slice\tvideo_misses\tfnv32\tguest_MHz\tp99_ms\n'
    for trial in 1 2 3 4 5; do
        "$results/av-pre" cpu
        "$results/av-post" cpu
        "$results/av-post" pcm
        "$results/av-post" active
        "$results/av-post" resident
    done
    printf 'workload\tnormal\turgent\tcritical\ttimed\tpcm_words\tstage_words\tfifo_min\tparked\textra_bus_edges\n'
    "$results/av-post" active trace
    exit
fi

if [ "$measure" = trace ] || [ "$measure" = snd ]; then
    compile "$baseline" "$results/pre"
    compile "$repo" "$results/post"
    "$baseline/build/cons32cc" --isa=6 -I "$baseline/kernel/include" \
        -o "$results/file.o" "$repo/tests/benchmarks/sequencer-file.c"
    "$baseline/build/cons32-ld" --libc "$baseline/build/libc.o" \
        -o "$results/SEQFILE" "$results/file.o"
    python3 -c 'import sys; sys.stdout.buffer.write(bytes((i*73+(i>>5)*17+9)&255 for i in range(32768)))' \
        > "$results/SEQDATA.BIN"
    cp "$baseline/build/system.img" "$results/file.img"
    "$baseline/build/cons32-disk" "$results/file.img" put "$results/SEQFILE" /BIN/SEQFILE
    "$baseline/build/cons32-disk" "$results/file.img" put "$results/SEQDATA.BIN" /SEQDATA.BIN
fi

record_sound() {
    "$2/build/cons32-ld" --libc "$2/build/libc.o" -o "$results/SEQSND" \
        "$results/snd.o" "$2/build/$4.o"
    cp "$results/file.img" "$results/snd.img"
    "$baseline/build/cons32-disk" "$results/snd.img" put "$results/SEQSND" /BIN/SEQSND
    "$results/$1" snd "$2/build/$3.c32n" "$results/snd.img" "$5"
}

if [ "$measure" = snd ]; then
    "$baseline/build/cons32cc" --isa=6 -I "$baseline/kernel/include" \
        -o "$results/snd.o" "$repo/tests/benchmarks/sequencer-snd.c"
    printf 'workload\tABI\tpolicy\tprep_edges\tupdate_edges\tprint_edges\tread_edges\tpcm_frames\tpcm_fnv\tpcm_bus_words\tretired\tactive_edges\tdisk_fnv\tonset_samples_from_schedule\tpcm_words_during_print\tpcm_words_during_read\tdisk_done\n'
    record_sound pre "$baseline" kernel libsnd baseline
    record_sound post "$repo" kernel libsnd native
    record_sound post "$repo" kernel-seq-bench libsnd-seq-bench trial
    exit
fi

record_file() {
    "$results/$1" file "$2/build/$3.c32n" "$results/file.img" "$4" "$measure" "$5"
}

printf 'workload\tABI\tcase\tmode\tbytes\telapsed_edges\tworker_count\tfnv32\tactive_edges\tretired\tdisk_words\tram_words\tdone\thost_ms\tpolicy\n'
for mode in file 'file busy' unaligned small row sector page; do
    record_file pre "$baseline" kernel "$mode" baseline
    record_file post "$repo" kernel "$mode" native
    record_file post "$repo" kernel-seq-bench "$mode" trial
done
record_file post "$repo" kernel-seq-bench native unavailable

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
