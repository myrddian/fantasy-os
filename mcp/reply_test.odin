/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package mcp

import "core:encoding/json"
import "core:testing"

@(test)
attach_reply_matches_the_pending_request :: proc(t: ^testing.T) {
	context.allocator = context.temp_allocator
	number := json.Integer(2)
	name := json.String("two")

	accepted := [?]struct {
		frame: string,
		id: json.Value,
	}{
		{`{"jsonrpc":"2.0","id":2,"result":{}}`, number},
		{`{"jsonrpc":"2.0","id":"two","result":{}}`, name},
		{`{"jsonrpc":"2.0","id":2,"error":{"code":-32602,"message":"Bad arguments"}}`, number},
	}
	for entry in accepted {
		testing.expect(t, response_matches(transmute([]byte)entry.frame, entry.id), entry.frame)
	}

	rejected := [?]string{
		`not a JSON-RPC reply`,
		`{"jsonrpc":"2.0","id":3,"result":{}}`,
		`{"jsonrpc":"2.0","id":"2","result":{}}`,
		`{"jsonrpc":"2.0","id":2,"result":null}`,
		`{"jsonrpc":"2.0","id":2,"result":{},"error":null}`,
		`{"jsonrpc":"2.0","id":2,"error":{"message":"Missing code"}}`,
		`{"jsonrpc":"2.0","id":2,"method":"ping"}`,
	}
	for frame in rejected {
		testing.expect(t, !response_matches(transmute([]byte)frame, number), frame)
	}
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
