/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package machine

import "core:testing"
import cpu "cons32:simulator/bindings"

// Blitter signalling, peripherals v10 (ADR 0030 §6): interrupt source 7 and operand locks that
// wait. Behaviour only. BLIT_EDGES and the edge that raises source 7 are contract values.

@(test)
blit_interrupt_rises_on_the_retirement_edge :: proc(t: ^testing.T) {
	devices := make([]byte, cpu.DEVICE_BYTES)
	defer delete(devices)
	state := &devices[0]
	cpu.cons32_devices_reset(state, cpu.RAM_BYTES)
	signal_buffered(t, state)
	signal_write(t, state, SIGNAL_ENABLE, SIGNAL_BLIT)

	signal_start(t, state, 1)
	testing.expect_value(t, signal_peek(state, 0x0c8), SIGNAL_COPY_EDGES)
	// The START edge's tick counts first, so the tick of edge start + BLIT_EDGES − 1 retires.
	signal_ticks(state, SIGNAL_COPY_EDGES - 1)
	testing.expect_value(t, signal_peek(state, 0x0cc), u32(1))
	testing.expect(t, !signal_pending_blit(state))
	testing.expect_value(t, cpu.cons32_devices_irq(state), u32(0))
	signal_ticks(state, 1)
	testing.expect_value(t, signal_peek(state, 0x0cc), u32(0))
	testing.expect(t, signal_pending_blit(state))
	testing.expect_value(t, cpu.cons32_devices_irq(state), u32(1))

	// PENDING is sticky until ACK.
	signal_ticks(state, 100)
	testing.expect(t, signal_pending_blit(state))
	signal_write(t, state, SIGNAL_ACK, SIGNAL_BLIT)
	testing.expect(t, !signal_pending_blit(state))
	testing.expect_value(t, cpu.cons32_devices_irq(state), u32(0))
}

@(test)
blit_interrupt_rises_on_an_empty_start_edge :: proc(t: ^testing.T) {
	devices := make([]byte, cpu.DEVICE_BYTES)
	defer delete(devices)
	state := &devices[0]
	cpu.cons32_devices_reset(state, cpu.RAM_BYTES)
	signal_buffered(t, state)

	// A rejected START raises nothing: the destination is outside the operand set.
	signal_reg(t, state, 0x0d4, 0x12345678)
	signal_reg(t, state, 0x0e8, 1 << 16 | 1)
	signal_reg(t, state, 0x0c4, 2)
	testing.expect_value(t, signal_peek(state, 0x0c0) >> 4, u32(3))
	signal_ticks(state, 1)
	testing.expect(t, !signal_pending_blit(state))

	// A fill clipped away entirely, at x 2,000, is an accepted empty operation.
	signal_reg(t, state, 0x0d4, SIGNAL_DRAW)
	signal_reg(t, state, 0x0dc, 2000)
	signal_reg(t, state, 0x0e4, 0)
	signal_reg(t, state, 0x0c4, 2)
	testing.expect_value(t, signal_peek(state, 0x0c0), u32(0))
	testing.expect_value(t, signal_peek(state, 0x0c8), u32(0))
	signal_ticks(state, 1)
	testing.expect(t, signal_pending_blit(state))
}

@(test)
irq_registers_hold_eight_sources :: proc(t: ^testing.T) {
	devices := make([]byte, cpu.DEVICE_BYTES)
	defer delete(devices)
	state := &devices[0]
	cpu.cons32_devices_reset(state, cpu.RAM_BYTES)
	signal_buffered(t, state)

	signal_write(t, state, SIGNAL_ENABLE, 0xffffffff)
	testing.expect_value(t, signal_read(state, SIGNAL_ENABLE), cpu.BUS_READY | 0xff)
	signal_start(t, state, 2)
	signal_ticks(state, SIGNAL_FILL_EDGES)
	pending := u32(signal_read(state, SIGNAL_PENDING))
	testing.expect_value(t, pending & 0xc0, u32(0xc0))
	testing.expect_value(t, pending & 0xffffff00, u32(0))
	// ACK takes the low 8 bits: bit 8 and up change nothing.
	signal_write(t, state, SIGNAL_ACK, 0xffffff00)
	testing.expect_value(t, u32(signal_read(state, SIGNAL_PENDING)), pending)
	signal_write(t, state, SIGNAL_ACK, 0xffffffff)
	testing.expect_value(t, u32(signal_read(state, SIGNAL_PENDING)) & 0xff, u32(0))
}

