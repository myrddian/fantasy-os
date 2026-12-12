#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# Graphics V2 host tools (Stage 6): the desktop (when its binary is given), the monitor's selection options, the V2 video line, the
# headless export of a V2 frame and the snapshot round trip, driven by one bare-metal fixture.

set -eu

monitor=$1
fixture=$2
mcp=$3
desktop=${4-}
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
trap 'exit 1' HUP INT TERM

hex_bytes() {
    od -An -tx1 -j "$2" -N "$3" "$1" | tr -d '[:space:]'
}

# pixel FILE X Y: the RGB of a pixel of a 1024-wide PPM with a 16-byte header.
pixel() {
    hex_bytes "$1" "$((16 + 3 * ($3 * 1024 + $2)))" 3
}

expect_pixel() {
    test "$(pixel "$1" "$2" "$3")" = "$4"
}

# monitor_v2_export
"$monitor" --graphics v2 --native "$fixture" --vblanks 4 --frame "$scratch/f.ppm" > "$scratch/run"
test "$(wc -c < "$scratch/f.ppm" | tr -d '[:space:]')" = 2359312
for point in "4 5" "11 5" "4 8" "11 8"; do
    # shellcheck disable=SC2086
    expect_pixel "$scratch/f.ppm" $point 3282b8
done
for point in "3 5" "12 5" "4 4" "4 9"; do
    # shellcheck disable=SC2086
    expect_pixel "$scratch/f.ppm" $point 101820
done

# monitor_v2_video_line
line=$(sed -n 's/^Video: frames=4 started=1 published=1 frame_cost=\([0-9][0-9]*\) commit_refusals=0 upload_refusals=0$/\1/p' "$scratch/run")
test -n "$line"
test "$line" -gt 4161

# monitor_v1_refuses_fixture
if "$monitor" --native "$fixture" --vblanks 4 > "$scratch/v1" 2>&1; then
    exit 1
fi
grep -q '^Faulted at ' "$scratch/v1"
grep -q 'TOS=F005C304' "$scratch/v1"

# monitor_v2_snapshot
"$monitor" --graphics v2 --native "$fixture" --vblanks 4 --save "$scratch/s.c32s" > /dev/null
test "$(wc -c < "$scratch/s.c32s" | tr -d '[:space:]')" = 70051808
test "$(od -An -tu4 -j 12 -N 20 "$scratch/s.c32s" | tr -s '[:space:]' ' ' | sed 's/^ //; s/ $//')" = \
    "2 65536 16384 32768 16777216"
"$monitor" --restore "$scratch/s.c32s" --vblanks 1 --frame "$scratch/g.ppm" > /dev/null
cmp "$scratch/f.ppm" "$scratch/g.ppm"
if "$monitor" --graphics v1 --restore "$scratch/s.c32s" --vblanks 1 > /dev/null 2> "$scratch/err"; then
    exit 1
fi
grep -qi 'v1' "$scratch/err"
grep -qi 'v2' "$scratch/err"
if "$monitor" --graphics v2 --vram-mib 32 --restore "$scratch/s.c32s" --vblanks 1 > /dev/null \
    2> "$scratch/err"; then
    exit 1
fi
grep -qi 'vram' "$scratch/err"

# monitor_usage
for bad in "--graphics v3" "--vram-mib 16" "--graphics v1 --tram-map-kib 16" "--graphics v2 --vram-mib 17"; do
    status=0
    # shellcheck disable=SC2086
    "$monitor" $bad --native "$fixture" > /dev/null 2> "$scratch/err" || status=$?
    test "$status" = 2
    grep -q '^Usage: cons32-monitor' "$scratch/err"
done

# MCP on a V2 machine. One run of the fixture (4 vertical blanks, 1,066,667 clocks), then the
# inspections twice, each of which must change nothing.
mcp_session() {
    {
        printf '%s\n' '{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-11-25","capabilities":{},"clientInfo":{"name":"v2-test","version":"1"}}}'
        printf '%s\n' '{"jsonrpc":"2.0","method":"notifications/initialized"}'
        printf '%s\n' '{"jsonrpc":"2.0","id":2,"method":"tools/call","params":{"name":"run_until","arguments":{"clocks":1066667}}}'
        n=3
        for call in video_inspect cpu_inspect video_inspect cpu_inspect; do
            printf '{"jsonrpc":"2.0","id":%d,"method":"tools/call","params":{"name":"%s"}}\n' "$n" "$call"
            n=$((n + 1))
        done
        for rect in '"x":4,"y":5,"w":2,"h":1' '"x":4,"y":5,"w":2,"h":1,"layer":"raster"' '"x":3,"y":5,"w":3,"h":1' \
            '"x":4,"y":5,"w":2,"h":1'; do
            printf '{"jsonrpc":"2.0","id":%d,"method":"tools/call","params":{"name":"frame_read","arguments":{%s}}}\n' "$n" "$rect"
            n=$((n + 1))
        done
        printf '{"jsonrpc":"2.0","id":%d,"method":"tools/call","params":{"name":"video_inspect"}}\n' "$n"
        printf '{"jsonrpc":"2.0","id":%d,"method":"tools/call","params":{"name":"machine_reset"}}\n' "$((n + 1))"
        printf '{"jsonrpc":"2.0","id":%d,"method":"tools/call","params":{"name":"video_inspect"}}\n' "$((n + 2))"
    } | "$mcp" "$@"
}

