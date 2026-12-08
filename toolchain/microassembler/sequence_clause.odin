/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package microassembler

import "core:reflect"
import "cons32:microcode"

parse_sequencing :: proc(parse: ^Parse) -> string {
	if message := claim(&parse.sequencing); message != "" {
		return message
	}
	micro := &parse.micro
	if parse.tokens[parse.next] == "IF" {
		args, ok := operands(parse, 1)
		condition, valid := reflect.enum_from_name(microcode.Cond, args[0] if ok else "")
		if !ok || !valid || condition == .ALWAYS {
			return "Invalid condition after IF"
		}
		micro.cond = condition
		if parse.next >= len(parse.tokens) || parse.tokens[parse.next] == "HALT" {
			return "IF requires a JMP, CALL, RET, NATIVE, DISPATCH or TRAP clause"
		}
	}
	token := parse.tokens[parse.next]
	switch token {
	case "JMP", "CALL":
		return parse_jump(parse, token)
	case "RET":
		micro.seq = .RET
	case "NATIVE":
		micro.seq = .NATIVE
	case "HALT":
		micro.seq = .HALT
	case "WAITIRQ":
		micro.seq = .WAITIRQ
	case "TRAP":
		return parse_trap(parse)
	case "DISPATCH":
		return parse_dispatch(parse)
	case:
		return "IF requires a JMP, CALL, RET, NATIVE, DISPATCH or TRAP clause"
	}
	parse.next += 1
	return ""
}

parse_jump :: proc(parse: ^Parse, token: string) -> string {
	args, ok := operands(parse, 1)
	if !ok {
		return "Expected a microaddress or label"
	}
	target, valid := resolve_target(args[0], parse.labels, parse.words)
	if !valid {
		return "Invalid microaddress or undefined label"
	}
	parse.micro.seq = .JMP if token == "JMP" else .CALL
	parse.micro.target = u16(target)
	return ""
}

parse_trap :: proc(parse: ^Parse) -> string {
	args, ok := operands(parse, 1)
	if !ok {
		return "Expected TRAP REASON"
	}
	reason, valid := number(args[0], 255)
	if !valid {
		return "Invalid TRAP reason byte"
	}
	if parse.trap_prefix != "" {
		return trap_jump(parse, reason)
	}
	parse.micro.seq, parse.micro.target = .TRAP, u16(reason)
	return ""
}

parse_dispatch :: proc(parse: ^Parse) -> string {
	args, ok := operands(parse, 4)
	if !ok {
		return "Expected DISPATCH M POSITION WIDTH BASE"
	}
	m, valid_m := m_source(args[0])
	position, valid_position := number(args[1], 31)
	width, valid_width := number(args[2], 10)
	base, valid_base := number(args[3], microcode.DISPATCH_COUNT - 1)
	if !valid_m || !valid_position || !valid_width || width == 0 || position + width > 32 || !valid_base {
		return "Invalid dispatch source, field or base"
	}
	parse.dispatch_m = m
	micro := &parse.micro
	micro.seq, micro.target = .DISPATCH, u16(base)
	micro.position, micro.width = u8(position), u8(width)
	return ""
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
