/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package machine

import cpu "cons32:simulator/bindings"

// General register indices from spec/snapshots/format-v2.md, inherited by v8.
TIMER_REGISTER_WORDS :: 3
INPUT_HEAD_INDEX :: 6
INPUT_DROPPED_INDEX :: 8
MAIL_FLAGS_INDEX :: 9
MAIL_IN_INDEX :: 10
MAIL_OUT_INDEX :: 11
DISK_LBA_INDEX :: 12
DISK_STATUS_INDEX :: 13
DISK_WAIT_INDEX :: 14
DISK_COMMAND_INDEX :: 15
INPUT_FIFO_INDEX :: 32

IO_Timer :: struct {
	period, remaining: u32,
	expired:           bool,
}

IO_Sound :: struct {
	volume_left, volume_right: u32,
	ended, playing, gated:     u32, // one bit per sample channel or synth voice
}

// The bus contract and the refresh signals of ABI v22. The two counts are host-only, count edges
// since reset and are zero on a V1 machine.
Bus_State :: struct {
	contract, refresh_age:                u32,
	refresh_edges, refresh_stall_edges:   u64,
}

bus_signals :: proc(system: ^Machine) -> Bus_State {
	return {
		contract = u32(cpu.cons32_cpu_observe(system.cpu_state, .Bus_Contract)),
		refresh_age = u32(cpu.cons32_cpu_observe(system.cpu_state, .Refresh_Age)),
		refresh_edges = cpu.cons32_cpu_observe(system.cpu_state, .Refresh_Edges),
		refresh_stall_edges = cpu.cons32_cpu_observe(system.cpu_state, .Refresh_Stall_Edges),
	}
}

IO_State :: struct {
	irq_pending, irq_enable:                            u32,
	irq_line:                                           bool,
	timers:                                             [2]IO_Timer,
	input_count, input_dropped, input_next:             u32,
	disk_lba, disk_status, disk_remaining, disk_command: u32,
	mail_flags, mail_in, mail_out:                       u32,
	text_mode, cursor_style:                            u32,
	cursor_x, cursor_y:                                 int,
	video:                                              Video_State,
	sound:                                              IO_Sound,
	bus:                                                Bus_State,
}

// Copies the current device state without a bus cycle. Observing FIFO and mailbox entries leaves
// them available for the guest and the host.
inspect_io :: proc(system: ^Machine) -> IO_State {
	cursor_x, cursor_y := cursor_position(system)
	state := IO_State{
		irq_pending = read_register(system, IRQ_PENDING_INDEX),
		irq_enable = read_register(system, IRQ_ENABLE_INDEX),
		irq_line = cpu.cons32_devices_irq(&system.devices[0]) != 0,
		input_count = read_register(system, INPUT_COUNT_INDEX),
		input_dropped = read_register(system, INPUT_DROPPED_INDEX),
		disk_lba = read_register(system, DISK_LBA_INDEX),
		disk_status = read_register(system, DISK_STATUS_INDEX),
		disk_remaining = read_register(system, DISK_WAIT_INDEX),
		disk_command = read_register(system, DISK_COMMAND_INDEX),
		mail_flags = read_register(system, MAIL_FLAGS_INDEX),
		text_mode = read_register(system, MODE_INDEX),
		cursor_x = cursor_x,
		cursor_y = cursor_y,
		cursor_style = read_register(system, CURSOR_STYLE_INDEX),
		video = inspect_video(system),
		sound = inspect_io_sound(system),
		bus = bus_signals(system),
	}
	for &timer, n in state.timers {
		base := n * TIMER_REGISTER_WORDS
		timer = {
			period = read_register(system, base),
			remaining = read_register(system, base + 1),
			expired = read_register(system, base + 2) != 0,
		}
	}
	if state.input_count != 0 {
		head := read_register(system, INPUT_HEAD_INDEX)
		state.input_next = read_register(system, INPUT_FIFO_INDEX + int(head))
	}
	if state.mail_flags & 1 != 0 {
		state.mail_in = read_register(system, MAIL_IN_INDEX)
	}
	if state.mail_flags & 2 != 0 {
		state.mail_out = read_register(system, MAIL_OUT_INDEX)
	}
	return state
}

@(private = "file")
inspect_io_sound :: proc(system: ^Machine) -> IO_Sound {
	// Offsets and play/gate bits from spec/devices/mmio-v3.md.
	volume, _ := sound_peek(system, 0x008)
	ended, _ := sound_peek(system, 0x00c)
	state := IO_Sound{volume_left = volume & 0xff, volume_right = volume >> 8, ended = ended}
	for n in u32(0) ..< SOUND_CHANNEL_COUNT {
		control, _ := sound_peek(system, SOUND_CHANNEL_BASE + SOUND_STRIDE * n + 0x1c)
		state.playing |= (control & 1) << n
	}
	for n in u32(0) ..< SOUND_VOICE_COUNT {
		control, _ := sound_peek(system, SOUND_VOICE_BASE + SOUND_STRIDE * n + 0x08)
		state.gated |= (control & 1) << n
	}
	return state
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
