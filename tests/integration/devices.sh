#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

set -eu

monitor=$1
mcp=$2
program=$3
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
trap 'exit 1' HUP INT TERM

# A 32 MiB image loads as the medium, and --disk-out exports the whole medium.
dd if=/dev/zero of="$scratch/source.img" bs=1048576 count=32 2>/dev/null
printf '\245' | dd of="$scratch/source.img" bs=1 seek=510 conv=notrunc 2>/dev/null
"$monitor" --native "$program" --disk "$scratch/source.img" --disk-out "$scratch/disk.img" \
    --frame "$scratch/frame.ppm" --wav "$scratch/audio.wav" > "$scratch/final"
total=$(sed -n 's/.* after \([0-9]*\) clocks.*/\1/p' "$scratch/final" | head -n 1)
test -n "$total"
grep -F 'TOS=00000001' "$scratch/final" >/dev/null

hex_bytes() {
    od -An -tx1 -j "$2" -N "$3" "$1" | tr -d '[:space:]'
}
test "$(wc -c < "$scratch/frame.ppm" | tr -d '[:space:]')" = 921615
test "$(hex_bytes "$scratch/frame.ppm" 0 15)" = 50360a363430203438300a3235350a
test "$(hex_bytes "$scratch/frame.ppm" 15 12)" = 00ff0000ff0000ff0000ff00
test "$(hex_bytes "$scratch/audio.wav" 0 4)" = 52494646
test "$(hex_bytes "$scratch/audio.wav" 22 6)" = 020044ac0000
# Phase is below 0x800000 for the first five frames. After attack and voice volume the source
# is -32 times the frame number. Centre pan and master volume yield -16 times the frame number
# on both sides. On frame six the high pulse yields 191 before pan, then 93 left and 94 right.
test "$(hex_bytes "$scratch/audio.wav" 44 24)" = f0fff0ffe0ffe0ffd0ffd0ffc0ffc0ffb0ffb0ff5d005e00
test "$(wc -c < "$scratch/disk.img" | tr -d '[:space:]')" = 33554432
test "$(hex_bytes "$scratch/disk.img" 510 1)" = a5
test "$(hex_bytes "$scratch/disk.img" 1024 4)" = 44332211
test "$(hex_bytes "$scratch/source.img" 510 1)" = a5
test "$(wc -c < "$scratch/source.img" | tr -d '[:space:]')" = 33554432

# Any size but 32 MiB is refused, naming both sizes: an 8 MiB image of peripherals v6 too.
for mib in 8 10; do
    dd if=/dev/zero of="$scratch/odd.img" bs=1048576 count=$mib 2>/dev/null
    if "$monitor" --native "$program" --disk "$scratch/odd.img" > "$scratch/odd.log" 2>&1; then
        echo "A $mib MiB disk image was accepted" >&2
        exit 1
    fi
    grep -F "is $((mib * 1048576)) bytes, but it must be 33554432 bytes (32 MiB)" "$scratch/odd.log" >/dev/null
done

# Pause halfway through the run; the exact edge is derived from the full run's clock count.
# Neither snapshot run consumes the queue, so both snapshots retain the same frames.
half=$((total / 2))
"$monitor" --native "$program" --disk "$scratch/source.img" --disk-volatile --save "$scratch/full.c32s" >/dev/null
"$monitor" --native "$program" --disk "$scratch/source.img" --disk-volatile --clocks "$half" \
    --save "$scratch/pending.c32s" >/dev/null
"$monitor" --restore "$scratch/pending.c32s" --save "$scratch/resumed.c32s" >/dev/null
cmp "$scratch/full.c32s" "$scratch/resumed.c32s"

# A corrupt FIFO count is rejected before replacing the machine. A snapshot is the 8-byte header,
# the 4-byte RAM size, the 20-byte machine configuration, 48,192 CPU bytes, 16 MiB RAM
# (16,777,216), 128 KiB ROM (131,072), then the device payload. The
# count sat 439,836 bytes into the payload when the disk was 128 KiB (after the disk and 28 more
# bytes); the 32 MiB (33,554,432) disk shifts it by 33,554,432 - 131,072 = 33,423,360 bytes. The
# text RAM (4,800) and font RAM (4,096) sit between the disk and the registers: 8,896 more.
payload=$((8 + 4 + 20 + 48192 + 16777216 + 131072))
fifo_count=$((payload + 439836 + 33554432 - 131072 + 4800 + 4096))
cp "$scratch/pending.c32s" "$scratch/corrupt.c32s"
printf '\377' | dd of="$scratch/corrupt.c32s" bs=1 seek="$fifo_count" conv=notrunc 2>/dev/null
if "$monitor" --restore "$scratch/corrupt.c32s" > "$scratch/corrupt.log" 2>&1; then
    echo "Corrupt device state was accepted" >&2
    exit 1
