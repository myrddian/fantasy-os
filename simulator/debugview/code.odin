package debugview

import "core:strings"
import "cons32:native"
import "cons32:simulator/machine"

// Disassembly of RAM for the Disassembly pane, through the shared disassembler (native) and
// labelled with the shared symbol resolver (resolve).

// One disassembled line. words are the instruction's one or two words, text is the disassembler's
// rendering without its address comment, for example `CALL 0x00400120` or `.word 0xDEADBEEF`,
// and instruction holds its parts for column layout. symbol is the line's name+offset, or "".
// current marks the dispatched instruction at the PC.
Code_Line :: struct {
	address:     u32,
	words:       []u32,
	text:        string,
	symbol:      string,
	breakpoint:  bool,
	current:     bool,
	instruction: native.Instruction_Text,
}

// At most lines lines from address, aligned down to its word. It reads RAM only, so it stops at
// the end of RAM and gives nothing from an address beyond it. A word that is no instruction, or
// an instruction whose operand word lies past RAM, is a `.word` line. The lines and their
// strings are allocated with context.temp_allocator.
code :: proc(v: ^Debug_View, address: u32, lines: int) -> []Code_Line {
	start := address &~ 3
	bytes := read_code(v, start, 2 * max(lines, 0))
	state := machine.inspect(v.machine).native
	result := make([dynamic]Code_Line, 0, max(lines, 0), context.temp_allocator)
	offset := 0
	for len(result) < lines {
		instruction := native.describe(bytes, offset, v.version)
		if instruction.size < 4 {
			break
		}
		line_address := start + u32(offset)
		append(&result, Code_Line{
			address = line_address,
			words = word_slice(bytes[offset:][:instruction.size]),
			text = line_text(bytes, offset, v.version),
			symbol = resolve(v, line_address),
			breakpoint = has_breakpoint(v, line_address),
			current = state.mode && state.ir_address == line_address,
			instruction = instruction,
		})
		offset += instruction.size
	}
	return result[:]
}

// Up to words RAM words from address, clipped at the end of RAM, as bytes in
// context.temp_allocator. read_memory takes MAX_ACCESS_COUNT words at a time.
@(private = "file")
read_code :: proc(v: ^Debug_View, address: u32, words: int) -> []byte {
	if u64(address) >= u64(len(v.machine.ram)) {
		return nil
	}
	available := (len(v.machine.ram) - int(address)) / 4
	count := min(words, available)
	bytes := make([]byte, 4 * count, context.temp_allocator)
	for done := 0; done < count; done += machine.MAX_ACCESS_COUNT {
		chunk := min(count - done, machine.MAX_ACCESS_COUNT)
		values, error := machine.read_memory(v.machine, address + 4 * u32(done), chunk, 4)
		if error != .None {
			return bytes[:4 * done]
		}
		for value, index in values {
			put_word(bytes[4 * (done + index):], value)
		}
		delete(values)
	}
	return bytes
}

@(private = "file")
put_word :: proc(bytes: []byte, value: u32) {
	for lane in 0..<4 {
		bytes[lane] = byte(value >> (8 * u32(lane)))
	}
}

@(private = "file")
word_slice :: proc(bytes: []byte) -> []u32 {
	words := make([]u32, len(bytes) / 4, context.temp_allocator)
	for &word, index in words {
		word = native.word_at(bytes, 4 * index)
	}
	return words
}

// The disassembler's line for the instruction at offset, up to its " ; address" comment.
@(private = "file")
line_text :: proc(bytes: []byte, offset, version: int) -> string {
	buffer: [64]byte
	text, _ := native.disassemble(bytes, offset, version, buffer[:])
	if end := strings.index(text, " ; "); end >= 0 {
		text = text[:end]
	}
	return strings.clone(text, context.temp_allocator)
}