# mcp_v2_inspect, mcp_v2_frame_read, mcp_inspection_is_pure, mcp_reset_keeps_config
mcp_session "$fixture" --graphics v2 > "$scratch/mcp"
jq -e -s '
    (map({key: (.id | tostring), value: .result}) | from_entries) as $r |
    ($r["3"].structuredContent | .device == 2 and .v2.frame_published == 1 and
        .v2.raster_page == 786432 and .v2.vram == 16777216 and .width == 1024) and
    ($r["4"].structuredContent.bus.contract == 9) and
    ($r["5"].structuredContent == $r["3"].structuredContent) and
    ($r["6"].structuredContent == $r["4"].structuredContent) and
    ($r["7"].structuredContent.rows == ["3282b83282b8"]) and
    ($r["8"].structuredContent.rows == ["0101"]) and
    ($r["9"].structuredContent.rows[0] | startswith("101820")) and
    ($r["10"].structuredContent == $r["7"].structuredContent) and
    ($r["11"].structuredContent == $r["3"].structuredContent) and
    ($r["13"].structuredContent | .device == 2 and .v2.frame_published == 0 and
        .v2.control == 1 and .v2.tram_input == 65536 and .v2.tram_map == 16384 and
        .v2.tram_output == 32768 and .v2.vram == 16777216)
' "$scratch/mcp" > /dev/null

# mcp_v1_unchanged
mcp_session "$fixture" > "$scratch/mcp1"
jq -e -s '
    (map({key: (.id | tostring), value: .result}) | from_entries) as $r |
    ($r["3"].structuredContent | .device == 1 and (has("v2") | not)) and
    ($r["4"].structuredContent.bus.contract == 8)
' "$scratch/mcp1" > /dev/null

# mcp_usage: exit 2, the usage block, and a message naming the option.
mcp_refused() {
    status=0
    # shellcheck disable=SC2086
    "$mcp" $1 < /dev/null > /dev/null 2> "$scratch/err" || status=$?
    test "$status" = 2
    grep -q '^Usage: cons32-mcp' "$scratch/err"
    grep -q -- "$2" "$scratch/err"
}
mcp_refused "--attach $scratch/sock --graphics v2" '--attach'
mcp_refused "--graphics v3" '--graphics takes v1 or v2'
mcp_refused "--vram-mib 16" '--vram-mib needs --graphics v2'
mcp_refused "--graphics v2 --vram-mib 17" '--vram-mib takes'
mcp_refused "--graphics v2 --vram-mib" '--vram-mib needs a value'

# mcp_inspection_is_pure: a twin session that is never inspected, run the same further clocks, must
# end with the same video state and frame rows as one that was inspected after the first run.
mcp_pure_session() {
    {
        printf '%s\n' '{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-11-25","capabilities":{},"clientInfo":{"name":"v2-test","version":"1"}}}'
        printf '%s\n' '{"jsonrpc":"2.0","method":"notifications/initialized"}'
        printf '%s\n' '{"jsonrpc":"2.0","id":2,"method":"tools/call","params":{"name":"run_until","arguments":{"clocks":1066667}}}'
        if [ "$1" = inspected ]; then
            for call in video_inspect cpu_inspect; do
                printf '{"jsonrpc":"2.0","id":50,"method":"tools/call","params":{"name":"%s"}}\n' "$call"
            done
            printf '%s\n' '{"jsonrpc":"2.0","id":51,"method":"tools/call","params":{"name":"frame_read","arguments":{"x":0,"y":0,"w":64,"h":16}}}'
            printf '%s\n' '{"jsonrpc":"2.0","id":52,"method":"tools/call","params":{"name":"frame_read","arguments":{"x":0,"y":0,"w":64,"h":16,"layer":"raster"}}}'
        fi
        printf '%s\n' '{"jsonrpc":"2.0","id":3,"method":"tools/call","params":{"name":"run_until","arguments":{"clocks":300000}}}'
        printf '%s\n' '{"jsonrpc":"2.0","id":4,"method":"tools/call","params":{"name":"video_inspect"}}'
        printf '%s\n' '{"jsonrpc":"2.0","id":5,"method":"tools/call","params":{"name":"frame_read","arguments":{"x":0,"y":0,"w":64,"h":16}}}'
        printf '%s\n' '{"jsonrpc":"2.0","id":6,"method":"tools/call","params":{"name":"frame_read","arguments":{"x":0,"y":0,"w":64,"h":16,"layer":"raster"}}}'
        printf '%s\n' '{"jsonrpc":"2.0","id":7,"method":"tools/call","params":{"name":"cpu_inspect"}}'
    } | "$mcp" "$fixture" --graphics v2 | jq -c 'select(.id >= 3 and .id <= 7) | .result.structuredContent'
}
mcp_pure_session inspected > "$scratch/inspected"
mcp_pure_session plain > "$scratch/plain"
test "$(wc -l < "$scratch/plain" | tr -d '[:space:]')" = 5
cmp "$scratch/inspected" "$scratch/plain"

