/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package machine

import "core:encoding/endian"
import "core:testing"
import cpu "cons32:simulator/bindings"

CLOCK_ORIGINAL_STACK :: 0x00f00000
CLOCK_ALTERNATE_STACK :: 0x00f10000

@(private = "file")
clock_irq_program :: proc() -> []byte {
	b := Builder{}
	branch(&b, .LIT, "interrupt")
	op(&b, .SETIVEC, .EI)
	with(&b, .RDCTX, 16)
	record(&b, 1, 0)
	with(&b, .RDCTX, 15)
	record(&b, 1, 1)
	with(&b, .RDCTX, 16)
	record(&b, 1, 2)
	op(&b, .HALT)
	mark(&b, "interrupt")
	poke(&b, 0, TIMER0_PERIOD)
	poke(&b, 1, IRQ_ACK)
	op(&b, .SPILL)
	with(&b, .RDCTX, 0)
	record(&b, 1, 3)
	with(&b, .RDCTX, 17)
	record(&b, 1, 4)
	lit(&b, CLOCK_ALTERNATE_STACK)
	with(&b, .WRCTX, 3)
	lit(&b, CLOCK_ALTERNATE_STACK)
	with(&b, .WRCTX, 0)
	with(&b, .RDCTX, 15)
	op(&b, .DROP)
	with(&b, .RDCTX, 16)
	record(&b, 1, 5)
	lit(&b, RESULTS + 16)
	op(&b, .LOAD)
	with(&b, .WRCTX, 17)
	lit(&b, CLOCK_ORIGINAL_STACK)
	with(&b, .WRCTX, 3)
	lit(&b, RESULTS + 12)
	op(&b, .LOAD)
	with(&b, .WRCTX, 0)
	op(&b, .IRET)
	return finish(&b)
}

@(private = "file")
advance_to_clock_sample :: proc(system: ^Machine) -> bool {
	// PASS_M A15 CTX -> TOS PUSH NATIVE is the retiring word of RDCTX 15.
	CLOCK_LO_WORD :: 0x40000207FA104000
	for _ in 0..<300 {
		if cpu.cons32_cpu_observe(system.cpu_state, .Instruction) == CLOCK_LO_WORD {
			return true
		}
		clock_edge(system, nil)
	}
	return false
}

@(test)
v5_1_clock_wrap_irq_and_snapshot_replay :: proc(t: ^testing.T) {
	system, fork: Machine
	if !testing.expect(t, init(&system)) {
		return
	}
	defer destroy(&system)
	if !testing.expect(t, init(&fork)) {
		return
	}
	defer destroy(&fork)

	image := clock_irq_program()
	defer delete(image)
	if !testing.expect(t, load_native(&system, image) && advance_to_clock_sample(&system)) {
		return
	}
	snapshot := make([]byte, SNAPSHOT_SIZE)
	defer delete(snapshot)
	CPU_CLOCKS_OFFSET :: SNAPSHOT_CPU_START + 8 * 9
	HIGH_LATCH_OFFSET :: SNAPSHOT_CPU_START + 8 * 48
	testing.expect(t, save_snapshot(&system, snapshot))
	endian.put_u64(snapshot[CPU_CLOCKS_OFFSET:][:8], .Little, 0x00000007ffffffff)
	if !testing.expect(t, restore_snapshot(&system, snapshot)) {
		return
	}

	// Timer expiry on the sample edge reaches the CPU on the next edge.
	testing.expect_value(t, cpu.cons32_devices_bus(&system.devices[0], .Write, IRQ_ENABLE, 1, 0xf), cpu.BUS_READY)
	testing.expect_value(t, cpu.cons32_devices_bus(&system.devices[0], .Write, TIMER0_PERIOD, 1, 0xf), cpu.BUS_READY)
	testing.expect_value(t, clock_edge(&system, nil), cpu.Event.Retired)
	captured := inspect(&system)
	testing.expect_value(t, captured.clocks, u64(0x0000000800000000))
	testing.expect_value(t, captured.native.tos, u32(0xffffffff))
	testing.expect_value(t, captured.native.clock_high_latch, 7)

	testing.expect(t, save_snapshot(&system, snapshot))
	saved, _ := endian.get_u64(snapshot[HIGH_LATCH_OFFSET:][:8], .Little)
	testing.expect_value(t, saved, 7)
	if !testing.expect(t, restore_snapshot(&fork, snapshot)) {
		return
	}
	testing.expect_value(t, inspect(&fork), captured)

	expected, halted := run_until(&system, 2_000)
	actual, replayed := run_until(&fork, 2_000)
	testing.expect_value(t, halted, Stop_Reason.Halted)
	testing.expect_value(t, replayed, Stop_Reason.Halted)
	testing.expect_value(t, actual, expected)
	testing.expect_value(t, actual.state.native.clock_high_latch, 7)
	// The alternate stack has a pair sampled in the new clock epoch. The interrupted task's
	// own pair still combines FFFFFFFF with its earlier epoch as if the IRQ had not captured.
	// The timer becomes visible one edge later, so the following LIT has also pushed
	// its destination address when the IRQ reaches the native dispatch boundary.
	recorded := [?]u32{0, 0xffffffff, 7, CLOCK_ORIGINAL_STACK - 8, 7, 8}
	expect_ram(t, &system, RESULTS, recorded[:])
	expect_ram(t, &fork, RESULTS, recorded[:])
}

@(test)
v5_1_clock_read_only_selectors_trap_on_raw_write :: proc(t: ^testing.T) {
	system: Machine
	if !testing.expect(t, init(&system)) {
		return
	}
	defer destroy(&system)
	for selector in ([?]u32{15, 16, 18, 31, 32}) {
		b := Builder{}
		lit(&b, 0xeeddaa55)
		with(&b, .WRCTX, 17)
		lit(&b, 0x12345678)
		with(&b, .WRCTX, selector)
		op(&b, .HALT)
		state := run_native(t, &system, finish(&b), 1_000)
		testing.expect_value(t, state.fault, cpu.Fault.Micro_Trap)
		testing.expect_value(t, state.instruction >> 45 & 255, u64(11))
		testing.expect_value(t, state.native.tos, u32(0x12345678))
		testing.expect_value(t, state.native.clock_high_latch, u32(0xeeddaa55))
	}
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
