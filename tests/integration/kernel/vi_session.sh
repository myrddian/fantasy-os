# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# Sourced by tools_vi.sh and tools_vi_edit.sh after session.sh: typing keys to VI and checking
# its screens. The caller also sets KEY_CLOCKS and DRAW_CLOCKS.

# key TEXT [COUNT [DRAWS]]: types TEXT (a JSON string body) of COUNT keys, by default 1, at most
# 30, which leaves a margin in the input FIFO's 32 slots. It runs a key's clocks for each and a
# draw's for each of the DRAWS times the file's rows are drawn again, by default none, and reads
# the screen.
key() {
    keys "$1"
    key_left=$((${2:-1} + ${3:-0} * DRAW_CLOCKS / KEY_CLOCKS))
    while [ "$key_left" -gt 0 ]; do
        key_run=$((key_left < 40 ? key_left : 40))
        clocks $((key_run * KEY_CLOCKS))
        key_left=$((key_left - key_run))
    done
    screen
}

# repeat TEXT COUNT: TEXT COUNT times.
repeat() {
    awk -v text="$1" -v n="$2" 'BEGIN { for (i = 0; i < n; i++) printf "%s", text }'
}

lines_of() {
    jq -c -s --argjson n "$1" 'map(select(.id == 1000 + $n))[0].result.structuredContent' "$out"
}

# view STEP STATUS ROW...: step STEP's screen holds the ROWs from the top, ~ on each row after them
# to row 28 and the status line STATUS on row 29.
view() {
    view_step=$1
    view_status=$2
    shift 2
    jq -e -s --argjson n "$view_step" --arg status "$view_status" '
        (map(select(.id == 1000 + $n))[0].result.structuredContent.lines) as $lines |
        ($ARGS.positional | length) as $k |
        ($lines | length) == 30 and $lines[0:$k] == $ARGS.positional and
        all($lines[$k:29][]; . == "~") and $lines[29] == $status
    ' "$out" --args "$@" >/dev/null || fail "step $view_step: $(lines_of "$view_step")"
}

# status STEP STATUS [X Y]: step STEP's status line is STATUS, and the cursor is at X, Y.
status() {
    jq -e -s --argjson n "$1" --arg status "$2" --argjson x "${3:-null}" --argjson y "${4:-null}" '
        (map(select(.id == 1000 + $n))[0].result.structuredContent) as $s |
        $s.lines[29] == $status and ($x == null or ($s.cursor.x == $x and $s.cursor.y == $y))
    ' "$out" >/dev/null || fail "step $1: $(lines_of "$1")"
}

# view_file STEP STATUS FIRST LAST FILE: view, with lines FIRST to LAST of FILE as the rows.
view_file() {
    view_file_step=$1
    view_file_status=$2
    sed -n "$3,$4p" "$5" >"$scratch/rows"
    set --
    while IFS= read -r row; do
        set -- "$@" "$row"
    done <"$scratch/rows"
    view "$view_file_step" "$view_file_status" "$@"
}

# quit STEP: after :q, the screen was cleared, so the shell's exit line and prompt are at the top.
quit() {
    jq -e -s --argjson n "$1" '
        (map(select(.id == 1000 + $n))[0].result.structuredContent.lines) as $lines |
        $lines[0:2] == ["exit 0", "/>"] and all($lines[2:][]; . == "")
    ' "$out" >/dev/null || fail "step $1: $(lines_of "$1")"
}

# dump STEP NAME HOSTFILE: step STEP's HEXDUMP of /S/NAME shows the bytes of HOSTFILE.
dump() {
    dump_step=$1
    dump_name=$2
    hexdump -C "$3" | grep -v '^[0-9a-f]*$' >"$scratch/dump" || true
    set --
    while IFS= read -r row; do
        set -- "$@" "$row"
    done <"$scratch/dump"
    expect_lines "$dump_step" "/> run HEXDUMP /S/$dump_name" '/>' "$@" 'exit 0'
}

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
