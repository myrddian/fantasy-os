# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# Sourced by mcp.sh with the MCP binary in $1, native assembler in $native and fixtures in $dir.

"$1" "$dir/debug.c32n" <<'REQUESTS' | jq -e -s '
    length == 14 and
    (.[1].result.isError and .[3].result.isError and .[6].result.isError and .[13].result.isError) and
    (.[2].result.structuredContent | .version == 1 and .active and .dispatches == 0 and
        .trailing_opcode == null and .opcodes == []) and
    (.[5].result.structuredContent | .active and .end_clock == 37 and .leading_clocks == 37 and
        .dispatches == 1 and .trailing_opcode == 1 and .trailing_clocks == 0 and
        .opcodes == [{opcode:1, mnemonic:"LIT", dispatches:1, completed_intervals:0, clocks:0}]) and
    (.[8].result.structuredContent | (.active | not) and .end_clock == 42 and .leading_clocks == 37 and
        .dispatches == 5 and .attributed_clocks == 4 and .trailing_clocks == 1 and .trailing_opcode == 0 and
        .opcodes == [{opcode:1, mnemonic:"LIT", dispatches:2, completed_intervals:2, clocks:2},
                     {opcode:5, mnemonic:"ADD", dispatches:1, completed_intervals:1, clocks:1},
                     {opcode:67, mnemonic:"NOP", dispatches:1, completed_intervals:1, clocks:1}]) and
    (.[9].result.structuredContent.opcodes | map(.mnemonic) == ["HALT","LIT","ADD","NOP"]) and
    (.[9].result.structuredContent == .[11].result.structuredContent)
