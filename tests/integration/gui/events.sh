# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# Sourced by the GUI's layout and routing tests after gui.sh: event words and the helpers that
# type and click into console 1, the GUI's own (ruling R1), as the keyboard and mouse would.

# Event words (spec/devices/mmio-v1.md, mmio-v2.md): a key is type 1 with its SDL scancode and the
# pressed bit 16, a character type 7, pointer motion type 2 and a pointer button type 3.
F10=$((0x01010043))
F11=$((0x01010044))
F12=$((0x01010045))
LEFT_DOWN=$((0x03010001))
LEFT_UP=$((0x03000001))

# motion X Y: a pointer movement event word.
motion() {
    echo $((0x02000000 | ($2 << 10) | $1))
}

# chars TEXT: TEXT's bytes as character event words, comma-separated.
chars() {
    printf '%s' "$1" | od -An -tu1 | tr -s ' \n' '\n\n' | awk 'NF { printf "%s%d", sep, 117440512 + $1; sep = "," }'
}

# send ID WORD...: queues a console_send of event words to console ID.
send() {
    to=$1
    shift
    words=$(printf '%s,' "$@")
    call console_send "{\"id\":$to,\"events\":[${words%,}]}"
}

# type_gui TEXT: types TEXT and Return into console 1, the GUI, for the focused pane.
type_gui() {
    call console_send "{\"id\":1,\"events\":[$(chars "$1"),117440522]}"
}

# cmdline TEXT: F10, then TEXT and Return on the command line, then a step for the GUI to act.
cmdline() {
    call console_send "{\"id\":1,\"events\":[$F10,$(chars "$1"),117440522]}"
    clocks "$STEP_CLOCKS"
}

# cells ID: queues console_cells of console ID and leaves its call number in $n.
cells() {
    call console_cells "{\"id\":$1}"
    n=$calls
}

# lacks_line N TEXT: console_cells call N has no line equal to TEXT.
lacks_line() {
    result "$1" | jq -e --arg line "$2" '.lines | index($line) == null' >/dev/null ||
        fail "line '$2' should not be in: $(result "$1")"
}

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
