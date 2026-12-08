#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# The packaged native Lisp editor on a disposable guest disk.
set -eu
mcp=$1
kernel=$2
disk_tool=$3
system_img=$4
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
trap 'exit 1' HUP INT TERM

INIT='{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-11-25","capabilities":{},"clientInfo":{"name":"emacs-test","version":"1"}}}
{"jsonrpc":"2.0","method":"notifications/initialized"}'
STEP_CLOCKS=180000000
. "$(dirname "$0")/session.sh"

# One physical Ctrl chord, including both releases. Ctrl-C also has a text event.
chord() {
    push $((0x1010000 + 224))
    push $((0x1010000 + $1))
    if [ "$1" -eq 6 ]; then push $((0x7000003)); fi
    push $((0x1000000 + $1))
    push $((0x1000000 + 224))
}

input() {
    keys "$1"
    clocks 75000000
    screen
}

start emacs
cmd 'run emacs /WORK/EDIT.TXT'
input 'one\ntwo'
chord 4 # C-a
chord 44 # C-Space
chord 8 # C-e
chord 26 # C-w
clocks 75000000
screen
input '\u0019!\u0018u' # yank, insert, undo
chord 27 # C-x
chord 22 # C-s
clocks 75000000
screen
input '\u001b<\u0013two\n'
input '\u0018\u0006/WORK/NEW.TXT\n'
input 'draft\u0018\u0003no\n'
input '\u0018b/WORK/EDIT.TXT\n'
input '\u001b:(+ 20 22)\n'
input '\u001b:(car 3)\n'
# Bind a system Lisp command from the minibuffer and run it through the keymap.
keys '\u001b:(setf (gethash 20 *em-map*)'
clocks 60000000
input " 'em-first)\n"
chord 23 # C-t
clocks 25000000
screen
# The final chord carries both the SDL key press and the Ctrl-C character.
chord 27
chord 6
input 'yes\n'
finish "$system_img" "$scratch/saved.img"

has() {
    jq -es --argjson id "$((1000 + $1))" --arg line "$2" '
        map(select(.id == $id))[0].result.structuredContent.lines | index($line) != null
    ' "$out" >/dev/null || {
        jq -cs --argjson id "$((1000 + $1))" 'map(select(.id == $id))[0].result.structuredContent' "$out"
        fail "step $1 missing '$2'"
    }
}
has 1 'New file'
has 2 'two'
has 3 '** EMACS  /WORK/EDIT.TXT   Col 0'
has 4 'two'
has 5 'Wrote /WORK/EDIT.TXT'
has 6 '-- EMACS  /WORK/EDIT.TXT   Col 3'
has 7 'New file'
has 8 'Quit cancelled'
has 9 'two'
has 10 '42'
has 11 'type-error: expected a cons or NIL'
has 12 'EM-FIRST'
has 13 '-- EMACS  /WORK/EDIT.TXT   Col 0'
has 14 'exit 0'
"$disk_tool" "$scratch/saved.img" get /WORK/EDIT.TXT "$scratch/actual"
printf 'one\ntwo' > "$scratch/expected"
cmp "$scratch/actual" "$scratch/expected"
echo "emacs: all tests passed"

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