' >/dev/null
{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-11-25","capabilities":{},"clientInfo":{"name":"profile-test","version":"1"}}}
{"jsonrpc":"2.0","method":"notifications/initialized"}
{"jsonrpc":"2.0","id":2,"method":"tools/call","params":{"name":"profile_read"}}
{"jsonrpc":"2.0","id":3,"method":"tools/call","params":{"name":"profile_start","arguments":{"mode":"exact"}}}
{"jsonrpc":"2.0","id":4,"method":"tools/call","params":{"name":"profile_start"}}
{"jsonrpc":"2.0","id":5,"method":"tools/call","params":{"name":"step_native"}}
{"jsonrpc":"2.0","id":6,"method":"tools/call","params":{"name":"profile_read"}}
{"jsonrpc":"2.0","id":7,"method":"tools/call","params":{"name":"profile_stop","arguments":{"from_opcode":256}}}
{"jsonrpc":"2.0","id":8,"method":"tools/call","params":{"name":"run_until","arguments":{"clocks":10000}}}
{"jsonrpc":"2.0","id":9,"method":"tools/call","params":{"name":"profile_stop","arguments":{"from_opcode":1}}}
{"jsonrpc":"2.0","id":10,"method":"tools/call","params":{"name":"profile_read"}}
{"jsonrpc":"2.0","id":11,"method":"tools/call","params":{"name":"run_clocks","arguments":{"clocks":10}}}
{"jsonrpc":"2.0","id":12,"method":"tools/call","params":{"name":"profile_read"}}
{"jsonrpc":"2.0","id":13,"method":"tools/call","params":{"name":"machine_reset"}}
{"jsonrpc":"2.0","id":14,"method":"tools/call","params":{"name":"profile_read"}}
REQUESTS

# Exercise two actual transport pages. Each operation leaves the stack empty for the next one.
{
    for operation in ADD SUB AND OR XOR EQ ULT SHL SHR SAR MUL DIV MOD DIVU MODU LT GT LE; do
        printf 'LIT 8\nLIT 2\n%s\nDROP\n' "$operation"
    done
    printf 'HALT\n'
} > "$dir/profile-pages.s32"
"$native" asm "$dir/profile-pages.s32" > "$dir/profile-pages.c32n"

"$1" "$dir/profile-pages.c32n" <<'REQUESTS' | jq -e -s '
    length == 5 and all(.[]; tojson | length <= 65536) and
    (.[3].result.structuredContent as $first | .[4].result.structuredContent as $last |
        ($first.opcodes | length) == 20 and $first.next_opcode == 42 and $last.next_opcode == 256 and
        ($first.opcodes + $last.opcodes | map(.opcode)) ==
            [0,1,3,5,6,7,8,9,10,11,30,31,32,33,34,35,36,37,40,41,42] and
        ($first.opcodes + $last.opcodes | map(.dispatches) | add) == $first.dispatches and
        ($first.opcodes + $last.opcodes | map(.clocks) | add) == $first.attributed_clocks)
' >/dev/null
{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-11-25","capabilities":{},"clientInfo":{"name":"profile-pages","version":"1"}}}
{"jsonrpc":"2.0","method":"notifications/initialized"}
{"jsonrpc":"2.0","id":2,"method":"tools/call","params":{"name":"profile_start","arguments":{"mode":"exact"}}}
{"jsonrpc":"2.0","id":3,"method":"tools/call","params":{"name":"run_until","arguments":{"clocks":10000}}}
{"jsonrpc":"2.0","id":4,"method":"tools/call","params":{"name":"profile_stop"}}
{"jsonrpc":"2.0","id":5,"method":"tools/call","params":{"name":"profile_read","arguments":{"from_opcode":42}}}
REQUESTS

# The default sampled profile: IR_ADDRESS every period edges, grouped by address with no kernel
# to name them. Its argument errors leave no profile running.
"$1" "$dir/profile-pages.c32n" <<'REQUESTS' | jq -e -s '
    length == 11 and ([.[1,2,3,4,5,9].result.isError] | all) and
    (.[6].result.structuredContent | .version == 2 and .mode == "sampled" and .active and .period == 7 and
        .samples == 0 and .functions == [] and .next == null) and
    (.[8].result.structuredContent as $p | $p.active == false and
        $p.samples == (($p.end_clock - $p.start_clock) / 7 | floor) and $p.samples > 20 and $p.unplaced == 0 and
        ($p.functions | length) > 2 and ($p.functions | length) <= 20 and $p.next == null and
        ($p.functions | map(.samples) | add) == $p.samples and
        ($p.functions | all(.symbol == null and .addresses == 1)) and
        ($p.functions | map(.samples) | . == (sort | reverse))) and
    (.[10].result.structuredContent.functions == .[8].result.structuredContent.functions[2:])
' >/dev/null
{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-11-25","capabilities":{},"clientInfo":{"name":"profile-samples","version":"1"}}}
{"jsonrpc":"2.0","method":"notifications/initialized"}
{"jsonrpc":"2.0","id":2,"method":"tools/call","params":{"name":"profile_start","arguments":{"mode":"exact","period":5}}}
{"jsonrpc":"2.0","id":3,"method":"tools/call","params":{"name":"profile_start","arguments":{"mode":"fast"}}}
{"jsonrpc":"2.0","id":4,"method":"tools/call","params":{"name":"profile_start","arguments":{"period":0}}}
{"jsonrpc":"2.0","id":5,"method":"tools/call","params":{"name":"profile_start","arguments":{"depth":2}}}
{"jsonrpc":"2.0","id":6,"method":"tools/call","params":{"name":"profile_read"}}
{"jsonrpc":"2.0","id":7,"method":"tools/call","params":{"name":"profile_start","arguments":{"period":7}}}
{"jsonrpc":"2.0","id":8,"method":"tools/call","params":{"name":"run_until","arguments":{"clocks":10000}}}
{"jsonrpc":"2.0","id":9,"method":"tools/call","params":{"name":"profile_stop"}}
{"jsonrpc":"2.0","id":10,"method":"tools/call","params":{"name":"profile_read","arguments":{"from_opcode":0}}}
{"jsonrpc":"2.0","id":11,"method":"tools/call","params":{"name":"profile_read","arguments":{"from":2}}}
REQUESTS

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
