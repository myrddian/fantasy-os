/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package machine

import "core:encoding/endian"
import cpu "cons32:simulator/bindings"

// Reading legacy snapshots with shorter CPU and device payloads.

// The v12 and v13 device payload: every part before the glyph map.
@(private = "file")
V13_DEVICE_BYTES :: cpu.GLYPH_MAP_OFFSET
// The v14 device payload: every part before the region table.
@(private = "file")
V14_DEVICE_BYTES :: cpu.REGION_OFFSET
// Region 0's working and display size words, 1024 x 768 at reset (peripherals v11).
@(private = "file")
LEGACY_REGION_SIZES :: [2]int{cpu.REGION_OFFSET + 4, cpu.REGION_OFFSET + 260}
@(private = "file")
LEGACY_REGION_IDENTITY :: u32(0x03000400)
// Video words 35-40 hold the glyph registers and their display copies. They are reserved in v13.
@(private = "file")
LEGACY_GLYPH_WORDS :: cpu.VIDEO_OFFSET + 4 * 35
@(private = "file")
LEGACY_GLYPH_WORDS_END :: cpu.VIDEO_OFFSET + 4 * 41
// Video words 41-63 hold BLIT_MODE, BLIT_END_XY and the queue. They are reserved in v14.
@(private = "file")
LEGACY_BLIT_WORDS_END :: cpu.VIDEO_OFFSET + 4 * 64
// General register words 22 and 23, IRQ PENDING and ENABLE, held seven sources in v13.
@(private = "file")
LEGACY_IRQ_PENDING :: cpu.REGISTER_OFFSET + 4 * 22
@(private = "file")
LEGACY_IRQ_MASK :: u32(0x7f)
// Video extension words 21 and 30, BLIT_EDGES and the active command. v14 knew operations 1-3 in
// replace mode, with the operation in bits 2:0 and the colour in bits 15:8, and its longest blit
// took 1,579,040 edges and its shortest 42.
@(private = "file")
LEGACY_BLIT_EDGES :: cpu.VIDEO_EXTENSION_OFFSET + 4 * 21
@(private = "file")
LEGACY_ACTIVE_COMMAND :: cpu.VIDEO_EXTENSION_OFFSET + 4 * 30
@(private = "file")
LEGACY_COMMAND_MASK :: u32(0xff03)
@(private = "file")
LEGACY_MIN_EDGES :: u32(42)
@(private = "file")
LEGACY_MAX_EDGES :: u32(1_579_040)

// A v12 CPU block cannot hold the interrupt-wait phase or a microword above format 7.
@(private)
legacy_cpu_block :: proc(words: []u64) -> bool {
	// Phase is word zero, MIR is word seven, and the control store ends the block.
	if words[0] == u64(cpu.Phase.Interrupt_Wait) || words[7] >> 60 > 7 {
		return false
	}
	for word in words[len(words) - 4096:] {
		if word >> 60 > 7 {
			return false
		}
	}
	return true
}

@(private)
legacy_v16_list_block :: proc(words: []u64) -> bool {
	// Reserved sample authority/microphases and the sample-read slot gained meaning in v17.
	for channel in 0 ..< 4 {
		record := words[V15_CPU_WORDS + 16 + channel * 48:][:48]
		// Inactive configuration read back bits that START would refuse in v16.
		active := record[10] >= 1 && record[10] <= 8
		if (active && record[6] & 0x00ff0000 != 0) || record[20] > 14 || record[43] != 0 {
			return false
		}
	}
	return true
}

// The length of the CPU block in each supported snapshot format, in u64 words.
@(private)
snapshot_cpu_word_count :: proc(version: u8) -> int {
	switch version {
	case 12 ..= 15:
		return V15_CPU_WORDS
	case 16:
		return V16_CPU_WORDS
	case 17, 18:
		return V18_CPU_WORDS
	}
	return cpu.CPU_SNAPSHOT_WORDS
}

// The device payload size of each snapshot format older than v19.
@(private)
legacy_device_bytes :: proc(version: u8) -> int {
	switch version {
	case 12, 13:
		return V13_DEVICE_BYTES
	case 14:
		return V14_DEVICE_BYTES
	case 15:
		return cpu.SEQ_DEVICE_OFFSET
	}
	return cpu.DEVICE_BYTES
}

// Validates the reserved bits of the source version, then extends it with reset state.
@(private)
legacy_device_payload :: proc(devices: []byte, version: u8) -> ([]byte, bool) {
	if version < 14 && !v13_words_clear(devices) {
		return nil, false
	}
	if version < 15 && !v14_words_clear(devices) {
		return nil, false
	}

	if version >= 14 && !legacy_irq_clear(devices, 0xff) {
		return nil, false
	}

	payload, error := make([]byte, cpu.DEVICE_BYTES)
	if error != nil {
		return nil, false
	}
	copy(payload, devices)
	if version < 14 {
		cpu.cons32_video_glyph_reset(&payload[0])
	}
	if version < 15 {
		for offset in LEGACY_REGION_SIZES {
			endian.put_u32(payload[offset:][:4], .Little, LEGACY_REGION_IDENTITY)
		}
	}
	return payload, true
}

// v13 reserved the glyph words and IRQ bits 31:7.
@(private = "file")
v13_words_clear :: proc(devices: []byte) -> bool {
	for value in devices[LEGACY_GLYPH_WORDS:LEGACY_GLYPH_WORDS_END] {
		if value != 0 {
			return false
		}
	}
	return legacy_irq_clear(devices, LEGACY_IRQ_MASK)
}

@(private = "file")
legacy_irq_clear :: proc(devices: []byte, mask: u32) -> bool {
	for word in 0 ..< 2 {
		value := legacy_word(devices, LEGACY_IRQ_PENDING + 4 * word)
		if value & ~mask != 0 {
			return false
		}
	}
	return true
}

// v14 reserved video words 41-63 and knew only the v5 operations in replace mode.
@(private = "file")
v14_words_clear :: proc(devices: []byte) -> bool {
	for value in devices[LEGACY_GLYPH_WORDS_END:LEGACY_BLIT_WORDS_END] {
		if value != 0 {
			return false
		}
	}
	command := legacy_word(devices, LEGACY_ACTIVE_COMMAND)
	edges := legacy_word(devices, LEGACY_BLIT_EDGES)
	if command & ~LEGACY_COMMAND_MASK != 0 || command & 7 > 3 {
		return false
	}
	return edges == 0 || (edges >= LEGACY_MIN_EDGES && edges <= LEGACY_MAX_EDGES)
}

@(private = "file")
legacy_word :: proc(devices: []byte, offset: int) -> u32 {
	value, _ := endian.get_u32(devices[offset:][:4], .Little)
	return value
}


// Versions through 17 reserved the service and reply words and encoded a fixed image delay.
@(private)
legacy_disk_state :: proc(devices: []byte) -> bool {
	regs := devices[cpu.REGISTER_OFFSET:]
	remaining, _ := endian.get_u32(regs[14 * 4:], .Little)
	status, _ := endian.get_u32(regs[13 * 4:], .Little)
	service, _ := endian.get_u32(regs[16 * 4:], .Little)
	error, _ := endian.get_u32(regs[17 * 4:], .Little)
	tag, _ := endian.get_u32(regs[18 * 4:], .Little)
	return status <= 3 && remaining <= 32 && (status == 1) == (remaining != 0) &&
	       service == 0 && error == 0 && tag == 0
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
