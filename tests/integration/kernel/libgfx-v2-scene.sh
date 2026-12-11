#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# Usage: libgfx-v2-scene.sh MONITOR KERNEL DISK-TOOL SYSTEM-IMG SCENE TILE-WRITE RESIDENCY
# The scene probe (tests/integration/kernel/libgfx-v2/scene.c) as the boot session of a Graphics
# V2 machine with the oracle sizes, and of a V1 machine: the sprite budget and scene admission
# are the same calls with the same answers on both, and the V2 machine adds the driver's own
# tests. TILE-WRITE (tile_write.c) moves a tile to V1's tile RAM with MOVER, which a V2 machine
# does not map. RESIDENCY (residency.c) is the probe of a V2 machine with the minimum sizes, where
# scenes are evicted, streamed and refused.
set -eu

monitor=$1
kernel=$2
disk_tool=$3
system_img=$4
program=$5
tile_write=$6
residency=$7

scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
trap 'exit 1' HUP INT TERM

fail() {
    echo "libgfx v2 scene: $*" >&2
    exit 1
}

BLANKS=600

cp "$system_img" "$scratch/scene.img"
"$disk_tool" "$scratch/scene.img" put "$program" /BIN/TST/GFXSCENE
printf 'SESSION=/BIN/TST/GFXSCENE\n' >"$scratch/boot.cfg"
"$disk_tool" "$scratch/scene.img" write "$scratch/boot.cfg" /SYS/BOOT.CFG

# probe DRIVER OPTIONS...: the probe passes on the machine that OPTIONS select.
probe() {
    driver=$1
    shift
    "$monitor" --native "$kernel" --disk "$scratch/scene.img" --disk-volatile "$@" \
        --vblanks "$BLANKS" --text "$scratch/screen-$driver.txt" >"$scratch/monitor.log" ||
        fail "cons32-monitor failed: $(cat "$scratch/monitor.log")"
    grep -F -q "LIBGFX scene checks passed on driver $driver" "$scratch/screen-$driver.txt" ||
        fail "the probe did not pass on driver $driver: $(grep -v '^ *$' "$scratch/screen-$driver.txt")"
}

probe 2 --graphics v2 --tram-input-kib 512 --tram-map-kib 64
echo "libgfx v2: the sprite budget, scene admission, residency, shared frames and odd map entries passed"
probe 1
echo "libgfx v1: the sprite budget and scene admission passed"

# residency: on the minimum sizes, which --graphics v2 alone selects. A streamed frame takes
# several vertical blanks, so the probe has more of them.
cp "$system_img" "$scratch/residency.img"
"$disk_tool" "$scratch/residency.img" put "$residency" /BIN/TST/GFXSCENE
"$disk_tool" "$scratch/residency.img" write "$scratch/boot.cfg" /SYS/BOOT.CFG
"$monitor" --native "$kernel" --disk "$scratch/residency.img" --disk-volatile --graphics v2 \
    --vblanks 1500 --text "$scratch/residency.txt" >"$scratch/monitor.log" ||
    fail "cons32-monitor failed: $(cat "$scratch/monitor.log")"
grep -F -q 'LIBGFX residency checks passed' "$scratch/residency.txt" ||
    fail "the residency probe did not pass: $(grep -v '^ *$' "$scratch/residency.txt")"
echo "libgfx v2: eviction, streaming, load-only frames and the refusals passed on the minimum sizes"

# block_tile_write: on the V2 machine F0200000 is unmapped (bus memory v9 ruling R1), so the
# MOVER is a bus error, trap reason 12, which ends the program before its next line. On the V1
# machine the same program finishes.
cp "$system_img" "$scratch/write.img"
"$disk_tool" "$scratch/write.img" put "$tile_write" /BIN/TST/GFXSCENE
"$disk_tool" "$scratch/write.img" write "$scratch/boot.cfg" /SYS/BOOT.CFG
tile_write() {
    "$monitor" --native "$kernel" --disk "$scratch/write.img" --disk-volatile "$@" \
        --vblanks 120 --text "$scratch/write.txt" >"$scratch/monitor.log" ||
        fail "cons32-monitor failed: $(cat "$scratch/monitor.log")"
}
tile_write --graphics v2 --tram-input-kib 512 --tram-map-kib 64
grep -q 'TRAP task [0-9]* GFXSCENE: reason 12' "$scratch/write.txt" ||
    fail "the MOVER to tile RAM did not trap on the V2 machine: $(grep -v '^ *$' "$scratch/write.txt")"
if grep -F -q 'tile RAM written' "$scratch/write.txt"; then
    fail "the MOVER to tile RAM finished on the V2 machine"
fi
tile_write
grep -F -q 'tile RAM written' "$scratch/write.txt" ||
    fail "the MOVER to tile RAM on the V1 machine: $(grep -v '^ *$' "$scratch/write.txt")"
echo "libgfx v2: a MOVER to tile RAM is a bus error on the V2 machine"

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
