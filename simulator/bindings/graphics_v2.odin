/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package bindings

when #config(CONS32_PGO_TRAIN, false) {
	foreign import cons32 "../../build/pgo/libcons32.a"
} else {
	foreign import cons32 "../../build/libcons32.a"
}

// The machine configuration and the Graphics V2 device array of C/Odin ABI v22
// (spec/abi/c-odin-v22.md). A zero selection word in a device array means V1.
GRAPHICS_V1 :: 1
GRAPHICS_V2 :: 2

// Payload v11 part 2 (spec/snapshots/format-v19.md). TRAM and VRAM follow DEVICE_V2_BASE_BYTES at
// offsets that depend on the sizes. DEVICE_BYTES and the other offsets of cpu.odin describe the
// V1 array only and must not be applied to a V2 array.
V2_VIDEO_OFFSET :: VIDEO_OFFSET
V2_EXTENSION_OFFSET :: V2_VIDEO_OFFSET + 256
V2_SCENE_PALETTE_OFFSET :: V2_VIDEO_OFFSET + 384
V2_COPPER_PALETTE_OFFSET :: V2_VIDEO_OFFSET + 2432
V2_COPPER_BANK_OFFSET :: V2_VIDEO_OFFSET + 3456
V2_GLYPH_MAP_OFFSET :: V2_VIDEO_OFFSET + 36224
V2_GLYPH_RAM_OFFSET :: V2_VIDEO_OFFSET + 85376
V2_REGION_OFFSET :: V2_VIDEO_OFFSET + 118144
V2_SEQ_DEVICE_OFFSET :: V2_VIDEO_OFFSET + 118656
V2_GFX_WORDS_OFFSET :: V2_VIDEO_OFFSET + 121216
V2_GFX_WORDS :: 256
V2_BANK_SETS_OFFSET :: V2_VIDEO_OFFSET + 122240
V2_SET_BYTES :: 20480
V2_LIST_BYTES :: 4096
DEVICE_V2_BASE_BYTES :: V2_VIDEO_OFFSET + 183680

#assert(DEVICE_V2_BASE_BYTES == 36_170_624)

// The words cons32_gfx_frame writes.
GFX_FRAME_WORDS :: 16

// The frame timeline of ABI v22 (Inspection): a summary of 8 words, events of 8 words and spans
// of 4 words. The maxima are the largest counts one set can give.
GFX_TIMELINE_SUMMARY_WORDS :: 8
GFX_TIMELINE_EVENT_WORDS :: 8
GFX_TIMELINE_EVENTS_MAX :: 4099
GFX_TIMELINE_SPAN_WORDS :: 4
GFX_TIMELINE_SPANS_MAX :: 263170

foreign cons32 {
	// The size of the device array for a configuration, or 0 when it is not valid. The four sizes
	// are zero for GRAPHICS_V1.
	cons32_devices_bytes     :: proc "c" (graphics, tram_input, tram_map, tram_output, vram: u32) -> u32 ---
	// Writes the configuration into zeroed storage once, before the first reset. Returns the size.
	cons32_devices_configure :: proc "c" (
		state: ^u8, capacity, graphics, tram_input, tram_map, tram_output, vram: u32,
	) -> u32 ---
	// Writes the five configuration words, selection first, and returns 1, or returns 0.
	cons32_devices_config    :: proc "c" (state: ^u8, words: ^[5]u32) -> u32 ---
	// Graphics V2 only: each returns 0 on a V1 array. Spaces: 0 VRAM, 1 input TRAM, 2 map RAM,
	// 3 and 4 the band buffers, 8-13 the working, pending and active list and descriptor banks.
	cons32_gfx_read          :: proc "c" (state: ^u8, space, address: u32, bytes: ^u8, count: u32) -> u32 ---
	cons32_gfx_frame         :: proc "c" (state: ^u8, words: ^[GFX_FRAME_WORDS]u32) -> u32 ---
	// Set 8 working, 10 pending, 12 active. Return the total count and write one window of it;
	// words may be nil when capacity is 0. Both return 0 on a V1 array.
	cons32_gfx_timeline      :: proc "c" (
		state: ^u8, set, first: u32, words: [^]u32, capacity: u32, summary: ^[GFX_TIMELINE_SUMMARY_WORDS]u32,
	) -> u32 ---
	cons32_gfx_timeline_detail :: proc "c" (
		state: ^u8, set, event, first: u32, words: [^]u32, capacity: u32,
	) -> u32 ---
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
