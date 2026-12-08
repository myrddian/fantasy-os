#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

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
STEP_CLOCKS=5000000  # one command
ECHO_CLOCKS=30000000 # past ECHO's one-second sleep (16,000,000 clocks)

# shellcheck source=tests/integration/kernel/session.sh
. "$(dirname "$0")/session.sh"

# Print's shim, from the export table's order, and an address 4 bytes into it.
print_index=$(grep '^    { "' "$exports" | grep -n '^    { "Print"' | cut -d : -f 1)
print_shim=$(printf '%08x' $((0x2000 + 8 * (print_index - 1))))
print_inside=$(printf '%x' $((0x2000 + 8 * (print_index - 1) + 4)))

# Session 1: files and the monitor commands.
start files
screen
cmd 'help'
cmd 'help me' 16000000
cmd 'ls /BIN' 10000000 # a long listing can end mid-scroll
cmd 'LS /NOPE'
cmd 'cat /README.TXT' 10000000 # printing and scrolling it takes more than one step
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
cmd 'peek 1000 2'
cmd 'peek 1000000'
cmd 'poke 7FFFF0 CAFE'
cmd 'peek 0x7ffff0'
cmd 'poke 7FFFF1 1'
cmd 'sym Print'
cmd "sym $print_inside"
cmd 'sym NoSuch'
cmd 'sym malloc'
cmd 'sym 0'
cmd 'frob'
cmd 'peek 1018'
finish

# shellcheck disable=SC2046
set -- $("$disk_tool" "$system_img" ls /BIN | cut -f 1)
bin_count=$#

jq -e -s '(map(select(.id == 1001))[0].result.structuredContent.lines) as $l |
    ($l | index("boot: starting session")) != null and
    ($l | index("boot: launching /BIN/SHELL")) as $start | $start != null and
    $l[$start + 1:$start + 3] == ["CONS-32 shell. Type help for the commands.", "/>"]' \
    "$out" >/dev/null || fail "no greeting and prompt: $(jq -s -c 'map(select(.id == 1001))' "$out")"
expect 2 '/> help' '.[0] == "Commands:" and any(.[]; test("^  ls \\[path\\] +List a directory$")) and
    any(.[]; test("^  sym name\\|addr +")) and (map(select(. == "/>")) | length) == 1 and
    (index("/>") as $stop | .[$stop - 1] | test("^help NAME for a program.s help$"))'
expect_lines 3 '/> help me' '/>' "error: no help for 'me'" 'exit 1'
# shellcheck disable=SC2086
expect_lines 4 '/> ls /BIN' '/>' $("$disk_tool" "$system_img" ls /BIN | cut -f 1)
[ "$bin_count" -ge 25 ] || fail "/BIN holds $bin_count entries, expected at least 25"
set -- $("$disk_tool" "$system_img" ls /BIN/TST | cut -f 1)
[ "$#" -ge 11 ] || fail "/BIN/TST holds $# programs"
expect_lines 5 '/> LS /NOPE' '/>' "error: cannot list '/NOPE': not found"
expect_lines 6 '/> cat /README.TXT' '/>' "CONS-32 system disk" "" \
    "/HOME is for personal files. /WORK is the project directory shared through MCP." \
    "/BIN system programs, /BIN/TST test programs, /DEMO demos, /MUSIC MODs." \
    "Programs are ELF objects (spec/abi/elf-v1.md) that TaskRun loads." \
    "Each links the C library, /SYS/LIB/LIBC.O, whose heap grows from the pool." \
    "Type a program name directly. Bare names search /BIN, /DEMO, then here." \
    "/BIN/CC compiles, /BIN/LD links and /BIN/MAKE builds programs on the machine." \
    "CC finds the system headers in /SYS/INCLUDE. /SRC/T is a project to try:" \
    "cd /SRC/T, then make, then ./HELLO." \
    "File tools: ls -l, cp SRC DST, mv SRC DST, rm -r, mkdir -p." \
    "cat \"Build Notes.TXT\" | grep 'needs review' > REVIEW.LOG" "" \
    "mem          Show RAM, page pool and system heap usage" \
    "lisp         Open the native Lisp REPL" "robolisp     Play native Lisp Robo-Soccer" \
    "maze         Text maze, first-person 3D, Star Seeker, or graphics and sound" \
    "more /DEMO/README.TXT lists the demos." "" \
    "copper      Play Copper Steps" "synth       Play the synth demo" "modplay     Choose a MOD file" \
    "copblit     Rainbow Copper, wobbling logo and a Blitter-filled vector demo" \
    "            Press Q or Ctrl-C to return to the shell."
