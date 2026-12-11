#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# Usage: libgfx-v2-upload.sh MONITOR KERNEL DISK-TOOL SYSTEM-IMG UPLOAD
# The V2 driver's uploads and bitmaps on a Graphics V2 machine with the oracle sizes. UPLOAD
# (tests/integration/kernel/libgfx-v2/upload.c) runs as the boot session, checks the device's
# counters itself and leaves three bitmaps in the bitmap heap. The host reads them back from VRAM,
# the last section of a snapshot (spec/snapshots/format-v19.md), at 500000.
set -eu

monitor=$1
kernel=$2
disk_tool=$3
system_img=$4
program=$5

scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
trap 'exit 1' HUP INT TERM

fail() {
    echo "libgfx v2 upload: $*" >&2
    exit 1
}

VRAM_BYTES=16777216
HEAP=$((0x500000))
BLANKS=420

cp "$system_img" "$scratch/upload.img"
"$disk_tool" "$scratch/upload.img" put "$program" /BIN/TST/GFXUP
printf 'SESSION=/BIN/TST/GFXUP\n' >"$scratch/boot.cfg"
"$disk_tool" "$scratch/upload.img" write "$scratch/boot.cfg" /SYS/BOOT.CFG
"$monitor" --native "$kernel" --disk "$scratch/upload.img" --disk-volatile --graphics v2 \
    --tram-input-kib 512 --tram-map-kib 64 --vblanks "$BLANKS" --save "$scratch/upload.c32s" \
    --text "$scratch/screen.txt" >"$scratch/monitor.log" ||
    fail "cons32-monitor failed: $(cat "$scratch/monitor.log")"
grep -F -q 'LIBGFX V2 upload checks passed' "$scratch/screen.txt" ||
    fail "the probe did not pass: $(grep -v '^ *$' "$scratch/screen.txt")"

# vram ADDRESS COUNT: COUNT bytes of VRAM from ADDRESS, as hex digits.
snapshot_bytes=$(wc -c <"$scratch/upload.c32s" | tr -d '[:space:]')
vram() {
    od -An -v -tx1 -j "$((snapshot_bytes - VRAM_BYTES + $1))" -N "$2" "$scratch/upload.c32s" |
        tr -d '[:space:]'
}

# The probe's image: byte i is 3 + 7 i + floor(i / 256), modulo 256.
image='function image(i) { return (3 + 7 * i + int(i / 256)) % 256 }'

# upload_chunks: 4,100 bytes in five chunks, as they lay in RAM.
expected=$(awk "$image"' BEGIN { for (i = 0; i < 4100; i++) printf "%02x", image(i) }')
[ "$(vram "$HEAP" 4100)" = "$expected" ] || fail "the chunked bitmap at 500000 differs"

# Three rows of 5 bytes, 7 apart in RAM from byte 1, each padded with zero bytes to a stride of 8.
expected=$(awk "$image"' BEGIN {
    for (row = 0; row < 3; row++) {
        for (x = 0; x < 5; x++) printf "%02x", image(1 + 7 * row + x)
        printf "000000"
    }
}')
[ "$(vram $((HEAP + 4100)) 24)" = "$expected" ] ||
    fail "the padded bitmap at 501004: $(vram $((HEAP + 4100)) 24)"

# The stepped upload: 30 rows of 40 bytes, 41 apart in RAM from byte 5.
expected=$(awk "$image"' BEGIN {
    for (row = 0; row < 30; row++) for (x = 0; x < 40; x++) printf "%02x", image(5 + 41 * row + x)
}')
[ "$(vram $((HEAP + 4124)) 1200)" = "$expected" ] || fail "the stepped bitmap at 50101C differs"
echo "libgfx v2: upload chunks, zero padding, busy and locked uploads and bitmap frees passed"

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
