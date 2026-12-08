#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# Run from the repository root after building the production and scalar-control libraries.
set -eu

output=${1:-build/tracker-live}
mkdir -p "$output"
for score in latch copper; do
    case "$score" in
        latch) module= ;;
        copper) module=build/test.mod ;;
    esac
    for backend in cpu list; do
        capture="$output/$score-$backend"
        sh tests/benchmarks/tracker-bench.sh "$capture" "$module" "$backend"
        input=${module:-$capture/score.mod}
        if [ "$backend" = list ]; then
            python3 tests/benchmarks/tracker-live-oracle.py "$input" "$capture" --batches
        else
            python3 tests/benchmarks/tracker-live-oracle.py "$input" "$capture"
        fi
    done
    python3 tests/benchmarks/tracker-live-compare.py "$output/$score-cpu" "$output/$score-list"
done

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
