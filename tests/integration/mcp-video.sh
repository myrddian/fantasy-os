#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

set -eu

"$1" <<'REQUESTS' | jq -e -s '
    length == 6 and
    (.[1].result.tools[] | select(.name == "video_inspect") | .inputSchema ==
        {type: "object", additionalProperties: false, properties: {}}) and
    (.[2].result.structuredContent.clocks == 0) and
    (.[3].result | .isError == false and
        (.content[0].text | fromjson) == .structuredContent and
        (.structuredContent | .width == 640 and .height == 480 and .frame == 0 and
            .scene_copper == {working: {enabled:false, bank:0}, effective: {enabled:false, bank:0},
                              bad_list:false, bad_entry:0} and .display_copper == .scene_copper and
            .raster_640 == {requested:false, active:false, flip_pending:false, front_page:0, flips:0} and
            .raster_1024 == .raster_640 and .blitter == {busy:false, result:0, edges:0, remaining:0})) and
    (.[4].result | .isError and .content[0].text == "This tool accepts no arguments") and
    (.[5].result.structuredContent == .[2].result.structuredContent)
' >/dev/null
{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-11-25","capabilities":{},"clientInfo":{"name":"video-test","version":"1"}}}
{"jsonrpc":"2.0","method":"notifications/initialized"}
{"jsonrpc":"2.0","id":2,"method":"tools/list"}
{"jsonrpc":"2.0","id":3,"method":"tools/call","params":{"name":"cpu_inspect"}}
{"jsonrpc":"2.0","id":4,"method":"tools/call","params":{"name":"video_inspect"}}
{"jsonrpc":"2.0","id":5,"method":"tools/call","params":{"name":"video_inspect","arguments":{"unexpected":true}}}
{"jsonrpc":"2.0","id":6,"method":"tools/call","params":{"name":"cpu_inspect"}}
REQUESTS

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
