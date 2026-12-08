#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# Exercise guest FAT writes and a separate native boot with the emitted medium.
set -eu

monitor=$1
mcp=$2
kernel=$3
disk=$4
source_disk=$5
verified_band_disk=${6:-}
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
trap 'exit 1' HUP INT TERM

INIT='{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-11-25","capabilities":{},"clientInfo":{"name":"lisp-band-test","version":"1"}}}
{"jsonrpc":"2.0","method":"notifications/initialized"}'
STEP_CLOCKS=2000000
. "$(dirname "$0")/kernel/session.sh"

boot_program() {
    "$disk" "$1" rm /SYS/BOOT.CFG
    printf 'SESSION=%s\n' "$2" >"$scratch/boot.cfg"
    "$disk" "$1" put "$scratch/boot.cfg" /SYS/BOOT.CFG
}

mode_file() {
    printf '%s' "$2" >"$scratch/mode.txt"
    "$disk" "$1" write "$scratch/mode.txt" /BANDMODE.TXT
}

monitor_boot() {
    budget=${3:-140000000}
    "$monitor" --native "$kernel" --disk "$1" --disk-out "$2.img" --max-clocks "$budget" \
        --text "$2.txt" >"$2.log" 2>&1 ||
        grep -qx "Clock budget exhausted after $budget clocks" "$2.log"
    if ! grep -q '^BAND fixture passed\.$' "$2.txt"; then
        cat "$2.txt" >&2
        fail "guest band fixture did not pass for ${2##*/}"
    fi
}

cp "$source_disk" "$scratch/base.img"
boot_program "$scratch/base.img" /BIN/TST/LISPBAND
monitor_boot "$scratch/base.img" "$scratch/saved" 200000000
grep -qx 'Lisp band saved: /SYS/LISP/WORLD.A generation 1' "$scratch/saved.txt"
grep -qx 'Lisp band saved: /SYS/LISP/WORLD.B generation 2' "$scratch/saved.txt"

cp "$scratch/saved.img" "$scratch/shifted.img"
mode_file "$scratch/shifted.img" V
monitor_boot "$scratch/shifted.img" "$scratch/verified"
grep -qx 'Lisp band restored: /SYS/LISP/WORLD.B generation 2' "$scratch/verified.txt"
old_code=$(awk '/^BAND cold code / {print $5}' "$scratch/saved.txt")
new_code=$(awk '/^BAND warm code / {print $4}' "$scratch/verified.txt")
old_pair=$(awk '/^BAND cold code / {print $7}' "$scratch/saved.txt")
new_pair=$(awk '/^BAND warm code / {print $6}' "$scratch/verified.txt")
[ -n "$old_code" ] && [ -n "$new_code" ] && [ "$old_code" != "$new_code" ]
[ -n "$old_pair" ] && [ -n "$new_pair" ] && [ "$old_pair" != "$new_pair" ]

damage_slot() {
    cp "$scratch/saved.img" "$scratch/damage-$2.img"
    mode_file "$scratch/damage-$2.img" "$1"
    monitor_boot "$scratch/damage-$2.img" "$scratch/damaged-$2" 160000000
    mode_file "$scratch/damaged-$2.img" F
    monitor_boot "$scratch/damaged-$2.img" "$scratch/recovered-$2"
    grep -qx 'Lisp band rejected: /SYS/LISP/WORLD.B' "$scratch/recovered-$2.txt"
    grep -qx 'Lisp band restored: /SYS/LISP/WORLD.A generation 1' "$scratch/recovered-$2.txt"
}
damage_slot R relocation
damage_slot X graph

# Compare that rollback with an A-only boot. Used pages must match when B's graph is discarded.
cp "$scratch/damaged-graph.img" "$scratch/previous.img"
"$disk" "$scratch/previous.img" rm /SYS/LISP/WORLD.B
monitor_boot "$scratch/previous.img" "$scratch/previous"
recovered_pool=$(awk '/^BAND warm code / {print $8}' "$scratch/recovered-graph.txt")
previous_pool=$(awk '/^BAND warm code / {print $8}' "$scratch/previous.txt")
[ -n "$recovered_pool" ] && [ "$recovered_pool" = "$previous_pool" ]

