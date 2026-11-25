#!/bin/sh
set -eu

assembler=$1
monitor=$2
example=$3
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
trap 'exit 1' HUP INT TERM

trace=$("$monitor" "$example")
printf '%s\n' "$trace" | grep -qx 'clock 07  uPC 01  DISPATCH \[21\] -> uPC 03'
printf '%s\n' "$trace" | grep -qx 'clock 10  uPC 03  CALL 07 -> uPC 07  return depth 1'
printf '%s\n' "$trace" | grep -qx 'clock 16  uPC 08  RET -> uPC 04  return depth 0'
printf '%s\n' "$trace" | grep -qx 'Halted at uPC=06 after 25 clocks   A0=0 A1=0 A2=1 M0=1 M1=0'

printf '\357\273\277\n\342\200\213\nHALT\n' > "$scratch/blank-lines.uasm"
printf '\357\273\277start: HALT\n' > "$scratch/bom-label.uasm"
"$assembler" "$scratch/blank-lines.uasm" > "$scratch/blank-lines.c32u"
"$assembler" "$scratch/bom-label.uasm" > "$scratch/bom-label.c32u"
cmp "$scratch/blank-lines.c32u" "$scratch/bom-label.c32u"
trace=$("$monitor" "$scratch/blank-lines.c32u")
printf '%s\n' "$trace" | grep -qx 'clock 03  uPC 00  HALT'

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
reject_source 'ALU ADD A16 ONE M0' 'Invalid datapath'
reject_source 'BYTE DEPOSIT A0 M0 A0 31 2' 'Invalid BYTE'
reject_source 'DISPATCH M0 0 9 0' 'Invalid dispatch'
reject_source 'JMP 18446744073709551616' 'Invalid microaddress'
reject_source 'again: HALT
again: HALT' 'Duplicate label'
reject_source 'HALT
.dispatch 1 0
.dispatch 1 0' 'Duplicate dispatch'
reject_source "$(awk 'BEGIN { for (i=0; i<257; ++i) print "HALT" }')" 'exceeds 256'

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
printf '\377' | dd of="$scratch/bad.c32u" bs=1 seek=13 conv=notrunc 2>/dev/null
reject_image 'invalid control word'
cp "$example" "$scratch/bad.c32u"
printf '\002' | dd of="$scratch/bad.c32u" bs=1 seek=1545 conv=notrunc 2>/dev/null
reject_image 'invalid control word or dispatch entry'

printf '%s\n' 'DISPATCH ZERO 0 1 0' > "$scratch/fault.uasm"
"$assembler" "$scratch/fault.uasm" > "$scratch/bad.c32u"
reject_image 'Dispatch_Missing'
grep -q 'Faulted at uPC=00 after 3 clocks' "$scratch/trace"

printf '%s\n' 'loop: JMP loop' > "$scratch/loop.uasm"
"$assembler" "$scratch/loop.uasm" > "$scratch/bad.c32u"
reject_image 'clock budget exhausted'
