/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package machine

import "core:encoding/endian"
import "core:testing"
import cpu "cons32:simulator/bindings"

@(private = "file")
CHANNEL0 :: 0xf005e100
@(private = "file")
DISK_DEST :: 0x4000
@(private = "file")
DISK_LBA :: 7
@(private = "file")
LIST_SNAPSHOT_START :: SNAPSHOT_CPU_START + V15_CPU_WORDS * 8

@(private = "file")
start_disk_list :: proc(t: ^testing.T, system: ^Machine) -> bool {
	b: Builder
	store_word(&b, DISK_DEST, CHANNEL0 + 0x10)
	store_word(&b, 512, CHANNEL0 + 0x14)
	store_word(&b, 4, CHANNEL0 + 0x18)
	store_word(&b, DISK_LBA, CHANNEL0 + 0x50)
	store_word(&b, 4, CHANNEL0 + 0x24)
	op(&b, .EI, .WAITIRQ, .HALT)
	image := finish(&b)
	defer delete(image)
	if !testing.expect(t, load_native(system, image)) {
		return false
	}
	for i in 0 ..< 512 {
		system.devices[cpu.DISK_OFFSET + DISK_LBA * 512 + i] = u8(11 + i * 37)
	}
	for _ in 0 ..< 2048 {
		channels, available := inspect_sequencer(system)
		if !available {
			break
		}
		channel := channels[0]
		if channel.wait == u32(Sequencer_Wait.Disk) {
			testing.expect_value(t, channel.target_low, DISK_LBA)
			testing.expect_value(t, channel.target_high, 0)
			testing.expect_value(t, channel.pair_valid, 3)
			testing.expect_value(t, channel.word0, 0x30000000)
			testing.expect(t, !channel.owns_latch)
		}
		if channel.owns_latch && channel.request_address == DISK_DEST {
			return true
		}
		if clock_edge(system, nil) == .Idle {
			break
		}
	}
	channels, _ := inspect_sequencer(system)
	return testing.expectf(t, false, "disk write never reached the physical latch: %v, CPU at %v",
		channels[0], inspect(system).phase)
}

@(test)
sequencer_disk_latch_snapshot_and_debug_edit :: proc(t: ^testing.T) {
	system, fork: Machine
	if !two_machines(t, &system, &fork) {
		return
	}
	defer destroy(&system)
	defer destroy(&fork)
	if !start_disk_list(t, &system) {
		return
	}
	channels, _ := inspect_sequencer(&system)
	active := channels[0]
	testing.expect_value(t, active.system_kind, 1)
	testing.expect_value(t, active.wait, u32(Sequencer_Wait.Latch))
	testing.expect_value(t, active.pc, 0)
	testing.expect_value(t, active.progress, 0)
	testing.expect_value(t, active.list_base, 0)
	peek: u32
	devices := &system.devices[0]
	testing.expect_value(t, cpu.cons32_machine_seq_peek(system.cpu_state, devices, CHANNEL0 + 0x28, &peek), 1)
	testing.expect_value(t, peek, u32(Sequencer_State.Running))
	testing.expect_value(t, cpu.cons32_machine_seq_peek(system.cpu_state, devices, CHANNEL0 + 0x24, &peek), 0)
	testing.expect_value(t, peek, u32(Sequencer_State.Running))
	testing.expect_value(t, write_memory(&system, DISK_DEST - 4, {1, 2}, 4), Debug_Error.Sequencer_Overlap)
	expect_ram(t, &system, DISK_DEST - 4, {0, 0})
	testing.expect_value(t, write_memory(&system, DISK_DEST - 4, {1}, 4), Debug_Error.None)
	testing.expect(t, !load_rom(&system, {0xfe}))

	snapshot := make([]byte, SNAPSHOT_SIZE)
	defer delete(snapshot)
	testing.expect(t, save_snapshot(&system, snapshot))
	verify_disk_snapshot_rejection(t, &fork, snapshot)
	testing.expect(t, restore_snapshot(&fork, snapshot))

	query, _ := inspect_sequencer(&fork)
	testing.expect_value(t, query, channels)
	testing.expect_value(t, inspect(&fork), inspect(&system))
	a := batch_disk_to_completion(&system)
	b := batch_disk_to_completion(&fork)
	testing.expect(t, a && b)
	expect_same_snapshot(t, &system, &fork, snapshot)
	testing.expect_value(t, fork.ram[DISK_DEST], 11)
	testing.expect_value(t, fork.ram[DISK_DEST + 511], u8((11 + 511 * 37) & 255))
	// Completion raised bit 8. A saved local sticky event requires that central IRQ bit.
	pending := SNAPSHOT_ROM_END + cpu.REGISTER_OFFSET + 4 * IRQ_PENDING_INDEX + 1
	testing.expect_value(t, snapshot[pending], 1)
	snapshot[pending] = 0
	testing.expect(t, !restore_snapshot(&fork, snapshot))
}

@(private = "file")
batch_disk_to_completion :: proc(system: ^Machine) -> bool {
	batch_edges(system, 4096)
	channels, _ := inspect_sequencer(system)
	return channels[0].progress == 128 && channels[0].state == u32(Sequencer_State.Done)
}

