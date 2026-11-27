#!/bin/sh
# Usage: tools_vi.sh MCP KERNEL.c32n DISK-TOOL SYSTEM-IMG
# The editor /BIN/VI (system/tools/vi, ADR 0015), run from the shell on the real kernel through
# MCP, on a scratch copy of the system disk that holds files in /S: a 40-line file whose first
# line has words and whose second has a tab and a control byte, a file without a final newline,
# an empty file, a file of 0D 0A lines, a 200-column line, 2,000 numbered lines and 100 KiB of
# lines. Each step sends keys and reads the whole screen: rows 0 to 28 are the file and row 29 the
# status line. HEXDUMP and LS -l then show that :wq on an unchanged file writes it again byte for
# byte.
set -eu

mcp=$1
kernel=$2
disk_tool=$3
system_img=$4
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
trap 'exit 1' HUP INT TERM

INIT='{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-11-25","capabilities":{},"clientInfo":{"name":"tools-vi-test","version":"1"}}}
{"jsonrpc":"2.0","method":"notifications/initialized"}'
BOOT_CLOCKS=50000000 # boot, the mount and loading /BIN/SHELL
STEP_CLOCKS=10000000 # loading VI, reading the file and drawing the screen
BIG_CLOCKS=30000000  # loading VI and reading 2,000 lines
HUGE_CLOCKS=50000000 # loading VI and reading 100 KiB, which takes about 40,000,000
KEY_CLOCKS=1000000   # VI taking one key and drawing the status line again
DRAW_CLOCKS=5000000  # VI drawing the file's rows again, about 4,000,000
DOWN=$((0x01000000 | 0x10000 | 81)) # a press of the down arrow (SDL scancode 81), a key event
UP=$((0x01000000 | 0x10000 | 82))

# shellcheck source=tests/integration/kernel/session.sh
. "$(dirname "$0")/session.sh"

# key TEXT [COUNT [DRAWS]]: types TEXT (a JSON string body) of COUNT keys, by default 1, at most
# 30, which leaves a margin in the input FIFO's 32 slots. It runs a key's clocks for each and a draw's for each of the DRAWS
# times the file's rows are drawn again, by default none, and reads the screen.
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

first='int x = foo(bar_1, 2);'
{
    echo "$first"
    printf 'a\tb\001c\n'
    seq 3 40 | awk '{ print "line " $0 }'
} >"$scratch/a.txt"
printf 'abc\ndef' >"$scratch/noeol.txt"
: >"$scratch/empty.txt"
printf 'one\r\ntwo\r\n' >"$scratch/crlf.txt"
wide=$(repeat 0123456789 20)
printf '%s\nend\n' "$wide" >"$scratch/wide.txt"
seq 1 2000 | awk '{ print "line " $0 }' >"$scratch/big.txt"
# About 100 KiB of lines of 6 to 70 bytes, so lines cross every 4 KiB boundary.
awk 'BEGIN {
    for (i = 1; i <= 2700; i++) {
        s = "row " i " "
        for (k = 0; k < (i * 7) % 61; k++) s = s "x"
        print s
    }
}' >"$scratch/huge.txt"
huge_size=$(wc -c <"$scratch/huge.txt" | tr -d ' ')
[ "$huge_size" -gt 100000 ] || fail "huge.txt has only $huge_size bytes"
img=$scratch/vi.img
cp "$system_img" "$img"
"$disk_tool" "$img" mkdir /S
for f in a noeol empty crlf wide big huge; do
    "$disk_tool" "$img" put "$scratch/$f.txt" "/S/$(echo "$f" | tr a-z A-Z).TXT"
done