# mcp_v2_timeline: the modelled frame timeline of the v2_fill fixture, read twice around video_inspect.
{
    printf '%s\n' '{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-11-25","capabilities":{},"clientInfo":{"name":"v2-test","version":"1"}}}'
    printf '%s\n' '{"jsonrpc":"2.0","method":"notifications/initialized"}'
    printf '%s\n' '{"jsonrpc":"2.0","id":2,"method":"tools/call","params":{"name":"run_until","arguments":{"clocks":1066667}}}'
    n=3
    for call in '"video_inspect"' '"gfx_timeline"' '"gfx_timeline_detail","arguments":{"event":1}' \
        '"gfx_timeline_detail","arguments":{"event":2}' '"gfx_timeline","arguments":{"count":257}' \
        '"gfx_timeline","arguments":{"set":"pending"}' '"video_inspect"' \
        '"gfx_timeline_detail","arguments":{"set":"pending","event":0}'; do
        printf '{"jsonrpc":"2.0","id":%d,"method":"tools/call","params":{"name":%s}}\n' "$n" "$call"
        n=$((n + 1))
    done
} | "$mcp" "$fixture" --graphics v2 > "$scratch/tl"
jq -e -s '
    (map({key: (.id | tostring), value: .result}) | from_entries) as $r |
    ($r["4"].structuredContent | .summary.cost == 4262 and .summary.events == 5 and
        .events[1].opcode == "FILL" and .events[1].duration == 97 and .events[1].bytes == 32 and
        .events[4].kind == "MEM_TRANSFER" and .events[4].duration == 4) and
    ($r["5"].structuredContent | .total == 4 and ([.spans[].kind] == ["DECODE", "SETUP", "ROWS", "MOVE"]) and
        ([.spans[].duration_q] == [4, 128, 128, 128])) and
    ($r["6"].structuredContent.total == 0) and
    ($r["7"].isError == true and ($r["7"].content[0].text | contains("256"))) and
    ($r["8"].isError == true) and
    ($r["9"].structuredContent == $r["3"].structuredContent) and
    ($r["10"].isError == true and ($r["10"].content[0].text | contains("pending set is absent")))
' "$scratch/tl" > /dev/null

# monitor_v2_timeline: the CSV exports, and the run itself is unchanged by asking for them.
"$monitor" --graphics v2 --native "$fixture" --vblanks 4 --save "$scratch/p.c32s" --frame "$scratch/p.ppm" > /dev/null
"$monitor" --graphics v2 --native "$fixture" --vblanks 4 --save "$scratch/q.c32s" --frame "$scratch/q.ppm" \
    --gfx-timeline "$scratch/t.csv" --gfx-timeline-event 1 --gfx-timeline-detail "$scratch/d.csv" > /dev/null
cmp "$scratch/p.c32s" "$scratch/q.c32s"
cmp "$scratch/p.ppm" "$scratch/q.ppm"
test "$(wc -l < "$scratch/t.csv" | tr -d '[:space:]')" = 6
test "$(awk -F, 'NR > 1 { sum += $3 } END { print sum }' "$scratch/t.csv")" = 4262
test "$(wc -l < "$scratch/d.csv" | tr -d '[:space:]')" = 5
if "$monitor" --native "$fixture" --vblanks 4 --gfx-timeline "$scratch/x.csv" > /dev/null 2> "$scratch/err"; then
    exit 1
fi
grep -q -- '--gfx-timeline' "$scratch/err"
test ! -e "$scratch/x.csv"
if "$monitor" --graphics v2 --native "$fixture" --vblanks 4 --gfx-timeline-detail "$scratch/x.csv" > /dev/null \
    2> "$scratch/err"; then
    exit 1
fi
grep -q -- '--gfx-timeline-detail needs --gfx-timeline-event' "$scratch/err"
# An ordinal outside the five events is an error that names the option, and writes no detail file.
if "$monitor" --graphics v2 --native "$fixture" --vblanks 4 --gfx-timeline-event 9 \
    --gfx-timeline-detail "$scratch/e.csv" > /dev/null 2> "$scratch/err"; then
    exit 1
fi
grep -q -- '--gfx-timeline-event' "$scratch/err"
test ! -e "$scratch/e.csv"

# desktop_v2_once: the desktop's headless export of a V2 machine equals the monitor's, byte for
# byte, because both compose through cons32_video_compose.
if [ -n "$desktop" ]; then
    SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy "$desktop" --once --graphics v2 --vblanks 4 \
        --frame "$scratch/d.ppm" "$fixture"
    cmp "$scratch/f.ppm" "$scratch/d.ppm"
    for bad in "--graphics v3" "--vram-mib 16" "--graphics v2 --vram-mib 17"; do
        status=0
        # shellcheck disable=SC2086
        SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy "$desktop" $bad --once "$fixture" > /dev/null \
            2> "$scratch/err" || status=$?
        test "$status" = 2
        grep -q '^Usage: cons32-desktop' "$scratch/err"
    done
fi