expect_lines 7 '/> cat /NOPE' '/>' "error: cannot show '/NOPE': not found"
expect_lines 8 '/> mkdir /TMP' '/>'
expect_lines 9 '/> ls' '/>' "BIN/" "DEMO/" "MUSIC/" "LISP/" "README.TXT" "SYS/" "SRC/" "HOME/" "WORK/" "TMP/"
expect_lines 10 '/> mkdir /BIN' '/>' "error: cannot make '/BIN': already exists"
expect_lines 11 '/> cd /tmp' '/TMP>'
expect_lines 12 '/TMP> cd /NOPE' '/TMP>' "error: cannot change to '/NOPE': not found"
expect_lines 13 '/TMP> cd' '/TMP>' "error: missing argument; usage: cd path"
expect_lines 14 '/TMP> cd ..' '/>'
expect_lines 15 '/> rm /TMP' '/>'
expect_lines 16 '/> ls /' '/>' "BIN/" "DEMO/" "MUSIC/" "LISP/" "README.TXT" "SYS/" "SRC/" "HOME/" "WORK/"
expect_lines 17 '/> rm /NOPE' '/>' "error: cannot remove '/NOPE': not found"
expect_lines 18 '/> peek 1000 2' '/>' "00001000: 4b323343 00000002"
expect_lines 19 '/> peek 1000000' '/>' "error: address 01000000 is outside RAM (00000000 to 00ffffff)"
# The poke target is in the middle of the page pool, between the code at its low end and the
# heaps at its high end, so no task in this session uses it.
expect_lines 20 '/> poke 7FFFF0 CAFE' '/>'
expect_lines 21 '/> peek 0x7ffff0' '/>' "007ffff0: 0000cafe"
expect_lines 22 '/> poke 7FFFF1 1' '/>' "error: address 007ffff1 is not word aligned"
expect_lines 23 '/> sym Print' '/>' "Print $print_shim"
expect_lines 24 "/> sym $print_inside" '/>' "Print+4"
expect_lines 25 '/> sym NoSuch' '/>' "error: no symbol 'NoSuch'"
# malloc is the C library's, linked into each program, and no kernel export.
expect_lines 26 '/> sym malloc' '/>' "error: no symbol 'malloc'"
expect_lines 27 '/> sym 0' '/>' "error: no symbol at 00000000"
expect_lines 28 '/> frob' '/>' "error: unknown command 'frob'; type help for the list"
# The info block's symbol count with the shell running includes both sets of kernel exports.
# The linked shell exports nothing.
profile_exports=$(dirname "$exports")/profile_exports.h
export_count=$(awk '/^    { "/ { count++ } END { print count }' "$exports" "$profile_exports")
expect_lines 29 '/> peek 1018' '/>' "00001018: $(printf '%08x' "$export_count")"

# Session 2: programs and tasks. Ids are handed out in turn: kernel 1, SHELL 2, HELLO 3, ECHO 4,
# SPIN 5, so the new shell after kill 2 is 6.
start tasks
cmd 'run /BIN/TST/HELLO'
cmd 'run NOPE'
keys 'run /BIN/TST/ECHO\n'
clocks "$STEP_CLOCKS"
keys 'hi there\n'
clocks "$ECHO_CLOCKS"
screen
cmd 'help'
cmd 'run /BIN/TST/SPIN &'
cmd 'ps'
cmd 'kill 5'
cmd 'ps'
cmd 'kill 99'
cmd 'kill 0'
cmd 'kill x'
cmd 'ps x'
cmd 'kill 2' "$BOOT_CLOCKS"
cmd 'ps'
cmd 'kill 1'
cmd 'run /BIN/TST/SPLIT'
cmd 'run /BIN/TST/DUPE'
cmd 'run /BIN/TST/NOLIBC'
cmd 'run /BIN/TST/DFREE'
cmd 'run /BIN/TST/ARGV x y'
cmd 'cd /BIN'
cmd 'run TST/ARGV  a   b '
cmd 'run NOPE x'
cmd 'run /BIN/TST/ARGV x &'
finish

