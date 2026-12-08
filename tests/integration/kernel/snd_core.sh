#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# Usage: snd_core.sh MCP KERNEL CC LD DISK-TOOL SYSTEM-IMG LIBC LIBSND
set -eu

mcp=$1
kernel=$2
cc=$(cd "$(dirname "$3")" && pwd)/$(basename "$3")
ld=$(cd "$(dirname "$4")" && pwd)/$(basename "$4")
disk_tool=$5
system_img=$6
libc=$(cd "$(dirname "$7")" && pwd)/$(basename "$7")
libsnd=$(cd "$(dirname "$8")" && pwd)/$(basename "$8")
here=$(cd "$(dirname "$0")" && pwd)
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
trap 'exit 1' HUP INT TERM

INIT='{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-11-25","capabilities":{},"clientInfo":{"name":"libsnd-test","version":"1"}}}
{"jsonrpc":"2.0","method":"notifications/initialized"}'
STEP_CLOCKS=10000000

# shellcheck source=tests/integration/kernel/session.sh
. "$here/session.sh"

command_pieces() {
    printf '%s\n' "$1" | fold -w 24 >"$scratch/command"
    while IFS= read -r piece; do
        keys "$piece"
        clocks "$STEP_CLOCKS"
    done <"$scratch/command"
    keys '\n'
    clocks 50000000
    clocks 50000000
    clocks 50000000
    screen
}

fixture=tests/integration/kernel/snd-core
"$cc" --compile-all -c -I kernel/include "$fixture/fixture.c" \
    "$fixture/samples.c" "$fixture/voices.c" -o "$scratch/fixture.o"
"$ld" --libc "$libc" -o "$scratch/CSOUND" "$scratch/fixture.o" "$libsnd"
"$cc" -c "$here/snd-core/client.HC" -o "$scratch/client.o"
"$ld" --libc "$libc" -o "$scratch/HSOUND" "$scratch/client.o" "$libsnd"

cp "$system_img" "$scratch/snd.img"
"$disk_tool" "$scratch/snd.img" get /SYS/LIB/LIBSND.O "$scratch/installed.o"
cmp "$libsnd" "$scratch/installed.o" || fail "installed LIBSND differs from host object"
"$disk_tool" "$scratch/snd.img" mkdir /SND
"$disk_tool" "$scratch/snd.img" put "$scratch/CSOUND" /SND/CSOUND
"$disk_tool" "$scratch/snd.img" put "$here/snd-core/client.HC" /SND/client.HC

start snd
cmd 'cd /SND'
command_pieces 'run CC -c client.HC'
command_pieces 'run LD -o HSOUND client.o /SYS/LIB/LIBSND.O'
cmd 'run ./HSOUND' 25000000
cmd 'run ./CSOUND' 50000000
keys 'run ./CSOUND lifecycle\n'
clocks 50000000
# The fixture loads a second copy of LIBSND for each of three child tasks.
clocks 50000000
# Allow the linked synth clip code and state to finish loading in the child runs.
clocks 10000000
screen
cmd 'run ./CSOUND hold &' 35000000
call sound_inspect
call sound_measure '{"clocks":16000000}'
finish "$scratch/snd.img" "$scratch/snd-out.img"

expect_lines 1 '/> cd /SND' '/SND>'
expect_lines 2 '/SND> run CC -c client.HC' '/SND>' 'exit 0'
expect_lines 3 '/SND> run LD -o HSOUND client.o /SYS/LIB/LIBSND.O' '/SND>' 'exit 0'
expect_lines 4 '/SND> run ./HSOUND' '/SND>' 'exit 79'
expect_lines 5 '/SND> run ./CSOUND' '/SND>' 'exit 77'
expect 6 '/SND> run ./CSOUND lifecycle' '
    any(.[]; startswith("TRAP task ") and contains("reason 12")) and any(.[]; . == "exit 78")'
jq -e -s '
    (map(select(.id == 2001))[0].result.structuredContent) as $sound |
    ($sound.channels[0] | .control == 1 and .rate == 65536 and .pan == 0) and
    ($sound.voices[0] | .control == 65 and .freq == 167392 and .pan == 255 and .env == 255) and
    (map(select(.id == 2002))[0].result.structuredContent |
        .frames == 44100 and .nonsilent_frames == 44100 and
        .peak_left > 0 and .peak_left < 32767 and .peak_right > 0 and .peak_right < 32767)
' "$out" >/dev/null || fail "LIBSND did not produce the expected guest stereo playback"
for output in client.o HSOUND; do
    "$disk_tool" "$scratch/snd-out.img" get "/SND/$output" "$scratch/guest-$output"
    cmp "$scratch/$output" "$scratch/guest-$output" || fail "guest $output differs from the host build"
done

echo "libsnd: guest C and HolyC32, sample arena, voices, task cleanup and stereo playback passed"

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
