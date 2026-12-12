#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

set -eu

responses=$(
    {
        cat <<'REQUESTS'
{"jsonrpc":"2.0","id":1,"method":"tools/list"}
{"jsonrpc":"2.0","id":2,"method":"initialize"}
{"jsonrpc":"2.0","id":"init","method":"initialize","params":{"protocolVersion":"2099-01-01","capabilities":{},"clientInfo":{"name":"smoke-test","version":"1"}}}
{"jsonrpc":"2.0","id":3,"method":"tools/list"}
{"jsonrpc":"2.0","method":"notifications/initialized"}
{"jsonrpc":"2.0","id":4,"method":"tools/list","params":{"_meta":{"progressToken":1}}}
{"jsonrpc":"2.0","id":5,"method":"tools/call","params":{"name":"cpu_inspect"}}
{"jsonrpc":"2.0","id":6,"method":"tools/call","params":{"name":"run_clocks","arguments":{"clocks":1}}}
{"jsonrpc":"2.0","id":7,"method":"tools/call","params":{"name":"step_microinstruction"}}
{"jsonrpc":"2.0","id":8,"method":"tools/call","params":{"name":"run_clocks","arguments":{"clocks":4097}}}
{"jsonrpc":"2.0","id":9,"method":"tools/call","params":{"name":"run_clocks","arguments":{"clocks":1.5}}}
{"jsonrpc":"2.0","id":10,"method":"tools/call","params":{"name":"unavailable"}}
{"jsonrpc":"2.0","id":11,"method":"tools/call","params":{"name":"run_clocks","arguments":{"clocks":4096}}}
{"jsonrpc":"2.0","id":12,"method":"tools/call","params":{"name":"step_microinstruction"}}
{"jsonrpc":"2.0","id":13,"method":"tools/call","params":{"name":"machine_reset"}}
{"jsonrpc":"2.0","id":14,"method":"tools/call","params":{"name":"run_clocks","arguments":{"clocks":9}}}
{"jsonrpc":"2.0","id":15,"method":"unknown"}
{"jsonrpc":"2.0","id":16,"method":"ping"} trailing
{"jsonrpc":"2.0","id":17,"method":"tools/call","params":{"name":"run_clocks","arguments":{"clocks":18446744073709551617}}}
{"jsonrpc":"2.0","id":19,"method":"tools/call","params":{"name":"scratch_read","arguments":{"bank":"A","start":0,"count":3}}}
{"jsonrpc":"2.0","id":20,"method":"tools/call","params":{"name":"scratch_read","arguments":{"bank":"A","start":192,"count":64}}}
{"jsonrpc":"2.0","id":21,"method":"tools/call","params":{"name":"scratch_read","arguments":{"bank":"A","start":0,"count":65}}}
{"jsonrpc":"2.0","id":22,"method":"tools/call","params":{"name":"scratch_read","arguments":{"bank":"M","start":16,"count":1}}}
{"jsonrpc":"2.0","id":23,"method":"tools/call","params":{"name":"scratch_read","arguments":{"bank":"A","start":193,"count":64}}}
{"jsonrpc":"2.0","id":24,"method":"tools/call","params":{"name":"scratch_read","arguments":{"bank":"X","start":0,"count":1}}}
{"jsonrpc":"2.0","id":25,"method":"tools/call","params":{"name":"machine_reset"}}
{"jsonrpc":"2.0","id":26,"method":"tools/call","params":{"name":"step_microinstruction"}}
{"jsonrpc":"2.0","id":27,"method":"tools/call","params":{"name":"sequencer_state"}}
{"jsonrpc":"2.0","id":28,"method":"tools/call","params":{"name":"sequencer_state","arguments":{}}}
{"jsonrpc":"2.0","id":29,"method":"tools/call","params":{"name":"sequencer_state","arguments":{"channel":0}}}
{"jsonrpc":"2.0","id":30,"method":"tools/call","params":{"name":"cpu_inspect"}}
{"jsonrpc":"2.0","id":31,"method":"tools/list","params":{"cursor":"30"}}
{"jsonrpc":"2.0","id":32,"method":"tools/list","params":{"cursor":"29"}}
REQUESTS
        awk 'BEGIN { for (i=0;i<40;i++) printf "["; for (i=0;i<40;i++) printf "]"; print "" }'
        awk 'BEGIN { for (i=0;i<17000;i++) printf "x"; print "" }'
        printf '%s\r\n' '{"jsonrpc":"2.0","id":18,"method":"ping"}'
    } | "$1"
)