start vi
cmd 'run VI /S/A.TXT'          # 1
key '$'                        # 2
key '0'                        # 3
key 'w'                        # 4
key 'w'                        # 5
key 'wwwww' 5                  # 6
key 'ww' 2                     # 7
key 'b'                        # 8
key 'b'                        # 9
key "$(repeat b 8)" 8          # 10
key 'jll' 3                    # 11
key 'k'                        # 12
key "$(repeat j 30)" 30 2      # 13
key "$(repeat k 30)" 30 2      # 14
push "$DOWN"
clocks "$KEY_CLOCKS"
screen                         # 15
push "$UP"
clocks "$KEY_CLOCKS"
screen                         # 16
key ':x' 2                     # 17
key '\n'                       # 18
key 'l'                        # 19
key ':\u001b' 2                # 20
key ':\b' 2                    # 21
key ':q\n' 3                   # 22
cmd 'run VI'                   # 23
key ':w\n' 3                   # 24
key ':wq\n' 4                  # 25
key ':w /NOPE/X.TXT\n' 15      # 26
key 'l'                        # 27
key ':q\n' 3                   # 28
cmd 'run VI /S/NOEOL.TXT'      # 29
key ':wq\n' 4                  # 30
cmd 'run VI /S/EMPTY.TXT'      # 31
key ':wq\n' 4                  # 32
cmd 'run VI /S/CRLF.TXT'       # 33
key ':w\n' 3                   # 34
key ':q\n' 3                   # 35
cmd 'run VI /S/NEW.TXT'        # 36
key ':wq\n' 4                  # 37
cmd 'run VI /S/NOEOL.TXT'      # 38
key ':w /S/COPY.TXT\n' 15      # 39
key 'l'                        # 40
key ':q\n' 3                   # 41
cmd 'run VI /S/WIDE.TXT'       # 42
key '$'                        # 43
key 'j'                        # 44
key 'k'                        # 45
key 'w'                        # 46
key 'w'                        # 47
key ':q\n' 3                   # 48
cmd 'run VI /S/BIG.TXT' "$BIG_CLOCKS" # 49
key "$(repeat j 30)" 30 2      # 50
key "$(repeat k 30)" 30 2      # 51
key ':q\n' 3                   # 52
cmd 'run VI a b'               # 53
cmd 'run VI -x'                # 54
cmd 'run VI /S'                # 55
cmd 'run HEXDUMP /S/NOEOL.TXT' # 56
cmd 'run HEXDUMP /S/EMPTY.TXT' # 57
cmd 'run HEXDUMP /S/CRLF.TXT'  # 58
cmd 'run HEXDUMP /S/COPY.TXT'  # 59
cmd 'run HEXDUMP /S/NEW.TXT'   # 60
cmd 'run LS -l /S'             # 61
cmd 'ls /'                     # 62
cmd 'run VI /S/HUGE.TXT' "$HUGE_CLOCKS" # 63
key ':wq\n' 40                 # 64: joining and writing 100 KiB
cmd 'run LS -l /S/HUGE.TXT'    # 65
# HEXDUMP windows across the 4 KiB and 64 KiB boundaries, in the middle and at the end.
huge_windows="4090 65530 51200 $((huge_size - 20))"
for offset in $huge_windows; do
    keys "run HEXDUMP -s $offset " # the whole line needs more than the input FIFO's 32 slots
    clocks "$KEY_CLOCKS"
    cmd '-n 20 /S/HUGE.TXT'    # 66 to 69
done
finish "$img"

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

# The first page: lines 1 to 29, the tab to column 8 and the byte 01 as ?.
sed -n '3,29p' "$scratch/a.txt" >"$scratch/a-rows"
set -- "$first" 'a       b?c'
while IFS= read -r row; do
    set -- "$@" "$row"
done <"$scratch/a-rows"
view 1 'A.TXT 1,1' "$@"
status 1 'A.TXT 1,1' 0 0
status 2 'A.TXT 1,22' 21 0
status 3 'A.TXT 1,1' 0 0
status 4 'A.TXT 1,5' 4 0      # w: int to x
status 5 'A.TXT 1,7' 6 0      # to =
status 6 'A.TXT 1,20' 19 0    # foo, (, bar_1, the comma and 2
status 7 'A.TXT 2,1' 0 1      # ); and then the next line
status 8 'A.TXT 1,21' 20 0    # b: back to );
status 9 'A.TXT 1,20' 19 0
status 10 'A.TXT 1,1' 0 0     # b at the start of the file stays there
status 11 'A.TXT 2,3' 8 1     # past the tab, which spans columns 1 to 7
status 12 'A.TXT 1,3' 2 0     # k keeps the column
view_file 13 'A.TXT 31,3' 3 31 "$scratch/a.txt" # j past the bottom scrolls a line at a time
status 13 'A.TXT 31,3' 2 28
status 14 'A.TXT 1,3' 2 0     # k past the top scrolls back
status 15 'A.TXT 2,3' 8 1     # the down arrow moves as j does
status 16 'A.TXT 1,3' 2 0
status 17 ':x' 2 29
status 18 'unknown command: x'
status 19 'A.TXT 1,4' 3 0     # any key clears the message
status 20 'A.TXT 1,4' 3 0     # Escape cancels a command
status 21 'A.TXT 1,4' 3 0     # so does Backspace on an empty one
quit 22

