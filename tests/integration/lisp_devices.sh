#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# Usage: lisp_devices.sh MCP KERNEL DISK-TOOL DEVICE-DISK [LEGACY-BAND-DISK]
set -eu

mcp=$1
kernel=$2
disk=$3
system_img=$4
legacy_band=${5:-}
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
trap 'exit 1' HUP INT TERM

INIT='{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-11-25","capabilities":{},"clientInfo":{"name":"lisp-device-test","version":"1"}}}
{"jsonrpc":"2.0","method":"notifications/initialized"}'
STEP_CLOCKS=3000000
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

launch() {
    form "$1" 50000000
    clocks 50000000
    clocks 50000000
    screen
}

expect_value() {
    wanted=$(jq -cn --arg value "$3" '$value')
    expect "$1" "$2" "index($wanted) != null"
}

test_seed() {
    cp "$system_img" "$scratch/seed.img"
    cat >"$scratch/probe.lsp" <<'LISP'
(defun check-av-lease ()
  (handler-case (device-call :gfx-palette-get 20)
    (device-error (condition) (aref (condition-fields condition) 1))))
LISP
    "$disk" "$scratch/seed.img" put "$scratch/probe.lsp" /LISP/DEVTEST.LSP
    start seed
    launch 'run lispav --no-debugger --seed'
    form '(device-call :gfx-open 0 0)'
    form '(device-call :gfx-palette-set 4 16711680)'
    form '(device-call :gfx-fill 0 0 24 24 4)'
    form '(device-call :gfx-present)'
    call video_inspect
    form '(setq bitmap (device-call :gfx-bitmap-alloc 8 8))'
    form '(setq bytes (make-byte-vector 72))'
    form '(device-call :gfx-bitmap-upload bitmap (vector bytes 1 64) 8)'
    form '(device-call :gfx-bitmap-upload bitmap (vector bytes 10 64) 8)'
    form '(device-call :gfx-bitmap-free bitmap)'
    form '(device-call :gfx-bitmap-free bitmap)'
    form '(device-call :gfx-damage-add (vector 1 2 4 8))'
    form '(aref (device-call :gfx-damage-read (vector bytes 1 16)) 0)'
    form '(list (byte-ref bytes 0) (byte-ref bytes 10) (byte-ref bytes 14))'
    form '(device-call :gfx-copper-begin 1)'
    form '(device-call :gfx-copper-move 4 260 16711680)'
    form '(numberp (device-call :gfx-copper-commit))'
    form '(numberp (device-call :gfx-copper-disable 1))'
    form '(device-call :gfx-close)'
    keys ':load /LISP/DEVTEST.LSP\n'
    clocks 5000000
    form ':load /LISP/AVDEMO.LSP' 10000000
    form '(av-start)' 10000000
    clocks 50000000
    clocks 50000000
    call video_inspect
    call sound_measure '{"clocks":1600000}'
    form '(list :repl (+ 19 23) (check-av-lease))' 50000000
    form '(av-stop)' 50000000
    call sound_measure '{"clocks":1600000}'
    form ':quit'
    finish "$scratch/seed.img"

    expect_lines 2 'CONS-32 Lisp bootstrap REPL. Type :quit to leave.' 'LISP>'
    expect_value 3 'LISP> (device-call :gfx-open 0 0)' 'T'
    expect_value 5 'LISP> (device-call :gfx-fill 0 0 24 24 4)' 'T'
    expect_value 6 'LISP> (device-call :gfx-present)' '1'
    expect_value 7 'LISP> (setq bitmap (device-call :gfx-bitmap-alloc 8 8))' '#<DEVICE-HANDLE>'
    expect_value 9 'LISP> (device-call :gfx-bitmap-upload bitmap (vector bytes 1 64) 8)' 'T'
    expect_value 10 'LISP> (device-call :gfx-bitmap-upload bitmap (vector bytes 10 64) 8)' \
        'Error: type-error: invalid device argument, slice, or handle'
    expect_value 11 'LISP> (device-call :gfx-bitmap-free bitmap)' 'T'
    expect_value 12 'LISP> (device-call :gfx-bitmap-free bitmap)' \
        'Error: type-error: invalid device argument, slice, or handle'
    expect_value 14 'LISP> (aref (device-call :gfx-damage-read (vector bytes 1 16)) 0)' '1'
    expect_value 15 'LISP> (list (byte-ref bytes 0) (byte-ref bytes 10) (byte-ref bytes 14))' '(0 4 3)'
    expect_value 18 'LISP> (numberp (device-call :gfx-copper-commit))' 'T'
    expect_value 19 'LISP> (numberp (device-call :gfx-copper-disable 1))' 'T'
    expect_value 20 'LISP> (device-call :gfx-close)' 'T'
    expect_value 22 'LISP> (av-start)' '(1 2)'
    expect_value 23 'LISP> (list :repl (+ 19 23) (check-av-lease))' '(:REPL 42 -6)'
    expect_value 24 'LISP> (av-stop)' '(:GRAPHICS-CLOSED :SOUND-CLOSED)'
    expect_lines 25 'LISP> :quit' '/>' 'exit 0'
    jq -e -s '
        def result($id): .[] | select(.id == $id) | .result.structuredContent;
        (result(2001) | .width == 1024 and .height == 768 and .raster_1024.active and
                         .raster_1024.flips == 1) and
        (result(2002) | .width == 640 and .height == 480 and .raster_640.active and
                         .raster_640.flips > 0) and
        (result(2003) | .frames == 4410 and .nonsilent_frames > 4000 and
                         .peak_left > 0 and .peak_left < 32767 and
                         .peak_right > 0 and .peak_right < 32767) and
        (result(2004) | .frames == 4410 and .nonsilent_frames == 0)
    ' "$out" >/dev/null || fail "expected live stereo during the demo and silence after cleanup"
}

