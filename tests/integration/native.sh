#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

set -eu

tool=$1
monitor=$2
demo=$3
mcp=$4
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
trap 'exit 1' HUP INT TERM

"$tool" disasm "$demo" > "$scratch/reassembled.s32"
grep -Fx 'CALL.short 0x0000004A ; 0000003E' "$scratch/reassembled.s32" >/dev/null
"$tool" asm "$scratch/reassembled.s32" > "$scratch/roundtrip.c32n"
cmp "$demo" "$scratch/roundtrip.c32n"

"$monitor" --native "$demo" --save "$scratch/complete.c32s" > "$scratch/trace.out" || exit 1
trace=$(cat "$scratch/trace.out")
printf '%s\n' "$trace" | grep -Eq '^clock [0-9]+  PC 0000003E  CALL$'
printf '%s\n' "$trace" | grep -Eq '^clock [0-9]+  PC 0000004E  RET$'
total=$(printf '%s\n' "$trace" | sed -n 's/.* after \([0-9]*\) clocks.*/\1/p' | head -n 1)
test -n "$total"
# A run-length budget, not a timing check: the demo halts in 164 clocks today.
printf '%s\n' "$trace" | grep -Eqx 'Halted at uPC=027 after [0-9]+ clocks   A0=0 A1=0 A2=0 M0=4294967295 M1=1048576'
test "$total" -le 200
printf '%s\n' "$trace" | grep -Fx 'PC=0000004A SP=00EFFFFC RP=01000000 HP=00100008 TOS=0000002A' >/dev/null
"$monitor" --native "$demo" --clocks "$((total / 2))" --save "$scratch/paused.c32s" >/dev/null
"$monitor" --restore "$scratch/paused.c32s" --save "$scratch/resumed.c32s" >/dev/null
cmp "$scratch/complete.c32s" "$scratch/resumed.c32s"

cat > "$scratch/alu.s32" <<'PROGRAM'
    LIT 0xffffffff
    LIT 1
    ADD
    JZ zero
    LIT 99
    HALT
zero:
    LIT 0xf0
    LIT 0x6c
    AND
    LIT 0x0f
    OR
    LIT 0xff
    XOR
    LIT 0x94
    SUB
    LIT -4
    EQ
    JZ wrong
    LIT 1
    LIT 2
    ULT
    JZ wrong
    LIT -42
    FIX
    DUP
    TAG
    JZ tag_ok
    JMP wrong
tag_ok:
    LIT 99
    DROP
    UNFIX
    LIT 0x100
    STORE
    LIT 0x100
    LOAD
    JMP done
wrong:
    LIT 99
done:
    HALT
PROGRAM
"$tool" asm "$scratch/alu.s32" > "$scratch/alu.c32n"
result=$("$monitor" --native "$scratch/alu.c32n")
printf '%s\n' "$result" | grep -E '^PC=.* SP=00EFFFFC RP=01000000 HP=00E00000 TOS=FFFFFFD6$' >/dev/null

cat > "$scratch/nested.s32" <<'PROGRAM'
    LIT 20
    CALL outer
    HALT
outer:
    CALL inner
    LIT 2
    ADD
    RET
inner:
    DUP
    ADD
    RET
PROGRAM
"$tool" asm "$scratch/nested.s32" > "$scratch/nested.c32n"
result=$("$monitor" --native "$scratch/nested.c32n")
printf '%s\n' "$result" | grep -E '^PC=.* SP=00EFFFFC RP=01000000 HP=00E00000 TOS=0000002A$' >/dev/null

# Data words, a function pointer, a frame and a signed divide use the same packed image.
cat > "$scratch/frame.s32" <<'PROGRAM'
.version 6
    LIT data
    LOAD
    LIT 3
    LIT double
    CALLI
    ADD
    LIT 7
    LIT -2
    DIV
    ADD
    HALT
double:
    ENTER 4
    STL -4
    LDL -4
    LIT 1
    SHL
    LEAVE
    RET
