#!/bin/sh
# Usage: tools_vi_edit.sh MCP KERNEL.c32n DISK-TOOL SYSTEM-IMG
# The edits of /BIN/VI (system/tools/vi, ADR 0015): insert mode from i, a and o, Return and
# Backspace in it, and x, dd, yy and p. It runs from the shell on the real kernel through MCP, on
# a scratch copy of the system disk that holds files in /S. Each step sends keys and reads the
# whole screen: rows 0 to 28 are the file and row 29 the status line. :q refuses while there are
# unsaved changes, and HEXDUMP then shows the bytes that :wq and :q! left in each file.
set -eu

mcp=$1
kernel=$2
disk_tool=$3
system_img=$4
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
trap 'exit 1' HUP INT TERM

INIT='{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-11-25","capabilities":{},"clientInfo":{"name":"tools-vi-edit-test","version":"1"}}}
{"jsonrpc":"2.0","method":"notifications/initialized"}'
BOOT_CLOCKS=50000000 # boot, the mount and loading /BIN/SHELL
STEP_CLOCKS=15000000 # loading VI, about 70 KB, reading the file and drawing the screen
KEY_CLOCKS=1000000   # VI taking one key and drawing the status line, and a changed line, again
DRAW_CLOCKS=5000000  # VI drawing the file's rows again, about 4,000,000

# shellcheck source=tests/integration/kernel/session.sh
. "$(dirname "$0")/session.sh"
# shellcheck source=tests/integration/kernel/vi_session.sh
. "$(dirname "$0")/vi_session.sh"

printf 'one two\nthree\n' >"$scratch/ed.txt"
printf 'keep\n' >"$scratch/keep.txt"
: >"$scratch/empty.txt"
printf 'abc\n' >"$scratch/one.txt"
img=$scratch/vi.img
cp "$system_img" "$img"
"$disk_tool" "$img" mkdir /S
for f in ed keep empty one; do
    "$disk_tool" "$img" put "$scratch/$f.txt" "/S/$(echo "$f" | tr a-z A-Z).TXT"
done

start vi
cmd 'run VI /S/ED.TXT'          # 1
key 'i\b\u001b' 3               # 2
key 'i'                         # 3
key 'hello' 5                   # 4
key '\u001b'                    # 5
key 'aX\u001b' 3                # 6
key '$a!\u001b' 4               # 7
key 'onew\u001b' 5 1            # 8
key '0li\n\u001b' 5 1           # 9
key 'i\b\u001b' 3 1             # 10
key '$a\b\b\u001b' 5            # 11
key 'a\tz\u001b' 4              # 12
key '0x' 2                      # 13
key 'x'                         # 14
key 'j$x' 3                     # 15
key 'kdd' 3 1                   # 16
key 'p' 1 1                     # 17
key 'kkyyp' 5 1                 # 18
key 'dj' 2                      # 19
key ':q\n' 3                    # 20
key 'l'                         # 21
key ':wq\n' 4                   # 22
cmd 'run VI /S/KEEP.TXT'        # 23
key 'yy' 2                      # 24
key 'x'                         # 25
key ':q\n' 3                    # 26
key ':q!\n' 4                   # 27
cmd 'run VI /S/EMPTY.TXT'       # 28
key 'i\b\u001b' 3               # 29
key 'x'                         # 30
key 'p'                         # 31
key 'dd' 2                      # 32
key 'p' 1 1                     # 33
key 'dd' 2 1                    # 34
key 'dd' 2                      # 35
key ':wq\n' 4                   # 36
cmd 'run VI /S/ONE.TXT'         # 37
key 'dd' 2 1                    # 38
key 'p' 1 1                     # 39
key 'oend\u001b' 5 1            # 40
key ':wq\n' 4                   # 41
cmd 'run HEXDUMP /S/ED.TXT'     # 42
cmd 'run HEXDUMP /S/KEEP.TXT'   # 43
cmd 'run HEXDUMP /S/EMPTY.TXT'  # 44
cmd 'run HEXDUMP /S/ONE.TXT'    # 45
finish "$img"

