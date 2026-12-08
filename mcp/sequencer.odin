/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package mcp

import "core:encoding/json"
import "cons32:simulator/machine"

@(private)
sequencer_state :: proc(system: ^machine.Machine, call: Reply, arguments: json.Object) -> bool {
	if len(arguments) != 0 {
		return tool_error(call, "This tool accepts no arguments")
	}
	channels, available := machine.inspect_sequencer(system)
	result := channels[:0]
	if available {
		result = channels[:]
	}
	return tool_result(call, struct {
		available: bool,
		channels:  []machine.Sequencer_Channel,
	}{available, result})
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