data:
    .word 42
PROGRAM
"$tool" asm "$scratch/frame.s32" > "$scratch/frame.c32n"
printf 'C32N\006\000\000\000' > "$scratch/frame-header"
head -c 8 "$scratch/frame.c32n" | cmp - "$scratch/frame-header"
"$tool" disasm "$scratch/frame.c32n" > "$scratch/frame-reassembled.s32"
head -n 1 "$scratch/frame-reassembled.s32" | grep -Fx '.version 6' >/dev/null
grep -E '^ENTER.short 0x00000004 ; [0-9A-F]+$' "$scratch/frame-reassembled.s32" >/dev/null
"$tool" asm "$scratch/frame-reassembled.s32" > "$scratch/frame-roundtrip.c32n"
cmp "$scratch/frame.c32n" "$scratch/frame-roundtrip.c32n"
result=$("$monitor" --native "$scratch/frame.c32n")
printf '%s\n' "$result" | grep -E '^PC=.* SP=00EFFFFC RP=01000000 HP=00E00000 TOS=0000002D$' >/dev/null
printf '.version 6\nRDCTX 7\nWRCTX 0x7\nHALT\n' > "$scratch/ctx.s32"
"$tool" asm "$scratch/ctx.s32" > "$scratch/ctx.c32n"
"$tool" disasm "$scratch/ctx.c32n" | grep -Fx 'WRCTX.short 7 ; 00000002' >/dev/null
# The frame's zero trap stack becomes the divide trap handler's stack.
printf '.version 6\nLIT 0x4000\nLIT handler\nSETTVEC\nLIT 1\nLIT 0\nDIV\nhandler: HALT\n' > "$scratch/divide.s32"
"$tool" asm "$scratch/divide.s32" > "$scratch/divide.c32n"
printf 'C32N\006\000\000\000' > "$scratch/divide-header"
head -c 8 "$scratch/divide.c32n" | cmp - "$scratch/divide-header"
"$tool" disasm "$scratch/divide.c32n" > "$scratch/divide-reassembled.s32"
head -n 1 "$scratch/divide-reassembled.s32" | grep -Fx '.version 6' >/dev/null
grep -Fx 'SETTVEC ; 0000000C' "$scratch/divide-reassembled.s32" >/dev/null
"$tool" asm "$scratch/divide-reassembled.s32" | cmp - "$scratch/divide.c32n"
"$monitor" --native "$scratch/divide.c32n" | grep -Fx 'PC=00000016 SP=00000000 RP=00000000 HP=00E00000' >/dev/null
# A v6 image takes its layout from RAM size T: DSP T - 1 MiB, RSP T and an empty pair heap
# at T - 2 MiB, where CONS traps with reason 5 (spec/isa/native-v4.md).
printf '.version 6\nRDCTX 2\nHALT\n' > "$scratch/layout.s32"
"$tool" asm "$scratch/layout.s32" > "$scratch/layout.c32n"
printf 'C32N\006\000\000\000' > "$scratch/layout-header"
head -c 8 "$scratch/layout.c32n" | cmp - "$scratch/layout-header"
"$tool" disasm "$scratch/layout.c32n" > "$scratch/layout-reassembled.s32"
head -n 1 "$scratch/layout-reassembled.s32" | grep -Fx '.version 6' >/dev/null
"$tool" asm "$scratch/layout-reassembled.s32" | cmp - "$scratch/layout.c32n"
"$monitor" --native "$scratch/layout.c32n" | grep -Fx 'PC=00000004 SP=00EFFFFC RP=01000000 HP=00E00000 TOS=00E00000' >/dev/null
"$monitor" --ram-mib 32 --native "$scratch/layout.c32n" |
    grep -Fx 'PC=00000004 SP=01EFFFFC RP=02000000 HP=01E00000 TOS=01E00000' >/dev/null
