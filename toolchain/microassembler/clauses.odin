/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package microassembler

import "core:reflect"
import "cons32:microcode"

// The clause kinds a microword may contain once each, and what the datapath and DISPATCH
// clauses said about the M field.
Parse :: struct {
	micro:       microcode.Micro,
	tokens:      []string,
	next:        int,
	labels:      map[string]int,
	words:       int,
	datapath:    bool,
	destination: bool,
	flags:       bool,
	stack:       bool,
	memory:      bool,
	sequencing:  bool,
	datapath_m:  microcode.M_Source,
	dispatch_m:  microcode.M_Source,
	trap_prefix: string,
	depth_named: bool,
}

// Parses the clauses of one microword and applies the decode validity rules.
parse_microword :: proc(
	source: Source_Instruction,
	labels: map[string]int,
	words: int,
) -> (microcode.Micro, string) {
	parse := Parse {
		tokens      = source.tokens,
		labels      = labels,
		words       = words,
		trap_prefix = source.trap_prefix,
	}
	for parse.next < len(parse.tokens) {
		if message := parse_clause(&parse); message != "" {
			return {}, message
		}
	}
	return finish_microword(&parse)
}

finish_microword :: proc(parse: ^Parse) -> (microcode.Micro, string) {
	micro := parse.micro
	switch {
	case parse.datapath && parse.sequencing && micro.seq == .DISPATCH && parse.datapath_m != parse.dispatch_m:
		return {}, "Conflicting M source between the datapath and DISPATCH"
	case parse.datapath:
		micro.m = parse.datapath_m
	case parse.sequencing && micro.seq == .DISPATCH:
		micro.m = parse.dispatch_m
	case parse.sequencing && micro.seq == .HALT:
		micro.m = .M0
	case:
		micro.m = .ZERO
	}
	if message := microcode.validate(micro); message != "" {
		return {}, message
	}
	return micro, ""
}

parse_clause :: proc(parse: ^Parse) -> string {
	token := parse.tokens[parse.next]
	if operation, ok := reflect.enum_from_name(microcode.Alu_Op, token); ok {
		return parse_datapath(parse, operation)
	}
	switch token {
	case "->":
		return parse_destination(parse)
	case "FLAGS":
		parse.next += 1
		return claim(&parse.flags, &parse.micro.flags)
	case "PUSH", "POP", "POP2":
		return parse_stack(parse, token)
	case "LOAD", "STORE", "LOADB", "STOREB":
		return parse_memory(parse, token)
	case "IF", "JMP", "CALL", "RET", "NATIVE", "DISPATCH", "HALT", "TRAP", "WAITIRQ":
		return parse_sequencing(parse)
	}
	return "Unknown clause"
}

// Marks a clause kind as seen. It reports a repeated kind.
claim :: proc(seen: ^bool, flag: ^bool = nil) -> string {
	if seen^ {
		return "Duplicate clause"
	}
	seen^ = true
	if flag != nil {
		flag^ = true
	}
	return ""
}

// Returns the next n tokens after the current one, or false when the line is too short.
operands :: proc(parse: ^Parse, count: int) -> ([]string, bool) {
	start := parse.next + 1
	if start + count > len(parse.tokens) {
		return nil, false
	}
	parse.next = start + count
	return parse.tokens[start:start + count], true
}

parse_datapath :: proc(parse: ^Parse, operation: microcode.Alu_Op) -> string {
	if message := claim(&parse.datapath); message != "" {
		return message
	}
	bitfield := operation == .EXTRACT || operation == .DEPOSIT
	args, ok := operands(parse, 4 if bitfield else 2)
	if !ok {
		return "Missing datapath operands"
	}
	micro := &parse.micro
	micro.alu = operation
	if name, depth_text, deep := split_depth(args[0]); deep && name == "DEEP" {
		micro.l = .DEEP
		if message := name_depth(parse, depth_text); message != "" {
			return message
		}
	} else if message := parse_l(micro, args[0]); message != "" {
		return message
	}
	parse.datapath_m, ok = m_source(args[1])
	if !ok {
		return "Invalid M source"
	}
	if bitfield {
		return parse_field(micro, args[2], args[3])
	}
	return ""
}