expect_lines 1 '/> run /BIN/TST/HELLO' '/>' "HELLO from HolyC32" "exit 0"
expect_lines 2 '/> run NOPE' '/>' "error: cannot run 'NOPE': not found in /BIN, /DEMO or the current directory"
# Typed while ECHO runs, the line reaches ECHO, not the shell, and the shell answers afterwards.
expect_lines 3 '/> run /BIN/TST/ECHO' '/>' "ECHO got 8: hi there" "exit 8"
expect 4 '/> help' '.[0] == "Commands:"'
expect_lines 5 '/> run /BIN/TST/SPIN &' '/>' "task 5 started"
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
# The kernel task, which restarts the shell, cannot be killed.
expect_lines 15 '/> kill 1' '/>' "error: task 1 is the kernel task; it cannot be killed"
# SPLIT defines a global Split, as the shell's own helper is named, and runs beside the shell.
expect_lines 16 '/> run /BIN/TST/SPLIT' '/>' "SPLIT 3" "exit 0"
# DUPE defines TaskYield, which the kernel exports, and the refusal names it.
expect_lines 17 '/> run /BIN/TST/DUPE' '/>' "TaskRun: symbol TaskYield is exported already" \
    "error: cannot run '/BIN/TST/DUPE': already exists"
# NOLIBC, linked without the C library, calls malloc, which the kernel does not export.
expect_lines 18 '/> run /BIN/TST/NOLIBC' '/>' "TaskRun: unresolved symbol malloc" \
    "error: cannot run '/BIN/TST/NOLIBC': it needs a symbol nobody exports"
# DFREE frees a block twice: the C library's abort ends it alone, and the shell carries on.
expect_lines 19 '/> run /BIN/TST/DFREE' '/>' "abort" "exit -1"
# run passes the words after the program to it, joined by single spaces.
expect 20 '/> run /BIN/TST/ARGV x y' '.[0] == "ARGV 3 /BIN/TST/ARGV x y" and (.[1] | test("^exit [0-9]+$"))'
expect 22 '/BIN> run TST/ARGV  a   b' '.[0] == "ARGV 3 TST/ARGV a b" and (.[1] | test("^exit [0-9]+$"))'
expect_lines 23 '/BIN> run NOPE x' '/BIN>' "error: cannot run 'NOPE': not found in /BIN, /DEMO or the current directory"
expect 24 '/BIN> run /BIN/TST/ARGV x &' '(.[0] | test("^task [0-9]+ started$")) and .[1] == "/BIN> ARGV 2 /BIN/TST/ARGV x"'

# Session 3: a full input queue drops characters without hanging. ECHO sleeps while 288
# characters arrive, the kernel keeps the first 256 for it, and the newline afterwards ends its
# line. Then a command wraps onto the next row and the shell still answers.
start full
keys 'run /BIN/TST/ECHO\n'
clocks "$STEP_CLOCKS"
for c in a b c d e f g h i; do
    keys "$(printf "%32s" "" | tr ' ' "$c")"
    clocks 500000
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
# A key event is not a character: a press of Return (SDL scancode 40) between "he" and "lp" does
# not end the line. Hosts send Enter as U+000A.
keys 'he'
push $((0x01010028))
cmd 'lp'
finish

a32=$(printf "%32s" "" | tr ' ' a)
expect_lines 1 '/> run /BIN/TST/ECHO' '/>' "ECHO got 256: $a32" "exit 256"
jq -e -s '(map(select(.id == 1002))[0].result.structuredContent.lines) as $l |
    any($l[]; test("^error: unknown command .xxxxxxxx"))' "$out" >/dev/null ||
    fail "wrapped line: $(jq -s -c 'map(select(.id == 1002))' "$out")"
expect 3 '/> help' '.[0] == "Commands:"'
expect 4 '/> help' '.[0] == "Commands:" and all(.[]; test("unknown") | not)'