printf '.version 6\nLIT 1\nLIT 2\nCONS\nHALT\n' > "$scratch/layout-cons.s32"
"$tool" asm "$scratch/layout-cons.s32" > "$scratch/layout-cons.c32n"
if "$monitor" --native "$scratch/layout-cons.c32n" > "$scratch/output" 2> "$scratch/error"; then
    echo "CONS on the empty pair heap did not trap" >&2
    exit 1
fi
grep -Fx 'CPU fault: Micro_Trap reason 5' "$scratch/error" >/dev/null
# The image fits below T - 2 MiB. One more slot exceeds the 16 MiB RAM layout.
head -c 14680064 /dev/zero | cat "$scratch/layout-header" - > "$scratch/layout-full.c32n"
"$monitor" --native "$scratch/layout-full.c32n" --max-clocks 100 > /dev/null
cat "$scratch/layout-full.c32n" "$scratch/layout-header" | head -c 14680074 > "$scratch/layout-large.c32n"
if "$monitor" --native "$scratch/layout-large.c32n" > "$scratch/output" 2> "$scratch/error"; then
    echo "Monitor accepted a packed image above T - 2 MiB" >&2
    exit 1
fi
grep -F 'holds 14680066 bytes but 16 MiB of RAM leaves 14680064 bytes below the stacks' "$scratch/error" >/dev/null
"$monitor" --ram-mib 17 --native "$scratch/layout-large.c32n" --max-clocks 100 > /dev/null

reject_source() {
    printf '%s\n' "$1" > "$scratch/rejected.s32"
    if "$tool" asm "$scratch/rejected.s32" > "$scratch/rejected.c32n" 2> "$scratch/error"; then
        echo "Native assembler accepted invalid source" >&2
        exit 1
    fi
    test ! -s "$scratch/rejected.c32n"
    grep -F "$2" "$scratch/error" >/dev/null
}
reject_source 'LIT 4294967296' 'Invalid operand'
reject_source 'LIT -2147483649' 'Invalid operand'
reject_source 'JMP 3' 'even byte address'
reject_source 'CALL missing' 'undefined label'
reject_source 'HALT 1' 'Incorrect number of operands'
reject_source 'HALT
.version 6' '.version must occur once before'
reject_source 'RDCTX 19' 'Context register code must be 0 to 18'
reject_source 'LIT missing' 'undefined label'
for version in 1 2 3 4 5 5.1; do
    reject_source ".version $version
HALT" 'Expected .version 6'
done

reject_image() {
    if "$monitor" --native "$1" > "$scratch/output" 2> "$scratch/error"; then
        echo "Monitor accepted an invalid native container" >&2
        exit 1
    fi
    grep -Fi 'invalid CONS-32 native image' "$scratch/error" >/dev/null
}
for version in 1 2 3 4 5; do
    printf "C32N\\00$version\\000\\000\\000\\000\\000" > "$scratch/legacy.c32n"
    reject_image "$scratch/legacy.c32n"
done
printf 'C32N\005\001\000\000\000\000' > "$scratch/legacy.c32n"
reject_image "$scratch/legacy.c32n"
printf 'C32N\006\000\000\000' > "$scratch/short.c32n"
reject_image "$scratch/short.c32n"
printf 'C32N\006\000\000\000\000' > "$scratch/odd.c32n"
reject_image "$scratch/odd.c32n"

trap_reason() {
    printf '%s\n' "$1" > "$scratch/trap.s32"
    "$tool" asm "$scratch/trap.s32" > "$scratch/trap.c32n"
    if "$monitor" --native "$scratch/trap.c32n" > "$scratch/output" 2> "$scratch/error"; then
        echo "Native execution missed an expected trap" >&2
        exit 1
    fi
    grep -Fx "CPU fault: Micro_Trap reason $2" "$scratch/error" >/dev/null
}
trap_reason 'DROP' 1
trap_reason 'RET' 3
trap_reason 'LIT 0x00100001
CDR' 6
trap_reason 'LIT 2
UNFIX' 7
trap_reason '.half 0xffff' 8
trap_reason 'LIT 0xffff
LIT written
STOREH
NOP
JMP written
written: HALT' 8
trap_reason 'LIT 5
LIT 0
DIV' 9
trap_reason 'LIT 1
LIT 0xF0052000
STORE
LIT 1
LIT 0xF005A004
STORE
EI
HALT' 10
trap_reason '.half 0x093a' 11

