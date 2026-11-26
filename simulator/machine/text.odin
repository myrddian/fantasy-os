package machine

import "core:encoding/endian"
import cpu "cons32:simulator/bindings"

// Device register word indices, as in the canonical device payload.
MODE_INDEX :: 19
CURSOR_INDEX :: 20
CURSOR_STYLE_INDEX :: 21
IRQ_PENDING_INDEX :: 22
IRQ_ENABLE_INDEX :: 23

GLYPH_WIDTH :: 8
GLYPH_HEIGHT :: 16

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

// Draws the text plane. With `opaque` every cell paints its background (mode 1). Otherwise
// only set glyph pixels are drawn over what is already in `pixels` (mode 2). A visible
// cursor is drawn last. The blink phase is a presentation matter, and a blinking visible
// cursor is treated as shown.
draw_text :: proc(machine: ^Machine, pixels: []byte, opaque: bool) {
	for y in 0 ..< cpu.TEXT_ROWS {
		for x in 0 ..< cpu.TEXT_COLUMNS {
			draw_cell(machine, pixels, x, y, opaque)
		}
	}
	draw_cursor(machine, pixels)
}

draw_cell :: proc(machine: ^Machine, pixels: []byte, x, y: int, opaque: bool) {
	char, attribute := text_cell(machine, x, y)
	foreground := palette_rgb(machine, int(attribute & 15))
	background := palette_rgb(machine, int(attribute >> 4))
	glyph := machine.devices[cpu.FONT_OFFSET + GLYPH_HEIGHT * int(char):][:GLYPH_HEIGHT]
	for row in 0 ..< GLYPH_HEIGHT {
		for column in 0 ..< GLYPH_WIDTH {
			is_set := glyph[row] & (u8(0x80) >> uint(column)) != 0
			if is_set || opaque {
				put_pixel(
					pixels,
					GLYPH_WIDTH * x + column,
					GLYPH_HEIGHT * y + row,
					foreground if is_set else background,
				)
			}
		}
	}
}

draw_cursor :: proc(machine: ^Machine, pixels: []byte) {
	position := read_register(machine, CURSOR_INDEX)
	style := read_register(machine, CURSOR_STYLE_INDEX)
	x, y := int(position & 0xFF), int(position >> 8 & 0xFF)
	first, last := int(style >> 8 & 15), int(style >> 12 & 15)
	if style & 1 == 0 || x >= cpu.TEXT_COLUMNS || y >= cpu.TEXT_ROWS {
		return
	}
	_, attribute := text_cell(machine, x, y)
	color := palette_rgb(machine, int(attribute & 15))
	for row in first ..= last {
		for column in 0 ..< GLYPH_WIDTH {
			put_pixel(pixels, GLYPH_WIDTH * x + column, GLYPH_HEIGHT * y + row, color)
		}
	}
}

palette_rgb :: proc(machine: ^Machine, index: int) -> [3]u8 {
	entry := machine.devices[cpu.PALETTE_OFFSET + 4 * index:][:4]
	return {entry[2], entry[1], entry[0]}
}

put_pixel :: proc(pixels: []byte, x, y: int, color: [3]u8) {
	base := 3 * (SCREEN_WIDTH * y + x)
	pixels[base] = color[0]
	pixels[base + 1] = color[1]
	pixels[base + 2] = color[2]
}
