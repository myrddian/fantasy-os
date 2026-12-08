/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package videobench

import "core:fmt"
import "core:time"
import "cons32:native"
import cpu "cons32:simulator/bindings"
import "cons32:simulator/machine"

// Blitter v2 cases of ADR 0031 §7: a full-page expand, 1,000 lines and a queue of 200 icon
// copies. Each reports the Blitter's edges, the guest CPU edges a hand-packed native program
// spends issuing the work, and the host time of ticking the devices through the Blitter's run,
// which is mostly the per-edge tick cost. It is a measurement and asserts nothing about speed.

BLIT_MODE_REG :: 0x100
BLIT_QUEUE_REG :: 0x108
BLIT_QUEUE_STATUS_REG :: 0x110
// Scratch layout: the 1-bit page at 0, eight 32 x 32 icons after it, then the descriptors.
EXPAND_STRIDE :: 128
ICON_BASE :: cpu.BLIT_SCRATCH_BASE + 0x18000
DESCRIPTOR_BASE :: cpu.BLIT_SCRATCH_BASE + 0x20000
// The fixture copies descriptors from RAM above the code.
RAM_DESCRIPTORS :: 0x100000
LINE_COUNT :: 1000
ICON_COUNT :: 200
DRAIN_LIMIT :: 4_000_000

Blitter_Case :: struct {
	blit_edges, cpu_edges: u64,
	host:                  time.Duration,
}

bench_blitter_v2 :: proc() -> bool {
	system: machine.Machine
	if !machine.init(&system) {
		fmt.eprintln("Could not initialize the CONS-32 machine")
		return false
	}
	defer machine.destroy(&system)
	clock: u64
	devices := &system.devices[0]
	if !write_video(devices, cpu.VIDEO_BASE + 0x010, 1) ||
	   !write_video(devices, cpu.VIDEO_BASE + RASTER_BUFFER_CONTROL, BUFFER_1024) {
		return false
	}
	advance_blank(&system, &clock)

	expand := measure_expand(&system) or_return
	lines := measure_queue(&system, line_descriptors()) or_return
	icons := measure_queue(&system, icon_descriptors(devices) or_return) or_return
	fmt.printfln("expand_blit_edges=%d expand_cpu_edges=%d expand_ns=%d",
		expand.blit_edges, expand.cpu_edges, i64(expand.host))
	fmt.printfln("lines=%d lines_blit_edges=%d lines_cpu_edges=%d lines_ns=%d", LINE_COUNT,
		lines.blit_edges, lines.cpu_edges, i64(lines.host))
	fmt.printfln("icons=%d icons_blit_edges=%d icons_cpu_edges=%d icons_ns=%d", ICON_COUNT,
		icons.blit_edges, icons.cpu_edges, i64(icons.host))
	return true
}

// A 1024 x 768 expand of a 1-bit page from scratch onto the draw page, opaque in two colours.
measure_expand :: proc(system: ^machine.Machine) -> (result: Blitter_Case, ok: bool) {
	devices := &system.devices[0]
	for offset in u32(0) ..< EXPAND_STRIDE * cpu.HIRES_HEIGHT / 4 {
		write_video(devices, cpu.BLIT_SCRATCH_BASE + 4 * offset, 0x5a3cc3a5 ~ offset) or_return
	}
	registers := [?][2]u32 {
		{BLIT_SRC, cpu.BLIT_SCRATCH_BASE},
		{0x0d8, 0},
		{0x0e0, EXPAND_STRIDE},
		{BLIT_DST, cpu.GFX_BASE},
		{0x0dc, 0},
		{0x0e4, 0},
		{BLIT_SIZE, cpu.HIRES_HEIGHT << 16 | cpu.HIRES_WIDTH},
		{BLIT_COLOR, 15},
		{BLIT_MODE_REG, 3 << 8},
		{BLIT_START, 4},
	}
	builder: Builder
	for reg in registers {
		store(&builder, cpu.VIDEO_BASE + reg[0], reg[1])
	}
	result.cpu_edges = run_fixture(system, finish(&builder), nil) or_return
	drain(system) or_return

	reply := cpu.cons32_devices_bus(devices, .Write, cpu.VIDEO_BASE + BLIT_START, 4, 15)
	ticks := drain(system) or_return
	result.host = timed_run(system, BLIT_START, 4, ticks) or_return
	edges, _ := machine.video_peek(system, BLIT_DURATION)
	if reply != cpu.BUS_READY || u64(edges) != ticks {
		fmt.eprintfln("Unexpected expand: blit_edges=%d ticks=%d", edges, ticks)
		return {}, false
	}
	result.blit_edges = ticks
	return result, true
}

// The fixture moves the descriptors into scratch with MOVEW and starts the queue. The host then
// restarts the same queue to time the Blitter's run alone.
measure_queue :: proc(system: ^machine.Machine, descriptors: []u32) -> (result: Blitter_Case, ok: bool) {
	defer delete(descriptors)
	builder: Builder
	lit(&builder, DESCRIPTOR_BASE)
	lit(&builder, RAM_DESCRIPTORS)
	lit(&builder, u32(len(descriptors)))
	op(&builder, .MOVEW)
	store(&builder, cpu.VIDEO_BASE + BLIT_QUEUE_REG, DESCRIPTOR_BASE)
	result.cpu_edges = run_fixture(system, finish(&builder), descriptors) or_return
	drain(system) or_return

	devices := &system.devices[0]
	reply := cpu.cons32_devices_bus(devices, .Write, cpu.VIDEO_BASE + BLIT_QUEUE_REG, DESCRIPTOR_BASE, 15)
	ticks := drain(system) or_return
	result.host = timed_run(system, BLIT_QUEUE_REG, DESCRIPTOR_BASE, ticks) or_return
	status, _ := machine.video_peek(system, BLIT_QUEUE_STATUS_REG)
	if reply != cpu.BUS_READY || status != u32(len(descriptors) / 12) << 16 {
		fmt.eprintfln("Unexpected queue: status=%08x", status)
		return {}, false
	}
	result.blit_edges = ticks
	return result, true
}

