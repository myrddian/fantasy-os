#!/bin/sh
# Usage: bench.sh MCP KERNEL.c32n DISK-TOOL GUI-IMG
# make bench-gui (GUI plan G2, ruling R7): the GUI's frame costs at the real 16 MHz, where a frame
# is 266,666 edges. It only reports; nothing here is a test (owner rule). /SYS/BOOT.CFG's BENCH=
# line makes /BIN/GUI log its measurements on console 1 (system/gui/bench.HC):
#   - idle: the full-area MAIN pane with nothing changing, work edges a frame;
#   - scroll: an 80 x 30 pane (BENCH=80x30) with /BIN/TST/FLOOD printing one line a frame;
#   - repaint: a forced repaint of the whole screen of text, 128 x 48 cells (BENCH=FULL);
#   - key: from a character entering the input FIFO (crash_report's clock just before
#     console_type) to the GUI's ConPush of it to the focused pane's console.
set -eu

mcp=$1
kernel=$2
disk_tool=$3
gui_img=$4
gui_tests=$(dirname "$0")/../integration/gui
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
trap 'exit 1' HUP INT TERM

INIT='{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-11-25","capabilities":{},"clientInfo":{"name":"gui-bench","version":"1"}}}
{"jsonrpc":"2.0","method":"notifications/initialized"}'

SECOND=16000000
FRAME=266666
KEYS=4
PANE=3

# shellcheck source=tests/integration/gui/gui.sh
. "$gui_tests/gui.sh"

# bench_disk NAME BENCH: a copy of gui.img whose BOOT.CFG also has BENCH=BENCH.
bench_disk() {
    cp "$gui_img" "$scratch/$1.img"
    printf 'SESSION=/BIN/GUI\nUSER=USER\nTHEME=FRIENDLY\nBENCH=%s\n' "$2" >"$scratch/$1.cfg"
    "$disk_tool" "$scratch/$1.img" write "$scratch/$1.cfg" /SYS/BOOT.CFG >/dev/null ||
        fail "cannot write BOOT.CFG into $1.img"
}

# seconds N COUNT: the last COUNT "GUI bench F ..." lines of console_cells call N, one a line.
seconds() {
    result "$1" | jq -r '.lines[] | select(test("^GUI bench [0-9]"))' | tail -n "$2"
}

# tagged N TAG COUNT: the numbers after TAG on the last COUNT lines of console_cells call N that
# begin with it.
tagged() {
    result "$1" | jq -r --arg tag "$2" '.lines[] | select(startswith($tag)) | ltrimstr($tag)' |
        tail -n "$3"
}

# The full-area pane: idle for 3 s, then the repaint lines.
bench_disk full FULL
start full
clocks $((3 * SECOND))
call console_cells '{"id":1}'
finish "$scratch/full.img"
idle=$(seconds 1 2 | awk '{ f += $4; e += $5; if ($6 > m) m = $6 } END {
    printf "%d edges a frame (max %d) over %d idle frames", f ? e / f : 0, m, f }')
repaint=$(tagged 1 'GUI bench repaint ' 2 | awk '{ s += $1; if ($1 > m) m = $1; n++ } END {
    printf "%d edges (max %d) over %d repaints", s / n, m, n }')

# An 80 x 30 pane: keys while idle, then FLOOD at one line a frame for 5 s, measured over 2 s.
bench_disk scroll 80x30
start scroll
for _ in $(seq "$KEYS"); do
    call crash_report
    keys 'x'
    clocks 2000000
done
call console_cells '{"id":1}'
call console_send "{\"id\":$PANE,\"text\":\"\\n/BIN/TST/FLOOD 300 1\\n\"}"
clocks $((3 * SECOND))
call console_cells '{"id":1}'
finish "$scratch/scroll.img"
scroll=$(seconds $((KEYS + 3)) 2 | awk '{ d += $7; e += $8; if ($9 > m) m = $9 } END {
    printf "%d edges a frame (max %d) over %d drawn frames", d ? e / d : 0, m, d }')
key=$(
    for n in $(seq "$KEYS"); do
        result "$n" | jq -r '.cpu.clocks'
    done >"$scratch/typed"
    tagged $((KEYS + 1)) 'GUI bench key ' "$KEYS" | paste "$scratch/typed" - |
        awk -v frame="$FRAME" '{ d = ($2 - $1) % 4294967296; if (d < 0) d += 4294967296
            s += d; if (d > m) m = d; n++ }
            END { printf "%d edges (max %d, %.2f frames) over %d keys", s / n, m, m / frame, n }'
)

echo "bench-gui: idle, full-area pane: $idle"
echo "bench-gui: one 80 x 30 pane scrolling a line a frame: $scroll"
echo "bench-gui: full repaint of 128 x 48 cells of text: $repaint"
echo "bench-gui: key to the focused console: $key"
