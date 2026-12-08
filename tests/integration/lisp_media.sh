#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# Exercise the public Lisp modules installed on the system disk.
set -eu

mcp=$1
kernel=$2
disk=$3
system_img=$4
mode=${5:-seed}
schedule_backend=${6:-sequencer}
fault_helper=${7:-}
here=$(dirname "$0")
scratch=$(mktemp -d)
pid=
cleanup() {
    if [ -n "$pid" ]; then
        kill "$pid" 2>/dev/null || :
        wait "$pid" 2>/dev/null || :
    fi
    rm -rf "$scratch"
}
trap cleanup EXIT
trap 'exit 1' HUP INT TERM

fail() {
    echo "Lisp media: $*" >&2
    exit 1
}

request() {
    id=$((id + 1))
    printf '{"jsonrpc":"2.0","id":%s,"method":"%s","params":%s}\n' "$id" "$1" "$2" >&3
    IFS= read -r response <&4 || fail "MCP closed during $1"
    printf '%s\n' "$response" | jq -e '.error == null and (.result.isError // false) == false' >/dev/null ||
        fail "$1 $2: $response"
}

tool() {
    arguments=${2-'{}'}
    request tools/call "{\"name\":\"$1\",\"arguments\":$arguments}"
}

advance() {
    tool run_until "{\"clocks\":${1:-10000000}}"
}

console() {
    tool console_read
    screen=$(printf '%s\n' "$response" | jq -r '.result.structuredContent.lines[] | select(length > 0)')
}

