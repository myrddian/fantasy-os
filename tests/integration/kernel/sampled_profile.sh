#!/bin/sh
# Usage: sampled_profile.sh MCP KERNEL.c32n KERNEL.o SYSTEM-IMG
# The default sampled profile of a kernel boot with --symbols names the functions it samples. The
# boot loads programs from disk and settles in the idle loop, so the idle loop (the static boot),
# disk_read_words (the sector transfer loop) and count_free are among the hottest, and every edge
# counts toward a sample. The boot takes more than one 45,000,000-clock run_until to reach the idle
# loop, so the profile spans two. The programs the boot loads have no symbols in the kernel object,
# so each of their sampled addresses is its own unnamed entry below the kernel, and a loop whose
# length divides the period gathers its samples on a few addresses: the check that the hottest
# entries are named looks at the kernel's addresses only, from its lowest named function up.
set -eu

mcp=$1
kernel=$2
kernel_object=$3
system_img=$4
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
trap 'exit 1' HUP INT TERM

"$mcp" "$kernel" --disk "$system_img" --symbols "$kernel_object" >"$scratch/out" <<'REQUESTS'
{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-11-25","capabilities":{},"clientInfo":{"name":"profile-test","version":"1"}}}
{"jsonrpc":"2.0","method":"notifications/initialized"}
{"jsonrpc":"2.0","id":2,"method":"tools/call","params":{"name":"profile_start"}}
{"jsonrpc":"2.0","id":3,"method":"tools/call","params":{"name":"run_until","arguments":{"clocks":45000000}}}
{"jsonrpc":"2.0","id":5,"method":"tools/call","params":{"name":"run_until","arguments":{"clocks":45000000}}}
{"jsonrpc":"2.0","id":4,"method":"tools/call","params":{"name":"profile_stop"}}
REQUESTS

if ! jq -e -s 'map(select(.id == 4))[0].result.structuredContent |
    .mode == "sampled" and .period == 1000 and .samples == 90000 and .unplaced == 0 and
    (.functions | map(.symbol)) as $names |
    (.functions | map(select(.symbol != null) | .address) | min) as $kernel |
    (.functions | map(select(.address >= $kernel)) | .[0:3] | all(.symbol != null)) and
    ($names | index("boot") != null and index("disk_read_words") != null and index("count_free") != null)' \
    "$scratch/out" >/dev/null; then
    echo "sampled_profile: the sampled boot profile does not name its hot functions" >&2
    jq -s -c 'map(select(.id == 4))[0].result' "$scratch/out" >&2
    exit 1
fi