# Each envelope defect must be independently rejected before selecting the older slot.
"$disk" "$scratch/saved.img" get /SYS/LISP/WORLD.B "$scratch/good.band"
size=$(wc -c <"$scratch/good.band")
check_envelope() {
    cp "$scratch/saved.img" "$scratch/bad-$1.img"
    mode_file "$scratch/bad-$1.img" F
    "$disk" "$scratch/bad-$1.img" write "$scratch/bad.band" /SYS/LISP/WORLD.B
    monitor_boot "$scratch/bad-$1.img" "$scratch/after-$1"
    grep -qx 'Lisp band rejected: /SYS/LISP/WORLD.B' "$scratch/after-$1.txt"
    grep -qx 'Lisp band restored: /SYS/LISP/WORLD.A generation 1' "$scratch/after-$1.txt"
}
patch_envelope() {
    cp "$scratch/good.band" "$scratch/bad.band"
    printf '%b' "$3" | dd of="$scratch/bad.band" bs=1 seek="$2" conv=notrunc 2>/dev/null
    if [ "$2" -lt "$((size - 8))" ]; then
        # gzip's trailer starts with the same little-endian CRC-32 as the band.
        head -c "$((size - 8))" "$scratch/bad.band" | gzip -nc | tail -c 8 | head -c 4 |
            dd of="$scratch/bad.band" bs=1 seek="$((size - 8))" conv=notrunc 2>/dev/null
    fi
    check_envelope "$1"
}
patch_envelope version 4 '\0001'
patch_envelope size 19 '\0377'
patch_envelope reference 55 '\0377'
checksum_byte=$(od -An -tu1 -j "$((size - 8))" -N 1 "$scratch/good.band")
checksum_flip=$(printf '\\0%03o' "$((checksum_byte ^ 1))")
patch_envelope checksum "$((size - 8))" "$checksum_flip"
patch_envelope footer "$((size - 1))" '\0000'

# Stopping after FileWrite leaves exactly the body, without the final FileAppend footer.
head -c "$((size - 8))" "$scratch/good.band" >"$scratch/bad.band"
check_envelope interrupted

