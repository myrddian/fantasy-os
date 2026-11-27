#!/bin/sh
set -eu

tool=$1
monitor=$2
mcp=$3
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
trap 'exit 1' HUP INT TERM

cat > "$scratch/pair.s32" <<'PROGRAM'
.version 5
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
printf 'C32N\005\000\000\000' > "$scratch/header"
head -c 8 "$scratch/pair.c32n" | cmp - "$scratch/header"
"$tool" disasm "$scratch/pair.c32n" > "$scratch/disassembled.s32"
grep -Fx '.version 5' "$scratch/disassembled.s32" >/dev/null
grep -Fx 'PAIRSET ; 00000008' "$scratch/disassembled.s32" >/dev/null
grep -Fx 'RDCTX 9 ; 00000024' "$scratch/disassembled.s32" >/dev/null
"$tool" asm "$scratch/disassembled.s32" | cmp - "$scratch/pair.c32n"
"$monitor" --native "$scratch/pair.c32n" | grep -F 'HP=00010008 TOS=00010008' >/dev/null

"$mcp" "$scratch/pair.c32n" <<'REQUESTS' > "$scratch/mcp.json"
{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-11-25","capabilities":{},"clientInfo":{"name":"native-v5-test","version":"1"}}}
{"jsonrpc":"2.0","method":"notifications/initialized"}
{"jsonrpc":"2.0","id":2,"method":"tools/call","params":{"name":"run_clocks","arguments":{"clocks":2000}}}
REQUESTS
jq -e -s '
    length == 2 and
    (.[1].result.structuredContent.state |
      .phase == "Halted" and .native.tos == 65544 and
      .a[7] == 65536 and .a[3] == 65544 and .m[9] == 65544)
' "$scratch/mcp.json" >/dev/null

reject_source() {
    printf '%s\n' "$1" > "$scratch/invalid.s32"
    if "$tool" asm "$scratch/invalid.s32" > "$scratch/invalid.c32n" 2> "$scratch/error"; then
        echo "Native assembler accepted an invalid pair-context instruction" >&2
        exit 1
    fi
    test ! -s "$scratch/invalid.c32n"
    grep -F "$2" "$scratch/error" >/dev/null
}
reject_source '.version 4
PAIRSET' 'Instruction requires .version 5'
reject_source '.version 4
RDCTX 8' 'Context register code must be 0 to 7'
reject_source '.version 5
WRCTX 8' 'Context register code must be 0 to 7'
reject_source '.version 5
RDCTX 11' 'Context register code must be 0 to 10'
echo "native v5 assembly, disassembly, monitor and MCP passed"
