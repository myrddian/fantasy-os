package native_tool

import "core:encoding/endian"
import "core:reflect"
import "core:strings"
import "cons32:native"

Diagnostic :: struct {
	line:    int,
	message: string,
}

// An operand word filled in once every label is known. kind .None marks a .word directive.
Fixup :: struct {
	text:   string,
	kind:   native.Operand,
	offset: int,
	line:   int,
	op:     native.Opcode,
}

Source :: struct {
	version: int,
	labels:  map[string]int,
	fixups:  [dynamic]Fixup,
	code:    []byte,
	size:    int,
}

// Assembles native source into output and returns the image size. Without `.version 2` the
// image is C32N v1 and is validated as before. With it, the image is v2: the v2 opcodes and
// `.word` become available and only labels are checked (spec/isa/native-v2.md#native-image).
// `.version 3` is the same with SETTVEC and a C32N v3 header (spec/isa/native-v3.md), and
// `.version 4` switches to its RAM-dependent layout. V5 adds PAIRSET and RDCTX 8–10.
// `.version 5.1` adds the block operations and selects their microprogram.
assemble :: proc(source: string, output: []byte) -> (int, Diagnostic) {
	context.allocator = context.temp_allocator
	state := Source {
		version = 1,
		labels  = make(map[string]int),
		fixups  = make([dynamic]Fixup),
		code    = output[native.HEADER_BYTES:],
	}
	line := 0
	remaining := strings.trim_prefix(source, "\uFEFF")
	for raw_line in strings.split_iterator(&remaining, "\n") {
		line += 1
		if message := assemble_line(&state, raw_line, line); message != "" {
			return 0, {line, message}
		}
	}
	if state.size == 0 {
		return 0, {1, "Expected at least one native instruction"}
	}
	if diagnostic := resolve(&state); diagnostic.message != "" {
		return 0, diagnostic
	}
	switch state.version {
	case 2:
		copy(output, native.HEADER_V2)
	case 3:
		copy(output, native.HEADER_V3)
	case 4:
		copy(output, native.HEADER_V4)
	case 5:
		copy(output, native.HEADER_V5)
	case native.VERSION_V5_1:
		copy(output, native.HEADER_V5_1)
	case:
		copy(output, native.HEADER)
		return native.HEADER_BYTES + state.size, validate_v1(&state)
	}
	return native.HEADER_BYTES + state.size, {}
}

assemble_line :: proc(state: ^Source, raw_line: string, line: int) -> string {
	text := raw_line
	if comment := strings.index_byte(text, ';'); comment >= 0 {
		text = text[:comment]
	}
	text = strings.trim_space(text)
	if colon := strings.index_byte(text, ':'); colon >= 0 {
		label := text[:colon]
		if !valid_label(label) {
			return "Invalid label"
		}
		if _, exists := state.labels[label]; exists {
			return "Duplicate label"
		}
		state.labels[label] = state.size
		text = text[colon + 1:]
	}

	name, has_name := strings.fields_iterator(&text)
	if !has_name {
		return ""
	}
	operand, has_operand := strings.fields_iterator(&text)
	if _, unexpected := strings.fields_iterator(&text); unexpected {
		return "Incorrect number of operands"
	}
	switch name {
	case ".version":
		return directive_version(state, operand, has_operand)
	case ".word":
		if state.version < 2 || !has_operand {
			return ".word requires .version 2 and one value"
		}
		return emit(state, 0, false, {text = operand, line = line})
	}
	op, recognized := reflect.enum_from_name(native.Opcode, name)
	if !recognized {
		return "Unknown native instruction"
	}
	if op > native.LAST_V1_OPCODE && state.version < 2 {
		return "Instruction requires .version 2"
	}
	if op > native.LAST_V2_OPCODE && state.version < 3 {
		return "Instruction requires .version 3"
	}
	if op > native.Opcode.SETTVEC && state.version < 5 {
		return "Instruction requires .version 5"
	}
	if op > native.Opcode.PAIRSET && state.version != native.VERSION_V5_1 {
		return "Instruction requires .version 5.1"
	}
	kind := native.operand_kind(op)
	if has_operand != (kind != .None) {
		return "Incorrect number of operands"
	}
	return emit(state, u32(op), true, {text = operand, kind = kind, line = line, op = op})
}

directive_version :: proc(state: ^Source, operand: string, has_operand: bool) -> string {
	version := 0
	if has_operand && operand == "5.1" {
		version = native.VERSION_V5_1
	} else if has_operand && len(operand) == 1 && operand[0] >= '1' && operand[0] <= '5' {
		version = int(operand[0] - '0')
	}
	if version == 0 {
		return "Expected .version 1, 2, 3, 4, 5 or 5.1"
	}
	if state.size != 0 || len(state.labels) != 0 {
		return ".version must precede the first instruction"
	}
	state.version = version
	return ""
}

// Appends an opcode word (when has_opcode) and, for an operand or .word, a word to resolve.
emit :: proc(state: ^Source, opcode: u32, has_opcode: bool, fixup: Fixup) -> string {
	limit := native.MAX_CODE_BYTES_V2 if state.version >= 2 else native.MAX_CODE_BYTES
	words := int(has_opcode) + int(fixup.kind != .None || !has_opcode)
	if state.size + 4 * words > limit {
		return "Native code exceeds 12 MiB" if state.version >= 2 else "Native code exceeds 1 MiB"
	}
	if has_opcode {
		endian.put_u32(state.code[state.size:state.size + 4], .Little, opcode)
		state.size += 4
	}
	if fixup.kind != .None || !has_opcode {
		entry := fixup
		entry.offset = state.size
		append(&state.fixups, entry)
		state.size += 4
	}
	return ""
}

