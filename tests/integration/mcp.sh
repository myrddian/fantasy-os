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
REQUESTS
        awk 'BEGIN { for (i=0;i<40;i++) printf "["; for (i=0;i<40;i++) printf "]"; print "" }'
        awk 'BEGIN { for (i=0;i<17000;i++) printf "x"; print "" }'
        printf '%s\r\n' '{"jsonrpc":"2.0","id":18,"method":"ping"}'
    } | "$1"
)

printf '%s\n' "$responses" | jq -e -s '
    length == 29 and
    all(.[]; tojson | length <= 8192) and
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
         "console_type", "console_read", "sound_inspect", "sound_measure"]) and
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
    ($r["15"].error.code == -32601) and
    ([.[] | select(.id == null)] | length == 4 and all(.[]; .error.code == -32700)) and
    ($r["18"].result == {})
' >/dev/null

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
