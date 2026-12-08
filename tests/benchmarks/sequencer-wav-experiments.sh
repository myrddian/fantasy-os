#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

set -eu

results=${1:-build/seqwav-experiments}
mkdir -p "$results"
sh tests/benchmarks/sequencer-wav.sh "$results" 8192 aligned prepare > "$results/summary.tsv"
printf 'disk_policy\tchunk_bytes\tmode\toutcome\n' > "$results/status.tsv"

run_case() {
    kernel=kernel
    if [ "$1" = trial ]; then
        kernel=kernel-seq-bench
    fi
    prefix="$results/$1-aligned-$2-$3"
    if "$results/wavbench" wav "build/$kernel.c32n" "$results/aligned.img" "$2" "$1" \
        "$results/aligned.wav" "$prefix-capture.wav" "$prefix-refills.tsv" aligned "$3" \
        > "$prefix.stdout" 2> "$prefix.stderr"; then
        cat "$prefix.stdout" >> "$results/summary.tsv"
        outcome=completed
    elif awk '/^PCM underruns [1-9][0-9]*, guest phase 2,/ { seen=1 } END { exit !seen }' "$prefix.stderr"; then
        outcome=underrun
    else
        cat "$prefix.stderr" >&2
        return 1
    fi
    printf '%s\t%s\t%s\t%s\n' "$1" "$2" "$3" "$outcome" >> "$results/status.tsv"
}

for policy in native trial; do
    for mode in default early ahead; do
        run_case "$policy" 8192 "$mode"
    done
    for mode in default load; do
        run_case "$policy" 32768 "$mode"
    done
done
cat "$results/status.tsv"
cat "$results/summary.tsv"

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
