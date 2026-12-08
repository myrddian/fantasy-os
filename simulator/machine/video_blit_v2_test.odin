/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package machine

import "core:slice"
import "core:testing"
import cpu "cons32:simulator/bindings"

// Blitter v2, peripherals v11 (ADR 0031 §1–2): BLIT_MODE and the destination logic modes.
// Expected bytes come from a model written here, and BLIT_EDGES values are spelled out.

@(private = "file")
BLIT_MODE_REG :: u32(0x100)
@(private = "file")
SIDE :: 64
// 32 + 8 × 64 plus 2 × T. A 64 × 64 copy has 2,048 transfers per operand, and a logic mode counts
// the destination's twice: T = 2 × 2048 + 2048 for a copy and 2 × 2048 for a fill.
@(private = "file")
XOR_COPY_EDGES :: u32(32 + 8 * 64 + 2 * (2 * 2048 + 2048))
@(private = "file")
XOR_FILL_EDGES :: u32(32 + 8 * 64 + 2 * (2 * 2048))

@(private = "file")
Rig :: struct {
	devices: []byte,
	state:   ^u8,
}

@(private = "file")
rig_make :: proc(t: ^testing.T) -> Rig {
	devices := make([]byte, cpu.DEVICE_BYTES)
	state := &devices[0]
	cpu.cons32_devices_reset(state, cpu.RAM_BYTES)
	signal_buffered(t, state)
	return {devices, state}
}

@(private = "file")
pattern :: proc(x, y, salt: u32) -> u8 {
	return u8(x * 7 + y * 13 + salt * 29 + 5)
}

// Writes a SIDE × rows block of pattern bytes at `base`, row stride `stride`.
@(private = "file")
put_pattern :: proc(t: ^testing.T, r: Rig, base, stride, rows, salt: u32) {
	for y in 0 ..< rows {
		for x := u32(0); x < SIDE; x += 4 {
			word := u32(0)
			for lane in 0 ..< u32(4) {
				word |= u32(pattern(x + lane, y, salt)) << (8 * lane)
			}
			signal_write(t, r.state, base + y * stride + x, word)
		}
	}
}

@(private = "file")
byte_at :: proc(r: Rig, address: u32) -> u8 {
	word := u32(signal_read(r.state, address &~ 3))
	return u8(word >> (8 * (address & 3)))
}

@(private = "file")
set_mode :: proc(t: ^testing.T, r: Rig, mode: u32) {
	signal_reg(t, r.state, BLIT_MODE_REG, mode)
}

// A 64 × 64 operation. START is written last and returns the accepted BLIT_EDGES.
@(private = "file")
run :: proc(
	t: ^testing.T, r: Rig, operation, src, src_xy, src_stride, dst_xy: u32, color := u32(0),
	loc := #caller_location,
) -> u32 {
	signal_reg(t, r.state, 0x0d0, src, loc)
	signal_reg(t, r.state, 0x0d8, src_xy, loc)
	signal_reg(t, r.state, 0x0e0, src_stride, loc)
	signal_reg(t, r.state, 0x0d4, SIGNAL_DRAW, loc)
	signal_reg(t, r.state, 0x0dc, dst_xy, loc)
	signal_reg(t, r.state, 0x0e4, 0, loc)
	signal_reg(t, r.state, 0x0e8, SIDE << 16 | SIDE, loc)
	signal_reg(t, r.state, 0x0ec, color, loc)
	signal_reg(t, r.state, 0x0c4, operation, loc)
	testing.expect_value(t, signal_peek(r.state, 0x0c0) >> 4, u32(0), loc)
	edges := signal_peek(r.state, 0x0c8)
	// A blit in flight carries its logic mode, so the state must still validate.
	testing.expect_value(t, cpu.cons32_devices_valid(r.state), u32(1), loc)
	signal_ticks(r.state, edges)
	testing.expect_value(t, signal_peek(r.state, 0x0cc), u32(0), loc)
	return edges
}

