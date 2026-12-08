#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# Usage: libgfx_video.sh MONITOR DESKTOP KERNEL DISK-TOOL SYSTEM-IMG VIEWER
set -eu

monitor=$1
desktop=$2
kernel=$3
disk_tool=$4
system_img=$5
viewer=$6
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
trap 'exit 1' HUP INT TERM

pixel() {
    od -An -tx1 -j "$((16 + 3 * (1024 * $3 + $2)))" -N 3 "$1" | tr -d '[:space:]'
}

cp "$system_img" "$scratch/view.img"
"$disk_tool" "$scratch/view.img" put "$viewer" /BIN/TST/GFXVIEW
printf 'SESSION=/BIN/TST/GFXVIEW\n' >"$scratch/boot.cfg"
"$disk_tool" "$scratch/view.img" write "$scratch/boot.cfg" /SYS/BOOT.CFG

# Sample the static drawing after the boot session has linked its libraries.
blank=240
"$monitor" --native "$kernel" --disk "$scratch/view.img" --vblanks "$blank" \
    --frame "$scratch/monitor.ppm" >"$scratch/monitor.log"
SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy "$desktop" --once --disk "$scratch/view.img" \
    --vblanks "$blank" --frame "$scratch/desktop.ppm" "$kernel" >"$scratch/desktop.log"
cmp "$scratch/monitor.ppm" "$scratch/desktop.ppm"
test "$(wc -c <"$scratch/monitor.ppm" | tr -d '[:space:]')" = 2359312
test "$(pixel "$scratch/monitor.ppm" 0 0)" = 101820
test "$(pixel "$scratch/monitor.ppm" 4 5)" = f9e79f
test "$(pixel "$scratch/monitor.ppm" 5 6)" = 3282b8
test "$(pixel "$scratch/monitor.ppm" 32 20)" = e16055
test "$(pixel "$scratch/monitor.ppm" 33 20)" = 101820
echo "libgfx: HolyC32 monitor and SDL frames match at blank $blank with the expected RGB values"

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
