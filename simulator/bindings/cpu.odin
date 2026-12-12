/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package bindings

when #config(CONS32_PGO_TRAIN, false) {
	foreign import cons32 "../../build/pgo/libcons32.a"
} else {
	foreign import cons32 "../../build/libcons32.a"
}

ABI_VERSION :: 22
SCRATCH_WORDS :: 16
A_WORDS :: 256
M_WORDS :: 16
// The default and minimum RAM size. A machine's RAM is whole RAM_UNIT_BYTES up to RAM_MAX_BYTES.
RAM_BYTES :: 0x01000000
RAM_MAX_BYTES :: 0x10000000
RAM_UNIT_BYTES :: 0x00100000
ROM_BYTES :: 0x00020000
// CPU block v8 of spec/snapshots/format-v19.md, for both graphics selections.
CPU_SNAPSHOT_WORDS :: 6024
MMIO_BASE :: 0xf0000000
MMIO_END :: 0xf0060000
GFX_BASE :: 0xf0100000
GFX_END :: 0xf0300000
VIDEO_BASE :: 0xf005c000
SCREEN_WIDTH :: 640
SCREEN_HEIGHT :: 480
FRAME_BYTES :: SCREEN_WIDTH * SCREEN_HEIGHT
DISK_OFFSET :: FRAME_BYTES + 1024 + 512
PALETTE_OFFSET :: FRAME_BYTES
DISK_BYTES :: 65536 * 512
TEXT_OFFSET :: DISK_OFFSET + DISK_BYTES
TEXT_COLUMNS :: 80
TEXT_ROWS :: 30
TEXT_BYTES :: 2 * TEXT_COLUMNS * TEXT_ROWS
FONT_OFFSET :: TEXT_OFFSET + TEXT_BYTES
FONT_BYTES :: 4096
REGISTER_OFFSET :: FONT_OFFSET + FONT_BYTES
SAMPLE_RATE :: 44_100
SAMPLE_CAPACITY :: 4096
SAMPLE_CHANNELS :: 2
SOUND_STATE_BYTES :: 4 * (16 + 8 * 16 + 8 * 16)
SAMPLE_RAM_BYTES :: 2 * 1024 * 1024
VIDEO_OFFSET :: REGISTER_OFFSET + 256 + SOUND_STATE_BYTES + 4 * SAMPLE_CAPACITY + SAMPLE_RAM_BYTES
HIRES_WIDTH :: 1024
HIRES_HEIGHT :: 768
HIRES_OFFSET :: VIDEO_OFFSET + 4 * 64
HIRES_BYTES :: HIRES_WIDTH * HIRES_HEIGHT
VIDEO_EXTENSION_OFFSET :: HIRES_OFFSET + HIRES_BYTES + 256 * 1024 + 64 * 1024 + 8192 + 2048 + 2 * FRAME_BYTES
VIDEO_EXTENSION_WORDS :: 32
COPPER_PALETTE_OFFSET :: VIDEO_EXTENSION_OFFSET + 4 * VIDEO_EXTENSION_WORDS
COPPER_BANK_OFFSET :: COPPER_PALETTE_OFFSET + 1024
COPPER_BANK_BYTES :: 8192
COPPER_BANK_BASE :: 0xf0254000
BLIT_SCRATCH_OFFSET :: COPPER_BANK_OFFSET + 4 * COPPER_BANK_BYTES
BLIT_SCRATCH_BYTES :: 262144
BLIT_SCRATCH_BASE :: 0xf0260000
RASTER_640_PAGE0_OFFSET :: BLIT_SCRATCH_OFFSET + BLIT_SCRATCH_BYTES
RASTER_640_PAGE1_OFFSET :: RASTER_640_PAGE0_OFFSET + FRAME_BYTES
RASTER_1024_PAGE0_OFFSET :: RASTER_640_PAGE1_OFFSET + FRAME_BYTES
RASTER_1024_PAGE1_OFFSET :: RASTER_1024_PAGE0_OFFSET + HIRES_BYTES
GLYPH_MAP_OFFSET :: RASTER_1024_PAGE1_OFFSET + HIRES_BYTES
GLYPH_MAP_BYTES :: 49152
GLYPH_MAP_BASE :: 0xf02a0000
GLYPH_RAM_OFFSET :: GLYPH_MAP_OFFSET + GLYPH_MAP_BYTES
GLYPH_RAM_BYTES :: 32768
GLYPH_RAM_BASE :: 0xf02b0000
REGION_OFFSET :: GLYPH_RAM_OFFSET + GLYPH_RAM_BYTES
REGION_BYTES :: 512
SEQ_DEVICE_OFFSET :: REGION_OFFSET + REGION_BYTES
DEVICE_BYTES :: SEQ_DEVICE_OFFSET + 640 * 4
BUS_READY :: u64(1) << 32
BUS_ERROR :: u64(1) << 33
BUS_REFUSED :: u64(1) << 34
BUS_REFUSAL_SHIFT :: 40
BUS_REFUSAL_MASK :: 0xff
BUS_PROFILE_LEGACY :: 0
BUS_PROFILE_V5_1 :: 1
FAULT_WRITE :: 0x100

