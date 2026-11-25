#!/bin/sh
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
{"jsonrpc":"2.0","id":14,"method":"tools/call","params":{"name":"run_clocks","arguments":{"clocks":24}}}
{"jsonrpc":"2.0","id":15,"method":"unknown"}
{"jsonrpc":"2.0","id":16,"method":"ping"} trailing
{"jsonrpc":"2.0","id":17,"method":"tools/call","params":{"name":"run_clocks","arguments":{"clocks":18446744073709551617}}}
REQUESTS
        awk 'BEGIN { for (i=0;i<40;i++) printf "["; for (i=0;i<40;i++) printf "]"; print "" }'
        awk 'BEGIN { for (i=0;i<17000;i++) printf "x"; print "" }'
        printf '%s\r\n' '{"jsonrpc":"2.0","id":18,"method":"ping"}'
    } | "$1"
)

printf '%s\n' "$responses" | jq -e -s '
    length == 21 and
    all(.[]; .jsonrpc == "2.0") and
    (map(select(.id != null)) | map({key: (.id|tostring), value: .}) | from_entries) as $r |
    ($r["1"].error.code == -32002) and
    ($r["2"].error.code == -32602) and
    ($r.init.result.protocolVersion == "2025-11-25") and
    ($r.init.result.capabilities.tools == {}) and
    ($r["3"].error.code == -32002) and
    ($r["4"].result.tools | map(.name) ==
        ["machine_reset", "cpu_inspect", "run_clocks", "step_microinstruction",
         "input_push", "mailbox_send", "mailbox_receive"]) and
    ($r["4"].result.tools[2].inputSchema.properties.clocks ==
        {type: "integer", minimum: 1, maximum: 4096}) and
    ($r["5"].result.structuredContent | .clocks == 0 and .phase == "Fetch" and
        .dispatch_index == 0 and .return_depth == 0 and .bus.command == "Idle" and
        (.a | length) == 16 and (.m | length) == 16) and
    ($r["6"].result.structuredContent | .clocks == 1 and .retired == 0 and .state.phase == "Read") and
    ($r["7"].result.structuredContent | .clocks == 2 and .retired == 1 and .state.a[0] == 1) and
    ($r["8"].result.isError == true) and
    ($r["9"].result.isError == true) and
    ($r["10"].error.code == -32602) and
    ($r["11"].result.structuredContent | .clocks == 21 and .retired == 7 and
        .state.clocks == 24 and .state.phase == "Halted" and .state.a[2] == 3) and
    (($r["11"].result.content[0].text | fromjson) == $r["11"].result.structuredContent) and
    ($r["12"].result.structuredContent | .clocks == 0 and .retired == 0) and
    ($r["13"].result.structuredContent == $r["5"].result.structuredContent) and
    ($r["14"].result.structuredContent.state == $r["11"].result.structuredContent.state) and
    ($r["15"].error.code == -32601) and
    ([.[] | select(.id == null)] | length == 4 and all(.[]; .error.code == -32700)) and
    ($r["18"].result == {})
' >/dev/null

"$1" "$2" <<'REQUESTS' | jq -e -s '
    length == 4 and
    (.[1].result.structuredContent | .clocks == 16 and .retired == 4 and
        .state.bus == {command: "Write", address: 4, data: 4294967295, lanes: 15, waited: 1}) and
    (.[2].result.structuredContent | .clocks == 1 and .retired == 1 and .state.phase == "Fetch") and
    (.[3].result.structuredContent | .state.clocks == 30 and .state.phase == "Halted" and
        .state.a[2] == 4294902015)
' >/dev/null
{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-11-25","capabilities":{},"clientInfo":{"name":"memory-test","version":"1"}}}
{"jsonrpc":"2.0","method":"notifications/initialized"}
{"jsonrpc":"2.0","id":2,"method":"tools/call","params":{"name":"run_clocks","arguments":{"clocks":16}}}
{"jsonrpc":"2.0","id":3,"method":"tools/call","params":{"name":"step_microinstruction"}}
{"jsonrpc":"2.0","id":4,"method":"tools/call","params":{"name":"run_clocks","arguments":{"clocks":100}}}
REQUESTS
