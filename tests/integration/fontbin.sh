#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# Usage: fontbin.sh FONTGEN FONT.txt FONT.bin
# The binary font is 256 glyphs of 16 rows, one byte per row with bit 7 leftmost.
set -eu
fontgen=$1
source=$2
binary=$3

size=$(wc -c < "$binary" | tr -d ' ')
[ "$size" -eq 4096 ] || { echo "font8x16.bin is $size bytes, expected 4096" >&2; exit 1; }

# Glyph 'A' (0x41) lives at offset 65 * 16.
want=$(awk '
	/^41$/ { on = 1; next }
	on && n < 16 {
		v = 0
		for (i = 1; i <= 8; i++) v = v * 2 + (substr($0, i, 1) == "#")
		printf "%02x", v
		n++
	}' "$source")
got=$(od -An -tx1 -j 1040 -N 16 "$binary" | tr -d ' \n')
[ "$got" = "$want" ] || { echo "glyph A differs: $got vs $want" >&2; exit 1; }
"$fontgen" --bin "$source" | cmp - "$binary"
echo "fontbin ok"

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
