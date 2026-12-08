#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

set -eu

tool=$1
monitor=$2
mcp=$3
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
trap 'exit 1' HUP INT TERM

cat > "$scratch/pair.s32" <<'PROGRAM'
.version 6
    LIT tuple
    PAIRSET
    LIT 0x11
    LIT 0x22
    CONS
    DROP
    RDCTX 9
    HALT
tuple:
    .word 0x10000
    .word 0x10000
    .word 0x10008
PROGRAM
"$tool" asm "$scratch/pair.s32" > "$scratch/pair.c32n"
printf 'C32N\006\000\000\000' > "$scratch/header"
head -c 8 "$scratch/pair.c32n" | cmp - "$scratch/header"
"$tool" disasm "$scratch/pair.c32n" > "$scratch/disassembled.s32"
grep -Fx '.version 6' "$scratch/disassembled.s32" >/dev/null
grep -Fx 'PAIRSET ; 00000006' "$scratch/disassembled.s32" >/dev/null
grep -Fx 'RDCTX.short 9 ; 00000010' "$scratch/disassembled.s32" >/dev/null
"$tool" asm "$scratch/disassembled.s32" | cmp - "$scratch/pair.c32n"
"$monitor" --native "$scratch/pair.c32n" | grep -F 'HP=00010008 TOS=00010008' >/dev/null

"$mcp" "$scratch/pair.c32n" <<'REQUESTS' > "$scratch/mcp.json"
{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-11-25","capabilities":{},"clientInfo":{"name":"native-pair-test","version":"1"}}}
{"jsonrpc":"2.0","method":"notifications/initialized"}
{"jsonrpc":"2.0","id":2,"method":"tools/call","params":{"name":"run_clocks","arguments":{"clocks":2000}}}
REQUESTS
jq -e -s '
    length == 2 and
    (.[1].result.structuredContent.state |
      .phase == "Halted" and .native.tos == 65544 and
      .a[7] == 65536 and .a[3] == 65544 and .m[9] == 65544)
' "$scratch/mcp.json" >/dev/null

echo "packed pairs: exact assembly, pair arena, monitor and MCP passed"

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
