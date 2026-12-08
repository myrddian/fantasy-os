#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

set -eu

tool=$1
monitor=$2
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
trap 'exit 1' HUP INT TERM

cat >"$scratch/block.s32" <<'PROGRAM'
.version 6
    LIT 0x8000
    LIT 42
    LIT 33
    FILLW
    DROP
    LIT 0x8100
    LIT 0x8000
    LIT 33
    MOVEW
    DROP
    LIT 0x8180
    LOAD
    HALT
PROGRAM
"$tool" asm "$scratch/block.s32" >"$scratch/block.c32n"
printf 'C32N\006\000\000\000' >"$scratch/header"
head -c 8 "$scratch/block.c32n" | cmp - "$scratch/header"
"$tool" disasm "$scratch/block.c32n" >"$scratch/disassembled.s32"
grep -Fx '.version 6' "$scratch/disassembled.s32" >/dev/null
grep -Fx 'FILLW ; 0000000A' "$scratch/disassembled.s32" >/dev/null
grep -Fx 'MOVEW ; 0000001C' "$scratch/disassembled.s32" >/dev/null
"$tool" asm "$scratch/disassembled.s32" | cmp - "$scratch/block.c32n"
"$monitor" --native "$scratch/block.c32n" >"$scratch/trace"
grep -F 'TOS=0000002A' "$scratch/trace" >/dev/null
[ "$(grep -c 'PC 0000001C  MOVEW' "$scratch/trace")" = 2 ]

# The rectangle operations take only the descriptor address and round-trip as no-operand slots.
cat >"$scratch/rect.s32" <<'PROGRAM'
.version 6
    LIT 0x6000
    MOVER
    FILLR
    MOVEK
    HALT
PROGRAM
"$tool" asm "$scratch/rect.s32" >"$scratch/rect.c32n"
"$tool" disasm "$scratch/rect.c32n" >"$scratch/rect.disassembled"
for line in 'MOVER ; 00000006' 'FILLR ; 00000008' 'MOVEK ; 0000000A'; do
    grep -Fx "$line" "$scratch/rect.disassembled" >/dev/null
done
"$tool" asm "$scratch/rect.disassembled" | cmp - "$scratch/rect.c32n"
printf '\106\000\107\000\110\000' >"$scratch/rect-slots"
tail -c +15 "$scratch/rect.c32n" | head -c 6 | cmp - "$scratch/rect-slots"

cat >"$scratch/context.s32" <<'PROGRAM'
.version 6
    RDCTX 11
    RDCTX 12
    RDCTX 13
    RDCTX 14
    RDCTX 15
    RDCTX 16
    RDCTX 17
    RDCTX 18
    WRCTX 11
    WRCTX 12
    WRCTX 13
    WRCTX 14
    WRCTX 17
    HALT
PROGRAM
"$tool" asm "$scratch/context.s32" >"$scratch/context.c32n"
"$tool" disasm "$scratch/context.c32n" >"$scratch/context.disassembled"
for code in 15 16 17 18; do
    grep -F "RDCTX.short $code" "$scratch/context.disassembled" >/dev/null
done
grep -F 'WRCTX.short 17' "$scratch/context.disassembled" >/dev/null
"$tool" asm "$scratch/context.disassembled" | cmp - "$scratch/context.c32n"

reject_context() {
    printf '.version 6\n%s %s\n' "$1" "$2" >"$scratch/context-invalid.s32"
    if "$tool" asm "$scratch/context-invalid.s32" >"$scratch/context-invalid.c32n" 2>"$scratch/error"; then
        echo "Native assembler accepted $1 $2" >&2
        exit 1
    fi
    test ! -s "$scratch/context-invalid.c32n"
    grep -F 'Context register code must be' "$scratch/error" >/dev/null
}
reject_context RDCTX 19
for code in 8 9 10 15 16 18 19 31 32; do
    reject_context WRCTX "$code"
done

echo "packed blocks: rectangles, context selectors and chunk continuation passed"

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