# Fill the FAT completely after saving A. The guest save must fail without creating B or changing A.
cp "$scratch/previous.img" "$scratch/full.img"
mode_file "$scratch/full.img" W
# The free clusters are the data clusters whose table entries are 0 (spec/disk/fat-v3.md).
read -r table_start _ data_start total last_cluster <<EOF
$(sh "$(dirname "$0")/disk_geometry.sh" "$scratch/full.img")
EOF
free=$(dd if="$scratch/full.img" bs=512 skip="$table_start" count=$(((total + 255) / 256)) 2>/dev/null |
    od -An -v -tu2 | awk -v first="$data_start" -v last="$last_cluster" '
        { for (i = 1; i <= NF; i++) { if (n >= first && n <= last && $i == 0) f++; n++ } }
        END { print f + 0 }')
head -c "$((free * 512))" /dev/zero >"$scratch/filler"
"$disk" "$scratch/full.img" put "$scratch/filler" /BAND-FILL.DAT
monitor_boot "$scratch/full.img" "$scratch/failed-save" 120000000
"$disk" "$scratch/previous.img" get /SYS/LISP/WORLD.A "$scratch/before.band"
"$disk" "$scratch/failed-save.img" get /SYS/LISP/WORLD.A "$scratch/after.band"
cmp "$scratch/before.band" "$scratch/after.band"
"$disk" "$scratch/failed-save.img" rm /BAND-FILL.DAT
mode_file "$scratch/failed-save.img" F
monitor_boot "$scratch/failed-save.img" "$scratch/after-full"
grep -qx 'Lisp band restored: /SYS/LISP/WORLD.A generation 1' "$scratch/after-full.txt"

# A cold save must validate the whole previous world before selecting a target.
cp "$scratch/damaged-graph.img" "$scratch/cold-bad.img"
mode_file "$scratch/cold-bad.img" C
monitor_boot "$scratch/cold-bad.img" "$scratch/cold-replaced" 200000000
grep -qx 'Lisp band rejected: /SYS/LISP/WORLD.B' "$scratch/cold-replaced.txt"
grep -qx 'Lisp band saved: /SYS/LISP/WORLD.B generation 2' "$scratch/cold-replaced.txt"
"$disk" "$scratch/cold-replaced.img" get /SYS/LISP/WORLD.A "$scratch/cold-old.band"
cmp "$scratch/before.band" "$scratch/cold-old.band"

# A fresh boot with two usable slots still keeps the largest generation and overwrites the other.
cp "$scratch/saved.img" "$scratch/cold-good.img"
mode_file "$scratch/cold-good.img" D
monitor_boot "$scratch/cold-good.img" "$scratch/cold-successor" 200000000
grep -qx 'Lisp band saved: /SYS/LISP/WORLD.A generation 3' "$scratch/cold-successor.txt"
"$disk" "$scratch/cold-successor.img" get /SYS/LISP/WORLD.B "$scratch/cold-current.band"
cmp "$scratch/good.band" "$scratch/cold-current.band"

# With no verifiable world and a valid envelope, preserve the disk byte for byte.
cp "$scratch/cold-bad.img" "$scratch/cold-uncertain.img"
"$disk" "$scratch/cold-uncertain.img" rm /SYS/LISP/WORLD.A
mode_file "$scratch/cold-uncertain.img" N
monitor_boot "$scratch/cold-uncertain.img" "$scratch/cold-refused"
cmp "$scratch/cold-uncertain.img" "$scratch/cold-refused.img"

source_free_session() {
    boot_program "$1" /BIN/LISP
    "$disk" "$1" rm /LISP/COMPILER.LSP
    "$disk" "$1" rm /LISP/PRELUDE.LSP
    "$disk" "$1" rm /LISP/CONDITIONS.LSP
}

# Interrupt B after its body write and boot the untouched A without compiler sources.
"$disk" "$scratch/cold-replaced.img" get /SYS/LISP/WORLD.B "$scratch/cold-new.band"
new_size=$(wc -c <"$scratch/cold-new.band")
head -c "$((new_size - 8))" "$scratch/cold-new.band" >"$scratch/cold-partial.band"
"$disk" "$scratch/cold-replaced.img" write "$scratch/cold-partial.band" /SYS/LISP/WORLD.B
source_free_session "$scratch/cold-replaced.img"
start cold_interrupted
clocks "$BOOT_CLOCKS"
clocks 50000000
clocks 25000000
screen
cmd '(band-answer)'
finish "$scratch/cold-replaced.img"
expect_lines 1 'Lisp band restored: /SYS/LISP/WORLD.A generation 1' 'LISP>' \
    'CONS-32 Lisp warm REPL. Type :quit to leave.'
expect_lines 2 'LISP> (band-answer)' 'LISP>' '42'

# Boot with both generations and exercise the interactive warm save.
cp "$scratch/saved.img" "$scratch/session.img"
source_free_session "$scratch/session.img"
start warm
clocks "$BOOT_CLOCKS"
clocks 50000000
clocks 25000000
screen
cmd '(band-answer)'
cmd '(funcall *old-answer*)'
cmd '(eq (cdr *left*) *right*)'
keys ':save BAND-ENTRY\n'
clocks 40000000
clocks 40000000
clocks 40000000
screen
finish "$scratch/session.img"
expect_lines 1 'Lisp band restored: /SYS/LISP/WORLD.B generation 2' 'LISP>' \
    'CONS-32 Lisp warm REPL. Type :quit to leave.'
expect_lines 2 'LISP> (band-answer)' 'LISP>' '73'
expect_lines 3 'LISP> (funcall *old-answer*)' 'LISP>' '42'
expect_lines 4 'LISP> (eq (cdr *left*) *right*)' 'LISP>' 'T'
expect_lines 5 'LISP> :save BAND-ENTRY' 'LISP>' 'Lisp band saved: /SYS/LISP/WORLD.A generation 3'
echo 'Lisp band: FAT generations, relocation, shared captures and cold/interrupted fallback verified'
if [ -n "$verified_band_disk" ]; then
    mv "$scratch/saved.img" "$verified_band_disk"
fi

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