fi
grep -F 'invalid CONS-32 snapshot' "$scratch/corrupt.log" >/dev/null

# A snapshot with a v2 header describes the v0 CPU and is rejected.
cp "$scratch/full.c32s" "$scratch/old.c32s"
printf '\002' | dd of="$scratch/old.c32s" bs=1 seek=4 conv=notrunc 2>/dev/null
if "$monitor" --restore "$scratch/old.c32s" > "$scratch/old.log" 2>&1; then
    echo "Snapshot with a v2 header was accepted" >&2
    exit 1
fi
grep -F 'invalid CONS-32 snapshot' "$scratch/old.log" >/dev/null

# A snapshot with a v3 header describes 4 MiB of RAM and is rejected too.
cp "$scratch/full.c32s" "$scratch/v3.c32s"
printf '\003' | dd of="$scratch/v3.c32s" bs=1 seek=4 conv=notrunc 2>/dev/null
if "$monitor" --restore "$scratch/v3.c32s" > "$scratch/v3.log" 2>&1; then
    echo "Snapshot with a v3 header was accepted" >&2
    exit 1
fi
grep -F 'invalid CONS-32 snapshot' "$scratch/v3.log" >/dev/null

# A v4 header has no fault-address latch or FAULT_VECTOR bit (CPU block v2) and is rejected.
cp "$scratch/full.c32s" "$scratch/v4.c32s"
printf '\004' | dd of="$scratch/v4.c32s" bs=1 seek=4 conv=notrunc 2>/dev/null
if "$monitor" --restore "$scratch/v4.c32s" > "$scratch/v4.log" 2>&1; then
    echo "Snapshot with a v4 header was accepted" >&2
    exit 1
fi
grep -F 'invalid CONS-32 snapshot' "$scratch/v4.log" >/dev/null
test "$(od -An -tx1 -N 12 "$scratch/full.c32s" | tr -d '[:space:]')" = 433332531300000000000001
test "$(wc -c < "$scratch/full.c32s" | tr -d '[:space:]')" = 57250784

# MCP loads a whole 32 MiB medium: the monitor's export with a mark in its last byte.
cp "$scratch/disk.img" "$scratch/full.img"
printf '\132' | dd of="$scratch/full.img" bs=1 seek=33554431 conv=notrunc 2>/dev/null
"$mcp" "$program" --disk "$scratch/full.img" --disk-out "$scratch/mcp.img" \
    <<'REQUESTS' > "$scratch/mcp.json"
{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-11-25","capabilities":{},"clientInfo":{"name":"device-test","version":"1"}}}
{"jsonrpc":"2.0","method":"notifications/initialized"}
{"jsonrpc":"2.0","id":2,"method":"tools/call","params":{"name":"input_push","arguments":{"word":16842756}}}
{"jsonrpc":"2.0","id":3,"method":"tools/call","params":{"name":"mailbox_send","arguments":{"word":2864434397}}}
{"jsonrpc":"2.0","id":4,"method":"tools/call","params":{"name":"mailbox_send","arguments":{"word":0}}}
{"jsonrpc":"2.0","id":5,"method":"tools/call","params":{"name":"run_clocks","arguments":{"clocks":3000}}}
{"jsonrpc":"2.0","id":6,"method":"tools/call","params":{"name":"mailbox_receive"}}
{"jsonrpc":"2.0","id":7,"method":"tools/call","params":{"name":"mailbox_receive"}}
REQUESTS
jq -e -s '
    length == 7 and
    .[1].result.structuredContent.accepted and
    .[2].result.structuredContent.accepted and
    .[3].result.isError and
    ([.[4].result.structuredContent.state.phase, .[4].result.structuredContent.state.clocks]
     == ["Halted", '"$total"']) and
    (.[5].result.structuredContent == {present: true, word: 2881146073}) and
    (.[6].result.structuredContent == {present: false, word: 0})
' "$scratch/mcp.json" >/dev/null

# The same guest sector write survives a clean MCP EOF, and so does the last sector.
cmp "$scratch/full.img" "$scratch/mcp.img"
test "$(hex_bytes "$scratch/mcp.img" 33554431 1)" = 5a

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