view 1 'ED.TXT 1,1' 'one two' 'three'
view 2 'ED.TXT 1,1' 'one two' 'three'          # Backspace at line 1, column 0 does nothing
status 2 'ED.TXT 1,1' 0 0
status 3 '-- INSERT --' 0 0
view 4 '-- INSERT --' 'helloone two' 'three'   # i puts the text in before the cursor
status 4 '-- INSERT --' 5 0
status 5 'ED.TXT [+] 1,5' 4 0                  # Escape moves one left, and [+] shows the change
view 6 'ED.TXT [+] 1,6' 'helloXone two' 'three' # a puts it in after the cursor
status 6 'ED.TXT [+] 1,6' 5 0
view 7 'ED.TXT [+] 1,14' 'helloXone two!' 'three'
view 8 'ED.TXT [+] 2,3' 'helloXone two!' 'new' 'three' # o opens a line below
status 8 'ED.TXT [+] 2,3' 2 1
view 9 'ED.TXT [+] 3,1' 'helloXone two!' 'n' 'ew' 'three' # Return splits the line
status 9 'ED.TXT [+] 3,1' 0 2
view 10 'ED.TXT [+] 2,1' 'helloXone two!' 'new' 'three' # Backspace at column 0 joins it again
status 10 'ED.TXT [+] 2,1' 0 1
view 11 'ED.TXT [+] 2,1' 'helloXone two!' 'n' 'three'   # Backspace takes out the byte before
view 12 'ED.TXT [+] 2,3' 'helloXone two!' 'n       z' 'three' # a tab goes in too
status 12 'ED.TXT [+] 2,3' 8 1
view 13 'ED.TXT [+] 2,1' 'helloXone two!' '        z' 'three' # x deletes the byte under the cursor
status 13 'ED.TXT [+] 2,1' 0 1
view 14 'ED.TXT [+] 2,1' 'helloXone two!' 'z' 'three'
view 15 'ED.TXT [+] 3,4' 'helloXone two!' 'z' 'thre'   # x on the last byte moves left
status 15 'ED.TXT [+] 3,4' 3 2
view 16 'ED.TXT [+] 2,1' 'helloXone two!' 'thre'       # dd takes the line out
status 16 'ED.TXT [+] 2,1' 0 1
view 17 'ED.TXT [+] 3,1' 'helloXone two!' 'thre' 'z'   # p puts it below the cursor's line
status 17 'ED.TXT [+] 3,1' 0 2
view 18 'ED.TXT [+] 2,1' 'helloXone two!' 'helloXone two!' 'thre' 'z' # yy then p copies it
status 18 'ED.TXT [+] 2,1' 0 1
view 19 'ED.TXT [+] 2,1' 'helloXone two!' 'helloXone two!' 'thre' 'z' # d then j does nothing
status 19 'ED.TXT [+] 2,1' 0 1
status 20 'unsaved changes; :q! to discard'    # :q refuses to lose the changes
status 21 'ED.TXT [+] 2,2' 1 1                 # and vi goes on, the changes kept
quit 22

view 23 'KEEP.TXT 1,1' keep
status 24 'KEEP.TXT 1,1' 0 0                   # yy changes nothing
view 25 'KEEP.TXT [+] 1,1' eep
status 26 'unsaved changes; :q! to discard'
quit 27                                        # :q! quits without writing

# An empty buffer: Backspace at line 1, column 0, x, p with nothing yanked and dd change nothing.
for n in 28 29 30 31 32; do
    view "$n" 'EMPTY.TXT 1,1' ''
done
view 33 'EMPTY.TXT [+] 2,1' '' ''              # dd yanked the empty line, which p puts
view 34 'EMPTY.TXT [+] 1,1' ''
view 35 'EMPTY.TXT [+] 1,1' ''
quit 36

view 37 'ONE.TXT 1,1' abc
view 38 'ONE.TXT [+] 1,1' ''                   # dd on the only line empties it
view 39 'ONE.TXT [+] 2,1' '' abc
view 40 'ONE.TXT [+] 3,3' '' abc end           # o on the last line
quit 41

# What :wq wrote, and that :q! wrote nothing.
printf 'helloXone two!\nhelloXone two!\nthre\nz\n' >"$scratch/ed-want"
printf '\nabc\nend\n' >"$scratch/one-want"
dump 42 ED.TXT "$scratch/ed-want"
dump 43 KEEP.TXT "$scratch/keep.txt"
dump 44 EMPTY.TXT "$scratch/empty.txt"
dump 45 ONE.TXT "$scratch/one-want"

echo "tools_vi_edit: all tests passed"
