/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package timing

import "core:encoding/endian"
import "core:testing"

import cpu "cons32:simulator/bindings"
import "cons32:simulator/machine"

CLOCK_RATE :: 16_000_000
FRAME_IRQ :: 1 << 6
SOUND_IRQ :: 1 << 5
SOUND_PHASE :: cpu.REGISTER_OFFSET + 256 + 4 * 6
VIDEO_PHASE :: cpu.VIDEO_OFFSET + 4 * 25

Edge_Race :: enum {
	None,
	Frame_Ack,
	Sound_Ack,
	Sound_Clear,
}

next_race :: proc(system: ^machine.Machine, injected: [Edge_Race]bool) -> Edge_Race {
	address, data, lanes, waited: u32
	cmd := cpu.cons32_cpu_bus_request(system.cpu_state, &address, &data, &lanes, &waited)
	if cmd != .Write {
		return .None
	}
	switch word(system, 14) {
	case 1:
		if !injected[.Frame_Ack] && address == IRQ_ACK && data == FRAME_IRQ {
			return .Frame_Ack
		}
	case 2:
		if !injected[.Sound_Ack] && address == IRQ_ACK && data == SOUND_IRQ {
			return .Sound_Ack
		}
		if !injected[.Sound_Clear] && address == SOUND_STATUS && data == 1 {
			return .Sound_Clear
		}
	}
	return .None
}

force_sound_edge :: proc(t: ^testing.T, system: ^machine.Machine, lane: u32) {
	base := 0xf005b100 + 64 * lane
	devices := &system.devices[0]
	testing.expect_value(t, cpu.cons32_devices_bus(devices, .Write, base + 4, 1, 15), cpu.BUS_READY)
	testing.expect_value(t, cpu.cons32_devices_bus(devices, .Write, base + 0x10, 0x10000, 15), cpu.BUS_READY)
	testing.expect_value(t, cpu.cons32_devices_bus(devices, .Write, base + 0x1c, 5, 15), cpu.BUS_READY)
	endian.put_u32(system.devices[SOUND_PHASE:][:4], .Little, CLOCK_RATE - cpu.SAMPLE_RATE)
}

race_step :: proc(t: ^testing.T, system: ^machine.Machine, injected: ^[Edge_Race]bool) -> machine.State {
	race := next_race(system, injected^)
	if race == .None {
		return machine.step_micro(system, 1).state
	}
	before := machine.inspect_io(system)
	switch race {
	case .Frame_Ack:
		testing.expect(t, before.irq_pending & FRAME_IRQ != 0)
		endian.put_u32(system.devices[VIDEO_PHASE:][:4], .Little, CLOCK_RATE - 60)
	case .Sound_Ack:
		testing.expect(t, before.irq_pending & SOUND_IRQ != 0 && before.sound.ended & 5 == 1)
		force_sound_edge(t, system, 2)
	case .Sound_Clear:
		testing.expect_value(t, before.sound.ended & 5, 5)
		force_sound_edge(t, system, 0)
	case .None:
	}
	state := machine.step_micro(system, 1).state
	after := machine.inspect_io(system)
	injected[race] = true
	if race == .Frame_Ack {
		testing.expect(t, after.irq_pending & FRAME_IRQ != 0)
		testing.expect_value(t, after.video.frame, before.video.frame + 1)
	} else {
		testing.expect(t, after.irq_pending & SOUND_IRQ != 0)
		testing.expect_value(t, after.sound.ended & 5, 5)
	}
	return state
}

@(test)
kernel_wait_device_edges_reassert_after_ack_and_clear :: proc(t: ^testing.T) {
	system: machine.Machine
	if !testing.expect(t, machine.init(&system)) {
		return
	}
	defer machine.destroy(&system)
	if !testing.expect(t, boot(&system) && machine.send_mail(&system, 2)) {
		return
	}

	injected: [Edge_Race]bool
	state: machine.State
	for _ in 0..<500_000 {
		state = race_step(t, &system, &injected)
		if state.phase == .Halted || state.phase == .Faulted {
			break
		}
	}
	testing.expect_value(t, state.phase, cpu.Phase.Halted)
	testing.expect_value(t, state.native.tos, PASS)
	testing.expect_value(t, word(&system, 14), 3)
	testing.expect_value(t, injected, [Edge_Race]bool{.None = false, .Frame_Ack = true, .Sound_Ack = true, .Sound_Clear = true})
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
