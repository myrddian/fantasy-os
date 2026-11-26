package machine

import "core:encoding/endian"
import cpu "cons32:simulator/bindings"

// Device register word indices, as in the canonical device payload.
MODE_INDEX :: 19
CURSOR_INDEX :: 20
CURSOR_STYLE_INDEX :: 21
IRQ_PENDING_INDEX :: 22
IRQ_ENABLE_INDEX :: 23

read_register :: proc(machine: ^Machine, index: int) -> u32 {
	offset := cpu.REGISTER_OFFSET + 4 * index
	value, _ := endian.get_u32(machine.devices[offset:offset + 4], .Little)
	return value
}

// Returns the character and attribute of the text cell (x, y), or zeros outside the grid.
text_cell :: proc(machine: ^Machine, x, y: int) -> (char: u8, attribute: u8) {
	if x < 0 || x >= cpu.TEXT_COLUMNS || y < 0 || y >= cpu.TEXT_ROWS {
		return 0, 0
	}
	offset := cpu.TEXT_OFFSET + 2 * (cpu.TEXT_COLUMNS * y + x)
	return machine.devices[offset], machine.devices[offset + 1]
}
