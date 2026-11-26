#!/bin/sh
# Usage: shell.sh MCP KERNEL.c32n EXPORTS.c DISK-TOOL SYSTEM-IMG
# The shell (system/shell, spec/abi/kernel-v1.md#shell) on the real kernel and the system disk,
# driven through MCP: console_type types a command, run_until runs the machine for a clock budget
# and console_read shows the screen. Each command's output is checked as the lines that follow
# the last echo of "<prompt> <command>" on the screen.
set -eu

mcp=$1
kernel=$2
exports=$3
disk_tool=$4
system_img=$5
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
trap 'exit 1' HUP INT TERM

INIT='{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-11-25","capabilities":{},"clientInfo":{"name":"shell-test","version":"1"}}}
{"jsonrpc":"2.0","method":"notifications/initialized"}'
BOOT_CLOCKS=50000000 # boot, the mount and loading /BIN/SHELL
STEP_CLOCKS=5000000  # one command
ECHO_CLOCKS=30000000 # past ECHO's one-second sleep (16,000,000 clocks)

fail() {
    echo "shell: $*" >&2
    exit 1
}

# A session is a list of requests built up by these helpers. Step n's console_read has id 1000 + n.
start() {
    requests=$scratch/$1.in
    out=$scratch/$1.json
    id=10
    step=0
    echo "$INIT" >"$requests"
    clocks "$BOOT_CLOCKS"
}

