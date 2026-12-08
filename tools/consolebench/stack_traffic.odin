/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package consolebench

Stack_Traffic :: struct {
	buffered: u64,
	clocks:   u64,
	spills:   u64,
	fills:    u64,
}

// A completed stack-bus transfer changes the buffer by one and stalls retirement on that
// edge (processor-v1, Bus unit and timing). PUSH, POP and context-register writes retire.
// The phase-word write seeds buffered. The interval starts on the following edge.
count_stack_edge :: proc(traffic: ^Stack_Traffic, buffered: u64, retired: u32) {
	traffic.clocks += 1
	if retired == 0 {
		if buffered < traffic.buffered {
			traffic.spills += traffic.buffered - buffered
		} else {
			traffic.fills += buffered - traffic.buffered
		}
	}
	traffic.buffered = buffered
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