printf '%s\n' "$responses" | jq -e -s '
    length == 35 and
    all(.[]; tojson | length <= 65536) and
    all(.[]; .jsonrpc == "2.0") and
    (map(select(.id != null)) | map({key: (.id|tostring), value: .}) | from_entries) as $r |
    ($r["1"].error.code == -32002) and
    ($r["2"].error.code == -32602) and
    ($r.init.result.protocolVersion == "2025-11-25") and
    ($r.init.result.capabilities.tools == {}) and
    ($r["3"].error.code == -32002) and
    ($r["4"].result.tools | map(.name) ==
        ["machine_reset", "cpu_inspect", "run_clocks", "step_microinstruction",
         "input_push", "mailbox_send", "mailbox_receive", "scratch_read",
         "console_type", "console_read", "sequencer_state", "video_inspect", "memory_read", "memory_write", "step_native",
         "breakpoint_set", "breakpoint_clear", "run_until", "stack_read", "sound_inspect", "sound_measure",
         "crash_report", "task_list", "symbol_lookup", "profile_start", "profile_read", "profile_stop",
         "glyph_read", "fs.list", "fs.read"]) and
    ($r["4"].result.nextCursor == "30") and
    ($r["31"].result.tools | map(.name) ==
        ["fs.write", "fs.stat", "fs.mkdir", "disk.status", "disk.checkpoint", "guest.run", "fs.search", "elf.inspect",
         "console_list", "console_cells", "console_send", "frame_read", "gfx_timeline", "gfx_timeline_detail"]) and
    ($r["31"].result.nextCursor == null) and
    ($r["32"].error.code == -32602) and
    ($r["4"].result.tools[8].inputSchema ==
        {type: "object", required: ["text"], additionalProperties: false,
         properties: {text: {type: "string"}}}) and
    ($r["4"].result.tools[9].inputSchema ==
        {type: "object", additionalProperties: false, properties: {}}) and
    ($r["4"].result.tools[7].inputSchema ==
        {type: "object", required: ["bank", "start", "count"], additionalProperties: false,
         properties: {bank: {type: "string", enum: ["A", "M"]},
                      start: {type: "integer", minimum: 0, maximum: 255},
                      count: {type: "integer", minimum: 1, maximum: 64}}}) and
    ($r["4"].result.tools[2].inputSchema.properties.clocks ==
        {type: "integer", minimum: 1, maximum: 4096}) and
    ($r["4"].result.tools[] | select(.name == "sound_measure") | .inputSchema ==
        {type: "object", required: ["clocks"], additionalProperties: false,
         properties: {clocks: {type: "integer", minimum: 1, maximum: 100000000}}}) and
    ($r["4"].result.tools[] | select(.name == "symbol_lookup") | .inputSchema ==
        {type: "object", additionalProperties: false,
         properties: {name: {type: "string"}, address: {type: "integer", minimum: 0, maximum: 4294967295}}}) and
    ($r["5"].result.structuredContent | .clocks == 0 and .phase == "Fetch" and
        .dispatch_index == 0 and .return_depth == 0 and .bus.command == "Idle" and
        (.a | length) == 16 and (.m | length) == 16 and .native.dsp == 0 and .native.rsp == 0) and
    ($r["6"].result.structuredContent | .clocks == 1 and .retired == 0 and .state.phase == "Execute") and
    ($r["7"].result.structuredContent | .clocks == 1 and .retired == 1 and .state.clocks == 2 and .state.a[0] == 1) and
    ($r["8"].result.isError == true) and
    ($r["9"].result.isError == true) and
    ($r["10"].error.code == -32602) and
    ($r["11"].result.structuredContent | .clocks == 7 and .retired == 7 and
        .state.clocks == 9 and .state.phase == "Halted" and .state.a[0:3] == [1, 2, 3]) and
    (($r["11"].result.content[0].text | fromjson) == $r["11"].result.structuredContent) and
    ($r["12"].result.structuredContent | .clocks == 0 and .retired == 0) and
    ($r["13"].result.structuredContent == $r["5"].result.structuredContent) and
    ($r["14"].result.structuredContent.state == $r["11"].result.structuredContent.state) and
    ($r["19"].result | .isError == false and .structuredContent == {words: [1, 2, 3]}) and
    ($r["20"].result | .isError == false and (.structuredContent.words | length) == 64) and
    ([$r["21","22","23","24"].result.isError] == [true, true, true, true]) and
    ($r["26"].result.structuredContent | .clocks == 2 and .retired == 1 and .state.clocks == 2) and
    ($r["27"].result.structuredContent == $r["28"].result.structuredContent) and
    ($r["27"].result.structuredContent | .available == true and
        (.channels | map(.channel)) == [0, 1, 2, 3] and
        all(.channels[]; length == 21 and .owns_latch == false and
            (del(.channel, .owns_latch) | all(.[]; . == 0)))) and
    ($r["29"].result.isError == true) and
    (($r["30"].result.structuredContent | del(.refusal_names, .trap_frame, .trap_handler)) == $r["26"].result.structuredContent.state) and
    ($r["15"].error.code == -32601) and
    ([.[] | select(.id == null)] | length == 4 and all(.[]; .error.code == -32700)) and
    ($r["18"].result == {})
