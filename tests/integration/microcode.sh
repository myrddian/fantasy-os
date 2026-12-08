#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

set -eu

assembler=$1
monitor=$2
example=$3
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
trap 'exit 1' HUP INT TERM

trace=$("$monitor" "$example")
printf '%s\n' "$trace" | grep -qx 'clock 03  uPC 001  DISPATCH M0 0 1 0x20  -> uPC 003'
printf '%s\n' "$trace" | grep -qx 'clock 04  uPC 003  CALL 0x007  -> uPC 007'
printf '%s\n' "$trace" | grep -qx 'clock 05  uPC 007  ADD A2 ONE -> A2 RET  -> uPC 004  A2=00000001'
printf '%s\n' "$trace" | grep -qx 'Halted at uPC=006 after 8 clocks   A0=0 A1=0 A2=1 M0=1 M1=0'

printf '\357\273\277\n\342\200\213\nHALT\n' > "$scratch/blank-lines.uasm"
printf '\357\273\277start: HALT\n' > "$scratch/bom-label.uasm"
"$assembler" "$scratch/blank-lines.uasm" > "$scratch/blank-lines.c32u"
"$assembler" "$scratch/bom-label.uasm" > "$scratch/bom-label.c32u"
cmp "$scratch/blank-lines.c32u" "$scratch/bom-label.c32u"
trace=$("$monitor" "$scratch/blank-lines.c32u")
printf '%s\n' "$trace" | grep -qx 'clock 02  uPC 000  HALT'

reject_source() {
    printf '%s\n' "$1" > "$scratch/bad.uasm"
    if "$assembler" "$scratch/bad.uasm" > "$scratch/bad.c32u" 2> "$scratch/error"; then
        echo "Microassembler accepted invalid source" >&2
        exit 1
    fi
    test ! -s "$scratch/bad.c32u"
    grep -q "$2" "$scratch/error"
}

reject_source 'JMP dangling' 'undefined label'
reject_source 'ADD A256 ONE' 'Invalid A register'
reject_source 'DEPOSIT A0 M0 31 2 -> A0' 'Invalid bit field'
reject_source 'DISPATCH M0 0 11 0' 'Invalid dispatch'
reject_source 'JMP 18446744073709551616' 'Invalid microaddress'
reject_source 'again: HALT
again: HALT' 'Duplicate label'
reject_source 'HALT
.dispatch 1 0
.dispatch 1 0' 'Duplicate dispatch'
reject_source "$(awk 'BEGIN { for (i=0; i<4097; ++i) print "HALT" }')" 'exceeds 4096'

reject_image() {
    if "$monitor" "$scratch/bad.c32u" > "$scratch/trace" 2> "$scratch/error"; then
        echo "Monitor accepted invalid or faulting image" >&2
        exit 1
    fi
    grep -q "$1" "$scratch/error"
}

printf 'C32U' > "$scratch/bad.c32u"
reject_image 'invalid CONS-32 image'
cp "$example" "$scratch/bad.c32u"
printf '\377' | dd of="$scratch/bad.c32u" bs=1 seek=15 conv=notrunc 2>/dev/null
reject_image 'invalid control word'
cp "$example" "$scratch/bad.c32u"
printf '\377' | dd of="$scratch/bad.c32u" bs=1 seek=32777 conv=notrunc 2>/dev/null
reject_image 'invalid control word or dispatch entry'

printf '%s\n' 'DISPATCH ZERO 0 1 0' > "$scratch/fault.uasm"
"$assembler" "$scratch/fault.uasm" > "$scratch/bad.c32u"
reject_image 'Dispatch_Missing'
grep -q 'Faulted at uPC=000 after 2 clocks' "$scratch/trace"

printf '%s\n' 'loop: JMP loop' > "$scratch/loop.uasm"
"$assembler" "$scratch/loop.uasm" > "$scratch/bad.c32u"
reject_image 'clock budget exhausted'

# DEST IE prints the full ALU result although IE stores only bit 0.
printf '%s\n' 'PASS_M A0 FOUR -> IE' 'PASS_M A0 IE -> M0' 'HALT' > "$scratch/ie.uasm"
"$assembler" "$scratch/ie.uasm" > "$scratch/ie.c32u"
trace=$("$monitor" "$scratch/ie.c32u")
printf '%s\n' "$trace" | grep -qx 'clock 02  uPC 000  PASS_M A0 FOUR -> IE  IE=00000004'
printf '%s\n' "$trace" | grep -qx 'clock 03  uPC 001  PASS_M A0 IE -> M0  M0=00000000'

# DEST FAULT_VECTOR (ABI v7) prints the same way, and FAULT_ADDRESS reads the latch.
printf '%s\n' 'NOT A0 ZERO -> FAULT_VECTOR' 'PASS_M A0 FAULT_ADDRESS -> M0' 'HALT' > "$scratch/fv.uasm"
"$assembler" "$scratch/fv.uasm" > "$scratch/fv.c32u"
trace=$("$monitor" "$scratch/fv.c32u")
printf '%s\n' "$trace" | grep -qx 'clock 02  uPC 000  NOT A0 ZERO -> FAULT_VECTOR  FAULT_VECTOR=FFFFFFFF'
printf '%s\n' "$trace" | grep -qx 'clock 03  uPC 001  PASS_M A0 FAULT_ADDRESS -> M0  M0=00000000'

# DEST MRET_CLEAR prints the ALU result and empties the micro-return stack, so the RET underflows.
printf '%s\n' 'CALL 2' 'HALT' 'PASS_M A0 FOUR -> MRET_CLEAR' 'RET' > "$scratch/mret.uasm"
"$assembler" "$scratch/mret.uasm" > "$scratch/mret.c32u"
"$monitor" "$scratch/mret.c32u" > "$scratch/mret.out" 2>&1 && exit 1
grep -qx 'clock 03  uPC 002  PASS_M A0 FOUR -> MRET_CLEAR  MRET_CLEAR=00000004' "$scratch/mret.out"
grep -q 'Return_Underflow' "$scratch/mret.out"

# .include reads relative to the including file and errors name the included file.
mkdir "$scratch/inc"
printf '%s\n' 'PASS_M A0 ONE -> A1' '.include "inc/leaf.uasm"' 'HALT' > "$scratch/top.uasm"
printf '%s\n' 'ADD A1 ONE -> A1' > "$scratch/inc/leaf.uasm"
"$assembler" "$scratch/top.uasm" > "$scratch/top.c32u"
printf '%s\n' 'PASS_M A0 ONE -> A1' 'ADD A1 ONE -> A1' 'HALT' > "$scratch/flat.uasm"
"$assembler" "$scratch/flat.uasm" > "$scratch/flat.c32u"
cmp "$scratch/top.c32u" "$scratch/flat.c32u"
printf '%s\n' 'HALT' 'FROB' > "$scratch/inc/leaf.uasm"
if "$assembler" "$scratch/top.uasm" > "$scratch/top.c32u" 2> "$scratch/error"; then
    echo "Microassembler accepted an invalid included file" >&2
    exit 1
fi
grep -q 'inc/leaf.uasm:2: Unknown clause' "$scratch/error"

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
