#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# Usage: console.sh MONITOR MCP ECHO.c32n ROWS.c32n HELLO.c32n
set -eu

monitor=$1
mcp=$2
echo_program=$3
rows_program=$4
hello_program=$5
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
trap 'exit 1' HUP INT TERM

INIT='{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-11-25","capabilities":{},"clientInfo":{"name":"console-test","version":"1"}}}
{"jsonrpc":"2.0","method":"notifications/initialized"}'

# Events carry code points unchanged. The echo program shows printable ASCII, so this test types
# ASCII. The smiley and CP437 mapping are covered through hello.s32.
{
    echo "$INIT"
    cat <<'REQUESTS'
{"jsonrpc":"2.0","id":2,"method":"tools/call","params":{"name":"console_type","arguments":{"text":"Hi!"}}}
{"jsonrpc":"2.0","id":3,"method":"tools/call","params":{"name":"run_clocks","arguments":{"clocks":4096}}}
{"jsonrpc":"2.0","id":4,"method":"tools/call","params":{"name":"console_read"}}
{"jsonrpc":"2.0","id":5,"method":"tools/call","params":{"name":"console_type","arguments":{"text":"ab"}}}
{"jsonrpc":"2.0","id":6,"method":"tools/call","params":{"name":"run_clocks","arguments":{"clocks":4096}}}
{"jsonrpc":"2.0","id":7,"method":"tools/call","params":{"name":"console_read"}}
{"jsonrpc":"2.0","id":8,"method":"tools/call","params":{"name":"console_type","arguments":{"text":"0123456789012345678901234567890123"}}}
{"jsonrpc":"2.0","id":9,"method":"tools/call","params":{"name":"console_type","arguments":{"text":"01234567890123456789012345678901"}}}
{"jsonrpc":"2.0","id":10,"method":"tools/call","params":{"name":"console_type","arguments":{"text":"x"}}}
{"jsonrpc":"2.0","id":11,"method":"tools/call","params":{"name":"console_type","arguments":{"text":1}}}
{"jsonrpc":"2.0","id":12,"method":"tools/call","params":{"name":"console_read","arguments":{"x":1}}}
REQUESTS
} | "$mcp" "$echo_program" > "$scratch/echo.json"
jq -e -s '
    length == 12 and
    all(.[]; tojson | length <= 65536) and
    (.[1].result | .isError == false and .structuredContent == {queued: 3, free: 29}) and
    (.[3].result | .isError == false and (.structuredContent.lines | length) == 30 and
        .structuredContent.lines[0] == "Hi!" and
        all(.structuredContent.lines[1:][]; . == "") and
        .structuredContent.cursor == {x: 3, y: 0} and
        (.content[0].text | fromjson) == .structuredContent) and
    (.[4].result | .isError == false and .structuredContent.queued == 2) and
    (.[6].result.structuredContent | .lines[0] == "Hi!ab" and .cursor == {x: 5, y: 0}) and
    (.[7].result | .isError == true) and
    (.[8].result | .isError == false and .structuredContent == {queued: 32, free: 0}) and
    (.[9].result.isError == true) and
    (.[10].result.isError == true) and
    (.[11].result.isError == true)
' "$scratch/echo.json" >/dev/null

# A rejected over-long text queues nothing: the next text still has the whole FIFO.
{
    echo "$INIT"
    cat <<'REQUESTS'
{"jsonrpc":"2.0","id":2,"method":"tools/call","params":{"name":"console_type","arguments":{"text":"012345678901234567890123456789012"}}}
{"jsonrpc":"2.0","id":3,"method":"tools/call","params":{"name":"console_type","arguments":{"text":"ok"}}}
{"jsonrpc":"2.0","id":4,"method":"tools/call","params":{"name":"run_clocks","arguments":{"clocks":4096}}}
{"jsonrpc":"2.0","id":5,"method":"tools/call","params":{"name":"console_read"}}
REQUESTS
} | "$mcp" "$echo_program" > "$scratch/reject.json"
jq -e -s '
    .[1].result.isError == true and
    (.[2].result.structuredContent | .queued == 2 and .free == 30) and
    (.[4].result.structuredContent | .lines[0] == "ok" and .cursor.x == 2)
' "$scratch/reject.json" >/dev/null