@(private = "file")
verify_disk_snapshot_rejection :: proc(t: ^testing.T, system: ^Machine, snapshot: []byte) {
	testing.expect_value(t, write_memory(system, DISK_DEST, {0xabcdef98}, 4), Debug_Error.None)
	testing.expect(t, load_rom(system, {0x7e}))
	profile_start(system, {mode = .Exact})
	before := inspect(system)
	// Each of the physically latched request's address, data, lanes, phase and generation.
	for word in ([?]int{8, 9, 10, 12, 14, 16 + 43}) {
		offset := LIST_SNAPSHOT_START + 8 * word
		snapshot[offset] ~= 1
		testing.expectf(t, !restore_snapshot(system, snapshot), "CPU suffix word %d was accepted", word)
		snapshot[offset] ~= 1
	}
	// Both the controller's LBA mismatch and an unused device word invalidate the joint image.
	for offset in ([?]int{cpu.REGISTER_OFFSET + 4 * 12, cpu.SEQ_DEVICE_OFFSET + 4 * 281}) {
		snapshot[SNAPSHOT_ROM_END + offset] ~= 1
		testing.expectf(t, !restore_snapshot(system, snapshot), "device payload offset %d was accepted", offset)
		snapshot[SNAPSHOT_ROM_END + offset] ~= 1
	}
	testing.expect_value(t, inspect(system), before)
	testing.expect(t, system.profile.active)
	testing.expect_value(t, system.rom[0], 0x7e)
	expect_ram(t, system, DISK_DEST, {0xabcdef98})
}

@(test)
sequencer_program_replacement_cancels_only_sequencer_state :: proc(t: ^testing.T) {
	system: Machine
	if !testing.expect(t, init(&system)) {
		return
	}
	defer destroy(&system)
	if !start_disk_list(t, &system) {
		return
	}
	channels, _ := inspect_sequencer(&system)
	state := inspect(&system)
	testing.expect(t, !load_native(&system, {0}))
	after_failure, _ := inspect_sequencer(&system)
	testing.expect_value(t, after_failure, channels)
	testing.expect_value(t, inspect(&system), state)

	disk := system.devices[cpu.DISK_OFFSET + DISK_LBA * 512]
	sample_offset := cpu.SEQ_DEVICE_OFFSET
	endian.put_u32(system.devices[sample_offset:][:4], .Little, 37)
	b: Builder
	op(&b, .HALT)
	image := finish(&b)
	defer delete(image)
	testing.expect(t, load_native(&system, image))
	after, available := inspect_sequencer(&system)
	testing.expect(t, available)
	for channel in after {
		testing.expect_value(t, channel.state, u32(Sequencer_State.Idle))
		testing.expect_value(t, channel.generation, 0)
		testing.expect(t, !channel.owns_latch)
	}
	testing.expect_value(t, system.devices[cpu.DISK_OFFSET + DISK_LBA * 512], disk)
	sample, _ := endian.get_u32(system.devices[sample_offset:][:4], .Little)
	testing.expect_value(t, sample, 37)
	testing.expect(t, load_rom(&system, {0xfe}))
}


@(test)
sequencer_snapshot_cooldown_round_trips_only_reachable_wrap_distances :: proc(t: ^testing.T) {
	system, fork: Machine
	if !two_machines(t, &system, &fork) {
		return
	}
	defer destroy(&system)
	defer destroy(&fork)
	batch_edges(&system, 2)
	snapshot := make([]byte, SNAPSHOT_SIZE)
	defer delete(snapshot)
	testing.expect(t, save_snapshot(&system, snapshot))

	CLOCK_WORD :: SNAPSHOT_CPU_START + 8 * 9
	TIMED_OWNER :: LIST_SNAPSHOT_START + 8 * 3
	COOLDOWN_WORD :: LIST_SNAPSHOT_START + 8 * 6
	NOW :: max(u64) - 3
	MAX_DELAY :: (u64(0x7fffffff) * 16_000_000 + 44_100 - 1) / 44_100 - 12
	owner, _ := endian.get_u64(snapshot[TIMED_OWNER:][:8], .Little)
	testing.expect_value(t, owner, 0)
	endian.put_u64(snapshot[CLOCK_WORD:][:8], .Little, NOW)
	endian.put_u64(snapshot[LIST_SNAPSHOT_START:][:8], .Little, 2)
	for edge in ([2]u64{NOW - 15, MAX_DELAY - 4}) {
		endian.put_u64(snapshot[COOLDOWN_WORD:][:8], .Little, edge)
		testing.expect(t, restore_snapshot(&fork, snapshot))
	}
	testing.expect_value(t, inspect(&fork).clocks, NOW)
	testing.expect_value(t, write_memory(&fork, DISK_DEST, {0xabcdef98}, 4), Debug_Error.None)
	testing.expect(t, load_rom(&fork, {0x7e}))
	profile_start(&fork, {mode = .Exact})
	before := inspect(&fork)
	for edge in ([3]u64{NOW - 16, MAX_DELAY - 3, 0x7ffffffffffffffc}) {
		endian.put_u64(snapshot[COOLDOWN_WORD:][:8], .Little, edge)
		testing.expectf(t, !restore_snapshot(&fork, snapshot), "unreachable cooldown edge %016X accepted", edge)
	}
	testing.expect_value(t, inspect(&fork), before)
	testing.expect(t, fork.profile.active)
	testing.expect_value(t, fork.rom[0], 0x7e)
	expect_ram(t, &fork, DISK_DEST, {0xabcdef98})
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
