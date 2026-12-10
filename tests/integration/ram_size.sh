#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# Checks --ram-mib and the RAM_SIZE register (bus memory v5) in the monitor and MCP. The desktop's
# option is checked by tests/integration/desktop.sh.
# Usage: sh tests/integration/ram_size.sh build/cons32-monitor build/cons32-native build/cons32-mcp
set -eu

monitor=$1
native=$2
mcp=$3
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
trap 'exit 1' HUP INT TERM

# --ram-mib sets the RAM size that RAM_SIZE at F005D000 reports (bus memory v5).
for size in 15 257 17.5 ''; do
    status=0
    "$monitor" --ram-mib "$size" > /dev/null 2> "$scratch/err" || status=$?
    test "$status" -eq 2
    grep -q 'RAM size must be a whole number of MiB from 16 to 256' "$scratch/err"
done
status=0
"$monitor" --ram-mib 32 --ram-mib 32 > /dev/null 2> "$scratch/err" || status=$?
test "$status" -eq 2
cat > "$scratch/ram-size.s32" <<'PROGRAM'
.version 6
    LIT 0xf005d000
    LOAD
    HALT
PROGRAM
"$native" asm "$scratch/ram-size.s32" > "$scratch/ram-size.c32n"
"$monitor" --native "$scratch/ram-size.c32n" | grep -q ' TOS=01000000$'
"$monitor" --ram-mib 32 --native "$scratch/ram-size.c32n" --save "$scratch/ram32.c32s" | grep -q ' TOS=02000000$'
# Snapshot v19 of a V1 machine stores 40,473,568 bytes of machine state plus installed RAM.
test "$(wc -c < "$scratch/ram32.c32s" | tr -d ' ')" -eq 74028000
"$monitor" --ram-mib 32 --restore "$scratch/ram32.c32s" | grep -q '^Halted at'
status=0
"$monitor" --restore "$scratch/ram32.c32s" > /dev/null 2> "$scratch/err" || status=$?
test "$status" -eq 1
grep -q 'snapshot RAM is 33554432 bytes but the machine has 16777216 bytes' "$scratch/err"

# --ram-mib sets the RAM size, so the last word of a 32 MiB RAM is readable only with it.
for size in 15 257 17.5 ''; do
    status=0
    "$mcp" --ram-mib "$size" < /dev/null > /dev/null 2> "$scratch/err" || status=$?
    test "$status" -eq 2
    grep -q 'Usage' "$scratch/err"
done
status=0
"$mcp" --ram-mib 32 --ram-mib 32 < /dev/null > /dev/null 2> "$scratch/err" || status=$?
test "$status" -eq 2
for size in 16 32; do
    printf '%s\n' \
        '{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-11-25","capabilities":{},"clientInfo":{"name":"ram-test","version":"1"}}}' \
        '{"jsonrpc":"2.0","method":"notifications/initialized"}' \
        '{"jsonrpc":"2.0","id":2,"method":"tools/call","params":{"name":"memory_read","arguments":{"address":33554428,"count":1}}}' |
        "$mcp" --ram-mib "$size" > "$scratch/ram-$size.json"
done
jq -e -s '.[1].result.isError == true' "$scratch/ram-16.json" > /dev/null
jq -e -s '.[1].result.isError != true and .[1].result.structuredContent.values == [0]' "$scratch/ram-32.json" > /dev/null

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
