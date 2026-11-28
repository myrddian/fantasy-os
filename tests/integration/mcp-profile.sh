# Sourced by mcp.sh with its MCP binary in $1 and word writer and fixtures in $dir.

"$1" "$dir/debug.c32n" <<'REQUESTS' | jq -e -s '
    length == 14 and
    (.[1].result.isError and .[3].result.isError and .[6].result.isError and .[13].result.isError) and
    (.[2].result.structuredContent | .version == 1 and .active and .dispatches == 0 and
        .trailing_opcode == null and .opcodes == []) and
    (.[5].result.structuredContent | .active and .end_clock == 30 and .leading_clocks == 30 and
        .dispatches == 1 and .trailing_opcode == 1 and .trailing_clocks == 0 and
        .opcodes == [{opcode:1, mnemonic:"LIT", dispatches:1, completed_intervals:0, clocks:0}]) and
    (.[8].result.structuredContent | (.active | not) and .end_clock == 41 and .leading_clocks == 30 and
        .dispatches == 4 and .attributed_clocks == 10 and .trailing_clocks == 1 and .trailing_opcode == 0 and
        .opcodes == [{opcode:1, mnemonic:"LIT", dispatches:2, completed_intervals:2, clocks:8},
                     {opcode:5, mnemonic:"ADD", dispatches:1, completed_intervals:1, clocks:2}]) and
    (.[9].result.structuredContent.opcodes | map(.mnemonic) == ["HALT","LIT","ADD"]) and
    (.[9].result.structuredContent == .[11].result.structuredContent)
' >/dev/null
{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-11-25","capabilities":{},"clientInfo":{"name":"profile-test","version":"1"}}}
{"jsonrpc":"2.0","method":"notifications/initialized"}
{"jsonrpc":"2.0","id":2,"method":"tools/call","params":{"name":"profile_read"}}
{"jsonrpc":"2.0","id":3,"method":"tools/call","params":{"name":"profile_start"}}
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
    printf 'C32N\002\000\000\000'
    for operation in 5 6 7 8 9 10 11 30 31 32 33 34 35 36 37 40 41 42; do
        word 1 8 1 2 "$operation" 3
    done
    word 0
} > "$dir/profile-pages.c32n"

"$1" "$dir/profile-pages.c32n" <<'REQUESTS' | jq -e -s '
    length == 5 and all(.[]; tojson | length <= 8192) and
    (.[3].result.structuredContent as $first | .[4].result.structuredContent as $last |
        ($first.opcodes | length) == 20 and $first.next_opcode == 42 and $last.next_opcode == 256 and
        ($first.opcodes + $last.opcodes | map(.opcode)) ==
            [0,1,3,5,6,7,8,9,10,11,30,31,32,33,34,35,36,37,40,41,42] and
        ($first.opcodes + $last.opcodes | map(.dispatches) | add) == $first.dispatches and
        ($first.opcodes + $last.opcodes | map(.clocks) | add) == $first.attributed_clocks)
' >/dev/null
{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-11-25","capabilities":{},"clientInfo":{"name":"profile-pages","version":"1"}}}
{"jsonrpc":"2.0","method":"notifications/initialized"}
{"jsonrpc":"2.0","id":2,"method":"tools/call","params":{"name":"profile_start"}}
{"jsonrpc":"2.0","id":3,"method":"tools/call","params":{"name":"run_until","arguments":{"clocks":10000}}}
{"jsonrpc":"2.0","id":4,"method":"tools/call","params":{"name":"profile_stop"}}
{"jsonrpc":"2.0","id":5,"method":"tools/call","params":{"name":"profile_read","arguments":{"from_opcode":42}}}
REQUESTS