@(private = "file")
dst_at :: proc(x, y: u32) -> u32 {
	return SIGNAL_DRAW + y * 1024 + x
}

@(private = "file")
expect_block :: proc(
	t: ^testing.T, r: Rig, x0, y0, salt_dst, salt_src: u32, mode: u32, loc := #caller_location,
) {
	for y in 0 ..< u32(SIDE) {
		for x in 0 ..< u32(SIDE) {
			old := pattern(x, y, salt_dst)
			incoming := pattern(x, y, salt_src)
			expected := logic_model(mode, old, incoming)
			testing.expect_value(t, byte_at(r, dst_at(x0 + x, y0 + y)), expected, loc)
		}
	}
}

@(private = "file")
logic_model :: proc(mode: u32, old, incoming: u8) -> u8 {
	switch mode {
	case 1:
		return old ~ incoming
	case 2:
		return old & incoming
	case 3:
		return old | incoming
	}
	return incoming
}

@(test)
xor_copy_twice_restores_the_page :: proc(t: ^testing.T) {
	r := rig_make(t)
	defer delete(r.devices)
	put_pattern(t, r, SIGNAL_SCRATCH, SIDE, SIDE, 1)
	put_pattern(t, r, SIGNAL_DRAW, 1024, SIDE, 2)
	set_mode(t, r, 1)

	testing.expect_value(t, run(t, r, 1, SIGNAL_SCRATCH, 0, SIDE, 0), XOR_COPY_EDGES)
	expect_block(t, r, 0, 0, 2, 1, 1)
	testing.expect_value(t, run(t, r, 1, SIGNAL_SCRATCH, 0, SIDE, 0), XOR_COPY_EDGES)
	expect_block(t, r, 0, 0, 2, 2, 0) // Restored: the original salt 2 pattern.
}

@(test)
xor_between_two_rectangles_of_one_surface_restores :: proc(t: ^testing.T) {
	r := rig_make(t)
	defer delete(r.devices)
	put_pattern(t, r, SIGNAL_DRAW, 1024, SIDE, 3)
	put_pattern(t, r, SIGNAL_DRAW + 128, 1024, SIDE, 4)
	set_mode(t, r, 1)
	// Source (0, 0) onto destination (128, 0) of the same draw page, twice.
	run(t, r, 1, SIGNAL_DRAW, 0, 0, 128)
	for y in 0 ..< u32(SIDE) {
		for x in 0 ..< u32(SIDE) {
			expected := pattern(x, y, 4) ~ pattern(x, y, 3)
			testing.expect_value(t, byte_at(r, dst_at(128 + x, y)), expected)
		}
	}
	run(t, r, 1, SIGNAL_DRAW, 0, 0, 128)
	for y in 0 ..< u32(SIDE) {
		for x in 0 ..< u32(SIDE) {
			testing.expect_value(t, byte_at(r, dst_at(128 + x, y)), pattern(x, y, 4))
			testing.expect_value(t, byte_at(r, dst_at(x, y)), pattern(x, y, 3))
		}
	}
}

@(test)
overlapping_xor_reads_the_source_before_it_writes :: proc(t: ^testing.T) {
	r := rig_make(t)
	defer delete(r.devices)
	put_pattern(t, r, SIGNAL_DRAW, 1024, SIDE + 1, 5)
	// Source (0, 0) onto (1, 1): each destination byte is old destination XOR old source.
	set_mode(t, r, 1)
	run(t, r, 1, SIGNAL_DRAW, 0, 0, 1 << 16 | 1)
	for y in 0 ..< u32(SIDE) {
		for x in 0 ..< u32(SIDE) {
			old := pattern(x + 1, y + 1, 5)
			if x + 1 >= SIDE {
				// Outside the 64-wide pattern the page was zero.
				old = 0
			}
			testing.expect_value(t, byte_at(r, dst_at(x + 1, y + 1)), old ~ pattern(x, y, 5))
		}
	}
}