# Performance bounds. Each program is assembled and run on the monitor, and its clock count is
# parsed from the summary line.
clocks_of() {
    "$tool" asm "$1" > "$scratch/perf.c32n"
    "$monitor" --native "$scratch/perf.c32n" > "$scratch/perf.out" || exit 1
    sed -n 's/.* after \([0-9]*\) clocks.*/\1/p' "$scratch/perf.out" | head -n 1
}

printf 'LIT 1\nHALT\n' > "$scratch/base.s32"
base=$(clocks_of "$scratch/base.s32")
{ echo 'LIT 1'; for _ in $(seq 100); do printf 'DUP\nADD\n'; done; echo HALT; } > "$scratch/alu-perf.s32"
alu=$(clocks_of "$scratch/alu-perf.s32")
{ echo 'LIT 1'; for _ in $(seq 100); do printf 'LIT 1\nADD\n'; done; echo HALT; } > "$scratch/lit-perf.s32"
lit=$(clocks_of "$scratch/lit-perf.s32")
cat > "$scratch/band.s32" <<'PROGRAM'
    LIT 0xf0023000
draw:
    DUP
    LIT 0x01010101
    SWAP
    STORE
    LIT 4
    ADD
    DUP
    LIT 0xf0023100
    EQ
    JZ draw
    DROP
    HALT
PROGRAM
band=$(clocks_of "$scratch/band.s32")
test -n "$base" && test -n "$alu" && test -n "$lit" && test -n "$band"
echo "native performance: base=$base alu=$alu lit=$lit band=$band"
test "$((alu - base))" -eq 200
test "$((lit - base))" -eq 200
test "$((band - base))" -le "$((64 * 24 + 8))"

# Set a one-word data stack and verify the declared overflow fault through MCP.
cat > "$scratch/overflow.s32" <<'PROGRAM'
    RDCTX 0
    LIT 4
    SUB
    WRCTX 2
    LIT 1
    LIT 2
PROGRAM
"$tool" asm "$scratch/overflow.s32" > "$scratch/overflow.c32n"
"$mcp" "$scratch/overflow.c32n" <<'REQUESTS' > "$scratch/overflow.json"
{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-11-25","capabilities":{},"clientInfo":{"name":"overflow-test","version":"1"}}}
{"jsonrpc":"2.0","method":"notifications/initialized"}
{"jsonrpc":"2.0","id":2,"method":"tools/call","params":{"name":"run_clocks","arguments":{"clocks":500}}}
REQUESTS
jq -e -s '
    length == 2 and
    (.[-1].result.structuredContent.state |
     .phase == "Faulted" and .fault == "Micro_Trap" and .native.tos == 1 and
     ((.instruction / 35184372088832 | floor) % 256) == 2)
' "$scratch/overflow.json" >/dev/null

# The MCP server reports the stack pointers in the state's native object.
"$mcp" "$demo" <<'REQUESTS' > "$scratch/mcp.json"
{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-11-25","capabilities":{},"clientInfo":{"name":"native-test","version":"1"}}}
{"jsonrpc":"2.0","method":"notifications/initialized"}
{"jsonrpc":"2.0","id":2,"method":"tools/call","params":{"name":"run_clocks","arguments":{"clocks":2000}}}
REQUESTS
jq -e -s --argjson total "$total" '
    length == 2 and
    (.[1].result.structuredContent.state |
     .phase == "Halted" and .clocks == $total and .native.dsp == 15728636 and .native.rsp == 16777216)
' "$scratch/mcp.json" >/dev/null

echo "packed native: admission, frames, traps, extent, snapshot and MCP passed"

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
