#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

set -eu

monitor=$1
desktop=$2
kernel=$3
disk=$4
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
trap 'exit 1' HUP INT TERM

# Boot identical media and capture the warm entry at the same machine edge.
blank=800
"$monitor" --native "$kernel" --disk "$disk" --vblanks "$blank" --frame "$scratch/monitor.ppm" \
    --wav "$scratch/monitor.wav" >"$scratch/monitor.log"
SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy "$desktop" --once --vblanks "$blank" \
    --disk "$disk" --frame "$scratch/desktop.ppm" "$kernel" >"$scratch/desktop.log"
cmp "$scratch/monitor.ppm" "$scratch/desktop.ppm"
test "$(wc -c <"$scratch/monitor.ppm" | tr -d '[:space:]')" = 921615
test "$(od -An -j $((15 + (177 * 640 + 25) * 3)) -N 3 -tx1 "$scratch/monitor.ppm" |
    tr -d '[:space:]')" = 1829e6
test "$(od -An -j 22 -N 14 -tx1 "$scratch/monitor.wav" | tr -d '[:space:]')" = \
    020044ac000010b1020004001000
# Check emitted samples, including separately active left and right channels.
od -An -v -j 44 -tx1 "$scratch/monitor.wav" | awk '
    { for (i = 1; i <= NF; i++) {
        frame = frame $i
        if (length(frame) == 8) {
            left = substr(frame, 1, 4)
            right = substr(frame, 5, 4)
            if (left != "0000") left_active++
            if (right != "0000") right_active++
            if (left != right) different++
            frame = ""
        }
    } }
    END { exit !(left_active > 4000 && right_active > 4000 && different > 4000) }
'
echo 'Warm Lisp published identical monitor and SDL frames and emitted stereo PCM'

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
