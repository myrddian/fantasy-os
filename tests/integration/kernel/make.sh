#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# Usage: make.sh MCP KERNEL.c32n SYSTEM-IMG MAKE CC LD LIBC
# make as a CONS-32 program (spec/tools/make-v1.md), /BIN/MAKE on the system disk. The shell, driven
# through MCP, runs MAKE in /SRC/T, whose MAKEFILE builds HELLO from two sources with CC and LD;
# runs it again, when everything is up to date; runs HELLO; recompiles hello.c by hand, so that
# MAKE then only links; and runs a target whose command fails, one whose command cannot start and
# one that does not exist. MCP runs as a coprocess, so each command runs until the shell's prompt
# follows it rather than for a fixed time. The host's MAKE, CC and LD on a copy of /SRC/T must print the same lines.
set -eu

mcp=$1
kernel=$2
system_img=$3
absolute() {
    (cd "$(dirname "$1")" && printf '%s/%s\n' "$(pwd)" "$(basename "$1")")
}
host_make=$(absolute "$4")
host_cc=$(absolute "$5")
host_ld=$(absolute "$6")
libc=$(absolute "$7")
here=$(cd "$(dirname "$0")" && pwd)
scratch=$(mktemp -d)
mcp_pid=
cleanup() {
    exec 3>&- 4<&- || true
    if [ -n "$mcp_pid" ]; then
        kill "$mcp_pid" 2>/dev/null || true
    fi
    rm -rf "$scratch"
}
trap cleanup EXIT
trap 'exit 1' HUP INT TERM

STEP_CLOCKS=5000000   # the shell taking one piece of typed text
CHUNK_CLOCKS=10000000 # one poll of a running command
MAX_CHUNKS=100        # 1,000,000,000 clocks for one command at most
PROMPT='/SRC/T>'

fail() {
    echo "make: $*" >&2
    exit 1
}

mkfifo "$scratch/to-mcp" "$scratch/from-mcp"
"$mcp" "$kernel" --disk "$system_img" --disk-volatile <"$scratch/to-mcp" >"$scratch/from-mcp" 2>"$scratch/mcp.err" &
mcp_pid=$!
exec 3>"$scratch/to-mcp" 4<"$scratch/from-mcp"
id=1

# request JSON: sends one request and puts its reply in $scratch/reply.
request() {
    printf '%s\n' "$1" >&3
    IFS= read -r reply <&4 || fail "cons32-mcp stopped: $(cat "$scratch/mcp.err")"
    printf '%s\n' "$reply" >"$scratch/reply"
    jq -e '.error == null and (.result.isError // false) == false' "$scratch/reply" >/dev/null ||
        fail "request failed: $reply"
}

# tool NAME ARGUMENTS: calls an MCP tool.
tool() {
    id=$((id + 1))
    request "{\"jsonrpc\":\"2.0\",\"id\":$id,\"method\":\"tools/call\",\"params\":{\"name\":\"$1\",\"arguments\":$2}}"
}

# run_clocks N: runs N clocks and sets $clocks to the machine's clock count.
run_clocks() {
    tool run_until "{\"clocks\":$1}"
    clocks=$(jq -r '.result.structuredContent.state.clocks' "$scratch/reply")
}

# type_line TEXT: types TEXT and Enter, in pieces that fit the input FIFO's 32 entries.
type_line() {
    printf '%s\n' "$1" | fold -w 24 >"$scratch/pieces"
    while IFS= read -r piece; do
        tool console_type "{\"text\":\"$piece\"}"
        run_clocks "$STEP_CLOCKS"
    done <"$scratch/pieces"
    tool console_type '{"text":"\n"}'
}

# shell_run TEXT: types the shell command TEXT and runs until the prompt follows its line. The
# lines between go to $scratch/lines, and $took is the clocks it ran for.
shell_run() {
    started=$clocks
    type_line "$1"
    n=0
    while :; do
        run_clocks "$CHUNK_CLOCKS"
        tool console_read '{}'
        jq -c --arg line "$PROMPT $1" --arg prompt "$PROMPT" '
            .result.structuredContent.lines as $lines | ($lines | indices($line) | last) as $i |
            if $i == null then null else ($lines[$i + 1:] | index($prompt)) as $stop |
                if $stop == null then null else $lines[$i + 1:$i + 1 + $stop] end end
        ' "$scratch/reply" >"$scratch/found"
        if [ "$(cat "$scratch/found")" != null ]; then
            jq -r '.[]' "$scratch/found" >"$scratch/lines"
            break
        fi
        n=$((n + 1))
        [ "$n" -lt "$MAX_CHUNKS" ] || fail "'$1' did not finish: $(jq -c '.result.structuredContent.lines' "$scratch/reply")"
    done
    took=$((clocks - started))
}

