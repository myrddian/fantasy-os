/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package microcode

WORD_COUNT :: 4096
DISPATCH_COUNT :: 1024
DISPATCH_UNSET :: 4096
HALT_WORD :: u64(6) << 60
WAIT_IRQ_WORD :: u64(8) << 60 | u64(16) << 26
IMAGE_HEADER :: "C32U\x03\x00\x00\x00"
CONTROL_BYTES :: 8 * WORD_COUNT
IMAGE_SIZE :: len(IMAGE_HEADER) + CONTROL_BYTES + 2 * DISPATCH_COUNT

Program :: struct {
	control:  [WORD_COUNT]u64,
	dispatch: [DISPATCH_COUNT]u16,
}

// A program whose control store is all HALT and whose dispatch entries are all unset.
empty_program :: proc() -> Program {
	program: Program
	for &word in program.control {
		word = HALT_WORD
	}
	for &target in program.dispatch {
		target = DISPATCH_UNSET
	}
	return program
}

// Serializes the C32U v3 image: header, little-endian microwords, little-endian dispatch entries.
image_bytes :: proc(program: ^Program) -> [IMAGE_SIZE]byte {
	data: [IMAGE_SIZE]byte
	copy(data[:], string(IMAGE_HEADER))
	offset := len(IMAGE_HEADER)
	for word in program.control {
		for index in 0..<8 {
			data[offset + index] = byte(word >> u32(8 * index))
		}
		offset += 8
	}
	for target in program.dispatch {
		data[offset] = byte(target)
		data[offset + 1] = byte(target >> 8)
		offset += 2
	}
	return data
}

// Parses a C32U v3 image. It rejects a wrong header or length, any microword that decode
// refuses and any dispatch entry above 4096, so nothing invalid reaches a machine.
read_image :: proc(data: []byte) -> (Program, bool) {
	if len(data) != IMAGE_SIZE || string(data[:len(IMAGE_HEADER)]) != IMAGE_HEADER {
		return {}, false
	}

	program: Program
	offset := len(IMAGE_HEADER)
	for &word in program.control {
		for index in 0..<8 {
			word |= u64(data[offset + index]) << u32(8 * index)
		}
		if _, valid := decode(word); !valid {
			return {}, false
		}
		offset += 8
	}
	for &target in program.dispatch {
		target = u16(data[offset]) | u16(data[offset + 1]) << 8
		if target > DISPATCH_UNSET {
			return {}, false
		}
		offset += 2
	}
	return program, true
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
