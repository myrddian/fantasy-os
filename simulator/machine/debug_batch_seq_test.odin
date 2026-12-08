/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package machine

import "core:testing"
import cpu "cons32:simulator/bindings"

// The batched breakpoint run and the sampled profile (watch.odin) against the single-edge loop
// while the sequencer runs: a disk list on channel 0 copies a sector into RAM, contending with
// the CPU for the bus, as the CPU calls a short function in a loop and parks for the timer.

@(private = "file")
CHANNEL0 :: 0xf005e100
@(private = "file")
DISK_DEST :: 0x4000
@(private = "file")
DISK_LBA :: 7

@(private = "file")
seq_call_loop :: proc() -> (image: []byte, hot: u32) {
	b: Builder
	branch(&b, .LIT, "handler")
	op(&b, .SETIVEC, .EI)
	store_word(&b, DISK_DEST, CHANNEL0 + 0x10)
	store_word(&b, 512, CHANNEL0 + 0x14)
	store_word(&b, 4, CHANNEL0 + 0x18)
	store_word(&b, DISK_LBA, CHANNEL0 + 0x50)
	store_word(&b, 4, CHANNEL0 + 0x24)
	// The CPU keeps the bus busy except while parked in WAITIRQ, which leaves the list its free
	// edges. Then it polls the channel's state register until Done, through the control aperture.
	mark(&b, "loop")
	branch(&b, .CALL, "hot")
	op(&b, .WAITIRQ)
	lit(&b, CHANNEL0 + 0x28)
	op(&b, .LOAD)
	lit(&b, u32(Sequencer_State.Done))
	op(&b, .SUB)
	branch(&b, .JZ, "done")
	branch(&b, .JMP, "loop")
	mark(&b, "done")
	op(&b, .HALT)
	mark(&b, "hot")
	hot = builder_pc(&b)
	lit(&b, 3)
	mark(&b, "spin")
	lit(&b, 1)
	op(&b, .SUB, .DUP)
	branch(&b, .JZ, "back")
	branch(&b, .JMP, "spin")
	mark(&b, "back")
	op(&b, .DROP, .RET)
	mark(&b, "handler")
	lit(&b, 1)
	lit(&b, IRQ_ACK)
	op(&b, .STORE, .IRET)
	return finish(&b), hot
}

@(private = "file")
start_seq_loop :: proc(t: ^testing.T, system: ^Machine, image: []byte) -> bool {
	if !testing.expect(t, init(system)) {
		return false
	}
	if !testing.expect(t, load_native(system, image)) {
		return false
	}
	for i in 0 ..< 512 {
		system.devices[cpu.DISK_OFFSET + DISK_LBA * 512 + i] = u8(11 + i * 37)
	}
	devices := &system.devices[0]
	ok := cpu.cons32_devices_bus(devices, .Write, TIMER0_PERIOD, 97, 15) == cpu.BUS_READY
	ok &&= cpu.cons32_devices_bus(devices, .Write, IRQ_ENABLE, 1, 15) == cpu.BUS_READY
	return testing.expect(t, ok)
}

@(private = "file")
channel_busy :: proc(system: ^Machine) -> bool {
	channels, available := inspect_sequencer(system)
	state := Sequencer_State(channels[0].state)
	return available && state != .Idle && state != .Done
}

@(test)
batched_breakpoints_match_single_edges_with_the_sequencer_running :: proc(t: ^testing.T) {
	image, hot := seq_call_loop()
	defer delete(image)
	batch, single: Machine
	defer destroy(&batch)
	defer destroy(&single)
	if !start_seq_loop(t, &batch, image) || !start_seq_loop(t, &single, image) {
		return
	}
	for system in ([?]^Machine{&batch, &single}) {
		testing.expect(t, set_breakpoint(system, hot))
	}
	a := make([]byte, snapshot_size(&batch))
	defer delete(a)
	b := make([]byte, len(a))
	defer delete(b)
	hits, busy_hits := 0, 0
	for _ in 0 ..< 2000 {
		// A budget that also ends runs between breakpoints.
		expected, expected_reason := single_edge_run(&single, 89, true)
		actual, reason := run_until(&batch, 89)
		testing.expect_value(t, reason, expected_reason)
		testing.expect_value(t, actual, expected)
		if !testing.expect(t, save_snapshot(&batch, a) && save_snapshot(&single, b)) || string(a) != string(b) {
			testing.expect(t, false, "the snapshots differ")
			return
		}
		if reason == .Breakpoint {
			hits += 1
			busy_hits += int(channel_busy(&batch))
		}
		if reason == .Halted || reason == .Faulted {
			break
		}
	}
	testing.expect(t, hits >= 10, "the loop hit its breakpoint")
	// The loop ends when the list is Done, so every hit came while the list ran.
	testing.expect_value(t, busy_hits, hits)
	testing.expect_value(t, inspect(&batch).phase, cpu.Phase.Halted)
	testing.expect_value(t, batch.ram[DISK_DEST + 511], u8((11 + 511 * 37) & 255))
}

@(test)
sampled_profile_leaves_a_sequencer_run_unchanged :: proc(t: ^testing.T) {
	image, _ := seq_call_loop()
	defer delete(image)
	plain, sampled: Machine
	defer destroy(&plain)
	defer destroy(&sampled)
	if !start_seq_loop(t, &plain, image) || !start_seq_loop(t, &sampled, image) {
		return
	}
	testing.expect(t, profile_start(&sampled, {period = 1}))
	a := make([]byte, snapshot_size(&plain))
	defer delete(a)
	b := make([]byte, len(a))
	defer delete(b)
	for budget in ([?]u32{1, 13, 200, 3000, 400_000}) {
		testing.expect_value(t, run(&sampled, budget, false), run(&plain, budget, false))
		testing.expect(t, save_snapshot(&plain, a) && save_snapshot(&sampled, b))
		testing.expect(t, string(a) == string(b))
	}
	report, _ := profile_samples(&sampled, context.temp_allocator)
	testing.expect_value(t, report.samples, inspect(&sampled).clocks - report.start_clock)
	testing.expect_value(t, plain.ram[DISK_DEST + 511], u8((11 + 511 * 37) & 255))
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