' >/dev/null

sh "$(dirname "$0")/mcp-video.sh" "$1"
sh "$(dirname "$0")/mcp-glyphs.sh" "$1" "$6"

"$1" "$2" <<'REQUESTS' | jq -e -s '
    length == 4 and
    (.[1].result.structuredContent | .clocks == 13 and .retired == 6 and
        .state.clocks == 13 and .state.phase == "Halted" and
        .state.a[0] == 4 and .state.a[2] == 4294902271) and
    (.[2].result.structuredContent | .clocks == 0 and .retired == 0 and .state.phase == "Halted") and
    (.[3].result.structuredContent | .clocks == 0 and .state.clocks == 13 and
        .state.a[2] == 4294902271)
' >/dev/null
{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-11-25","capabilities":{},"clientInfo":{"name":"memory-test","version":"1"}}}
{"jsonrpc":"2.0","method":"notifications/initialized"}
{"jsonrpc":"2.0","id":2,"method":"tools/call","params":{"name":"run_clocks","arguments":{"clocks":16}}}
{"jsonrpc":"2.0","id":3,"method":"tools/call","params":{"name":"step_microinstruction"}}
{"jsonrpc":"2.0","id":4,"method":"tools/call","params":{"name":"run_clocks","arguments":{"clocks":100}}}
REQUESTS

# Pause before ADD at the upper half of an aligned word with both operands live.
dir=$(mktemp -d)
trap 'rm -rf "$dir"' EXIT
native=$6

cat > "$dir/debug.s32" <<'PROGRAM'
    LIT 5
    LIT 6
    NOP
    ADD
    HALT
PROGRAM
"$native" asm "$dir/debug.s32" > "$dir/debug.c32n"

. "$(dirname "$0")/mcp-profile.sh"

"$1" "$dir/debug.c32n" <<'REQUESTS' | jq -e -s '
    length == 21 and
    all(.[]; tojson | length <= 65536) and
    (map(select(.id != null)) | map({key: (.id|tostring), value: .}) | from_entries) as $r |
    ($r["2"].result.structuredContent == {address: 0, width: 4, values: [100730113, 327747, 0]}) and
    ($r["3"].result.structuredContent == {written: 2}) and
    ($r["4"].result.structuredContent.values == [3735928559, 7]) and
    ($r["5"].result.structuredContent.values == [239, 190, 173, 222]) and
    ([$r["6","7","8","9"].result.isError] == [true, true, true, true]) and
    ($r["10"].result.structuredContent == {breakpoints: [6]}) and
    ($r["11"].result.isError == true) and
    ($r["12"].result.structuredContent | .stop == "Breakpoint" and .state.native.ir_address == 6 and
        .state.native.tos == 6 and .state.native.nos == 5) and
    ($r["13"].result.structuredContent == {values: [6, 5]}) and
    ($r["14"].result.structuredContent | .clocks > 0 and .state.native.dispatches == 5 and
        .state.native.ir_address == 8) and
    ($r["15"].result.structuredContent == {breakpoints: []}) and
    ($r["16"].result.isError == true) and
    ($r["17"].result.structuredContent | .stop == "Halted" and .state.phase == "Halted") and
    ($r["18"].result.structuredContent == {frames: []}) and
    ($r["19"].result.structuredContent |
        .trap_frame == 0 and .trap_handler == 0 and .native.ir_address == 8 and
        .native.fault_address == 0 and (has("trap") | not)) and
    ([$r["20","21"].result.isError] == [true, true])
' >/dev/null
{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-11-25","capabilities":{},"clientInfo":{"name":"debug-test","version":"1"}}}
{"jsonrpc":"2.0","method":"notifications/initialized"}
{"jsonrpc":"2.0","id":2,"method":"tools/call","params":{"name":"memory_read","arguments":{"address":0,"count":3}}}
{"jsonrpc":"2.0","id":3,"method":"tools/call","params":{"name":"memory_write","arguments":{"address":8192,"values":[3735928559,7]}}}
{"jsonrpc":"2.0","id":4,"method":"tools/call","params":{"name":"memory_read","arguments":{"address":8192,"count":2,"width":4}}}
{"jsonrpc":"2.0","id":5,"method":"tools/call","params":{"name":"memory_read","arguments":{"address":8192,"count":4,"width":1}}}
{"jsonrpc":"2.0","id":6,"method":"tools/call","params":{"name":"memory_read","arguments":{"address":4026531840,"count":1}}}
{"jsonrpc":"2.0","id":7,"method":"tools/call","params":{"name":"memory_read","arguments":{"address":2,"count":1}}}
{"jsonrpc":"2.0","id":8,"method":"tools/call","params":{"name":"memory_read","arguments":{"address":0,"count":257}}}
{"jsonrpc":"2.0","id":9,"method":"tools/call","params":{"name":"memory_write","arguments":{"address":16777214,"values":[1,2],"width":4}}}
{"jsonrpc":"2.0","id":10,"method":"tools/call","params":{"name":"breakpoint_set","arguments":{"address":6}}}
{"jsonrpc":"2.0","id":11,"method":"tools/call","params":{"name":"breakpoint_set","arguments":{"address":7}}}
{"jsonrpc":"2.0","id":12,"method":"tools/call","params":{"name":"run_until","arguments":{"clocks":10000}}}
{"jsonrpc":"2.0","id":13,"method":"tools/call","params":{"name":"stack_read","arguments":{"kind":"data"}}}
{"jsonrpc":"2.0","id":14,"method":"tools/call","params":{"name":"step_native"}}
{"jsonrpc":"2.0","id":15,"method":"tools/call","params":{"name":"breakpoint_clear","arguments":{"address":6}}}
{"jsonrpc":"2.0","id":16,"method":"tools/call","params":{"name":"breakpoint_clear","arguments":{"address":6}}}
{"jsonrpc":"2.0","id":17,"method":"tools/call","params":{"name":"run_until","arguments":{"clocks":10000}}}
{"jsonrpc":"2.0","id":18,"method":"tools/call","params":{"name":"stack_read","arguments":{"kind":"frames"}}}
{"jsonrpc":"2.0","id":19,"method":"tools/call","params":{"name":"cpu_inspect"}}
{"jsonrpc":"2.0","id":20,"method":"tools/call","params":{"name":"run_until","arguments":{"clocks":50000001}}}
{"jsonrpc":"2.0","id":21,"method":"tools/call","params":{"name":"stack_read","arguments":{"kind":"other"}}}
REQUESTS

# Install a trap frame and run DROP at PC 98. The handler at 100 halts.
poke() {
    printf 'LIT %s\nLIT %s\nSTORE\n' "$1" "$2"
}

{
    poke 524288 16436
    poke 528384 16440
    poke 528384 16444
    poke 532480 16448
    poke 536576 16452
    poke 536576 16456
    printf 'LIT 16384\nLIT handler\nSETTVEC\nDROP\nhandler: HALT\n'
} > "$dir/trap.s32"
"$native" asm "$dir/trap.s32" > "$dir/trap.c32n"

"$1" "$dir/trap.c32n" <<'REQUESTS' | jq -e -s '
    length == 3 and
    all(.[]; tojson | length <= 65536) and
    (.[1].result.structuredContent | .stop == "Halted" and .state.phase == "Halted") and
    (.[2].result.structuredContent | .trap_frame == 16384 and .trap_handler == 100 and
        .trap == {status: 1, reason: 1, pc: 98, npc: 100, dsp: 15728640, rsp: 16777216,
                  fp: 16777216, ds_limit: 14680064, ds_base: 15728640, rs_limit: 15728640,
                  rs_base: 16777216, ie: 0, fault_address: 0})
' >/dev/null
{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-11-25","capabilities":{},"clientInfo":{"name":"trap-test","version":"1"}}}
{"jsonrpc":"2.0","method":"notifications/initialized"}
{"jsonrpc":"2.0","id":2,"method":"tools/call","params":{"name":"run_until","arguments":{"clocks":100000}}}
{"jsonrpc":"2.0","id":3,"method":"tools/call","params":{"name":"cpu_inspect"}}
REQUESTS

# The display demo gates its 330 Hz voice when it consumes the queued key press.
# An earlier run queues 11 frames. The measure call must exclude them. The frame clock
# gives floor((4096 + 441000) * 44100 / 16000000) - 11 = 1215 new frames.
"$1" "$3" <<'REQUESTS' | jq -e -s '
    length == 8 and
    .[1].result.structuredContent.accepted and
    .[2].result.structuredContent.clocks == 4096 and
    .[3].result.isError and
    (.[4].result.structuredContent |
        .frames == 1215 and .nonsilent_frames > 0 and .nonsilent_frames < .frames and
        .peak_left > 0 and .peak_right > 0 and
        .rms_left > 0 and .rms_left <= .peak_left and .rms_right > 0 and .rms_right <= .peak_right) and
    (.[5].result.structuredContent |
        .globals.master_volume == 65535 and (.globals | has("sram_data") | not) and
        (.channels | length) == 8 and (.voices | length) == 8 and
        .voices[0].freq == 125544 and .voices[0].control == 65) and
    .[6].result.structuredContent.clocks == 445096 and
    .[7].result.structuredContent.frames == 0
' >/dev/null
{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-11-25","capabilities":{},"clientInfo":{"name":"sound-test","version":"1"}}}
{"jsonrpc":"2.0","method":"notifications/initialized"}
{"jsonrpc":"2.0","id":2,"method":"tools/call","params":{"name":"input_push","arguments":{"word":16842756}}}
{"jsonrpc":"2.0","id":3,"method":"tools/call","params":{"name":"run_clocks","arguments":{"clocks":4096}}}
{"jsonrpc":"2.0","id":4,"method":"tools/call","params":{"name":"sound_measure","arguments":{"clocks":100000001}}}
{"jsonrpc":"2.0","id":5,"method":"tools/call","params":{"name":"sound_measure","arguments":{"clocks":441000}}}
{"jsonrpc":"2.0","id":6,"method":"tools/call","params":{"name":"sound_inspect"}}
{"jsonrpc":"2.0","id":7,"method":"tools/call","params":{"name":"cpu_inspect"}}
{"jsonrpc":"2.0","id":8,"method":"tools/call","params":{"name":"sound_measure","arguments":{"clocks":1}}}
REQUESTS

# --disk loads the medium as the monitor does. The program reads sector 0 and halts with its first word,
# the boot block magic bytes 43 33 32 46 read as a little-endian word.
disk_program=$4
disk_tool=$5
"$disk_tool" "$dir/formatted.img" format
cksum < "$dir/formatted.img" > "$dir/formatted.sum"
{
    printf '%s\n' '{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-11-25","capabilities":{},"clientInfo":{"name":"disk-test","version":"1"}}}'
    printf '%s\n' '{"jsonrpc":"2.0","method":"notifications/initialized"}'
    printf '%s\n' '{"jsonrpc":"2.0","id":2,"method":"tools/call","params":{"name":"run_clocks","arguments":{"clocks":4096}}}'
    printf '%s\n' '{"jsonrpc":"2.0","id":3,"method":"tools/call","params":{"name":"cpu_inspect"}}'
} | "$1" "$disk_program" --disk "$dir/formatted.img" | jq -e -s '
    length == 3 and
    (.[1].result.structuredContent.state.phase == "Halted") and
    (.[2].result.structuredContent.native.tos == 1177695043)
' >/dev/null
# The order of the arguments does not matter, and a run without a disk reads zeros.
{
    printf '%s\n' '{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-11-25","capabilities":{},"clientInfo":{"name":"disk-test","version":"1"}}}'
    printf '%s\n' '{"jsonrpc":"2.0","method":"notifications/initialized"}'
    printf '%s\n' '{"jsonrpc":"2.0","id":2,"method":"tools/call","params":{"name":"run_clocks","arguments":{"clocks":4096}}}'
    printf '%s\n' '{"jsonrpc":"2.0","id":3,"method":"tools/call","params":{"name":"cpu_inspect"}}'
} | "$1" --disk "$dir/formatted.img" "$disk_program" | jq -e -s '
    .[2].result.structuredContent.native.tos == 1177695043' >/dev/null
{
    printf '%s\n' '{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-11-25","capabilities":{},"clientInfo":{"name":"disk-test","version":"1"}}}'
    printf '%s\n' '{"jsonrpc":"2.0","method":"notifications/initialized"}'
    printf '%s\n' '{"jsonrpc":"2.0","id":2,"method":"tools/call","params":{"name":"run_clocks","arguments":{"clocks":4096}}}'
    printf '%s\n' '{"jsonrpc":"2.0","id":3,"method":"tools/call","params":{"name":"cpu_inspect"}}'
} | "$1" "$disk_program" | jq -e -s '.[2].result.structuredContent.native.tos == 0' >/dev/null
# The medium is not written back.
cksum < "$dir/formatted.img" | cmp - "$dir/formatted.sum"

# expect_exit STATUS MESSAGE ARGUMENT...: cons32-mcp exits with STATUS and its standard error has MESSAGE.
expect_exit() {
    want=$1
    text=$2
    shift 2
    status=0
    "$mcp_binary" "$@" < /dev/null > "$dir/stdout" 2> "$dir/stderr" || status=$?
    [ "$status" = "$want" ] || { echo "mcp.sh: $*: status $status, expected $want" >&2; exit 1; }
    grep -F -- "$text" "$dir/stderr" > /dev/null || { echo "mcp.sh: $*: no '$text' in stderr" >&2; exit 1; }
}
mcp_binary=$1
head -c 100 /dev/zero > "$dir/unaligned.img"
head -c 10485760 /dev/zero > "$dir/odd.img"
head -c 33554944 /dev/zero > "$dir/oversize.img"
sizes="but it must be 33554432 bytes (32 MiB)"
expect_exit 1 "absent.img" --disk "$dir/absent.img"
expect_exit 1 "is 100 bytes, $sizes" --disk "$dir/unaligned.img"
expect_exit 1 "is 10485760 bytes, $sizes" --disk "$dir/odd.img"
expect_exit 1 "is more than 33554432 bytes, $sizes" "$disk_program" --disk "$dir/oversize.img"
expect_exit 2 "Usage" --disk
expect_exit 2 "Usage" "$disk_program" --disk "$dir/formatted.img" --disk "$dir/formatted.img"
expect_exit 2 "Usage" "$disk_program" "$disk_program"
expect_exit 2 "Usage" --disk "$dir/formatted.img" --disk-out
expect_exit 2 "Usage" --disk-out "$dir/unwritten.img"
expect_exit 2 "Usage" --attach "$dir/live.sock" --disk-out "$dir/unwritten.img"
expect_exit 2 "Usage" --disk "$dir/formatted.img" --disk-out "$dir/unwritten.img" --disk-out "$dir/unwritten.img"
expect_exit 1 "absent.img" --disk "$dir/absent.img" --disk-out "$dir/unwritten.img"
expect_exit 1 "missing-dir" --disk "$dir/formatted.img" --disk-out "$dir/missing-dir/out.img"
[ ! -e "$dir/unwritten.img" ]
"$1" --disk-out "$dir/exported.img" --disk "$dir/formatted.img" </dev/null
# The export is the whole 32 MiB medium.
cmp "$dir/formatted.img" "$dir/exported.img"

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
