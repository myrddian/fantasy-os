/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package monitor

import "core:fmt"
import "cons32:simulator/machine"

@(private)
print_sequencer :: proc(system: ^machine.Machine) {
	channels, available := machine.inspect_sequencer(system)
	if !available {
		fmt.println("Sequencer unavailable")
		return
	}
	for channel in channels {
		fmt.printfln("SEQ %d  %v  PC %d  pair %d %08X %08X  wait %s  mode %d  target %08X%08X  request %08X",
			channel.channel, machine.Sequencer_State(channel.state), channel.pc, channel.pair_valid,
			channel.word0, channel.word1, machine.sequencer_wait_name(machine.Sequencer_Wait(channel.wait)),
			channel.wait_mode, channel.target_high, channel.target_low, channel.request_address)
	}
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
