#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

set -eu

monitor=$1
sample_program=$2
display_program=$3
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
trap 'exit 1' HUP INT TERM

# Include the runtime's text console initialization in the boot-to-halt budget.
"$monitor" --native "$sample_program" --max-clocks 1000000 --wav "$scratch/sample.wav" > "$scratch/run"
grep -q ' TOS=00002001$' "$scratch/run"

hex_bytes() {
    od -An -tx1 -j "$2" -N "$3" "$1" | tr -d '[:space:]'
}

test "$(hex_bytes "$scratch/sample.wav" 22 14)" = 020044ac000010b1020004001000

# The first four ramp points are 1, 2, 3 and 4. Multiplying each by 256 then applying
# volume, left pan and master (each 255/256, rounded down at each step) gives
# 253, 506, 759 and 1012. The right samples are zero. Skip the silence from startup.
first_frames=$(od -An -v -tx1 -j 44 "$scratch/sample.wav" | awk '
    { for (i = 1; i <= NF; i++) {
        frame = frame $i
        if (length(frame) == 8) {
            if (frame != "00000000" || frames > 0) {
                printf "%s", frame
                if (++frames == 4) exit
            }
            frame = ""
        }
    } }')
test "$first_frames" = fd000000fa010000f7020000f4030000

# This 2,000,000-edge run makes 5,512 frames, more than the ring can hold at once.
if "$monitor" --native "$display_program" --max-clocks 2000000 --wav "$scratch/long.wav" \
    > "$scratch/long.log" 2>&1; then
    echo "The display program halted before its audio recording reached the clock budget" >&2
    exit 1
fi
grep -Fxq 'Clock budget exhausted after 2000000 clocks' "$scratch/long.log"
test "$(wc -c < "$scratch/long.wav" | tr -d '[:space:]')" = 22092
test "$(hex_bytes "$scratch/long.wav" 40 4)" = 20560000

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
