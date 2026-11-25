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

trace=$("$monitor" --native "$demo" --save "$scratch/complete.c32s")
printf '%s\n' "$trace" | grep -Fx 'clock 557  PC 00000020  CALL' >/dev/null
printf '%s\n' "$trace" | grep -Fx 'clock 817  PC 00000044  RET' >/dev/null
printf '%s\n' "$trace" | grep -F 'after 1308 clocks' >/dev/null
printf '%s\n' "$trace" | grep -Fx 'PC=0000003C SP=003EFFFC RP=00400000 HP=00100008 TOS=0000002A' >/dev/null
"$monitor" --native "$demo" --clocks 42 --save "$scratch/paused.c32s" >/dev/null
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

"$mcp" "$demo" <<'REQUESTS' > "$scratch/mcp.json"
{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-11-25","capabilities":{},"clientInfo":{"name":"native-test","version":"1"}}}
{"jsonrpc":"2.0","method":"notifications/initialized"}
{"jsonrpc":"2.0","id":2,"method":"tools/call","params":{"name":"run_clocks","arguments":{"clocks":2000}}}
REQUESTS
jq -e -s '
    length == 2 and
    (.[1].result.structuredContent.state |
     .phase == "Halted" and .clocks == 1308 and .a[1] == 4128764 and .a[2] == 4194304)
' "$scratch/mcp.json" >/dev/null
