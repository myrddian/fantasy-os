#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# Drive an already running SDL desktop through the actual stdio bridge. The restarted desktop has
# 32 MiB of RAM and the kernel object's symbols, so attach sees the kernel at the top of that RAM.
set -eu

desktop=$1
mcp=$2
kernel=$3
disk=$4
font=$5
kernel_object=$6
scratch=$(mktemp -d /tmp/cons32-attach.XXXXXX)
socket="$scratch/live.sock"
desktop_pid=
bridge_pid=

cleanup() {
    if [ -n "$bridge_pid" ]; then
        kill "$bridge_pid" 2>/dev/null || true
        wait "$bridge_pid" 2>/dev/null || true
    fi
    if [ -n "$desktop_pid" ]; then
        kill "$desktop_pid" 2>/dev/null || true
        wait "$desktop_pid" 2>/dev/null || true
    fi
    rm -rf "$scratch"
}
trap cleanup EXIT
trap 'exit 1' HUP INT TERM

fail() {
    printf 'attach: %s\n' "$*" >&2
    if [ -f "$scratch/desktop.log" ]; then
        cat "$scratch/desktop.log" >&2
    fi
    exit 1
}

await_reply() {
    reply_attempt=0
    while [ "$reply_attempt" -lt 80 ]; do
        reply_attempt=$((reply_attempt + 1))
        if jq -ces --argjson id "$request_id" '.[] | select(.id == $id)' "$scratch/replies" \
            >"$scratch/reply" 2>/dev/null; then
            return
        fi
        sleep 0.05
    done
    fail "no reply for request $request_id"
}

request() {
    request_id=$((request_id + 1))
    printf '{"jsonrpc":"2.0","id":%s,"method":"%s","params":%s}\n' "$request_id" "$1" "$2" >&3
    await_reply
}

tool() {
    arguments=${2:-'{}'}
    request tools/call "$(printf '{"name":"%s","arguments":%s}' "$1" "$arguments")"
}

expect() {
    jq -e "$1" "$scratch/reply" >/dev/null || fail "unexpected reply: $(cat "$scratch/reply")"
}

# start_desktop [OPTION...] passes the options to the desktop before the kernel image.
start_desktop() {
    "$desktop" --listen "$socket" --frame "$scratch/screen.ppm" --disk "$disk" "$@" "$kernel" \
        >"$scratch/desktop.log" 2>&1 &
    desktop_pid=$!
    start_attempt=0
    while [ "$start_attempt" -lt 60 ]; do
        start_attempt=$((start_attempt + 1))
        if [ -S "$socket" ]; then
            return
        fi
        kill -0 "$desktop_pid" 2>/dev/null || break
        sleep 0.05
    done
    fail "the desktop did not open its socket"
}

stop_desktop() {
    # SDL turns SIGTERM into a quit event so the desktop exports its last presented frame.
    kill -TERM "$desktop_pid"
    wait "$desktop_pid" || fail "the desktop did not exit cleanly"
    desktop_pid=
    [ ! -e "$socket" ] || fail "the desktop left its socket behind"
}

wait_console() {
    console_attempt=0
    while [ "$console_attempt" -lt 40 ]; do
        console_attempt=$((console_attempt + 1))
        tool console_read
        if jq -e "$1" "$scratch/reply" >/dev/null; then
            return
        fi
        sleep 0.05
    done
    fail "console never reached the expected state: $(cat "$scratch/reply")"
}

start_desktop
mkfifo "$scratch/requests"
"$mcp" --attach "$socket" <"$scratch/requests" >"$scratch/replies" &
bridge_pid=$!
exec 3>"$scratch/requests"
request_id=0
request initialize '{"protocolVersion":"2025-11-25","capabilities":{},"clientInfo":{"name":"attach-test","version":"1"}}'
expect '.result.serverInfo.name == "cons32-live"'
printf '%s\n' '{"jsonrpc":"2.0","method":"notifications/initialized"}' >&3

request tools/list '{}'
expect '[.result.tools[].name] | (index("console_read") != null) and (index("machine_pause") != null) and
    (index("video_inspect") != null) and (index("sequencer_state") != null) and (index("profile_start") != null) and
    (index("machine_reset") == null) and (index("sound_measure") == null)'
wait_console '.result.structuredContent.lines | any(.[]; startswith("CONS-32 kernel 0.1.0+")) and any(. == "/>")'
tool task_list
expect '.result.structuredContent.tasks | any(.name == "SHELL")'
tool machine_reset
expect '.result.isError == true'
tool machine_pause
expect '.result.structuredContent.paused == true'
paused_clock=$(jq -er '.result.structuredContent.clocks' "$scratch/reply")
tool video_inspect
expect '.result.structuredContent | .width == 640 and .height == 480 and .frame > 0 and
    (.scene_copper.working.enabled | not) and (.display_copper.effective.enabled | not) and
    (.raster_640.active | not) and (.blitter.busy | not)'
