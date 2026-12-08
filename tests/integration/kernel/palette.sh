#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# Usage: palette.sh MONITOR KERNEL.c32n SYSTEM-IMG
# The kernel loads the standard text palette at boot (spec/abi/kernel-v1.md#boot, step 4), so the
# banner, drawn with attribute 07, presents as AAAAAA on 000000. The boot palette is RGB332, where
# index 7 would present as nearly pure blue. The first text row is 16 scanlines of 640 pixels.
set -eu

monitor=$1
kernel=$2
system_img=$3
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
trap 'exit 1' HUP INT TERM

fail() {
    echo "palette: $*" >&2
    exit 1
}

"$monitor" --native "$kernel" --disk "$system_img" --max-clocks 45000000 --frame "$scratch/boot.ppm" \
    >/dev/null || true
test "$(wc -c <"$scratch/boot.ppm" | tr -d '[:space:]')" = 921615 || fail "no frame"

# The header is 15 bytes. Row 0 is the banner, so it holds only these two colours, and some of its
# pixels are glyph pixels.
tail -c +16 "$scratch/boot.ppm" | head -c 30720 | od -An -v -tx1 | tr -d ' \n' | fold -w 6 |
    sort -u >"$scratch/colours"
test "$(cat "$scratch/colours")" = "000000
aaaaaa" || fail "the banner row is not AAAAAA on 000000: $(tr '\n' ' ' <"$scratch/colours")"

# The last pixel is background.
test "$(tail -c 3 "$scratch/boot.ppm" | od -An -tx1 | tr -d '[:space:]')" = 000000 ||
    fail "the background is not 000000"

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