@(test)
and_or_replace_copies_are_bytewise :: proc(t: ^testing.T) {
	r := rig_make(t)
	defer delete(r.devices)
	put_pattern(t, r, SIGNAL_SCRATCH, SIDE, SIDE, 6)
	for mode in ([?]u32{2, 3, 0}) {
		put_pattern(t, r, SIGNAL_DRAW, 1024, SIDE, 7)
		set_mode(t, r, mode)
		edges := run(t, r, 1, SIGNAL_SCRATCH, 0, SIDE, 0)
		expect_block(t, r, 0, 0, 7, 6, mode)
		// Replace keeps the v5 count, a logic mode adds the destination reads.
		testing.expect_value(t, edges, mode == 0 ? SIGNAL_COPY_EDGES : XOR_COPY_EDGES)
	}
}

@(test)
logic_modes_apply_to_fill_and_key_copy :: proc(t: ^testing.T) {
	r := rig_make(t)
	defer delete(r.devices)
	put_pattern(t, r, SIGNAL_DRAW, 1024, SIDE, 8)
	set_mode(t, r, 3)
	testing.expect_value(t, run(t, r, 2, 0, 0, 0, 0, 0x30), XOR_FILL_EDGES)
	for y in 0 ..< u32(SIDE) {
		for x in 0 ..< u32(SIDE) {
			testing.expect_value(t, byte_at(r, dst_at(x, y)), pattern(x, y, 8) | 0x30)
		}
	}

	// A key copy writes only the bytes that differ from the key, through the logic.
	put_pattern(t, r, SIGNAL_SCRATCH, SIDE, SIDE, 9)
	put_pattern(t, r, SIGNAL_DRAW, 1024, SIDE, 10)
	key := u32(pattern(5, 3, 9))
	set_mode(t, r, 1)
	testing.expect_value(t, run(t, r, 3, SIGNAL_SCRATCH, 0, SIDE, 0, key), XOR_COPY_EDGES)
	for y in 0 ..< u32(SIDE) {
		for x in 0 ..< u32(SIDE) {
			old := pattern(x, y, 10)
			incoming := pattern(x, y, 9)
			expected := incoming == u8(key) ? old : old ~ incoming
			testing.expect_value(t, byte_at(r, dst_at(x, y)), expected)
		}
	}
}

@(test)
replace_mode_keeps_v5_pixels_and_edges_with_other_mode_bits_set :: proc(t: ^testing.T) {
	r := rig_make(t)
	defer delete(r.devices)
	put_pattern(t, r, SIGNAL_SCRATCH, SIDE, SIDE, 11)
	put_pattern(t, r, SIGNAL_DRAW, 1024, SIDE, 12)
	// The expansion background and transparency bits are stored and have no effect here.
	set_mode(t, r, 0x1ab00)
	testing.expect_value(t, run(t, r, 1, SIGNAL_SCRATCH, 0, SIDE, 0), SIGNAL_COPY_EDGES)
	expect_block(t, r, 0, 0, 12, 11, 0)
	testing.expect_value(t, run(t, r, 2, 0, 0, 0, 0, 0x44), u32(4640))
}