# Editing, wrapping and scrolling: CR and LF start a line, BS erases a cell, a code point above 126
# shows as "?", text wraps at column 80, and typing past the last row scrolls the screen up.
{
    echo "$INIT"
    printf '%s\n' '{"jsonrpc":"2.0","id":2,"method":"tools/call","params":{"name":"console_type","arguments":{"text":"ab\rcd\bX\n\u00e9"}}}'
    for n in 3 4; do
        printf '{"jsonrpc":"2.0","id":%d,"method":"tools/call","params":{"name":"run_clocks","arguments":{"clocks":4096}}}\n' "$n"
    done
    echo '{"jsonrpc":"2.0","id":5,"method":"tools/call","params":{"name":"console_read"}}'
    id=6
    for chunk in 1 2 3 4 5; do
        printf '{"jsonrpc":"2.0","id":%d,"method":"tools/call","params":{"name":"console_type","arguments":{"text":"0123456789abcdef"}}}\n' "$id"
        id=$((id + 1))
        for n in 1 2 3 4; do
            printf '{"jsonrpc":"2.0","id":%d,"method":"tools/call","params":{"name":"run_clocks","arguments":{"clocks":4096}}}\n' "$id"
            id=$((id + 1))
        done
    done
    printf '{"jsonrpc":"2.0","id":%d,"method":"tools/call","params":{"name":"console_read"}}\n' "$id"
    id=$((id + 1))
    for row in $(seq 1 30); do
        printf '{"jsonrpc":"2.0","id":%d,"method":"tools/call","params":{"name":"console_type","arguments":{"text":"r%02d\\n"}}}\n' "$id" "$row"
        id=$((id + 1))
        for n in $(seq 1 24); do
            printf '{"jsonrpc":"2.0","id":%d,"method":"tools/call","params":{"name":"run_clocks","arguments":{"clocks":4096}}}\n' "$id"
            id=$((id + 1))
        done
    done
    printf '{"jsonrpc":"2.0","id":%d,"method":"tools/call","params":{"name":"console_read"}}\n' "$id"
} | "$mcp" "$echo_program" > "$scratch/edit.json"
jq -e -s '
    ([.[] | select(.result.structuredContent.lines)] | length) == 3 and
    ([.[] | select(.result.structuredContent.lines)][0].result.structuredContent |
        .lines[0:3] == ["ab", "cX", "?"] and .cursor == {x: 1, y: 2}) and
    ([.[] | select(.result.structuredContent.lines)][1].result.structuredContent |
        .lines[2] == "?0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcde" and
        .lines[3] == "f" and .cursor == {x: 1, y: 3}) and
    ([.[] | select(.result.structuredContent.lines)][2].result.structuredContent |
        .lines[0] == "r02" and .lines[27] == "r29" and .lines[28:] == ["r30", ""] and
        .cursor == {x: 0, y: 29})
' "$scratch/edit.json" >/dev/null

# Keyboard events (type 1) do nothing: the desktop sends Enter and Backspace as LF and BS
# characters too, so the echo program reads only characters and sees each key once.
push() { printf '{"jsonrpc":"2.0","id":%d,"method":"tools/call","params":{"name":"input_push","arguments":{"word":%d}}}\n' "$1" "$2"; }
{
    echo "$INIT"
    echo '{"jsonrpc":"2.0","id":2,"method":"tools/call","params":{"name":"console_type","arguments":{"text":"ab"}}}'
    push 3 $((0x01010028))
    push 4 $((0x01000028))
    echo '{"jsonrpc":"2.0","id":5,"method":"tools/call","params":{"name":"console_type","arguments":{"text":"cd"}}}'
    push 6 $((0x01010004))
    push 7 $((0x0101002a))
    push 8 $((0x0100002a))
    push 9 $((0x01010058))
    for n in 10 11; do
        printf '{"jsonrpc":"2.0","id":%d,"method":"tools/call","params":{"name":"run_clocks","arguments":{"clocks":4096}}}\n' "$n"
    done
    echo '{"jsonrpc":"2.0","id":12,"method":"tools/call","params":{"name":"console_read"}}'
} | "$mcp" "$echo_program" > "$scratch/keys.json"
jq -e -s '
    all(.[2:9][]; .result.isError == false) and
    (.[11].result.structuredContent | .lines[0:2] == ["abcd", ""] and .cursor == {x: 4, y: 0})