refusal_name :: proc(kind: u32) -> string {
	switch kind & ~u32(FAULT_WRITE) {
	case 0: return "none"
	case 1: return "direction"
	case 2: return "width"
	case 3: return "value"
	case 4: return "busy"
	case 5: return "full"
	case 6: return "locked"
	case 7: return "sealed"
	case: return "unknown"
	}
}

Bus_Command :: enum u32 {Idle, Read, Write}
// Phases 1 and 5 are retired and never reported.
Phase :: enum u32 {Fetch, Read, Execute, Halted, Faulted, Lookup, Bus_Wait, Interrupt_Wait}
Signal :: enum u32 {
	Micro_PC, Phase, Flags, Clocks, Fault, Instruction, A_Operand, M_Operand,
	Dispatch_Index, Return_Depth, NPC, IR, DSP, RSP, TOS, NOS, Buffered, Prefetched,
	Native_Mode, Native_Count, DS_Limit, DS_Base, RS_Limit, RS_Base, IR_Address,
	IE, IRQ, Fault_Address, Fault_Vector,
	Bus_Profile, Fault_Count, Fault_First, Fault_Kind, Fault_Control, Fault_Reply, Fault_Cause,
	Clock_High_Latch, Native_Length, Native_Operand, Native_Operand_Valid, Fault_PC,
	// Host observation only (ABI v18): not architectural, not in snapshots, zeroed by reset.
	Idle_Edges, Idle_Prefetch_Edges, Idle_Empty_Edges,
	// ABI v22. The first two are architectural; the counts are host-only and zeroed by reset.
	Bus_Contract, Refresh_Age, Refresh_Edges, Refresh_Stall_Edges,
}
Event :: enum u32 {Idle, Advanced, Retired, Trapped}
// Eight u32 words in the order specified by cons32_machine_step.
Machine_Bus_Report :: struct {
	command:                                                   Bus_Command,
	address, data, lanes, waited, source, reply_low, reply_high: u32,
}

// cons32_machine_run_watched (ABI v19): host observation only.
WATCH_MAX_BREAKPOINTS :: 64
Watch_Result :: enum u32 {Clocks, Retired, Samples, Hit}
WATCH_RESULT_WORDS :: len(Watch_Result)

Fault :: enum u32 {
	None, Bad_Instruction, PC_Overflow, Dispatch_Overflow, Dispatch_Missing,
	Return_Overflow, Return_Underflow, Memory_Error, Micro_Trap,
}
Bank :: enum u32 {A, M}

