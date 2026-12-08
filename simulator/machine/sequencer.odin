/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package machine

import cpu "cons32:simulator/bindings"

SEQUENCER_CHANNELS :: 4

Sequencer_State :: enum u32 {
	Idle, Accepted, Running, Waiting, Armed, Stream_Bound, Priming, Playing, Draining, Done, Cancelled, Error,
}

Sequencer_Wait :: enum u32 {
	None, Bus, Latch, Programmed, Timed, Producer_Data, PCM, Publication, Blitter, Disk,
}

// The public observer's numeric record, with the physical latch represented as a boolean.
Sequencer_Channel :: struct {
	channel, generation, state, phase, authority, list_base: u32,
	pc, pair_valid, word0, word1, wait, wait_mode:            u32,
	target_low, target_high, progress, events, error:         u32,
	error_address, system_kind:                             u32,
	owns_latch:                                             bool,
	request_address:                                        u32,
}

inspect_sequencer :: proc(machine: ^Machine) -> ([SEQUENCER_CHANNELS]Sequencer_Channel, bool) {
	channels: [SEQUENCER_CHANNELS]Sequencer_Channel
	for &channel, idx in channels {
		words: [20]u32
		if cpu.cons32_machine_seq_channel(machine.cpu_state, &machine.devices[0], u32(idx), &words[0]) == 0 {
			return {}, false
		}
		channel = {
			u32(idx), words[0], words[1], words[2], words[3], words[4],
			words[5], words[6], words[7], words[8], words[9], words[10],
			words[11], words[12], words[13], words[14], words[15],
			words[16], words[17], words[18] != 0, words[19],
		}
	}
	return channels, true
}

sequencer_wait_name :: proc(wait: Sequencer_Wait) -> string {
	switch wait {
	case .None:          return "none"
	case .Bus:           return "bus opportunity"
	case .Latch:         return "bus READY"
	case .Programmed:    return "programmed WAIT"
	case .Timed:         return "timed eligibility"
	case .Producer_Data: return "producer data"
	case .PCM:           return "PCM priming/drain"
	case .Publication:   return "display publication"
	case .Blitter:       return "Blitter drain"
	case .Disk:          return "disk ready"
	}
	return "unknown"
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