parse_field :: proc(micro: ^microcode.Micro, position_text, width_text: string) -> string {
	position, valid_position := number(position_text, 31)
	width, valid_width := number(width_text, 32)
	if !valid_position || !valid_width || width == 0 || position + width > 32 {
		return "Invalid bit field"
	}
	micro.position, micro.width = u8(position), u8(width)
	return ""
}

parse_l :: proc(micro: ^microcode.Micro, text: string) -> string {
	switch text {
	case "TOS":
		micro.l = .TOS
	case "NOS":
		micro.l = .NOS
	case:
		index, ok := register(text, 'A', 255)
		if !ok {
			return "Invalid A register"
		}
		micro.l, micro.a = .A, u8(index)
	}
	return ""
}

parse_destination :: proc(parse: ^Parse) -> string {
	if message := claim(&parse.destination); message != "" {
		return message
	}
	args, ok := operands(parse, 1)
	if !ok {
		return "Expected -> DEST"
	}
	micro := &parse.micro
	if name, depth_text, deep := split_depth(args[0]); deep {
		micro.dest_kind = .M_SPACE
		micro.dest = u8(microcode.Dest_M.DEEP if name == "DEEP" else microcode.Dest_M.XCHG)
		return name_depth(parse, depth_text)
	}
	if index, is_a := register(args[0], 'A', 255); is_a {
		micro.dest_kind, micro.dest = .A, u8(index)
		return ""
	}
	if destination, found := reflect.enum_from_name(microcode.Dest_M, args[0]); found {
		micro.dest_kind, micro.dest = .M_SPACE, u8(destination)
		return ""
	}
	return "Invalid destination"
}

parse_stack :: proc(parse: ^Parse, token: string) -> string {
	parse.next += 1
	switch token {
	case "PUSH":
		parse.micro.stack = .PUSH
	case "POP":
		parse.micro.stack = .POP
	case "POP2":
		parse.micro.stack = .POP2
	}
	return claim(&parse.stack)
}

parse_memory :: proc(parse: ^Parse, token: string) -> string {
	parse.next += 1
	switch token {
	case "LOAD":
		parse.micro.mem = .LOAD
	case "STORE":
		parse.micro.mem = .STORE
	case "LOADB":
		parse.micro.mem = .LOADB
	case "STOREB":
		parse.micro.mem = .STOREB
	}
	return claim(&parse.memory)
}

register :: proc(text: string, bank: byte, limit: u64) -> (u64, bool) {
	if len(text) < 2 || text[0] != bank {
		return 0, false
	}
	return number(text[1:], limit, allow_hex = false)
}

m_source :: proc(text: string) -> (microcode.M_Source, bool) {
	return reflect.enum_from_name(microcode.M_Source, text)
}

// Splits DEEP, DEEP.n, XCHG or XCHG.n (ADR 0033) into its name and depth text.
split_depth :: proc(text: string) -> (name: string, depth: string, deep: bool) {
	name, depth = text, ""
	for index in 0 ..< len(text) {
		if text[index] == '.' {
			name, depth = text[:index], text[index + 1:]
			break
		}
	}
	return name, depth, name == "DEEP" || name == "XCHG"
}

// Records the depth in the A field. A datapath and a destination that both name one agree.
name_depth :: proc(parse: ^Parse, text: string) -> string {
	depth := u64(microcode.OPERAND_DEPTH)
	if text != "" {
		value, ok := number(text, microcode.NEAR_DEPTH, false)
		if !ok {
			return "Invalid depth"
		}
		depth = value
	}
	if parse.depth_named && u64(parse.micro.a) != depth {
		return "Conflicting depths"
	}
	parse.depth_named = true
	parse.micro.a = u8(depth)
	return ""
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
