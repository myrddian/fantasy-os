#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# The two command-line runners sample the same kernel at the same guest edges.
set -eu
build=$1
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
trap 'exit 1' HUP INT TERM

measure() {
    report=$1
    shift
    "$@" --symbols "$build/kernel.o" --hotspots "$report" --disk "$build/system.img" \
        --disk-volatile --vblanks 180 > /dev/null
}
measure "$scratch/monitor.txt" "$build/cons32-monitor" --native "$build/kernel.c32n"
measure "$scratch/desktop.txt" "$build/cons32-desktop" --once "$build/kernel.c32n" 2>"$scratch/host-rate"
grep -Eq '^HOST_MAX_CPU [0-9]+\.[0-9]{2} MHz$' "$scratch/host-rate"
cmp "$scratch/monitor.txt" "$scratch/desktop.txt"
grep -E '^Random samples 3000 +Active [1-9][0-9]+ +WAITIRQ [1-9][0-9]+' "$scratch/desktop.txt" > /dev/null
grep -E '[[:xdigit:]]{8}  [[:alpha:]_]' "$scratch/desktop.txt" > /dev/null
echo "Hotspots: monitor and desktop agree on kernel symbols, sampled execution and parked time"

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
