#!/bin/sh
set -eu

tool=$1
monitor=$2
demo=$3
mcp=$4
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
trap 'exit 1' HUP INT TERM

"$tool" disasm "$demo" > "$scratch/reassembled.s32"
grep -Fx 'CALL 0x0000003C ; 00000020' "$scratch/reassembled.s32" >/dev/null
"$tool" asm "$scratch/reassembled.s32" > "$scratch/roundtrip.c32n"
cmp "$demo" "$scratch/roundtrip.c32n"

"$monitor" --native "$demo" --save "$scratch/complete.c32s" > "$scratch/trace.out" || exit 1
trace=$(cat "$scratch/trace.out")
printf '%s\n' "$trace" | grep -Eq '^clock [0-9]+  PC 00000020  CALL$'
printf '%s\n' "$trace" | grep -Eq '^clock [0-9]+  PC 00000044  RET$'
total=$(printf '%s\n' "$trace" | sed -n 's/.* after \([0-9]*\) clocks.*/\1/p' | head -n 1)
test -n "$total"
printf '%s\n' "$trace" | grep -Fx 'Halted at uPC=018 after 85 clocks   A0=0 A1=0 A2=0 M0=4294967295 M1=4128768' >/dev/null
test "$total" = 85
printf '%s\n' "$trace" | grep -Fx 'PC=0000003C SP=003EFFFC RP=00400000 HP=00100008 TOS=0000002A' >/dev/null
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
printf '%s\n' "$result" | grep -E '^PC=.* SP=003EFFFC RP=00400000 HP=00100000 TOS=FFFFFFD6$' >/dev/null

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
printf '%s\n' "$result" | grep -E '^PC=.* SP=003EFFFC RP=00400000 HP=00100000 TOS=0000002A$' >/dev/null

reject_source() {
    printf '%s\n' "$1" > "$scratch/rejected.s32"
    if "$tool" asm "$scratch/rejected.s32" > "$scratch/rejected.c32n" 2> "$scratch/error"; then
        echo "Native assembler accepted invalid source" >&2
        exit 1
    fi
    test ! -s "$scratch/rejected.c32n"
    grep -F "$2" "$scratch/error" >/dev/null
}
reject_source 'LIT 4294967296' 'Invalid 32-bit literal'
reject_source 'LIT -2147483649' 'Invalid 32-bit literal'
reject_source 'JMP 4
HALT' 'Branch target must point to an opcode'
reject_source 'CALL missing' 'Invalid address or undefined label'
reject_source 'HALT 1' 'Incorrect number of operands'

printf 'C32N\001\000\000\000\001\000\000\000' > "$scratch/truncated.c32n"
if "$monitor" --native "$scratch/truncated.c32n" > "$scratch/output" 2> "$scratch/error"; then
    echo "Monitor accepted a native image with a truncated LIT" >&2
    exit 1
fi
grep -F 'invalid CONS-32 native image' "$scratch/error" >/dev/null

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
trap_reason 'LIT 0x100
LIT 28
STORE
JMP written
written: HALT' 8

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
test "$((alu - base))" -le 410
test "$((lit - base))" -le 610
test "$((band - base))" -le "$((64 * 36 + 40))"

# The data stack overflow trap (reason 2) needs about 2.6 million clocks, far beyond the monitor's
# 4096-clock budget, so it runs through 800 MCP run_clocks calls of 4096 clocks in one session.
printf 'loop:\n    LIT 1\n    JMP loop\n' > "$scratch/overflow.s32"
"$tool" asm "$scratch/overflow.s32" > "$scratch/overflow.c32n"
{
    printf '%s\n' '{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-11-25","capabilities":{},"clientInfo":{"name":"overflow-test","version":"1"}}}'
    printf '%s\n' '{"jsonrpc":"2.0","method":"notifications/initialized"}'
    seq 2 801 | awk '{ printf "{\"jsonrpc\":\"2.0\",\"id\":%d,\"method\":\"tools/call\",\"params\":{\"name\":\"run_clocks\",\"arguments\":{\"clocks\":4096}}}\n", $1 }'
} > "$scratch/overflow-requests.json"
"$mcp" "$scratch/overflow.c32n" < "$scratch/overflow-requests.json" > "$scratch/overflow.json"
jq -e -s '
    length == 801 and
    (.[-1].result.structuredContent.state |
     .phase == "Faulted" and .fault == "Micro_Trap" and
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
     .phase == "Halted" and .clocks == $total and .native.dsp == 4128764 and .native.rsp == 4194304)
' "$scratch/mcp.json" >/dev/null
