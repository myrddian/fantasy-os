#!/bin/sh
# Usage: demos.sh MCP SYSTEM-IMG COPPER-STEPS-KERNEL SYNTH-KERNEL
set -eu

# Boot timing is measured, not validated (ADR 0029 section 4). After a 50,000,000-clock boot, one of
# the next twelve 0.1-second windows must be playing throughout, whenever the demo's music starts.
# The boot decodes the whole kernel image, so its length follows the kernel's size: twelve windows
# leave room for the kernel to grow without making this a speed check.

mcp=$1
disk=$2

check_demo() {
    result=$(
        "$mcp" --disk "$disk" "$1" <<'JSON'
{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-11-25","capabilities":{},"clientInfo":{"name":"demo-test","version":"1"}}}
{"jsonrpc":"2.0","method":"notifications/initialized"}
{"jsonrpc":"2.0","id":2,"method":"tools/call","params":{"name":"run_until","arguments":{"clocks":50000000}}}
{"jsonrpc":"2.0","id":30,"method":"tools/call","params":{"name":"sound_measure","arguments":{"clocks":1600000}}}
{"jsonrpc":"2.0","id":31,"method":"tools/call","params":{"name":"sound_measure","arguments":{"clocks":1600000}}}
{"jsonrpc":"2.0","id":32,"method":"tools/call","params":{"name":"sound_measure","arguments":{"clocks":1600000}}}
{"jsonrpc":"2.0","id":33,"method":"tools/call","params":{"name":"sound_measure","arguments":{"clocks":1600000}}}
{"jsonrpc":"2.0","id":34,"method":"tools/call","params":{"name":"sound_measure","arguments":{"clocks":1600000}}}
{"jsonrpc":"2.0","id":35,"method":"tools/call","params":{"name":"sound_measure","arguments":{"clocks":1600000}}}
{"jsonrpc":"2.0","id":36,"method":"tools/call","params":{"name":"sound_measure","arguments":{"clocks":1600000}}}
{"jsonrpc":"2.0","id":37,"method":"tools/call","params":{"name":"sound_measure","arguments":{"clocks":1600000}}}
{"jsonrpc":"2.0","id":38,"method":"tools/call","params":{"name":"sound_measure","arguments":{"clocks":1600000}}}
{"jsonrpc":"2.0","id":39,"method":"tools/call","params":{"name":"sound_measure","arguments":{"clocks":1600000}}}
{"jsonrpc":"2.0","id":40,"method":"tools/call","params":{"name":"sound_measure","arguments":{"clocks":1600000}}}
{"jsonrpc":"2.0","id":41,"method":"tools/call","params":{"name":"sound_measure","arguments":{"clocks":1600000}}}
{"jsonrpc":"2.0","id":4,"method":"tools/call","params":{"name":"console_type","arguments":{"text":"\u0003"}}}
{"jsonrpc":"2.0","id":5,"method":"tools/call","params":{"name":"run_until","arguments":{"clocks":10000000}}}
{"jsonrpc":"2.0","id":6,"method":"tools/call","params":{"name":"console_read"}}
{"jsonrpc":"2.0","id":7,"method":"tools/call","params":{"name":"sound_measure","arguments":{"clocks":1600000}}}
JSON
    )
    printf '%s\n' "$result" | jq -e -s --arg banner "$2" '
        def response($id): .[] | select(.id == $id) | .result.structuredContent;
        all(.[]; .error == null and (.result.isError // false) == false) and
        any(range(30; 42) as $id | response($id);
            .nonsilent_frames > 4000 and .peak_left > 0 and .peak_right > 0) and
        (response(6) | .lines | any(startswith($banner)) and any(. == "/>")) and
        (response(7) | .nonsilent_frames == 0)
    ' >/dev/null || {
        printf 'Sound demo failed: %s\n%s\n' "$1" "$result" >&2
        return 1
    }
}

check_demo "$3" 'Playing /MUSIC/TEST.MOD'
check_demo "$4" 'Synth demo.'
echo "sound demos: autoplay, Ctrl-C and return to shell passed"
