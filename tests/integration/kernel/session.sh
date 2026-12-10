# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# Sourced by shell.sh: MCP sessions on the real kernel. A session is a list of requests that the
# helpers build up, sent to cons32-mcp at once by finish, and its screens are checked afterwards.
# The caller sets mcp, kernel, system_img, scratch, INIT and STEP_CLOCKS.

# Allow the packed kernel to relocate, mount the disk and launch the shell.
BOOT_CLOCKS=${BOOT_CLOCKS:-60000000}

fail() {
    echo "shell: $*" >&2
    exit 1
}

# A session is a list of requests built up by these helpers. Step n's console_read has id 1000 + n
# and call n's tool call has id 2000 + n.
# start NAME [CLOCKS]: a new session, which first runs CLOCKS, by default BOOT_CLOCKS.
start() {
    requests=$scratch/$1.in
    out=$scratch/$1.json
    id=10
    step=0
    calls=0
    echo "$INIT" >"$requests"
    clocks "${2:-$BOOT_CLOCKS}"
}

clocks() {
    remaining=$1
    while [ "$remaining" -gt 50000000 ]; do
        clock_request 50000000
        remaining=$((remaining - 50000000))
    done
    clock_request "$remaining"
}

clock_request() {
    printf '{"jsonrpc":"2.0","id":%d,"method":"tools/call","params":{"name":"run_until","arguments":{"clocks":%d}}}\n' \
        "$id" "$1" >>"$requests"
    id=$((id + 1))
}

# keys TEXT: TEXT is a JSON string body, so a newline is written \n.
keys() {
    printf '{"jsonrpc":"2.0","id":%d,"method":"tools/call","params":{"name":"console_type","arguments":{"text":"%s"}}}\n' \
        "$id" "$1" >>"$requests"
    id=$((id + 1))
}

# push WORD: queues one raw input event.
push() {
    printf '{"jsonrpc":"2.0","id":%d,"method":"tools/call","params":{"name":"input_push","arguments":{"word":%d}}}\n' \
        "$id" "$1" >>"$requests"
    id=$((id + 1))
}

# call TOOL [ARGUMENTS]: calls a tool with a JSON object of arguments, by default {}.
call() {
    calls=$((calls + 1))
    printf '{"jsonrpc":"2.0","id":%d,"method":"tools/call","params":{"name":"%s","arguments":%s}}\n' \
        "$((2000 + calls))" "$1" "${2:-"{}"}" >>"$requests"
}

screen() {
    step=$((step + 1))
    printf '{"jsonrpc":"2.0","id":%d,"method":"tools/call","params":{"name":"console_read"}}\n' \
        "$((1000 + step))" >>"$requests"
}

# cmd TEXT [CLOCKS]: types TEXT and Enter, runs and reads the screen.
cmd() {
    keys "$1\\n"
    clocks "${2:-$STEP_CLOCKS}"
    screen
}

# finish [DISK [DISK-OUT]]: run the queued MCP requests and optionally export the guest disk.
# GRAPHICS_ARGS, when set, is split into words and passed to cons32-mcp after the other options,
# for example '--graphics v2'. Unset, the machine is V1.
finish() {
    disk_export=${2:-}
    set -- "$kernel" --disk "${1:-$system_img}"
    if [ -n "$disk_export" ]; then
        set -- "$@" --disk-out "$disk_export"
    else
        set -- "$@" --disk-volatile
    fi
    # shellcheck disable=SC2086
    set -- "$@" ${GRAPHICS_ARGS:-}
    "$mcp" "$@" <"$requests" >"$out" || fail "cons32-mcp failed"
    jq -e -s 'all(.[]; .error == null and (.result.isError // false) == false)' "$out" >/dev/null ||
        fail "a request failed: $(jq -s -c 'map(select(.error != null or .result.isError == true))' "$out")"
}

# expect STEP LINE FILTER: on step STEP's screen, the lines after the last one equal to LINE pass
# the jq FILTER.
expect() {
    jq -e -s --argjson n "$1" --arg line "$2" "
        (map(select(.id == 1000 + \$n))[0].result.structuredContent.lines) as \$lines |
        (\$lines | indices(\$line) | last) as \$i |
        \$i != null and (\$lines[\$i + 1:] | $3)
    " "$out" >/dev/null ||
        fail "step $1, after '$2': $(jq -s -c "map(select(.id == 1000 + $1))[0].result.structuredContent.lines" "$out")"
}

# expect_lines STEP LINE PROMPT OUTPUT...: the lines after LINE are OUTPUT, then PROMPT.
expect_lines() {
    n=$1
    line=$2
    prompt=$3
    shift 3
    jq -e -s --argjson n "$n" --arg line "$line" --arg prompt "$prompt" '
        (map(select(.id == 1000 + $n))[0].result.structuredContent.lines) as $lines |
        ($lines | indices($line) | last) as $i |
        ($ARGS.positional + [$prompt]) as $want |
        $i != null and $lines[$i + 1:$i + 1 + ($want | length)] == $want
    ' "$out" --args "$@" >/dev/null ||
        fail "step $n, after '$line': $(jq -s -c "map(select(.id == 1000 + $n))[0].result.structuredContent.lines" "$out")"
}

# sys_ls_names PATH: the names ls -1 prints for PATH on the system disk, directories first, each group
# by name without regard to case.
sys_ls_names() {
    "$disk_tool" "$system_img" ls "$1" | awk -F '\t' '{ printf "%d\t%s\t%s\n", ($2 == "<DIR>" ? 0 : 1), tolower($1), $1 }' |
        LC_ALL=C sort -t "$(printf '\t')" -k1,1n -k2,2 | cut -f 3
}

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
