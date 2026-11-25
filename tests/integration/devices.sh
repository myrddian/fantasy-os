#!/bin/sh
set -eu

monitor=$1
mcp=$2
program=$3
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
trap 'exit 1' HUP INT TERM

dd if=/dev/zero of="$scratch/source.img" bs=512 count=1 2>/dev/null
printf '\245' | dd of="$scratch/source.img" bs=1 seek=510 conv=notrunc 2>/dev/null
"$monitor" --native "$program" --disk "$scratch/source.img" --disk-out "$scratch/disk.img" \
    --frame "$scratch/frame.ppm" --wav "$scratch/audio.wav" --save "$scratch/full.c32s" \
    > "$scratch/final"
grep -F 'after 2444 clocks' "$scratch/final" >/dev/null
grep -F 'TOS=00000001' "$scratch/final" >/dev/null

hex_bytes() {
    od -An -tx1 -j "$2" -N "$3" "$1" | tr -d '[:space:]'
}
test "$(wc -c < "$scratch/frame.ppm" | tr -d '[:space:]')" = 921615
test "$(hex_bytes "$scratch/frame.ppm" 0 15)" = 50360a363430203438300a3235350a
test "$(hex_bytes "$scratch/frame.ppm" 15 12)" = 00ff0000ff0000ff0000ff00
test "$(hex_bytes "$scratch/audio.wav" 0 4)" = 52494646
test "$(hex_bytes "$scratch/audio.wav" 24 4)" = 007d0000
test "$(hex_bytes "$scratch/audio.wav" 44 8)" = 0000000000040004
test "$(wc -c < "$scratch/disk.img" | tr -d '[:space:]')" = 131072
test "$(hex_bytes "$scratch/disk.img" 510 1)" = a5
test "$(hex_bytes "$scratch/disk.img" 1024 4)" = 44332211
test "$(hex_bytes "$scratch/source.img" 510 1)" = a5
test "$(wc -c < "$scratch/source.img" | tr -d '[:space:]')" = 512

# Clock 1742 accepted the write command, with 31 device clocks remaining.
"$monitor" --native "$program" --disk "$scratch/source.img" --clocks 1742 \
    --save "$scratch/pending.c32s" >/dev/null
"$monitor" --restore "$scratch/pending.c32s" --save "$scratch/resumed.c32s" >/dev/null
cmp "$scratch/full.c32s" "$scratch/resumed.c32s"

# A corrupt FIFO count is rejected before replacing the machine.
cp "$scratch/pending.c32s" "$scratch/corrupt.c32s"
printf '\377' | dd of="$scratch/corrupt.c32s" bs=1 seek=4769732 conv=notrunc 2>/dev/null
if "$monitor" --restore "$scratch/corrupt.c32s" > "$scratch/corrupt.log" 2>&1; then
    echo "Corrupt device state was accepted" >&2
    exit 1
fi
grep -F 'invalid CONS-32 snapshot' "$scratch/corrupt.log" >/dev/null

# Older snapshots contain the same CPU and memory prefix and no device state.
dd if="$scratch/full.c32s" of="$scratch/old.c32s" bs=4329896 count=1 2>/dev/null
printf '\001' | dd of="$scratch/old.c32s" bs=1 seek=4 conv=notrunc 2>/dev/null
"$monitor" --restore "$scratch/old.c32s" --disk-out "$scratch/old.img" > "$scratch/old.log"
grep -F 'after 2444 clocks' "$scratch/old.log" >/dev/null
test "$(hex_bytes "$scratch/old.img" 1024 4)" = 00000000

"$mcp" "$program" <<'REQUESTS' > "$scratch/mcp.json"
{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-11-25","capabilities":{},"clientInfo":{"name":"device-test","version":"1"}}}
{"jsonrpc":"2.0","method":"notifications/initialized"}
{"jsonrpc":"2.0","id":2,"method":"tools/call","params":{"name":"input_push","arguments":{"word":16842756}}}
{"jsonrpc":"2.0","id":3,"method":"tools/call","params":{"name":"mailbox_send","arguments":{"word":2864434397}}}
{"jsonrpc":"2.0","id":4,"method":"tools/call","params":{"name":"mailbox_send","arguments":{"word":0}}}
{"jsonrpc":"2.0","id":5,"method":"tools/call","params":{"name":"run_clocks","arguments":{"clocks":3000}}}
{"jsonrpc":"2.0","id":6,"method":"tools/call","params":{"name":"mailbox_receive"}}
{"jsonrpc":"2.0","id":7,"method":"tools/call","params":{"name":"mailbox_receive"}}
REQUESTS
jq -e -s '
    length == 7 and
    .[1].result.structuredContent.accepted and
    .[2].result.structuredContent.accepted and
    .[3].result.isError and
    ([.[4].result.structuredContent.state.phase, .[4].result.structuredContent.state.clocks]
     == ["Halted", 2444]) and
    (.[5].result.structuredContent == {present: true, word: 2881146073}) and
    (.[6].result.structuredContent == {present: false, word: 0})
' "$scratch/mcp.json" >/dev/null