// One access held on the bus as the CPU holds it, one edge at a time with a device tick after
// each. Its waited count starts past the graphics window's one wait edge, so only the lock
// holds it. Returns the reply and the number of edges taken, the completing edge included.
@(private = "file")
held_access :: proc(state: ^u8, write: bool, address: u32) -> (reply: u64, edges: u32) {
	command := cpu.Bus_Command.Write if write else cpu.Bus_Command.Read
	for edges < 2 * SIGNAL_COPY_EDGES && reply == 0 {
		edges += 1
		if address >= cpu.GFX_BASE {
			reply = cpu.cons32_video_bus_profile(state, command, address, 0x5a5a5a5a, 15, edges,
			                                     cpu.BUS_PROFILE_V5_1)
		} else {
			reply = cpu.cons32_devices_bus_profile(state, command, address, 0x5a5a5a5a, 15,
			                                       cpu.BUS_PROFILE_V5_1)
		}
		cpu.cons32_devices_tick(state)
	}
	return
}

@(test)
blitter_locks_wait_until_the_edge_after_retirement :: proc(t: ^testing.T) {
	devices := make([]byte, cpu.DEVICE_BYTES)
	defer delete(devices)
	state := &devices[0]
	cpu.cons32_devices_reset(state, cpu.RAM_BYTES)
	signal_buffered(t, state)

	// The fill's START edge is edge 0 and retires on edge 4,639. An access held from edge 1
	// waits on edges 1 to 4,639 and completes on edge 4,640, as on an idle Blitter.
	for write in ([?]bool{true, false}) {
		signal_start(t, state, 2)
		signal_ticks(state, 1)
		reply, edges := held_access(state, write, SIGNAL_DRAW + 4)
		testing.expect_value(t, edges, SIGNAL_FILL_EDGES)
		want := cpu.BUS_READY if write else cpu.BUS_READY | 0x21212121
		testing.expect_value(t, reply, want)
		written := u32(0x5a5a5a5a) if write else 0x21212121
		testing.expect_value(t, u32(signal_read(state, SIGNAL_DRAW + 4)), written)
		testing.expect_value(t, u32(signal_read(state, SIGNAL_DRAW + 8)), u32(0x21212121))
	}

	// A copy locks its source against writes only, in every window that maps it: here the
	// direct 640 × 480 framebuffer, which the devices bus answers. The read on edge 1 completes
	// at once; the write held from edge 2 completes on edge 8,736.
	signal_start(t, state, 1, SIGNAL_DIRECT_640, 0)
	testing.expect_value(t, signal_peek(state, 0x0c8), SIGNAL_COPY_EDGES)
	signal_ticks(state, 1)
	reply, edges := held_access(state, false, SIGNAL_DIRECT_640)
	testing.expect_value(t, reply, cpu.BUS_READY)
	testing.expect_value(t, edges, u32(1))
	reply, edges = held_access(state, true, SIGNAL_DIRECT_640)
	testing.expect_value(t, reply, cpu.BUS_READY)
	testing.expect_value(t, edges, SIGNAL_COPY_EDGES - 1)
	testing.expect_value(t, signal_peek(state, 0x0cc), u32(0))
}

@(test)
other_graphics_locks_keep_their_refusals :: proc(t: ^testing.T) {
	devices := make([]byte, cpu.DEVICE_BYTES)
	defer delete(devices)
	state := &devices[0]
	cpu.cons32_devices_reset(state, cpu.RAM_BYTES)
	signal_buffered(t, state)
	locked := cpu.BUS_READY | cpu.BUS_REFUSED | u64(6) << cpu.BUS_REFUSAL_SHIFT
	sealed := cpu.BUS_READY | cpu.BUS_REFUSED | u64(7) << cpu.BUS_REFUSAL_SHIFT

	// A sealed draw page refuses at once on an idle Blitter. During the Blitter's fill of it the
	// write waits for the fill, then meets the seal, as it would on an idle Blitter.
	signal_start(t, state, 2)
	signal_reg(t, state, 0x0ac, 2)
	signal_ticks(state, 1)
	reply, edges := held_access(state, true, SIGNAL_DRAW)
	testing.expect_value(t, reply, sealed)
	testing.expect_value(t, edges, SIGNAL_FILL_EDGES)
	reply = cpu.cons32_video_bus_profile(state, .Write, SIGNAL_DRAW, 1, 15, 1, cpu.BUS_PROFILE_V5_1)
	testing.expect_value(t, reply, sealed)
	signal_ticks(state, SIGNAL_FIRST_VBLANK)

	// Tile RAM refuses writes at once while the scene renderer is busy.
	signal_reg(t, state, 0x094, 1)
	signal_reg(t, state, 0x004, 1)
	reply = cpu.cons32_video_bus_profile(state, .Write, SIGNAL_TILE, 1, 15, 1, cpu.BUS_PROFILE_V5_1)
	testing.expect_value(t, reply, locked)
	reply = cpu.cons32_video_bus_profile(state, .Write, SIGNAL_TILE, 1, 15, 1, cpu.BUS_PROFILE_LEGACY)
	testing.expect_value(t, reply, cpu.BUS_READY | cpu.BUS_ERROR)
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