foreign cons32 {
	cons32_cpu_abi_version   :: proc "c" () -> u32 ---
	cons32_cpu_size          :: proc "c" () -> u32 ---
	cons32_cpu_alignment     :: proc "c" () -> u32 ---
	// Resets the architectural state and keeps the control store and the bus contract.
	cons32_cpu_reset         :: proc "c" (state: rawptr) ---
	// The bus contract, 8 or 9. Returns 0 for any other value and changes nothing.
	cons32_cpu_configure     :: proc "c" (state: rawptr, bus_contract: u32) -> u32 ---
	cons32_cpu_tick_bus      :: proc "c" (state: rawptr, response: u64) -> Event ---
	cons32_cpu_set_irq       :: proc "c" (state: rawptr, level: u32) ---
	cons32_machine_run      :: proc "c" (
		state: rawptr, ram, rom: ^u8, ram_bytes: u32, devices: ^u8, budget, stop_at_terminal: u32,
		clocks, retired: ^u32,
	) -> Event ---
	cons32_machine_step :: proc "c" (
		state: rawptr, ram, rom: ^u8, ram_bytes: u32, devices: ^u8, bus: ^Machine_Bus_Report,
	) -> Event ---
	cons32_machine_bus_request :: proc "c" (state: rawptr, bus: ^Machine_Bus_Report) -> Bus_Command ---
	cons32_machine_seq_peek :: proc "c" (state: rawptr, devices: ^u8, address: u32, value: ^u32) -> u32 ---
	cons32_machine_seq_channel :: proc "c" (state: rawptr, devices: ^u8, channel: u32, words: ^u32) -> u32 ---
	cons32_machine_seq_overlap :: proc "c" (state: rawptr, address, bytes: u32) -> u32 ---
	cons32_machine_state_valid :: proc "c" (state: rawptr, devices: ^u8, ram_bytes: u32) -> u32 ---
	cons32_machine_seq_reset :: proc "c" (state: rawptr, devices: ^u8) ---
	cons32_machine_run_watched :: proc "c" (
		state: rawptr, ram, rom: ^u8, ram_bytes: u32, devices: ^u8, budget, stop_at_terminal: u32,
		breakpoints: ^u32, breakpoint_count, sample_period: u32, sample_countdown, samples: ^u32,
		sample_capacity: u32, results: ^[WATCH_RESULT_WORDS]u32,
	) -> Event ---
	cons32_machine_vblank_clocks :: proc "c" (devices: ^u8, count: u32) -> u64 ---
	cons32_cpu_bus_request   :: proc "c" (state: rawptr, address, data, lanes, waited: ^u32) -> Bus_Command ---
	cons32_memory_cycle      :: proc "c" (ram, rom: ^u8, ram_bytes: u32, command: Bus_Command,
	                                     address, data, lanes, waited: u32) -> u64 ---
	cons32_cpu_snoop_ram_write :: proc "c" (state: rawptr, address, length: u32) ---
	cons32_cpu_save          :: proc "c" (state: rawptr, words: ^u64) ---
	cons32_cpu_restore       :: proc "c" (state: rawptr, words: ^u64) -> u32 ---
	cons32_cpu_load_program  :: proc "c" (state: rawptr, control: ^u64, dispatch: ^u16) -> u32 ---
	cons32_cpu_load_program_profile :: proc "c" (
		state: rawptr, control: ^u64, dispatch: ^u16, profile: u32,
	) -> u32 ---
	cons32_cpu_write_control :: proc "c" (state: rawptr, address: u32, word: u64) -> u32 ---
	cons32_cpu_read_scratch  :: proc "c" (state: rawptr, bank: Bank, address: u32) -> u32 ---
	cons32_cpu_observe       :: proc "c" (state: rawptr, signal: Signal) -> u64 ---
	cons32_cpu_stack_buffer  :: proc "c" (state: rawptr, index: u32, value: ^u32) -> bool ---
	cons32_devices_reset     :: proc "c" (state: ^u8, ram_bytes: u32) ---
	cons32_devices_valid     :: proc "c" (state: ^u8) -> u32 ---
	cons32_disk_service      :: proc "c" (state: ^u8, service: u32) -> u32 ---
	cons32_disk_request      :: proc "c" (state: ^u8, lba, tag: ^u32, write_sector: ^u8) -> u32 ---
	cons32_disk_reply        :: proc "c" (state: ^u8, command, lba, tag, success: u32, read_sector: ^u8) -> u32 ---
	cons32_devices_tick      :: proc "c" (state: ^u8) ---
	cons32_devices_irq       :: proc "c" (state: ^u8) -> u32 ---
	cons32_devices_bus       :: proc "c" (state: ^u8, command: Bus_Command, address, data, lanes: u32) -> u64 ---
	cons32_video_bus         :: proc "c" (state: ^u8, command: Bus_Command,
	                                     address, data, lanes, waited: u32) -> u64 ---
	cons32_devices_bus_profile :: proc "c" (
		state: ^u8, command: Bus_Command, address, data, lanes, profile: u32,
	) -> u64 ---
	cons32_video_bus_profile :: proc "c" (
		state: ^u8, command: Bus_Command, address, data, lanes, waited, profile: u32,
	) -> u64 ---
	cons32_video_peek        :: proc "c" (state: ^u8, offset: u32, value: ^u32) -> u32 ---
	cons32_video_glyph_reset :: proc "c" (state: ^u8) ---
	cons32_video_compose     :: proc "c" (state, rgb: ^u8, capacity: u32, width, height: ^u32) -> u32 ---
	cons32_input_push        :: proc "c" (state: ^u8, event: u32) -> u32 ---
	cons32_mail_send         :: proc "c" (state: ^u8, word: u32) -> u32 ---
	cons32_mail_receive      :: proc "c" (state: ^u8, word: ^u32) -> u32 ---
	cons32_audio_read        :: proc "c" (state: ^u8, frames: ^i16, capacity: u32) -> u32 ---
	cons32_sound_peek        :: proc "c" (state: ^u8, offset: u32, value: ^u32) -> u32 ---
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
