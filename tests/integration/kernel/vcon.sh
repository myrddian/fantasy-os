#!/bin/sh
# Usage: vcon.sh MCP KERNEL.c32n SYSTEM-IMG
# Virtual consoles (docs/adr/0024-virtual-consoles.md, spec/abi/kernel-v5.md#virtual-consoles) on
# the real kernel through MCP, from SHELL on the system console. The rescue key, Ctrl+Alt+F1 sent
# as key events with input_push, shows the system console: with it already shown the screen is
# repainted from its grid, unchanged, and the keys reach SHELL's line as nothing, so a command
# typed around them still runs.
set -eu

mcp=$1
kernel=$2
system_img=$3
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
trap 'exit 1' HUP INT TERM

INIT='{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-11-25","capabilities":{},"clientInfo":{"name":"vcon-test","version":"1"}}}
{"jsonrpc":"2.0","method":"notifications/initialized"}'
BOOT_CLOCKS=50000000 # boot, the mount and loading /BIN/SHELL
STEP_CLOCKS=5000000  # one command
KEY_CLOCKS=1000000   # SHELL taking a few events

# key SCANCODE PRESSED: a key event word for the SDL scancode, a press when PRESSED is 1.
key() {
    echo $((0x01000000 | $2 << 16 | $1))
}

F1=58
LCTRL=224
LALT=226

# shellcheck source=tests/integration/kernel/session.sh
. "$(dirname "$0")/session.sh"

# view STEP: the lines and the cursor of step STEP's console_read, as one JSON value.
view() {
    jq -c -s "map(select(.id == 1000 + $1))[0].result.structuredContent" "$out"
}

start rescue
keys 'he'
clocks "$KEY_CLOCKS"
screen
push "$(key "$LCTRL" 1)"
push "$(key "$LALT" 1)"
push "$(key "$F1" 1)"
clocks "$KEY_CLOCKS"
screen
push "$(key "$F1" 0)"
push "$(key "$LALT" 0)"
push "$(key "$LCTRL" 0)"
cmd 'lp'
finish

expect 1 '/> he' 'all(.[]; . == "")'
[ "$(view 1)" = "$(view 2)" ] || fail "the rescue key changed the screen: $(view 1) then $(view 2)"
expect 3 '/> help' '.[0] == "Commands:" and all(.[]; test("unknown") | not)'