@(test)
blit_mode_register_values_and_refusals :: proc(t: ^testing.T) {
	r := rig_make(t)
	defer delete(r.devices)
	address := cpu.VIDEO_BASE + BLIT_MODE_REG
	testing.expect_value(t, signal_peek(r.state, BLIT_MODE_REG), u32(0))
	for value in ([?]u32{0, 1, 2, 3, 0xff00, 0x10000, 0x1ff03}) {
		set_mode(t, r, value)
		testing.expect_value(t, signal_peek(r.state, BLIT_MODE_REG), value)
		testing.expect_value(t, signal_read(r.state, address), cpu.BUS_READY | u64(value))
	}
	set_mode(t, r, 2)
	refused := cpu.BUS_READY | cpu.BUS_REFUSED | u64(3) << cpu.BUS_REFUSAL_SHIFT
	for value in ([?]u32{4, 0x80, 0xfc, 0x20000, 0x80000000, 0xffffffff}) {
		strict := cpu.cons32_devices_bus_profile(r.state, .Write, address, value, 15, cpu.BUS_PROFILE_V5_1)
		testing.expect_value(t, strict, refused)
		legacy := cpu.cons32_devices_bus(r.state, .Write, address, value, 15)
		testing.expect_value(t, legacy, cpu.BUS_READY | cpu.BUS_ERROR)
		testing.expect_value(t, signal_peek(r.state, BLIT_MODE_REG), u32(2))
	}
	width := cpu.BUS_READY | cpu.BUS_REFUSED | u64(2) << cpu.BUS_REFUSAL_SHIFT
	partial := cpu.cons32_devices_bus_profile(r.state, .Write, address, 1, 3, cpu.BUS_PROFILE_V5_1)
	testing.expect_value(t, partial, width)

	// The rest of the page is unmapped until its own task adds it.
	unmapped := cpu.BUS_READY | cpu.BUS_ERROR
	for offset in ([?]u32{0x114, 0x1fc, 0x300}) {
		reply := cpu.cons32_devices_bus_profile(r.state, .Read, cpu.VIDEO_BASE + offset, 0, 15, cpu.BUS_PROFILE_V5_1)
		testing.expect_value(t, reply, unmapped)
	}
	testing.expect_value(t, cpu.cons32_devices_valid(r.state), u32(1))
	cpu.cons32_devices_reset(r.state, cpu.RAM_BYTES)
	testing.expect_value(t, signal_peek(r.state, BLIT_MODE_REG), u32(0))
}

@(test)
xor_blits_with_overlapping_destinations_commute :: proc(t: ^testing.T) {
	r := rig_make(t)
	defer delete(r.devices)
	put_pattern(t, r, SIGNAL_SCRATCH, SIDE, SIDE, 13)
	put_pattern(t, r, SIGNAL_DRAW, 1024, SIDE + 16, 14)
	set_mode(t, r, 1)
	snapshot :: proc(r: Rig) -> [dynamic]u8 {
		bytes := make([dynamic]u8)
		for y in 0 ..< u32(SIDE + 16) {
			for x in 0 ..< u32(SIDE + 16) {
				append(&bytes, byte_at(r, dst_at(x, y)))
			}
		}
		return bytes
	}
	original := snapshot(r)
	defer delete(original)
	// Two copies of the same scratch pattern at destinations that overlap each other.
	run(t, r, 1, SIGNAL_SCRATCH, 0, SIDE, 0)
	run(t, r, 1, SIGNAL_SCRATCH, 0, SIDE, 16 << 16 | 16)
	both := snapshot(r)
	defer delete(both)
	testing.expect(t, both[0] != original[0] || both[5] != original[5])
	// Undo in the same order, then do it all again and undo in the other order.
	run(t, r, 1, SIGNAL_SCRATCH, 0, SIDE, 0)
	run(t, r, 1, SIGNAL_SCRATCH, 0, SIDE, 16 << 16 | 16)
	first := snapshot(r)
	defer delete(first)
	testing.expect(t, slice.equal(original[:], first[:]))
	run(t, r, 1, SIGNAL_SCRATCH, 0, SIDE, 0)
	run(t, r, 1, SIGNAL_SCRATCH, 0, SIDE, 16 << 16 | 16)
	run(t, r, 1, SIGNAL_SCRATCH, 0, SIDE, 16 << 16 | 16)
	run(t, r, 1, SIGNAL_SCRATCH, 0, SIDE, 0)
	second := snapshot(r)
	defer delete(second)
	testing.expect(t, slice.equal(original[:], second[:]))
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
