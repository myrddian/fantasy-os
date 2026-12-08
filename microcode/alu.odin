/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package microcode

// The ALU result of a microword for operands l and m, as spec/microcode/format-v1.md defines it.
// Hosts use it to print values the CPU does not expose, such as the word written to DEST IE.
alu_value :: proc(micro: Micro, l, m: u32) -> u32 {
	shift := m & 31
	mask := ~u32(0) >> (32 - u32(effective_width(micro)))
	position := u32(micro.position)
	switch micro.alu {
	case .PASS_L:
		return l
	case .PASS_M:
		return m
	case .ADD:
		return l + m
	case .SUB:
		return l - m
	case .AND:
		return l & m
	case .OR:
		return l | m
	case .XOR:
		return l ~ m
	case .NOT:
		return ~l
	case .SHL:
		return l << shift
	case .SHR:
		return l >> shift
	case .SAR:
		return u32(i32(l) >> shift)
	case .MUL:
		return l * m
	case .EXTRACT:
		return (m >> position) & mask
	case .DEPOSIT:
		return (l & ~(mask << position)) | ((m & mask) << position)
	}
	return 0
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
