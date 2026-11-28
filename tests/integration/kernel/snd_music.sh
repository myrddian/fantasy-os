#!/bin/sh
# Usage: snd_music.sh MCP KERNEL CC LD MONITOR DISK-TOOL SYSTEM-IMG LIBC LIBSND
set -eu

mcp=$1
kernel=$2
cc=$3
ld=$4
monitor=$5
disk_tool=$6
system_img=$7
libc=$8
libsnd=$9
fixture=tests/integration/kernel/snd-music
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
trap 'exit 1' HUP INT TERM
BOOT_CLOCKS=30000000
STEP_CLOCKS=30000000

INIT='{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-11-25","capabilities":{},"clientInfo":{"name":"libsnd-music","version":"1"}}}
{"jsonrpc":"2.0","method":"notifications/initialized"}'

# shellcheck source=tests/integration/kernel/session.sh
. "$(dirname "$0")/session.sh"

check_clock() {
    "$cc" --compile-all -I kernel/include "$fixture/clock_fixture.c" \
        system/libsnd/clock.c system/libsnd/edges.c -o "$scratch/clock.c32n"
    "$monitor" --native "$scratch/clock.c32n" --max-clocks 2000000 >"$scratch/clock.out"
    grep -q 'TOS=0000600D' "$scratch/clock.out" || fail "fallback clock: $(cat "$scratch/clock.out")"
}

large_fixture() {
    dd if=/dev/zero of="$1" bs=1 count=0 seek=68668 2>/dev/null
    printf '\200\000\000\100' | dd of="$1" bs=1 seek=42 conv=notrunc 2>/dev/null
    printf '\001' | dd of="$1" bs=1 seek=950 conv=notrunc 2>/dev/null
    printf '8CHN' | dd of="$1" bs=1 seek=1080 conv=notrunc 2>/dev/null
    printf '\001\254\020\000' | dd of="$1" bs=1 seek=1112 conv=notrunc 2>/dev/null
    printf '\177\200\177\200' | dd of="$1" bs=1 seek=3132 conv=notrunc 2>/dev/null
}

prepare_disk() {
    "$cc" --compile-all -c -I kernel/include "$fixture/fixture.c" "$fixture/storage.c" \
        "$fixture/transport.c" -o "$scratch/fixture.o"
    "$ld" --libc "$libc" -o "$scratch/MUSICTST" "$scratch/fixture.o" "$libsnd"
    "$cc" -c -I kernel/include examples/sound/mod-effects.HC -o "$scratch/effects.o"
    "$ld" --libc "$libc" -o "$scratch/MODEFFECT" "$scratch/effects.o" "$libsnd"
    cp "$system_img" "$scratch/music.img"
    "$disk_tool" "$scratch/music.img" put "$scratch/MUSICTST" /BIN/MUSICTST
    "$disk_tool" "$scratch/music.img" put "$scratch/MODEFFECT" /BIN/MODEFFECT
    large_fixture "$scratch/old.mod"
    cp "$scratch/old.mod" "$scratch/new.mod"
    printf '\040' | dd of="$scratch/new.mod" bs=1 seek=3132 conv=notrunc 2>/dev/null
    "$disk_tool" "$scratch/music.img" put "$scratch/old.mod" /MUSIC/REPLACE.MOD
    "$disk_tool" "$scratch/music.img" put "$scratch/new.mod" /MUSIC/NEW.MOD
}

check_clock
prepare_disk
start music
cmd 'run musictst' 30000000
keys 'run musictst load\n'
clocks 40000000
clocks 40000000
screen
cmd 'run modeffect' 30000000
call sound_inspect
keys 'x'
clocks 800000
call sound_inspect
call sound_measure '{"clocks":1600000}'
keys '\u0003'
clocks 5000000
screen
call sound_measure '{"clocks":1600000}'
finish "$scratch/music.img"

expect_lines 1 '/> run musictst' '/>' 'exit 81'
expect_lines 2 '/> run musictst load' '/>' 'exit 81'
expect 3 '/> run modeffect' 'any(.[]; . == "Press a key for a sound effect. Ctrl-C stops.")'
expect 4 '/> run modeffect' 'any(.[]; . == "/>")'
jq -e -s '
    def reply($id): .[] | select(.id == $id) | .result.structuredContent;
    # The fourth score lane is a percussion one-shot. The first three loop.
    (reply(2001) | all(.channels[0:3][]; .control == 1) and .channels[4].control == 0) and
    (reply(2002) | all(.channels[0:3][]; .control == 1) and
        (.channels[4] | .control == 1 and .pan == 255 and .length == 8192)) and
    (reply(2003) | .frames == 4410 and .nonsilent_frames > 4000 and
        .peak_left > 0 and .peak_left < 32767 and .peak_right > 0 and .peak_right < 32767) and
    (reply(2004) | .nonsilent_frames == 0)
' "$out" >/dev/null || fail "MOD and resident sample did not produce the expected combined output"

echo "libsnd music: fallback clock, transport, staged rollback, effects and HolyC32 playback passed"
