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

// The input FIFO's resume points (tests/kernel/input_flow/main.c, precheck I3): this host pushes
// the guest's events whenever it asks, and checks that phase B's are all queued by the time the
// next tick starts, which only the idle task's resume brings about, that the idle task then
// sleeps before that tick, and that no span with interrupts off in which the FIFO lost an event
// lasts over 8,295 clocks.
FLOW_IMAGE :: #load("../../build/kernel-input-flow-test.c32n", []byte)
FLOW_PHASE :: 0x1100
FLOW_REQUEST :: 0x1104
FLOW_LIST :: 0x1108
FLOW_COUNT_ADDRESS :: 0x1110
FLOW_LIMIT :: u64(8295)
FLOW_TAG :: 0x1a5e_0000
FLOW_EVENTS :: 12
FLOW_TICKS :: 0x1000 + 4 * 9 // the info block's tick count
FLOW_EDGES :: u64(400_000_000)

ram_word :: proc(system: ^machine.Machine, address: u32) -> u32 {
	value, _ := endian.get_u32(system.ram[address:][:4], .Little)
	return value
}

@(test)
input_flow_resume_points :: proc(t: ^testing.T) {
	system: machine.Machine
	if !testing.expect(t, machine.init(&system)) {
		return
	}
	defer machine.destroy(&system)
	if !testing.expect(t, machine.load_native(&system, FLOW_IMAGE)) {
		return
	}
	state := system.cpu_state
	watching := false
	watched_ticks: u32
	at_tick := -1
	slept := false
	stalled_sleep := false
	event: cpu.Event
	masked_from: u64
	masked, popped := false, false
	longest: u64 // the longest span with interrupts off in which the FIFO lost an event
	fifo := machine.read_register(&system, machine.INPUT_COUNT_INDEX)
	for edges: u64 = 0; edges < FLOW_EDGES; {
		clocks, retired: u32
		event = cpu.cons32_machine_run(
			state, &system.ram[0], &system.rom[0], system.ram_bytes, &system.devices[0], 1, 0,
			&clocks, &retired,
		)
		edges += u64(clocks)
		if event == .Idle || event == .Trapped {
			break
		}
		now := cpu.cons32_cpu_observe(state, .Clocks)
		ie := cpu.cons32_cpu_observe(state, .IE) != 0
		count := machine.read_register(&system, machine.INPUT_COUNT_INDEX)
		if !ie && !masked {
			masked, popped, masked_from = true, false, now
		}
		popped = popped || (masked && count < fifo)
		if ie && masked {
			masked = false
			if popped {
				longest = max(longest, now - masked_from)
			}
		}
		fifo = count
		if watching && cpu.Phase(cpu.cons32_cpu_observe(state, .Phase)) == .Interrupt_Wait &&
		   ram_word(&system, ram_word(&system, FLOW_COUNT_ADDRESS)) == FLOW_EVENTS {
			slept = true
		}
		if ram_word(&system, FLOW_PHASE) == 6 && ram_word(&system, FLOW_REQUEST) == 0 &&
		   cpu.Phase(cpu.cons32_cpu_observe(state, .Phase)) == .Interrupt_Wait {
			stalled_sleep = true
		}
		if watching && ram_word(&system, FLOW_TICKS) != watched_ticks {
			at_tick = int(ram_word(&system, ram_word(&system, FLOW_COUNT_ADDRESS)))
			watching = false
		}
		request := ram_word(&system, FLOW_REQUEST)
		if request & 0xffff_0000 != FLOW_TAG {
			continue
		}
		list := ram_word(&system, FLOW_LIST)
		for i in u32(0) ..< min(request & 0xffff, 32) {
			machine.push_input(&system, ram_word(&system, list + 4 * i))
			fifo += 1
		}
		endian.put_u32(system.ram[FLOW_REQUEST:][:4], .Little, 0)
		if ram_word(&system, FLOW_PHASE) == 2 {
			watching, watched_ticks = true, ram_word(&system, FLOW_TICKS)
		}
	}
	testing.expectf(t, cpu.cons32_cpu_observe(state, .TOS) == PASS, "the guest stopped with %x",
	                cpu.cons32_cpu_observe(state, .TOS))
	testing.expect_value(t, at_tick, FLOW_EVENTS)
	testing.expect(t, slept, "the idle task did not sleep once phase B's events were queued")
	testing.expect(t, stalled_sleep, "the idle task did not sleep while no drain could move")
	testing.expectf(t, longest <= FLOW_LIMIT, "a span that drained the FIFO lasted %d clocks", longest)
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