test_native() {
    cp "$system_img" "$scratch/native.img"
    printf '%s\n' '(defun av-native (x) (+ x (device-call :snd-voice-freq-note 69)))' \
        >"$scratch/native.lsp"
    "$disk" "$scratch/native.img" put "$scratch/native.lsp" /LISP/AVNATIVE.LSP

    start native
    form 'run lispav --no-debugger /LISP/CONTROL.LSP /LISP/COMPILER.LSP' 50000000
    for tick in 1 2 3 4 5 6 7 8 9 10 11 12; do clocks 50000000; done
    screen
    form ':compile /LISP/AVNATIVE.LSP' 50000000
    for tick in 1 2 3 4 5 6 7 8 9 10 11 12; do clocks 50000000; done
    form '(av-native 2)' 10000000
    finish "$scratch/native.img"
    expect_lines 2 'CONS-32 Lisp native REPL. Type :quit to leave.' 'LISP>'
    expect_value 4 'LISP> (av-native 2)' '167394'
}

test_band() {
    cp "$legacy_band" "$scratch/band.img"
    "$disk" "$scratch/band.img" put "$scratch/lispav" /BIN/LISPAV
    printf 'SESSION=/BIN/SHELL\n' >"$scratch/boot.cfg"
    "$disk" "$scratch/band.img" write "$scratch/boot.cfg" /SYS/BOOT.CFG

    start band
    launch 'run lispav --no-debugger'
    form '(band-answer)'
    form '(device-call :snd-init)'
    form '(setq voice (vector 12000 0 32 0 225 120 100 0))'
    form '(setq steps (vector (vector 0 12000 120 1) (vector 70000000 12000 120 0)))'
    form '(setq effect (device-call :snd-effect-synth voice steps 0))'
    form '(device-call :snd-update)'
    form ':save BAND-ENTRY'
    form '(device-call :snd-shutdown)'
    form '(setq effect nil)'
    form '(device-call :gfx-open 0 0)'
    form '(setq bitmap (device-call :gfx-bitmap-alloc 8 8))'
    form '(device-call :gfx-bitmap-free bitmap)'
    form '(device-call :gfx-close)'
    form ':save BAND-ENTRY' 30000000
    form '(setq bitmap nil)'
    form ':save BAND-ENTRY' 50000000
    clocks 50000000
    screen
    form ':quit'
    launch 'run lispav --no-debugger'
    form '(band-answer)'
    finish "$scratch/band.img" "$scratch/saved.img"
    expect_lines 2 'Lisp band restored: /SYS/LISP/WORLD.B generation 2' 'LISP>' \
        'CONS-32 Lisp warm REPL. Type :quit to leave.'
    expect_value 3 'LISP> (band-answer)' '73'
    expect_value 7 'LISP> (setq effect (device-call :snd-effect-synth voice steps 0))' '#<DEVICE-HANDLE>'
    expect_value 8 'LISP> (device-call :snd-update)' 'T'
    expect_value 9 'LISP> :save BAND-ENTRY' \
        'Error: storage-condition: close the device sessions before saving'
    expect_value 10 'LISP> (device-call :snd-shutdown)' 'T'
    expect_value 16 'LISP> :save BAND-ENTRY' \
        'Error: storage-condition: world reaches an unsaveable device handle'
    expect_value 19 'LISP> :save BAND-ENTRY' 'Lisp band saved: /SYS/LISP/WORLD.A generation 3'
    expect_lines 22 'Lisp band restored: /SYS/LISP/WORLD.A generation 3' 'LISP>' \
        'CONS-32 Lisp warm REPL. Type :quit to leave.'
    expect_value 23 'LISP> (band-answer)' '73'
}

if [ -n "$legacy_band" ]; then
    "$disk" "$system_img" get /BIN/LISPAV "$scratch/lispav"
    test_band
    echo 'lisp devices: legacy band, transient-handle rejection and clean resave passed'
else
    test_seed
    test_native
    echo 'lisp devices: typed guest seed and native calls, concurrent graphics and stereo passed'
fi

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