view 23 '[No Name] 1,1' ''
status 24 'no file name'
status 25 'no file name'      # :wq does not quit without a name
status 26 "error: cannot write '/NOPE/X.TXT': not found"
status 27 '[No Name] 1,1'
quit 28

view 29 'NOEOL.TXT 1,1' abc def
quit 30
view 31 'EMPTY.TXT 1,1' ''
quit 32
view 33 'CRLF.TXT 1,1' 'one?' 'two?'
status 34 'CRLF.TXT: 2 lines written'
quit 35
view 36 'NEW.TXT 1,1' ''
quit 37
status 39 'COPY.TXT: 2 lines written'
status 40 'COPY.TXT 1,2' 1 0  # :w NAME names the buffer
quit 41

view 42 'WIDE.TXT 1,1' "$(repeat 0123456789 8)" "$(repeat 0123456789 8)" "$(repeat 0123456789 4)" end
status 43 'WIDE.TXT 1,200' 39 2 # the cursor follows the line onto its third row
status 44 'WIDE.TXT 2,3' 2 3
status 45 'WIDE.TXT 1,200' 39 2
status 46 'WIDE.TXT 2,1' 0 3    # w moves from the last word to the next line
status 47 'WIDE.TXT 2,3' 2 3    # and at the end of the file to its last character
quit 48

view_file 49 'BIG.TXT 1,1' 1 29 "$scratch/big.txt"
view_file 50 'BIG.TXT 31,1' 3 31 "$scratch/big.txt"
view_file 51 'BIG.TXT 1,1' 1 29 "$scratch/big.txt"
quit 52

expect_lines 53 '/> run VI a b' '/>' 'usage: vi [FILE]' 'exit 1'
expect_lines 54 '/> run VI -x' '/>' 'usage: vi [FILE]' 'exit 1'
expect_lines 55 '/> run VI /S' '/>' "error: cannot read '/S': not valid here" 'exit 1'

# :wq wrote each unchanged file back byte for byte, :w NAME made a copy and :wq made the new file
# empty. MCP never writes the disk image back, so HEXDUMP on CONS-32 shows the files: it prints
# what hexdump -C prints on the host, less the final offset line.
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
dump 56 NOEOL.TXT "$scratch/noeol.txt"
dump 57 EMPTY.TXT "$scratch/empty.txt"
dump 58 CRLF.TXT "$scratch/crlf.txt"
dump 59 COPY.TXT "$scratch/noeol.txt"
dump 60 NEW.TXT "$scratch/empty.txt"
# Each write stamped the file again: its stamp is past the one cons32-disk gave it.
for name in NOEOL.TXT EMPTY.TXT CRLF.TXT; do
    before=$("$disk_tool" "$img" ls -l /S | awk -F '\t' -v name="$name" '$1 == name { print $3 }')
    expect 61 '/> run LS -l /S' "any(.[]; split(\" \") | map(select(. != \"\")) |
        .[3] == \"$name\" and (.[2] | tonumber) > $before)"
done
expect 62 '/> ls /' 'all(.[]; . != "NOPE/")' # the failed :w made nothing

# :wq on 100 KiB writes it whole: the size, a new stamp and the bytes at each window are the same.
view_file 63 'HUGE.TXT 1,1' 1 29 "$scratch/huge.txt"
quit 64
huge_before=$("$disk_tool" "$img" ls -l /S | awk -F '\t' '$1 == "HUGE.TXT" { print $3 }')
expect 65 '/> run LS -l /S/HUGE.TXT' "(.[0] | split(\" \") | map(select(. != \"\"))) as \$f |
    \$f[1] == \"$huge_size\" and (\$f[2] | tonumber) > $huge_before and \$f[3] == \"/S/HUGE.TXT\""
dump_step=66
for offset in $huge_windows; do
    hexdump -C -s "$offset" -n 20 "$scratch/huge.txt" | grep -v '^[0-9a-f]*$' >"$scratch/dump"
    set --
    while IFS= read -r row; do
        set -- "$@" "$row"
    done <"$scratch/dump"
    expect_lines "$dump_step" "/> run HEXDUMP -s $offset -n 20 /S/HUGE.TXT" '/>' "$@" 'exit 0'
    dump_step=$((dump_step + 1))
done

echo "tools_vi: all tests passed"