clocks() {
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

finish() {
    "$mcp" "$kernel" --disk "${1:-$system_img}" <"$requests" >"$out" || fail "cons32-mcp failed"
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

# Session 1: files and the monitor commands.
start files
screen
cmd 'help'
cmd 'help me'
cmd 'ls /BIN'
cmd 'LS /NOPE'
cmd 'cat /README.TXT'
cmd 'cat /NOPE'
cmd 'mkdir /TMP'
cmd 'ls'
cmd 'mkdir /BIN'
cmd 'cd /tmp'
cmd 'cd /NOPE'
cmd 'cd'
cmd 'cd ..'
cmd 'rm /TMP'
cmd 'ls /'
cmd 'rm /NOPE'
cmd 'peek 3FFF00 2'
cmd 'peek 1000000'
cmd 'poke 3FFF40 CAFE'
cmd 'peek 0x3fff40'
cmd 'poke 3FFF41 1'
cmd 'sym Print'
cmd 'sym 400044'
cmd 'sym NoSuch'
cmd 'sym 0'
cmd 'frob'
finish

# shellcheck disable=SC2046
set -- $("$disk_tool" "$system_img" ls /BIN | cut -f 1)
bin_count=$#
print_index=$(grep '^    { "' "$exports" | grep -n '^    { "Print"' | cut -d : -f 1)
print_shim=$(printf '%08x' $((0x400000 + 8 * (print_index - 1))))

jq -e -s '(map(select(.id == 1001))[0].result.structuredContent.lines) as $l |
    $l[0] == "CONS-32 kernel 1" and $l[1] == "CONS-32 shell. Type help for the commands." and $l[2] == "/>"' \
    "$out" >/dev/null || fail "no greeting and prompt: $(jq -s -c 'map(select(.id == 1001))' "$out")"
expect 2 '/> help' '.[0] == "Commands:" and any(.[]; test("^  ls \\[path\\] +List a directory$")) and
    any(.[]; test("^  sym name\\|addr +")) and (map(select(. == "/>")) | length) == 1'
expect_lines 3 '/> help me' '/>' "error: too many arguments; usage: help"
# shellcheck disable=SC2086
expect_lines 4 '/> ls /BIN' '/>' $("$disk_tool" "$system_img" ls /BIN | cut -f 1)
[ "$bin_count" -ge 11 ] || fail "/BIN holds $bin_count programs"
expect_lines 5 '/> LS /NOPE' '/>' "error: cannot list '/NOPE': not found"
expect_lines 6 '/> cat /README.TXT' '/>' "CONS-32 system disk" "" \
    "/BIN holds the programs. Each is an ELF relocatable object (spec/abi/elf-v1.md)" \
    "that the kernel loads with TaskRun (spec/abi/kernel-v1.md#programs)."
expect_lines 7 '/> cat /NOPE' '/>' "error: cannot show '/NOPE': not found"
expect_lines 8 '/> mkdir /TMP' '/>'
expect_lines 9 '/> ls' '/>' "BIN/" "README.TXT" "TMP/"
expect_lines 10 '/> mkdir /BIN' '/>' "error: cannot make '/BIN': already exists"
expect_lines 11 '/> cd /tmp' '/TMP>'
expect_lines 12 '/TMP> cd /NOPE' '/TMP>' "error: cannot change to '/NOPE': not found"
expect_lines 13 '/TMP> cd' '/TMP>' "error: missing argument; usage: cd path"
expect_lines 14 '/TMP> cd ..' '/>'
expect_lines 15 '/> rm /TMP' '/>'
expect_lines 16 '/> ls /' '/>' "BIN/" "README.TXT"
expect_lines 17 '/> rm /NOPE' '/>' "error: cannot remove '/NOPE': not found"
expect_lines 18 '/> peek 3FFF00 2' '/>' "003fff00: 4b323343 00000001"
expect_lines 19 '/> peek 1000000' '/>' "error: address 01000000 is outside RAM (00000000 to 00ffffff)"
expect_lines 20 '/> poke 3FFF40 CAFE' '/>'
expect_lines 21 '/> peek 0x3fff40' '/>' "003fff40: 0000cafe"
expect_lines 22 '/> poke 3FFF41 1' '/>' "error: address 003fff41 is not word aligned"
expect_lines 23 '/> sym Print' '/>' "Print $print_shim"
expect_lines 24 '/> sym 400044' '/>' "Print+4"
expect_lines 25 '/> sym NoSuch' '/>' "error: no symbol 'NoSuch'"
expect_lines 26 '/> sym 0' '/>' "error: no symbol at 00000000"
expect_lines 27 '/> frob' '/>' "error: unknown command 'frob'; type help for the list"

# Session 2: programs and tasks. Ids are handed out in turn: kernel 1, SHELL 2, HELLO 3, ECHO 4,
# SPIN 5, so the new shell after kill 2 is 6.
start tasks
cmd 'run HELLO'
cmd 'run NOPE'
keys 'run ECHO\n'
clocks "$STEP_CLOCKS"
keys 'hi there\n'
clocks "$ECHO_CLOCKS"
screen
cmd 'help'
cmd 'run SPIN &'
cmd 'ps'
cmd 'kill 5'
cmd 'ps'
cmd 'kill 99'
cmd 'kill 0'
cmd 'kill x'
cmd 'ps x'
cmd 'kill 2' "$BOOT_CLOCKS"
cmd 'ps'
finish

expect_lines 1 '/> run HELLO' '/>' "HELLO from HolyC32" "exit 0"
expect_lines 2 '/> run NOPE' '/>' "error: cannot run '/BIN/NOPE': not found"
# Typed while ECHO runs, the line reaches ECHO, not the shell, and the shell answers afterwards.
expect_lines 3 '/> run ECHO' '/>' "ECHO got 8: hi there" "exit 8"
expect 4 '/> help' '.[0] == "Commands:"'
expect_lines 5 '/> run SPIN &' '/>' "task 5 started"
expect 6 '/> ps' '.[0] == "ID STATE    PRIORITY    NAME            PAGES" and
    any(.[]; test("^ 0 ready    background  idle +0$")) and
    any(.[]; test("^ 1 blocked  system      kernel +0$")) and
    any(.[]; test("^ 2 running  interactive SHELL +16$")) and
    any(.[]; test("^ 5 (ready|running) +background  SPIN +16$"))'
expect_lines 7 '/> kill 5' '/>' "killed task 5"
expect 8 '/> ps' 'any(.[]; test("SHELL")) and all(.[]; test("SPIN") | not)'
expect_lines 9 '/> kill 99' '/>' "error: no task 99"
expect_lines 10 '/> kill 0' '/>' "error: task 0 is the idle task; it cannot be killed"
expect_lines 11 '/> kill x' '/>' "error: 'x' is not a task id; usage: kill id"
expect_lines 12 '/> ps x' '/>' "error: too many arguments; usage: ps"
# Killing the shell ends it, and the kernel starts it again.
expect_lines 13 '/> kill 2' '/>' "CONS-32 shell. Type help for the commands."
expect 14 '/> ps' 'any(.[]; test("^ 6 running  interactive SHELL +16$")) and all(.[]; test("^ 2 ") | not)'

# Session 3: a full input buffer drops characters without hanging. ECHO sleeps while 96
# characters arrive, the kernel keeps the first 64 for it, and the newline afterwards ends its
# line. Then an over-long shell line is cut at the line limit and the shell still answers.
start full
keys 'run ECHO\n'
clocks "$STEP_CLOCKS"
for c in a b c; do
    keys "$(printf "%32s" "" | tr ' ' "$c")"
    clocks 1000000
done
clocks "$ECHO_CLOCKS"
keys '\n'
clocks "$STEP_CLOCKS"
screen
for c in x y z; do
    keys "$(printf "%32s" "" | tr ' ' "$c")"
    clocks 1000000
done
cmd ''
cmd 'help'
finish

a32=$(printf "%32s" "" | tr ' ' a)
expect_lines 1 '/> run ECHO' '/>' "ECHO got 64: $a32" "exit 64"
jq -e -s '(map(select(.id == 1002))[0].result.structuredContent.lines) as $l |
    any($l[]; test("^error: unknown command .xxxxxxxx"))' "$out" >/dev/null ||
    fail "over-long line: $(jq -s -c 'map(select(.id == 1002))' "$out")"
expect 3 '/> help' '.[0] == "Commands:"'

# Session 4: without /BIN/SHELL the kernel says so and idles.
cp "$system_img" "$scratch/noshell.img"
"$disk_tool" "$scratch/noshell.img" rm /BIN/SHELL
start noshell
screen
finish "$scratch/noshell.img"
jq -e -s '(map(select(.id == 1001))[0].result.structuredContent.lines) as $l |
    $l[0] == "CONS-32 kernel 1" and $l[1] == "error: no /BIN/SHELL" and $l[2] == ""' "$out" >/dev/null ||
    fail "no message for a missing shell: $(jq -s -c 'map(select(.id == 1001))' "$out")"

echo "shell: all tests passed"