' "$scratch/keys.json" >/dev/null

# The largest reply: every cell is a three-byte character, and the request ID is the longest the
# server accepts (128 bytes). The reply must stay within the 64 KiB response cap.
long_id=$(awk 'BEGIN { for (i = 0; i < 128; i++) printf "i"; }')
{
    echo "$INIT"
    awk 'BEGIN { for (i = 2; i <= 12; i++)
        printf "{\"jsonrpc\":\"2.0\",\"id\":%d,\"method\":\"tools/call\",\"params\":{\"name\":\"run_clocks\",\"arguments\":{\"clocks\":4096}}}\n", i }'
    printf '{"jsonrpc":"2.0","id":"%s","method":"tools/call","params":{"name":"console_read"}}\n' "$long_id"
} | "$mcp" "$rows_program" > "$scratch/rows.json"
tail -n 1 "$scratch/rows.json" > "$scratch/rows-last.json"
size=$(wc -c < "$scratch/rows-last.json" | tr -d '[:space:]')
test "$size" -le 65536
jq -e '
    .result | .isError == false and (.structuredContent.lines | length) == 30 and
    all(.structuredContent.lines[]; . == ("█" * 80)) and
    .structuredContent.cursor == {x: 0, y: 0}
' "$scratch/rows-last.json" >/dev/null

# An ID of 128 control characters is echoed as 768 bytes of \u escapes. The full screen still fits
# the 64 KiB cap, with the ID echoed whole, and the session goes on.
escape_id=$(awk 'BEGIN { for (i = 0; i < 128; i++) printf "\\u0001" }')
{
    echo "$INIT"
    awk 'BEGIN { for (i = 2; i <= 12; i++)
        printf "{\"jsonrpc\":\"2.0\",\"id\":%d,\"method\":\"tools/call\",\"params\":{\"name\":\"run_clocks\",\"arguments\":{\"clocks\":4096}}}\n", i }'
    printf '{"jsonrpc":"2.0","id":"%s","method":"tools/call","params":{"name":"console_read"}}\n' "$escape_id"
    echo '{"jsonrpc":"2.0","id":"after","method":"ping"}'
} | "$mcp" "$rows_program" > "$scratch/escape.json"
jq -e -s '
    all(.[]; tojson | length <= 65536) and
    (.[-2].result.isError == false) and (.[-2].id | length) == 128 and
    (.[-2].result.structuredContent.lines | length) == 30 and
    (.[-1] | .id == "after" and .result == {})
' "$scratch/escape.json" >/dev/null

# The monitor's text export and the MCP reading of the same program agree.
"$monitor" --native "$hello_program" --text "$scratch/hello.txt" >/dev/null
test "$(wc -l < "$scratch/hello.txt" | tr -d '[:space:]')" = 30
test "$(sed -n 1p "$scratch/hello.txt")" = "Hi ☺"
test "$(sed -n 2,30p "$scratch/hello.txt" | tr -d '\n' | wc -c | tr -d '[:space:]')" = 0
{
    echo "$INIT"
    echo '{"jsonrpc":"2.0","id":2,"method":"tools/call","params":{"name":"run_clocks","arguments":{"clocks":4096}}}'
    echo '{"jsonrpc":"2.0","id":3,"method":"tools/call","params":{"name":"console_read"}}'
} | "$mcp" "$hello_program" > "$scratch/hello.json"
jq -r -s '.[2].result.structuredContent.lines[]' "$scratch/hello.json" > "$scratch/hello-mcp.txt"
cmp "$scratch/hello.txt" "$scratch/hello-mcp.txt"
jq -e -s '.[2].result.structuredContent.cursor == {x: 4, y: 0}' "$scratch/hello.json" >/dev/null

# The text-mode frame export follows MODE: a black background with light glyph pixels.
"$monitor" --native "$hello_program" --frame "$scratch/text.ppm" >/dev/null
test "$(wc -c < "$scratch/text.ppm" | tr -d '[:space:]')" = 921615
test "$(od -An -tx1 -j 15 -N 3 "$scratch/text.ppm" | tr -d '[:space:]')" = 000000
test "$(tail -c +16 "$scratch/text.ppm" | tr -d '\000' | wc -c | tr -d '[:space:]')" -gt 0

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