tool sequencer_state
expect '.result.structuredContent | .available == true and (.channels | map(.channel)) == [0, 1, 2, 3] and
    all(.channels[]; length == 21 and (.owns_latch | type) == "boolean")'
seq_state_before=$(jq -cS '.result.structuredContent' "$scratch/reply")
tool sequencer_state '{}'
test "$seq_state_before" = "$(jq -cS '.result.structuredContent' "$scratch/reply")"
tool machine_status
expect ".result.structuredContent | .paused and .clocks == $paused_clock"
tool profile_start '{"mode":"exact"}'
expect ".result.structuredContent | .active and .start_clock == $paused_clock and .dispatches == 0"
tool step_native
expect ".result.structuredContent | .paused and .clocks > $paused_clock"
tool profile_read
expect '.result.structuredContent | .active and .dispatches == 1 and .end_clock > .start_clock'

tool symbol_lookup '{"name":"Print"}'
target=$(jq -er '.result.structuredContent.target | select(. > 0)' "$scratch/reply")
tool breakpoint_set "{\"address\":$target}"
expect ".result.structuredContent.breakpoints | index($target) != null"
tool console_type '{"text":"ls -1\n"}'
expect '.result.structuredContent.queued == 6'
tool machine_resume
expect '.result.structuredContent.paused == false'
break_attempt=0
while [ "$break_attempt" -lt 40 ]; do
    break_attempt=$((break_attempt + 1))
    tool machine_status
    if jq -e '.result.structuredContent.paused == true' "$scratch/reply" >/dev/null; then
        break
    fi
    sleep 0.05
done
expect ".result.structuredContent | .paused and .pc == $target"
break_clock=$(jq -er '.result.structuredContent.clocks' "$scratch/reply")
tool profile_stop
expect ".result.structuredContent | (.active | not) and .dispatches > 1 and .end_clock == $break_clock and
    .leading_clocks + .attributed_clocks + .trailing_clocks == .end_clock - .start_clock"
tool breakpoint_clear "{\"address\":$target}"
expect '.result.structuredContent.breakpoints == []'
tool machine_resume
expect '.result.structuredContent.paused == false'
wait_console '.result.structuredContent.lines | any(. == "/> ls -1") and any(. == "BIN/") and any(. == "/>")'
bin_row=$(jq -er '.result.structuredContent.lines | index("BIN/")' "$scratch/reply")
tool profile_read
expect ".result.structuredContent | (.active | not) and .end_clock == $break_clock"

stop_desktop
[ -f "$scratch/screen.ppm" ] || fail "no desktop framebuffer was exported"
# Match the first glyph in BIN/ against the boot font in the SDL-presented PPM.
od -An -v -tu1 -j $((66 * 16)) -N 16 "$font" | awk '{for (i = 1; i <= NF; i++) print $i}' >"$scratch/glyph"
row=0
while [ "$row" -lt 16 ]; do
    offset=$((15 + (bin_row * 16 + row) * 640 * 3))
    od -An -v -tu1 -j "$offset" -N 24 "$scratch/screen.ppm" |
        awk '{for (i = 1; i <= NF; i++) {
                  lit += $i
                  if (++n % 3 == 0) {bits = 2 * bits + (lit > 0); lit = 0}
              }}
             END {print bits + 0}'
    row=$((row + 1))
done >"$scratch/pixels"
if ! cmp -s "$scratch/glyph" "$scratch/pixels"; then
    diff "$scratch/glyph" "$scratch/pixels" >&2 || true
    fail "the shell listing was missing from desktop framebuffer row $bin_row"
fi

tool console_read
expect '.result.isError == true and (.result.content[0].text | contains("desktop is unavailable"))'
start_desktop --ram-mib 32 --symbols "$kernel_object"
wait_console '.result.structuredContent.lines | any(. == "/>") and all(. != "/> ls -1")'
tool task_list
expect '.result.structuredContent.tasks | any(.name == "SHELL")'
# sched_current is not exported: only the --symbols object names it, in the kernel below the stacks.
tool symbol_lookup '{"name":"sched_current"}'
expect '.result.structuredContent | .shim == 0 and .target >= 16777216 and .target < 31457280'
internal=$(jq -er '.result.structuredContent.target' "$scratch/reply")
tool symbol_lookup "{\"address\":$internal}"
expect '.result.structuredContent | .symbol == "sched_current+0" and .kind == "Kernel"'
tool memory_read '{"address":33554428,"count":1}'
expect '.result.structuredContent.values | length == 1'
tool memory_read '{"address":33554432,"count":1}'
expect '.result.isError == true'
stop_desktop
exec 3>&-
wait "$bridge_pid" || fail "the MCP bridge did not exit cleanly"
bridge_pid=
printf '%s\n' 'attach: SDL console, shared breakpoints, pause/step, reconnect at 32 MiB with symbols passed'

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
