package machine

import "core:encoding/endian"
import cpu "cons32:simulator/bindings"

// Reading snapshots older than v14: the v12 CPU block and the v12 and v13 device payload, which
// ends before the glyph plane (spec/snapshots/format-v14.md).

// The v12 and v13 device payload: every part before the glyph map.
LEGACY_DEVICE_BYTES :: cpu.GLYPH_MAP_OFFSET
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
// General register words 22 and 23, IRQ PENDING and ENABLE, held seven sources in v13.
@(private = "file")
LEGACY_IRQ_PENDING :: cpu.REGISTER_OFFSET + 4 * 22
@(private = "file")
LEGACY_IRQ_MASK :: u32(0x7f)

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

// Returns a v14 payload, allocated with context.allocator, for a v12 or v13 payload: the same
// bytes followed by the reset glyph plane and region table. Words that v13 reserved must be zero.
@(private)
legacy_device_payload :: proc(devices: []byte) -> ([]byte, bool) {
	for value in devices[LEGACY_GLYPH_WORDS:LEGACY_GLYPH_WORDS_END] {
		if value != 0 {
			return nil, false
		}
	}
	for word in 0..<2 {
		offset := LEGACY_IRQ_PENDING + 4 * word
		value, _ := endian.get_u32(devices[offset:][:4], .Little)
		if value & ~LEGACY_IRQ_MASK != 0 {
			return nil, false
		}
	}

	payload, error := make([]byte, cpu.DEVICE_BYTES)
	if error != nil {
		return nil, false
	}
	copy(payload, devices)
	cpu.cons32_video_glyph_reset(&payload[0])
	for offset in LEGACY_REGION_SIZES {
		endian.put_u32(payload[offset:][:4], .Little, LEGACY_REGION_IDENTITY)
	}
	return payload, true
}
