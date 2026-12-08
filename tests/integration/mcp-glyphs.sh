#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# Usage: mcp-glyphs.sh MCP NATIVE-ASSEMBLER
# MCP glyph_read on a reset machine: its schema, a zero map, the rectangle checks, and the whole
# zero map in one reply under the 64 KiB cap. Then the response cap: a map of real cell words
# (tests/integration/mcp/glyph-fill.s32) is too large to read whole, a tool error after which the
# session goes on.
set -eu

mcp=$1
native=$2
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
trap 'exit 1' HUP INT TERM

"$mcp" <<'REQUESTS' | jq -e -s '
    length == 12 and
    all(.[]; tojson | length <= 65536) and
    (map({key: (.id | tostring), value: .result}) | from_entries) as $r |
    ($r["2"].tools[] | select(.name == "glyph_read") | .inputSchema ==
        {type: "object", required: ["x", "y", "w", "h"], additionalProperties: false,
         properties: {x: {type: "integer", minimum: 0, maximum: 127},
                      y: {type: "integer", minimum: 0, maximum: 95},
                      w: {type: "integer", minimum: 1, maximum: 128},
                      h: {type: "integer", minimum: 1, maximum: 96}}}) and
    ($r["3"] | .isError == false and (.content[0].text | fromjson) == .structuredContent and
        .structuredContent == {lines: ["", ""], cells: [[0, 0, 0], [0, 0, 0]], control: 0, font: 0,
                               origin: 0, display: {control: 0, font: 0, origin: 0}}) and
    ($r["4"] | .isError == false and (.structuredContent.cells | length) == 1 and
        (.structuredContent.cells[0] | length) == 128) and
    ([$r["5","6","7","8","9","10"] | .isError] == [true, true, true, true, true, true]) and
    ($r["6"].content[0].text | test("x \\+ w")) and
    ($r["11"] | .isError == false and (.structuredContent.cells | length) == 96)
' >/dev/null
{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-11-25","capabilities":{},"clientInfo":{"name":"glyph-test","version":"1"}}}
{"jsonrpc":"2.0","method":"notifications/initialized"}
{"jsonrpc":"2.0","id":2,"method":"tools/list"}
{"jsonrpc":"2.0","id":3,"method":"tools/call","params":{"name":"glyph_read","arguments":{"x":125,"y":94,"w":3,"h":2}}}
{"jsonrpc":"2.0","id":4,"method":"tools/call","params":{"name":"glyph_read","arguments":{"x":0,"y":0,"w":128,"h":1}}}
{"jsonrpc":"2.0","id":5,"method":"tools/call","params":{"name":"glyph_read","arguments":{"x":0,"y":0,"w":0,"h":1}}}
{"jsonrpc":"2.0","id":6,"method":"tools/call","params":{"name":"glyph_read","arguments":{"x":120,"y":0,"w":9,"h":1}}}
{"jsonrpc":"2.0","id":7,"method":"tools/call","params":{"name":"glyph_read","arguments":{"x":0,"y":90,"w":1,"h":7}}}
{"jsonrpc":"2.0","id":8,"method":"tools/call","params":{"name":"glyph_read","arguments":{"x":0,"y":0,"w":1}}}
{"jsonrpc":"2.0","id":9,"method":"tools/call","params":{"name":"glyph_read","arguments":{"x":0,"y":0,"w":1,"h":1,"z":1}}}
{"jsonrpc":"2.0","id":10,"method":"tools/call","params":{"name":"glyph_read","arguments":{"x":0.5,"y":0,"w":1,"h":1}}}
{"jsonrpc":"2.0","id":11,"method":"tools/call","params":{"name":"glyph_read","arguments":{"x":0,"y":0,"w":128,"h":96}}}
{"jsonrpc":"2.0","id":12,"method":"tools/call","params":{"name":"cpu_inspect"}}
REQUESTS

"$native" asm "$(dirname "$0")/mcp/glyph-fill.s32" >"$scratch/fill.c32n"
"$mcp" "$scratch/fill.c32n" <<'REQUESTS' | jq -e -s '
    length == 5 and all(.[]; tojson | length <= 65536) and
    (map({key: (.id | tostring), value: .result}) | from_entries) as $r |
    $r["2"].structuredContent.stop == "Halted" and
    ($r["3"] | .isError == false and .structuredContent.cells == [[4294967295, 4294967295]]) and
    ($r["4"] | .isError and (.content[0].text | test("65536-byte response cap"))) and
    $r["5"] == {}
' >/dev/null
{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-11-25","capabilities":{},"clientInfo":{"name":"glyph-test","version":"1"}}}
{"jsonrpc":"2.0","method":"notifications/initialized"}
{"jsonrpc":"2.0","id":2,"method":"tools/call","params":{"name":"run_until","arguments":{"clocks":10000000}}}
{"jsonrpc":"2.0","id":3,"method":"tools/call","params":{"name":"glyph_read","arguments":{"x":126,"y":95,"w":2,"h":1}}}
{"jsonrpc":"2.0","id":4,"method":"tools/call","params":{"name":"glyph_read","arguments":{"x":0,"y":0,"w":128,"h":96}}}
{"jsonrpc":"2.0","id":5,"method":"ping"}
REQUESTS

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
