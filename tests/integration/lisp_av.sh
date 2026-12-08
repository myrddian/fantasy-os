#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# Exercise the installed Lisp image, or prepare a warm audiovisual capture disk.
set -eu

mcp=$1
kernel=$2
disk=$3
system_img=$4
capture=${5:-}
legacy_band=${6:-}
band_maker=${7:-}
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
trap 'exit 1' HUP INT TERM

INIT='{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-11-25","capabilities":{},"clientInfo":{"name":"lisp-av-profile","version":"1"}}}
{"jsonrpc":"2.0","method":"notifications/initialized"}'
STEP_CLOCKS=10000000
. "$(dirname "$0")/kernel/session.sh"

form() {
    printf '%s\n' "$1" | fold -w 20 >"$scratch/form"
    while IFS= read -r part; do
        keys "$part"
        clocks 300000
    done <"$scratch/form"
    keys '\n'
    clocks "${2:-$STEP_CLOCKS}"
    screen
}

expect_value() {
    wanted=$(jq -cn --arg value "$3" '$value')
    expect "$1" "$2" "index($wanted) != null"
}

test_live() {
    cp "$system_img" "$scratch/live.img"
    "$disk" "$scratch/live.img" put "$(dirname "$0")/lisp/av_profile.lsp" /LISP/AVWAIT.LSP
    start live
    form 'run lisp --no-debugger --seed /LISP/AVDEMO.LSP /LISP/AVWAIT.LSP' 50000000
    clocks 50000000
    clocks 50000000
    screen
    form '(av-await-probe)' 50000000
    form '(av-start)' 30000000
    clocks 40000000
    call video_inspect
    call sound_inspect
    call sound_measure '{"clocks":1600000}'
    form '(list :repl (+ 19 23))'
    form ':save AV-CAPTURE'
    call video_inspect
    form '(av-stop)' 20000000
    call sound_measure '{"clocks":1600000}'
    form ':quit'
    finish "$scratch/live.img"

    expect_lines 2 'CONS-32 Lisp bootstrap REPL. Type :quit to leave.' 'LISP>'
    expect_value 3 'LISP> (av-await-probe)' '(NIL T T T)'
    expect_value 4 'LISP> (av-start)' '(1 2)'
    expect_value 5 'LISP> (list :repl (+ 19 23))' '(:REPL 42)'
    expect 6 'LISP> :save AV-CAPTURE' 'any(.[]; startswith("Error: storage-condition:"))'
    expect_value 7 'LISP> (av-stop)' '(:GRAPHICS-CLOSED :SOUND-CLOSED)'
    expect_lines 8 'LISP> :quit' '/>' 'exit 0'
    jq -e -s '
        def result($id): .[] | select(.id == $id) | .result.structuredContent;
        (result(2001) | .width == 640 and .height == 480 and .raster_640.active and
            .raster_640.flips > 0) and
        (result(2002) | [.channels[0:4][] | select((.control % 2) == 1)] | length >= 2) and
        (result(2002) | .channels[4].control % 2 == 1 and .channels[4].length == 8 and
            .channels[4].pan == 240) and
        (result(2003) | .frames == 4410 and .nonsilent_frames > 4000 and
            .peak_left > 0 and .peak_left < 32767 and .peak_right > 0 and .peak_right < 32767) and
        (result(2004).raster_640.flips > result(2001).raster_640.flips) and
        (result(2005) | .frames == 4410 and .nonsilent_frames == 0)
    ' "$out" >/dev/null || {
        jq -c 'select(.id >= 2001 and .id <= 2005) |
            {id, state: .result.structuredContent}' "$out" >&2
        fail "expected changing raster and mixed stereo, then silent cleanup"
    }
    echo 'Lisp shared world, responsive REPL, raster and concurrent MOD/effect passed'
}

capture_disk() {
    cp "$system_img" "$scratch/setup.img"
    "$disk" "$scratch/setup.img" mkdir /SYS/LISP
    for slot in A B; do
        "$disk" "$legacy_band" get "/SYS/LISP/WORLD.$slot" "$scratch/WORLD.$slot"
        "$disk" "$scratch/setup.img" put "$scratch/WORLD.$slot" "/SYS/LISP/WORLD.$slot"
    done
    "$disk" "$scratch/setup.img" put "$band_maker" /BIN/AVCAP
    start capture
    form 'run lisp --no-debugger' 50000000
    for tick in 1 2 3; do clocks 50000000; done
    screen
    form '(band-answer)'
    form ':save BAND-ENTRY' 50000000
    clocks 50000000
    screen
    form ':quit'
    form 'run AVCAP' 50000000
    for tick in 1 2 3; do clocks 50000000; done
    screen
    finish "$scratch/setup.img" "$scratch/warm.img"

    expect_lines 2 'Lisp band restored: /SYS/LISP/WORLD.B generation 2' 'LISP>' \
        'CONS-32 Lisp warm REPL. Type :quit to leave.'
    expect_value 3 'LISP> (band-answer)' '73'
    expect_lines 5 'LISP> :save BAND-ENTRY' 'LISP>' \
        'Lisp band saved: /SYS/LISP/WORLD.A generation 3'
    expect_lines 6 'LISP> :quit' '/>' 'exit 0'
    expect 8 '/> run AVCAP' '
        index("Lisp band saved: /SYS/LISP/WORLD.B generation 4") != null and
        index("exit 0") != null'
    printf '%s\n' 'SESSION=/BIN/LISP' >"$scratch/boot.cfg"
    "$disk" "$scratch/warm.img" write "$scratch/boot.cfg" /SYS/BOOT.CFG

    start warm
    for tick in 1 2 3 4; do clocks 50000000; done
    screen
    call video_inspect
    call sound_measure '{"clocks":1600000}'
    finish "$scratch/warm.img"
    expect 1 'Lisp band restored: /SYS/LISP/WORLD.B generation 4' 'index("LISP>") != null'
    jq -e -s '
        def result($id): .[] | select(.id == $id) | .result.structuredContent;
        (result(2001) | .raster_640.active and .raster_640.flips > 0) and
        (result(2002) | .frames == 4410 and .nonsilent_frames > 4000 and
            .peak_left > 0 and .peak_left < 32767 and .peak_right > 0 and .peak_right < 32767)
    ' "$out" >/dev/null || fail "warm Lisp did not reopen graphics and stereo output"
    mv "$scratch/warm.img" "$capture"
    echo 'Lisp native warm entry saved and restored on the system disk'
}

if [ -n "$capture" ]; then
    capture_disk
else
    test_live
fi

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
