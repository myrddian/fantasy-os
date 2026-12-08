#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# Usage: tools_vi_undo.sh MCP KERNEL.c32n DISK-TOOL SYSTEM-IMG
# The undo and search of /BIN/VI (system/tools/vi, ADR 0015): u undoes the last change, one level,
# and a second u does it again; an insert session from i or o to Escape is one change. /TEXT and
# Return searches forward for the literal TEXT, wrapping at the end of the file, and n repeats it.
# u also takes out a line that p put and the lines of an insert session that pressed Return.
# It runs from the shell on the real kernel through MCP, on a scratch copy of the system disk that
# holds files in /S. Each step sends keys and reads the whole screen: rows 0 to 28 are the file
# and row 29 the status line. A failed :w keeps the [+], and HEXDUMP then shows that :wq after the
# undos wrote the file back byte for byte.
set -eu

mcp=$1
kernel=$2
disk_tool=$3
system_img=$4
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
trap 'exit 1' HUP INT TERM

INIT='{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-11-25","capabilities":{},"clientInfo":{"name":"tools-vi-undo-test","version":"1"}}}
{"jsonrpc":"2.0","method":"notifications/initialized"}'
STEP_CLOCKS=15000000 # loading VI, about 70 KB, reading the file and drawing the screen
KEY_CLOCKS=1000000   # VI taking one key and drawing the status line, and a changed line, again
DRAW_CLOCKS=5000000  # VI drawing the file's rows again, about 4,000,000

# shellcheck source=tests/integration/kernel/session.sh
. "$(dirname "$0")/session.sh"
# shellcheck source=tests/integration/kernel/vi_session.sh
. "$(dirname "$0")/vi_session.sh"

printf 'one\ntwo needle\nthree\nneedle four\n' >"$scratch/u.txt"
img=$scratch/vi.img
cp "$system_img" "$img"
"$disk_tool" "$img" mkdir /S
"$disk_tool" "$img" put "$scratch/u.txt" /S/U.TXT

start vi
cmd 'run VI /S/U.TXT'           # 1
key 'u' 1                       # 2
key 'dd' 2 1                    # 3
key 'u' 1 1                     # 4
key 'u' 1 1                     # 5
key 'u' 1 1                     # 6
key 'jonew\u001b' 6 2           # 7
key 'u' 1 1                     # 8
key 'x'                         # 9
key 'u' 1 1                     # 10
key 'ji\bX\u001b' 5 2           # 11
key 'u' 1 1                     # 12
key '/needle\n' 8               # 13
key 'n'                         # 14
key 'n'                         # 15
key '/nope\n' 6                 # 16
key 'l'                         # 17
key ':w /NOPE/X\n' 15           # 18
key 'l'                         # 19
key 'yyp' 3 1                   # 20
key 'u' 1 1                     # 21
key 'oab\ncd\u001b' 7 2          # 22
key 'u' 1 1                     # 23
key ':wq\n' 4                   # 24
cmd 'run HEXDUMP /S/U.TXT'      # 25
finish "$img"

view 1 'U.TXT 1,1' one 'two needle' three 'needle four'
view 2 'U.TXT 1,1' one 'two needle' three 'needle four' # u with no change does nothing
view 3 'U.TXT [+] 1,1' 'two needle' three 'needle four'
view 4 'U.TXT [+] 1,1' one 'two needle' three 'needle four' # u puts the line back
view 5 'U.TXT [+] 1,1' 'two needle' three 'needle four'     # a second u deletes it again
view 6 'U.TXT [+] 1,1' one 'two needle' three 'needle four'
view 7 'U.TXT [+] 3,3' one 'two needle' new three 'needle four'
view 8 'U.TXT [+] 2,1' one 'two needle' three 'needle four' # the whole o session is one change
status 8 'U.TXT [+] 2,1' 0 1
view 9 'U.TXT [+] 2,1' one 'wo needle' three 'needle four'
view 10 'U.TXT [+] 2,1' one 'two needle' three 'needle four' # u puts the character back
view 11 'U.TXT [+] 2,11' one 'two needleXthree' 'needle four'
# Backspace at column 0 joined the line above the session's first, and u puts both back.
view 12 'U.TXT [+] 3,1' one 'two needle' three 'needle four'
status 12 'U.TXT [+] 3,1' 0 2
status 13 'U.TXT [+] 4,1' 0 3   # /needle finds the next match
status 14 'U.TXT [+] 2,5' 4 1   # n wraps at the end of the file
status 15 'U.TXT [+] 4,1' 0 3
status 16 'not found' 0 3       # a missing text leaves the cursor
status 17 'U.TXT [+] 4,2' 1 3
status 18 "error: cannot write '/NOPE/X': not found"
status 19 'U.TXT [+] 4,3' 2 3   # a failed :w keeps the [+]
view 20 'U.TXT [+] 5,1' one 'two needle' three 'needle four' 'needle four'
view 21 'U.TXT [+] 4,3' one 'two needle' three 'needle four' # u takes the put line out
view 22 'U.TXT [+] 6,2' one 'two needle' three 'needle four' ab cd
# u takes out both lines of an insert session that split its line with Return.
view 23 'U.TXT [+] 4,3' one 'two needle' three 'needle four'
quit 24

# The undos left the text as it was, so :wq wrote the file back byte for byte.
dump 25 U.TXT "$scratch/u.txt"

echo "tools_vi_undo: all tests passed"

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
