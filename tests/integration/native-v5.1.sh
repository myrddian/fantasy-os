#!/bin/sh
set -eu

tool=$1
monitor=$2
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
trap 'exit 1' HUP INT TERM

cat >"$scratch/block.s32" <<'PROGRAM'
.version 5.1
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
printf 'C32N\005\001\000\000' >"$scratch/header"
head -c 8 "$scratch/block.c32n" | cmp - "$scratch/header"
"$tool" disasm "$scratch/block.c32n" >"$scratch/disassembled.s32"
grep -Fx '.version 5.1' "$scratch/disassembled.s32" >/dev/null
grep -Fx 'FILLW ; 00000018' "$scratch/disassembled.s32" >/dev/null
grep -Fx 'MOVEW ; 00000038' "$scratch/disassembled.s32" >/dev/null
"$tool" asm "$scratch/disassembled.s32" | cmp - "$scratch/block.c32n"
"$monitor" --native "$scratch/block.c32n" >"$scratch/trace"
grep -F 'TOS=0000002A' "$scratch/trace" >/dev/null
[ "$(grep -c 'PC 00000038  MOVEW' "$scratch/trace")" = 2 ]

printf '.version 5\nMOVEB\n' >"$scratch/legacy.s32"
if "$tool" asm "$scratch/legacy.s32" >"$scratch/legacy.c32n" 2>"$scratch/error"; then
    echo "Native assembler accepted a v5.1 instruction in a v5.0 image" >&2
    exit 1
fi
test ! -s "$scratch/legacy.c32n"
grep -F 'Instruction requires .version 5.1' "$scratch/error" >/dev/null

cat >"$scratch/context.s32" <<'PROGRAM'
.version 5.1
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
    grep -F "RDCTX $code" "$scratch/context.disassembled" >/dev/null
done
grep -F 'WRCTX 17' "$scratch/context.disassembled" >/dev/null
"$tool" asm "$scratch/context.disassembled" | cmp - "$scratch/context.c32n"

reject_context() {
    printf '.version %s\n%s %s\n' "$1" "$2" "$3" >"$scratch/context-invalid.s32"
    if "$tool" asm "$scratch/context-invalid.s32" >"$scratch/context-invalid.c32n" 2>"$scratch/error"; then
        echo "Native assembler accepted $2 $3 in profile $1" >&2
        exit 1
    fi
    test ! -s "$scratch/context-invalid.c32n"
    grep -F 'Context register code must be' "$scratch/error" >/dev/null
}
reject_context 5.1 RDCTX 19
for code in 8 9 10 15 16 18 19 31 32; do
    reject_context 5.1 WRCTX "$code"
done
for code in 11 15 16 17; do
    reject_context 5 RDCTX "$code"
done
reject_context 5 WRCTX 14
reject_context 5 WRCTX 17

measure_block() {
    opcode=$1
    destination=$2
    source=$3
    first=$4
    second=$5
    full=$6
    continuation=$7
    reverse=$8
    for count in 1 2 32 33; do
        printf '.version 5.1\nLIT %s\nLIT %s\nLIT %s\n%s\nHALT\n' \
            "$destination" "$source" "$((count + reverse))" "$opcode" >"$scratch/timing.s32"
        "$tool" asm "$scratch/timing.s32" >"$scratch/timing.c32n"
        "$monitor" --native "$scratch/timing.c32n" >"$scratch/timing.trace"
        edges=$(awk '$3 == "PC" && ($4 == "00000018" || $4 == "0000001C") {
            if (previous) { printf "%s%d", separator, $2 - previous; separator = "+" }
            previous = $2
        }' "$scratch/timing.trace")
        case $count in
            1) expected=$first ;;
            2) expected=$second ;;
            32) expected=$full ;;
            33) expected=$continuation+$first ;;
        esac
        if [ "$edges" != "$expected" ]; then
            echo "$opcode $destination $count units took '$edges' clocks, expected '$expected'" >&2
            exit 1
        fi
    done
}
measure_block MOVEW 0x8000 0x7000 118 144 924 937 0
measure_block MOVEW 0x8000 0x7000 124 147 837 847 2147483648
measure_block MOVEB 0x8001 0x7003 106 132 912 925 0
measure_block MOVEB 0x8001 0x7003 112 135 825 835 2147483648
measure_block FILLW 0x8000 0x11223344 90 111 741 754 0
measure_block FILLB 0x8001 0x11223344 81 102 732 745 0
measure_block OUTW 0xf005b004 0x7000 121 146 896 909 0
echo "native v5.1 assembly, disassembly, profile gate and block timing passed"