# Session 4: without /BIN/SHELL the kernel says so and idles.
cp "$system_img" "$scratch/noshell.img"
"$disk_tool" "$scratch/noshell.img" rm /BIN/SHELL
start noshell
screen
finish "$scratch/noshell.img"
jq -e -s '(map(select(.id == 1001))[0].result.structuredContent.lines) as $l |
    ($l | index("boot: starting session")) != null and
    ($l | index("boot: launching /BIN/SHELL")) as $start | $start != null and
    $l[$start + 1:$start + 3] == ["error: no /BIN/SHELL", ""]' "$out" >/dev/null ||
    fail "no message for a missing shell: $(jq -s -c 'map(select(.id == 1001))' "$out")"

# Session 5: with every task slot taken, a killed shell cannot start (-7), and the kernel tries
# again each second until a slot is free. FILL (task 3) fills the table with threads 4 to 63,
# then its thread SWAP (63, after the last of them ends) kills the shell, takes its slot (2) and
# ends three seconds later.
start full-table
keys 'run /BIN/TST/FILL &\n'
# FILL's 60 spawns, the kill and the take need about 5,000,000 clocks, so this step has twice that.
clocks $((2 * STEP_CLOCKS))
screen
clocks "$BOOT_CLOCKS"
clocks "$BOOT_CLOCKS"
screen
cmd 'help'
finish

# FILL prints after the shell's prompt, and the new shell's greeting follows its last line.
expect_lines 1 '/> run /BIN/TST/FILL &' '' "task 3 started" "/> FILL holds 60 threads, error -7" "FILL took slot 2"
expect_lines 2 '/> run /BIN/TST/FILL &' '/>' "task 3 started" "/> FILL holds 60 threads, error -7" "FILL took slot 2" \
    "FILL frees task 63" "CONS-32 shell. Type help for the commands."
expect 3 '/> help' '.[0] == "Commands:"'

# Session 6: a shell that ends at once is started again only after a second's pause, and after
# five quick ends in a row the kernel stops. HELLO stands in for the shell.
"$disk_tool" "$system_img" get /BIN/TST/HELLO "$scratch/hello.o"
cp "$system_img" "$scratch/quick.img"
"$disk_tool" "$scratch/quick.img" rm /BIN/SHELL
"$disk_tool" "$scratch/quick.img" put "$scratch/hello.o" /BIN/SHELL
start quick 24000000
for probe in 1 2 3 4 5 6 7 8 9 10; do
    screen
    clocks 4000000
done
clocks "$BOOT_CLOCKS"
clocks "$BOOT_CLOCKS"
screen
finish "$scratch/quick.img"

hello='HELLO from HolyC32'
# A sub-second sample interval catches the first run before the one-second restart,
# even when the packed loader's boot time changes.
jq -e -s --arg hello "$hello" 'any(.[] | select(.id >= 1001 and .id <= 1010);
    .result.structuredContent.lines as $l | ($l | index("boot: launching /BIN/SHELL")) as $i |
    $i != null and ($l[$i + 1:] | map(select(length != 0))) == [$hello])' "$out" >/dev/null ||
    fail 'did not observe a single shell start before the one-second restart'
expect_lines 11 'boot: launching /BIN/SHELL' '' "$hello" "$hello" "$hello" "$hello" "$hello" \
    "error: /BIN/SHELL ended 5 times in a row within a second; not restarting it"

# Session 7: run the disk's graphics demo and return to the foreground shell.
start graphics
cmd 'run copblit' 40000000 # Wait for a visible flip after loading COPBLIT, which links LIBGFX.
call video_inspect
keys 'q'
clocks 8000000 # Consume Q and return to the shell.
screen
finish

graphic_banner='COPBLIT. Q or Ctrl-C returns to the shell.'
expect 1 '/> run copblit' '.[0] == "COPBLIT. Q or Ctrl-C returns to the shell." and all(.[]; test("^TRAP|^exit") | not)'
jq -e -s 'map(select(.id == 2001))[0].result.structuredContent |
    .published > 0 and .raster_640.active and .raster_640.flips > 0' "$out" >/dev/null ||
    fail "COPBLIT did not present a buffered frame"
expect_lines 2 '/> run copblit' '/>' "$graphic_banner" 'exit 0'

echo "shell: all tests passed"

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