# expect_output TEXT LINE...: the lines that shell_run TEXT printed are exactly LINE...
expect_output() {
    what=$1
    shift
    printf '%s\n' "$@" >"$scratch/want"
    cmp -s "$scratch/lines" "$scratch/want" ||
        fail "'$what' printed: $(cat "$scratch/lines"), want: $(cat "$scratch/want")"
}

init='{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-11-25","capabilities":{},"clientInfo":{"name":"make-test","version":"1"}}}'
request "$init"
printf '%s\n' '{"jsonrpc":"2.0","method":"notifications/initialized"}' >&3
clocks=0
run_clocks 50000000
run_clocks 10000000

# The host's make on a copy of /SRC/T, with CC and LD in PATH as the host's tools. The host's LD
# links LIBC, the C library that LD on CONS-32 finds as /SYS/LIB/LIBC.O.
mkdir "$scratch/host" "$scratch/bin"
cp -R "$here/src-t/." "$scratch/host/"
# Wrappers rather than links: cons32cc finds its runtime headers from the path it ran as.
printf '#!/bin/sh\nexec "%s" "$@"\n' "$host_cc" >"$scratch/bin/CC"
printf '#!/bin/sh\nexec "%s" --libc "%s" "$@"\n' "$host_ld" "$libc" >"$scratch/bin/LD"
chmod +x "$scratch/bin/CC" "$scratch/bin/LD"
(cd "$scratch/host" && PATH="$scratch/bin:$PATH" "$host_make") >"$scratch/host-build" ||
    fail "the host's make failed"
(cd "$scratch/host" && PATH="$scratch/bin:$PATH" "$host_make" HELLO) >"$scratch/host-again" ||
    fail "the host's second make failed"

# The prompt is / until cd, so cd runs for a fixed time; every later command waits for /SRC/T>.
type_line 'cd /SRC/T'
run_clocks "$STEP_CLOCKS"
shell_run 'run MAKE'
printf 'exit 0\n' >>"$scratch/host-build"
cmp -s "$scratch/lines" "$scratch/host-build" ||
    fail "the machine's make printed: $(cat "$scratch/lines"), the host's: $(cat "$scratch/host-build")"
expect_output 'run MAKE' 'CC hello.c' 'CC -I INC util_with_long_name.HC' \
    'LD -o HELLO hello.o util_with_long_name.o' 'exit 0'
echo "make: the full build ran $took clocks"

shell_run 'run MAKE HELLO'
printf 'exit 0\n' >>"$scratch/host-again"
cmp -s "$scratch/lines" "$scratch/host-again" ||
    fail "the machine's second make printed: $(cat "$scratch/lines"), the host's: $(cat "$scratch/host-again")"
expect_output 'run MAKE HELLO' "make: 'HELLO' is up to date." 'exit 0'
echo "make: the up-to-date check ran $took clocks"

shell_run 'run ./HELLO'
expect_output 'run ./HELLO' 'Hello from ./HELLO, linked on CONS-32' 'twice 6, argc 1' 'exit 7'

# A newer hello.o, written by CC, makes MAKE link again and compile nothing.
shell_run 'run CC hello.c'
expect_output 'run CC hello.c' 'exit 0'
shell_run 'run MAKE -f MAKEFILE'
expect_output 'run MAKE -f MAKEFILE' 'LD -o HELLO hello.o util_with_long_name.o' 'exit 0'
echo "make: the relink ran $took clocks"

# The first failing command stops MAKE, which names the target and exits 1.
shell_run 'run MAKE broken'
tail -n 2 "$scratch/lines" >"$scratch/tail"
printf '%s\n' 'make: broken: command failed (1)' 'exit 1' >"$scratch/want"
cmp -s "$scratch/tail" "$scratch/want" || fail "'run MAKE broken' printed: $(cat "$scratch/lines")"
head -n 1 "$scratch/lines" | grep -qx 'CC missing_source.c' ||
    fail "'run MAKE broken' did not print its command: $(cat "$scratch/lines")"
# A command that cannot start: sys_run names the TaskRunWith error before MAKE stops.
shell_run 'run MAKE notprog'
expect_output 'run MAKE notprog' './hello.c' 'TaskRunWith ./hello.c: -9 (not a program)' \
    "make: notprog: cannot run './hello.c'" 'exit 1'
shell_run 'run MAKE nothing'
expect_output 'run MAKE nothing' "make: no rule to make 'nothing'" 'exit 1'

echo "make: all tests passed"

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