# Await the completed command instead of feeding later input while its evaluation is still busy.
form() {
    typed=$1
    prompt=$2
    remaining=${3:-25}
    jq -cn --arg text "$typed" 'range(0; ($text | length); 24) as $i | {text: $text[$i:$i+24]}' >"$scratch/keys"
    while IFS= read -r part; do
        tool console_type "$part"
        advance 400000
    done <"$scratch/keys"
    tool console_type '{"text":"\n"}'
    while [ "$remaining" -gt 0 ]; do
        advance
        console
        transcript=$(printf '%s\n' "$screen" | awk -v cmd="$typed" '
            ($0 == "LISP> " cmd || $0 == "/> " cmd) { seen=1; output=""; next }
            seen { output=output $0 "\n" }
            END { printf "%s", output }')
        if printf '%s\n' "$transcript" | grep -q '^Error: '; then
            fail "$typed: $transcript"
        fi
        if [ -n "$transcript" ] && [ "$(printf '%s\n' "$transcript" | tail -n 1)" = "$prompt" ]; then
            return
        fi
        remaining=$((remaining - 1))
    done
    fail "expected $prompt after $typed, console was:
$screen"
}

expect_text() {
    printf '%s\n' "$transcript" | grep -Fqx -- "$1" || fail "$typed: expected $1, got $transcript"
}

expect_device() {
    printf '%s\n' "$response" | jq -e ".result.structuredContent | $1" >/dev/null ||
        fail "after $typed: expected $1, got $response"
}

run_lisp() {
    advance 50000000
    advance 10000000
    if [ -n "$fault_helper" ] && [ "$schedule_backend" = sequencer ]; then
        form 'run /BIN/SNDFAULT &' '/>'
        printf '%s\n' "$transcript" | grep -Eq '^task [0-9]+ started$' ||
            fail "sample terminal-wake helper did not start: $transcript"
    fi
    if [ "$mode" = native ]; then
        form 'run lisp --repl /LISP/GFX.LSP /LISP/SND.LSP /LISP/CONTROL.LSP /LISP/C.LSP' 'LISP>' 65
        expect_text 'CONS-32 Lisp native REPL. Type :quit to leave.'
    else
        form 'run lisp --seed' 'LISP>'
        expect_text 'CONS-32 Lisp bootstrap REPL. Type :quit to leave.'
    fi
}

test_native() {
    form ':compile /LISP/MEDIA-CLIENT.LSP' 'LISP>' 150
    form '(gfx-open :buffered-640 :text-overlay)' 'LISP>'
    form '(gfx-palette-set 12 16711680)' 'LISP>'
    form '(media-native-client)' 'LISP>'
    expect_text '(16711680 167392)'
    form '(gfx-close)' 'LISP>'
    echo 'Lisp media: real guest-compiled client used both installed modules'
}

observe() {
    tool "$@"
    printf '%s\n' "$response" >>"$scratch/observations"
}

test_seed() {
    form ':load /LISP/GFX.LSP' 'LISP>'
    form ':load /LISP/SND.LSP' 'LISP>'
    form ':load /LISP/TESTGFX.LSP' 'LISP>'
    form ':load /LISP/TESTSND.LSP' 'LISP>'
    observe video_inspect
    observe sound_measure '{"clocks":1000000}'
    form '(gfx-open)' 'LISP>'
    form '(gfx-present)' 'LISP>'
    observe video_inspect
    form '(gfx-close)' 'LISP>'
    form '(media-gfx-draw)' 'LISP>'
    expect_text '65280'
    form "(%join (%spawn #'media-gfx-peer-rejected))" 'LISP>'
    expect_text '-6'
    form '(media-snd-start)' 'LISP>'
    for attempt in 1 2 3 4 5; do
        advance 20000000
        form '*media-snd-ready*' 'LISP>'
        if printf '%s\n' "$transcript" | grep -Fxq T; then break; fi
    done
    expect_text 'T'
    form '(media-snd-busy)' 'LISP>'
    expect_text ':SOUND-BUSY'
    observe video_inspect
    observe sound_measure '{"clocks":1600000}'
    form '(+ 19 23)' 'LISP>'
    expect_text '42'
    form '(media-snd-stop)' 'LISP>'
    expect_text ':SOUND-CLOSED'
    observe sound_measure '{"clocks":1600000}'
    form '(gfx-close)' 'LISP>'
    form '(media-gfx-cleanup)' 'LISP>'
    expect_text '42'
    form '(media-gfx-reopen)' 'LISP>'
    expect_text '42'
    form '(media-snd-probe)' 'LISP>'
    expect_text '(:GAIN-REJECTED :UNWOUND :RANGE-REJECTED 3 167392 65536)'
    jq -e -s '
        map(.result.structuredContent) as $r |
        ($r[0] | (.raster_640.active or .raster_1024.active) | not) and
        ($r[1].nonsilent_frames == 0) and
        ($r[2] | .width == 1024 and .height == 768 and .raster_1024.active) and
        ($r[3] | .raster_640.active and .raster_640.flips > 0) and
        ($r[4] | .frames == 4410 and .nonsilent_frames > 4000 and .peak_left > 0 and .peak_right > 0) and
        ($r[5] | .frames == 4410 and .nonsilent_frames == 0)
    ' "$scratch/observations" >/dev/null || fail "unexpected video or audio: $(cat "$scratch/observations")"
    echo 'Lisp media: packaged modules, default raster, peer ownership, concurrent stereo and cleanup passed'
}

test_schedule() {
    if [ "$mode" = native ]; then
        form ':compile /LISP/MEDIAOPS.LSP' 'LISP>' 150
        form '(gfx-open :buffered-640 :text-overlay)' 'LISP>'
        form '(gfx-palette-set 40 65280)' 'LISP>'
        form '(gfx-fill 24 176 64 32 40)' 'LISP>'
        form '(media-schedule-flip)' 'LISP>'
        form '(snd-open)' 'LISP>'
        form '(media-schedule-start-effect 35000)' 'LISP>'
        expect_text '#<DEVICE-HANDLE>'
        form '(snd-update)' 'LISP>'
    else
        form ':load /LISP/MEDIAOPS.LSP' 'LISP>'
        form ':load /LISP/SCHEDULE.LSP' 'LISP>'
        form '(media-schedule-present)' 'LISP>'
        expect_text '65280'
        form '(media-schedule-open)' 'LISP>'
        expect_text ':ARMED'
        form "(%join (%spawn #'media-schedule-reject-peer))" 'LISP>'
        expect_text '-6'
    fi
    tool video_inspect
    expect_device '.raster_640.active and .raster_640.flips > 0'
    tool sound_inspect
    expect_device '.voices[0].freq == 12000 and (.voices[0].control % 2) == 1'
    advance 50000000
    advance 50000000
    tool sound_inspect
    if [ "$schedule_backend" = sequencer ]; then
        expect_device '.voices[0].freq == 35000'
    else
        expect_device '.voices[0].freq == 12000'
    fi
    tool sound_measure '{"clocks":1600000}'
    expect_device '.frames == 4410 and .nonsilent_frames > 4000 and .peak_left > 0 and .peak_right > 0'
    form '(snd-update)' 'LISP>'
    tool sound_inspect
    expect_device '.voices[0].freq == 35000'
    if [ "$mode" = native ]; then
        form '(snd-close)' 'LISP>'
    else
        form '(media-schedule-close)' 'LISP>'
        expect_text ':CLOSED'
        form '(media-schedule-unwind)' 'LISP>'
        expect_text ':CANCELLED'
    fi
    advance 50000000
    advance 50000000
    tool sound_inspect
    expect_device '.voices[0].freq != 42000 and .voices[0].control == 0'
    tool sound_measure '{"clocks":1600000}'
    expect_device '.frames == 4410 and .nonsilent_frames == 0'
    form '(gfx-close)' 'LISP>'
    echo "Lisp media: $mode timed sound, presentation and cleanup with $schedule_backend backend passed"
}

test_sample_clip() {
    form '(snd-open)' 'LISP>'
    if [ "$mode" = native ]; then
        form '(defparameter *clip-pcm* (make-byte-vector 8))' 'LISP>'
        form '(%byte-set *clip-pcm* 0 112)' 'LISP>'
        form '(defparameter *clip-sample* (snd-upload-pcm *clip-pcm*))' 'LISP>'
        form '(media-clip-native-arm *clip-sample*)' 'LISP>'
        expect_text '#<DEVICE-HANDLE>'
        form '(snd-update)' 'LISP>'
    else
        form ':load /LISP/CLIP.LSP' 'LISP>'
        form '(defparameter *clip-state* (media-clip-arm))' 'LISP>'
    fi
    tool sound_inspect
    expect_device '.channels[0] | .rate == 65536 and .position == 8 and .control == 0'
    advance 50000000
    advance 50000000
    if [ "$schedule_backend" != sequencer ]; then
        tool sound_inspect
        expect_device '.channels[0] | .rate == 65536 and .control == 0'
        form '(snd-service)' 'LISP>'
    fi
    tool sound_inspect
    expect_device '.channels[0] | .rate == 0 and .volume == 192 and .pan == 220 and
        .position == 0 and .control == 1'
    tool sound_measure '{"clocks":1600000}'
    expect_device '.nonsilent_frames == 4410 and .peak_right > .peak_left and .peak_left > 0'
    advance 40000000
    advance 40000000
    advance 40000000
    if [ "$schedule_backend" = sequencer ]; then
        tool sound_inspect
        expect_device '.channels[0].control == 0'
    fi
    form '(snd-service)' 'LISP>'
    if [ "$mode" = native ]; then
        form '(snd-free-sample *clip-sample*)' 'LISP>'
        expect_text 'T'
    else
        form '(snd-free-sample (aref *clip-state* 0))' 'LISP>'
        expect_text 'T'
        form '(setq *clip-state* nil)' 'LISP>'
        form '(media-clip-guards)' 'LISP>'
        expect_text '(:SHAPE :SCHEDULE :HANDLE :RETIRED)'
    fi
    form '(snd-close)' 'LISP>'
    tool sound_measure '{"clocks":1600000}'
    expect_device '.nonsilent_frames == 0'
    echo "Lisp media: $mode sample clip automation, retrigger and release passed"
}

test_sample_terminal_wake() {
    form '(snd-open)' 'LISP>'
    form '(defparameter *fault-sample* (snd-upload-pcm (make-byte-vector 8)))' 'LISP>'
    form '(media-clip-fault-arm *fault-sample*)' 'LISP>'
    expect_text '#<DEVICE-HANDLE>'
    form '(snd-update)' 'LISP>'
    tool sequencer_state
    expect_device 'any(.channels[]; .authority == 65537 and .state == 4 and .progress == 0)'

    # With only the final STOP as its deadline, the old await cannot return in this window.
    form '(snd-service)' 'LISP>' 5
    expect_text 'T'
    tool sequencer_state
    expect_device 'any(.channels[]; .authority == 65537 and .state == 10 and .progress == 1)'
    tool sound_inspect
    expect_device '.channels[0] | .volume == 201 and .pan == 128'

    # The following await services the uncommitted pan at its original scalar deadline.
    form '(snd-service)' 'LISP>' 8
    expect_text 'T'
    tool sound_inspect
    expect_device '.channels[0] | .volume == 201 and .pan == 231'
    form '(snd-close)' 'LISP>'
    echo "Lisp media: $mode sample clip resumed after early sequencer cancellation"
}

cp "$system_img" "$scratch/media.img"
"$disk" "$scratch/media.img" put "$here/lisp/media-schedule-calls.lsp" /LISP/MEDIAOPS.LSP
"$disk" "$scratch/media.img" put "$here/lisp/media-schedule.lsp" /LISP/SCHEDULE.LSP
if [ -n "$fault_helper" ] && [ "$schedule_backend" = sequencer ]; then
    "$disk" "$scratch/media.img" put "$fault_helper" /BIN/SNDFAULT
fi
if [ "$mode" = native ]; then
    # Use the installed compiler bytes under a shorter path to fit the guest shell input limit.
    "$disk" "$scratch/media.img" get /LISP/COMPILER.LSP "$scratch/compiler.lsp"
    "$disk" "$scratch/media.img" put "$scratch/compiler.lsp" /LISP/C.LSP
    printf '%s\n' '(defun media-native-client () (list (gfx-palette-get 12) (snd-note-frequency 69)))' \
        >"$scratch/native.lsp"
    "$disk" "$scratch/media.img" put "$scratch/native.lsp" /LISP/MEDIA-CLIENT.LSP
else
    "$disk" "$scratch/media.img" put "$here/lisp/media-gfx.lsp" /LISP/TESTGFX.LSP
    "$disk" "$scratch/media.img" put "$here/lisp/media-snd.lsp" /LISP/TESTSND.LSP
    "$disk" "$scratch/media.img" put "$here/lisp/media-sample-clip.lsp" /LISP/CLIP.LSP
fi
mkfifo "$scratch/in" "$scratch/out"
"$mcp" "$kernel" --disk "$scratch/media.img" <"$scratch/in" >"$scratch/out" &
pid=$!
exec 3>"$scratch/in" 4<"$scratch/out"
id=0
request initialize '{"protocolVersion":"2025-11-25","capabilities":{},"clientInfo":{"name":"lisp-media","version":"1"}}'
printf '%s\n' '{"jsonrpc":"2.0","method":"notifications/initialized"}' >&3
run_lisp
if [ "$mode" = native ]; then
    test_native
else
    test_seed
fi
test_schedule
test_sample_clip
if [ -n "$fault_helper" ] && [ "$schedule_backend" = sequencer ]; then
    test_sample_terminal_wake
fi
form ':quit' '/>'
expect_text 'exit 0'
if [ -n "$fault_helper" ] && [ "$schedule_backend" = sequencer ]; then
    tool task_list
    expect_device 'all(.tasks[]; .name != "SNDFAULT" and .name != "SNDSTOP")'
fi
exec 3>&- 4<&-
wait "$pid"
pid=

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
