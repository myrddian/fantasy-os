#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# Usage: sound_kernel.sh MCP KERNEL SYSTEM-IMG DISK-TOOL
set -eu

mcp=$1
kernel=$2
disk=$3
disk_tool=$4
scratch=$(mktemp -d)
server=
trap '[ -z "$server" ] || kill "$server" 2>/dev/null || :; rm -rf "$scratch"' EXIT
trap 'exit 1' HUP INT TERM

fail() {
    echo "sound kernel: $*" >&2
    exit 1
}

# Test a second file that exceeds the TaskRun heap and spans more than one upload chunk.
# Its only note is on channel 7, starting 512 bytes into the second chunk (effect 982).
large_mod() {
    cp "$disk" "$scratch/sound.img"
    dd if=/dev/zero of="$scratch/large.mod" bs=1 count=0 seek=68668 2>/dev/null
    printf '\200\000\000\100' | dd of="$scratch/large.mod" bs=1 seek=42 conv=notrunc 2>/dev/null
    printf '\001' | dd of="$scratch/large.mod" bs=1 seek=950 conv=notrunc 2>/dev/null
    printf '8CHN' | dd of="$scratch/large.mod" bs=1 seek=1080 conv=notrunc 2>/dev/null
    printf '\001\254\031\202' | dd of="$scratch/large.mod" bs=1 seek=1112 conv=notrunc 2>/dev/null
    LC_ALL=C awk 'BEGIN { for (i = 0; i < 16128; i++) printf "%c%c", 127, 128 }' |
        dd of="$scratch/large.mod" bs=1 seek=36412 conv=notrunc 2>/dev/null
    "$disk_tool" "$scratch/sound.img" put "$scratch/large.mod" /MUSIC/LARGE.MOD
}

start() {
    mkfifo "$scratch/in" "$scratch/out"
    "$mcp" --disk "$scratch/sound.img" "$kernel" <"$scratch/in" >"$scratch/out" &
    server=$!
    exec 3>"$scratch/in" 4<"$scratch/out"
    printf '%s\n' \
        '{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-11-25","capabilities":{},"clientInfo":{"name":"sound-test","version":"1"}}}' \
        '{"jsonrpc":"2.0","method":"notifications/initialized"}' >&3
    IFS= read -r line <&4 || fail "initializing MCP"
}

call() {
    args=${2:-'{}'}
    printf '{"jsonrpc":"2.0","id":2,"method":"tools/call","params":{"name":"%s","arguments":%s}}\n' \
        "$1" "$args" >&3
    IFS= read -r line <&4 || fail "reading $1"
    reply=$(printf '%s\n' "$line" | jq -ec 'select(.result.isError == false).result.structuredContent') ||
        fail "$1 failed: $line"
}

check() {
    printf '%s\n' "$reply" | jq -e "$1" >/dev/null || fail "$2: $reply"
}

clocks() {
    call run_until "{\"clocks\":$1}"
    check '.stop == "Budget"' "kernel stopped"
}

type_text() {
    call console_type "$(jq -nc --arg text "$1" '{text:$text}')"
}

command_line() {
    type_text "$(printf '%s\r' "$1")"
    clocks 2500000
}

prompt_mod() {
    command_line 'run modplay'
    clocks 20000000
    call console_read
    check 'any(.lines[]; . == "MOD path [/MUSIC/TEST.MOD]:")' "MOD path prompt"
}

inspect() {
    call sound_inspect
}

STOPPED='all(.channels[]; (.control % 2) == 0) and all(.voices[]; (.control % 2) == 0)'

await_sound() {
    tries=0
    while [ "$tries" -lt "$2" ]; do
        inspect
        if printf '%s\n' "$reply" | jq -e "$1" >/dev/null; then
            return
        fi
        clocks "${3:-80000}"
        tries=$((tries + 1))
    done
    call console_read
    fail "waiting for sound: $reply"
}

task_id() {
    call task_list
    id=$(printf '%s\n' "$reply" | jq -er --arg name "$1" '.tasks[] | select(.name == $name).id') ||
        fail "$1 task is absent: $reply"
}

large_mod
start
clocks 50000000 # Packed boot through the shell prompt
clocks 10000000
inspect
cold=$reply
prompt_mod
command_line '/README.TXT'
call console_read
check 'any(.lines[]; . == "modplay: invalid or truncated MOD")' "bad file was accepted"
inspect
[ "$cold" = "$reply" ] || fail "bad file changed the sound device"

prompt_mod
type_text "$(printf '\r')"
await_sound 'all(.channels[0:4][]; .control == 1)' 300
check '[.channels[0:4][].rate] == [12315,24630,16471,18494] and
       [.channels[0:4][].pan] == [64,192,192,64]' "first row pitches or panning"
call sound_measure '{"clocks":16000000}'
check '.frames == 44100 and .nonsilent_frames > 40000 and
       .peak_left > 0 and .peak_left < 32767 and .peak_right > 0 and .peak_right < 32767' "MOD stereo output or clipping"
type_text "$(printf '\003')"
clocks 1000000
inspect
check "$STOPPED" "Ctrl-C left sound on"

command_line 'run synth &'
await_sound '(.voices[5].control / 2 | floor % 2) == 1 and .globals.filter_mode == 1' 40 500000
cutoff=$(printf '%s\n' "$reply" | jq '.globals.filter_cutoff')
clocks 4000000
inspect
check ".globals.filter_cutoff != $cutoff" "filter did not sweep"
call sound_measure '{"clocks":16000000}'
check '.nonsilent_frames > 40000 and .peak_left > 0 and .peak_right > 0' "synth stereo output"
task_id SYNTH
synth_id=$id
command_line 'run modplay &'
clocks 20000000
call console_read
check 'any(.lines[]; endswith("modplay: sound device busy"))' "device claim"
command_line "kill $synth_id"
inspect
check "$STOPPED" "killing synth left a gate on"
call sound_measure '{"clocks":100000}'
check '.nonsilent_frames == 0' "terminated synth still audible"

command_line 'run modplay &'
await_sound 'all(.channels[0:4][]; .control == 1)' 300
task_id MODPLAY
command_line "kill $id"
inspect
check "$STOPPED" "killing MOD player left a channel on"

command_line 'run copper'
await_sound 'all(.channels[0:4][]; .control == 1)' 300
task_id COPPER
type_text "$(printf '\003')"
clocks 1000000
inspect
check "$STOPPED" "Copper Steps Ctrl-C left sound on"

prompt_mod
type_text "$(printf '/MUSIC/LARGE.MOD\r')"
await_sound '.channels[7].control == 1' 80 1000000
check '.channels[7] | .start == 33280 and .rate == 12315 and .pan == 64' "8-channel offset"
call sound_measure '{"clocks":2000}'
check '.peak_left > 0 and .peak_right > 0' "sample data after streaming offset"
type_text "$(printf '\003')"
clocks 1000000
inspect
check "$STOPPED" "8-channel Ctrl-C left sound on"

exec 3>&- 4<&-
wait "$server"
server=
echo "sound kernel: MOD playback, synth, rejection, task cleanup and streaming passed"

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