// Lines of up to 50 pixels each way, spread over the page, linked in order.
line_descriptors :: proc() -> []u32 {
	words := make([]u32, 12 * LINE_COUNT)
	for i in u32(0) ..< LINE_COUNT {
		x0, y0 := (i * 97) % 924 + 50, (i * 53) % 668 + 50
		x1, y1 := x0 + (i * 37) % 101 - 50, y0 + (i * 71) % 101 - 50
		d := words[12 * i:][:12]
		d[1], d[3], d[7], d[9], d[10] = cpu.GFX_BASE, y0 << 16 | x0, i & 255, y1 << 16 | x1, 5
		d[11] = link(i, LINE_COUNT)
	}
	return words
}

// 32 x 32 copies of eight icons in scratch onto a 20 x 10 grid of the draw page.
icon_descriptors :: proc(devices: ^u8) -> ([]u32, bool) {
	for offset in u32(0) ..< 8 * 1024 / 4 {
		if !write_video(devices, ICON_BASE + 4 * offset, 0x01010101 * (offset / 256 + 1)) {
			return nil, false
		}
	}
	words := make([]u32, 12 * ICON_COUNT)
	for i in u32(0) ..< ICON_COUNT {
		x, y := (i % 20) * 48 + 16, (i / 20) * 64 + 40
		d := words[12 * i:][:12]
		d[0], d[1], d[3], d[4], d[6] = ICON_BASE + 1024 * (i % 8), cpu.GFX_BASE, y << 16 | x, 32, 32 << 16 | 32
		d[10], d[11] = 1, link(i, ICON_COUNT)
	}
	return words, true
}

link :: proc(i, count: u32) -> u32 {
	return 0 if i + 1 == count else DESCRIPTOR_BASE + 48 * (i + 1)
}

// Loads the fixture, places the RAM data and returns the guest edges from start to HALT.
run_fixture :: proc(system: ^machine.Machine, image: []byte, data: []u32) -> (u64, bool) {
	defer delete(image)
	if !machine.load_native(system, image) {
		fmt.eprintln("Could not load the bench fixture")
		return 0, false
	}
	for word, i in data {
		offset := RAM_DESCRIPTORS + 4 * i
		system.ram[offset], system.ram[offset + 1] = byte(word), byte(word >> 8)
		system.ram[offset + 2], system.ram[offset + 3] = byte(word >> 16), byte(word >> 24)
	}
	before := machine.inspect(system).clocks
	for _ in 0 ..< DRAIN_LIMIT {
		state := machine.step_micro(system).state
		if state.phase == .Halted {
			return state.clocks - before, true
		}
		if state.phase == .Faulted {
			break
		}
	}
	fmt.eprintln("The bench fixture did not halt")
	return 0, false
}

// Host time to start the work with one register write and tick the devices through its edges,
// without sampling anything in between, as the machine does between bus accesses.
timed_run :: proc(system: ^machine.Machine, register, value: u32, edges: u64) -> (time.Duration, bool) {
	devices := &system.devices[0]
	start := time.tick_now()
	reply := cpu.cons32_devices_bus(devices, .Write, cpu.VIDEO_BASE + register, value, 15)
	for _ in 0 ..< edges {
		cpu.cons32_devices_tick(devices)
	}
	elapsed := time.tick_since(start)
	status, _ := machine.video_peek(system, BLIT_STATUS)
	if reply != cpu.BUS_READY || status & 1 != 0 {
		fmt.eprintln("The timed Blitter run did not retire on its last edge")
		return 0, false
	}
	return elapsed, true
}

// Ticks the devices until BLIT_STATUS BUSY clears and returns the ticks.
drain :: proc(system: ^machine.Machine) -> (u64, bool) {
	for ticks in u64(0) ..< DRAIN_LIMIT {
		status, _ := machine.video_peek(system, BLIT_STATUS)
		if status & 1 == 0 {
			return ticks, true
		}
		cpu.cons32_devices_tick(&system.devices[0])
	}
	fmt.eprintln("The Blitter did not go idle")
	return 0, false
}

Builder :: struct {
	slots: [dynamic]u16,
}

lit :: proc(builder: ^Builder, value: u32) {
	append(&builder.slots, (u16(native.Opcode.LIT) << 8) | 0xfe, u16(value), u16(value >> 16))
}

op :: proc(builder: ^Builder, opcode: native.Opcode) {
	append(&builder.slots, u16(opcode))
}

store :: proc(builder: ^Builder, address, value: u32) {
	lit(builder, value)
	lit(builder, address)
	op(builder, .STORE)
}

// Ends the fixture with HALT and returns its C32N v6 image, owned by the caller.
finish :: proc(builder: ^Builder) -> []byte {
	op(builder, .HALT)
	image := make([]byte, native.HEADER_BYTES + 2 * len(builder.slots))
	copy(image, native.HEADER_V6)
	for slot, index in builder.slots {
		offset := native.HEADER_BYTES + 2 * index
		image[offset], image[offset + 1] = byte(slot), byte(slot >> 8)
	}
	delete(builder.slots)
	return image
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
