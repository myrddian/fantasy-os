/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_DEVICES_H
#define CONS32_DEVICES_H

#include "cons32.h"

#define CONS32_MMIO_BASE UINT32_C(0xf0000000)
#define CONS32_MMIO_END UINT32_C(0xf0060000)
#define CONS32_IRQ_BASE UINT32_C(0xf005a000)
#define CONS32_SCREEN_WIDTH UINT32_C(640)
#define CONS32_SCREEN_HEIGHT UINT32_C(480)
#define CONS32_FRAME_BYTES (CONS32_SCREEN_WIDTH * CONS32_SCREEN_HEIGHT)
#define CONS32_PALETTE_OFFSET CONS32_FRAME_BYTES
#define CONS32_SECTOR_BYTES UINT32_C(512)
#define CONS32_SECTOR_COUNT UINT32_C(65536)
#define CONS32_DISK_BYTES (CONS32_SECTOR_BYTES * CONS32_SECTOR_COUNT)
#define CONS32_DISK_OFFSET (CONS32_FRAME_BYTES + UINT32_C(1024) + CONS32_SECTOR_BYTES)
#define CONS32_TEXT_OFFSET (CONS32_DISK_OFFSET + CONS32_DISK_BYTES)
#define CONS32_TEXT_COLUMNS UINT32_C(80)
#define CONS32_TEXT_ROWS UINT32_C(30)
#define CONS32_TEXT_BYTES (2 * CONS32_TEXT_COLUMNS * CONS32_TEXT_ROWS)
#define CONS32_FONT_OFFSET (CONS32_TEXT_OFFSET + CONS32_TEXT_BYTES)
#define CONS32_FONT_BYTES UINT32_C(4096)
#define CONS32_SOUND_BASE UINT32_C(0xf005b000)
#define CONS32_SOUND_RAM_BYTES UINT32_C(2097152)
#define CONS32_SOUND_CHANNEL_COUNT UINT32_C(8)
#define CONS32_SOUND_VOICE_COUNT UINT32_C(8)
#define CONS32_SAMPLE_RATE UINT32_C(44100)
#define CONS32_SAMPLE_CAPACITY UINT32_C(4096)
#define CONS32_VIDEO_OFFSET                                                                        \
    (CONS32_FONT_OFFSET + CONS32_FONT_BYTES + UINT32_C(256) + UINT32_C(1088) +                     \
     4 * CONS32_SAMPLE_CAPACITY + CONS32_SOUND_RAM_BYTES)
#define CONS32_VIDEO_WORDS UINT32_C(64)
#define CONS32_HIRES_WIDTH UINT32_C(1024)
#define CONS32_HIRES_HEIGHT UINT32_C(768)
#define CONS32_HIRES_BYTES (CONS32_HIRES_WIDTH * CONS32_HIRES_HEIGHT)
#define CONS32_HIRES_OFFSET (CONS32_VIDEO_OFFSET + 4 * CONS32_VIDEO_WORDS)
#define CONS32_TILE_OFFSET (CONS32_HIRES_OFFSET + CONS32_HIRES_BYTES)
#define CONS32_MAP_OFFSET (CONS32_TILE_OFFSET + UINT32_C(262144))
#define CONS32_SPRITE_OFFSET (CONS32_MAP_OFFSET + UINT32_C(65536))
#define CONS32_SCENE_PALETTE_OFFSET (CONS32_SPRITE_OFFSET + UINT32_C(8192))
#define CONS32_SCENE_OFFSET (CONS32_SCENE_PALETTE_OFFSET + UINT32_C(2048))
#define CONS32_SCENE_STRIDE UINT32_C(640)
#define CONS32_SCENE_BYTES (CONS32_SCENE_STRIDE * CONS32_SCREEN_HEIGHT)
#define CONS32_VIDEO_EXTENSION_OFFSET (CONS32_SCENE_OFFSET + 2 * CONS32_SCENE_BYTES)
#define CONS32_VIDEO_EXTENSION_WORDS UINT32_C(32)
#define CONS32_COPPER_PALETTE_OFFSET                                                               \
    (CONS32_VIDEO_EXTENSION_OFFSET + 4 * CONS32_VIDEO_EXTENSION_WORDS)
#define CONS32_COPPER_BANK_OFFSET (CONS32_COPPER_PALETTE_OFFSET + UINT32_C(1024))
#define CONS32_COPPER_BANK_BYTES UINT32_C(8192)
#define CONS32_BLIT_SCRATCH_OFFSET (CONS32_COPPER_BANK_OFFSET + 4 * CONS32_COPPER_BANK_BYTES)
#define CONS32_BLIT_SCRATCH_BYTES UINT32_C(262144)
#define CONS32_RASTER_640_PAGE0_OFFSET (CONS32_BLIT_SCRATCH_OFFSET + CONS32_BLIT_SCRATCH_BYTES)
#define CONS32_RASTER_640_PAGE1_OFFSET (CONS32_RASTER_640_PAGE0_OFFSET + CONS32_FRAME_BYTES)
#define CONS32_RASTER_1024_PAGE0_OFFSET (CONS32_RASTER_640_PAGE1_OFFSET + CONS32_FRAME_BYTES)
#define CONS32_RASTER_1024_PAGE1_OFFSET (CONS32_RASTER_1024_PAGE0_OFFSET + CONS32_HIRES_BYTES)
#define CONS32_GLYPH_MAP_OFFSET (CONS32_RASTER_1024_PAGE1_OFFSET + CONS32_HIRES_BYTES)
#define CONS32_GLYPH_MAP_BYTES UINT32_C(49152)
#define CONS32_GLYPH_RAM_OFFSET (CONS32_GLYPH_MAP_OFFSET + CONS32_GLYPH_MAP_BYTES)
#define CONS32_GLYPH_RAM_BYTES UINT32_C(32768)
/* The raster region table: 64 working words, then the 64 words latched at vertical blank. */
#define CONS32_REGION_OFFSET (CONS32_GLYPH_RAM_OFFSET + CONS32_GLYPH_RAM_BYTES)
#define CONS32_REGION_BYTES UINT32_C(512)
#define CONS32_SEQ_DEVICE_OFFSET (CONS32_REGION_OFFSET + CONS32_REGION_BYTES)
#define CONS32_SEQ_DEVICE_WORDS UINT32_C(640)
#define CONS32_DEVICE_BYTES (CONS32_SEQ_DEVICE_OFFSET + 4 * CONS32_SEQ_DEVICE_WORDS)
/* Machine configuration (C/Odin ABI v22). A zero selection word is a V1 machine. */
#define CONS32_GRAPHICS_V1 UINT32_C(1)
#define CONS32_GRAPHICS_V2 UINT32_C(2)
/* Payload v11 part 2, the Graphics V2 layout. TRAM and VRAM follow at size-dependent offsets. */
#define CONS32_V2_VIDEO_OFFSET CONS32_VIDEO_OFFSET
#define CONS32_V2_EXTENSION_OFFSET (CONS32_V2_VIDEO_OFFSET + UINT32_C(256))
#define CONS32_V2_SCENE_PALETTE_OFFSET (CONS32_V2_VIDEO_OFFSET + UINT32_C(384))
#define CONS32_V2_COPPER_PALETTE_OFFSET (CONS32_V2_VIDEO_OFFSET + UINT32_C(2432))
#define CONS32_V2_COPPER_BANK_OFFSET (CONS32_V2_VIDEO_OFFSET + UINT32_C(3456))
#define CONS32_V2_GLYPH_MAP_OFFSET (CONS32_V2_VIDEO_OFFSET + UINT32_C(36224))
#define CONS32_V2_GLYPH_RAM_OFFSET (CONS32_V2_VIDEO_OFFSET + UINT32_C(85376))
#define CONS32_V2_REGION_OFFSET (CONS32_V2_VIDEO_OFFSET + UINT32_C(118144))
#define CONS32_V2_SEQ_DEVICE_OFFSET (CONS32_V2_VIDEO_OFFSET + UINT32_C(118656))
#define CONS32_V2_GFX_WORDS_OFFSET (CONS32_V2_VIDEO_OFFSET + UINT32_C(121216))
#define CONS32_V2_GFX_WORDS UINT32_C(256)
#define CONS32_V2_BANK_SETS_OFFSET (CONS32_V2_VIDEO_OFFSET + UINT32_C(122240))
#define CONS32_V2_SET_BYTES UINT32_C(20480)
#define CONS32_V2_LIST_BYTES UINT32_C(4096)
#define CONS32_DEVICE_V2_BASE_BYTES (CONS32_V2_VIDEO_OFFSET + UINT32_C(183680))
#define CONS32_GFX_BASE UINT32_C(0xf0100000)
#define CONS32_GFX_END UINT32_C(0xf0300000)
#define CONS32_VIDEO_BASE UINT32_C(0xf005c000)
#define CONS32_COPPER_BANK_BASE UINT32_C(0xf0254000)
#define CONS32_BLIT_SCRATCH_BASE UINT32_C(0xf0260000)
#define CONS32_GLYPH_MAP_BASE UINT32_C(0xf02a0000)
#define CONS32_GLYPH_RAM_BASE UINT32_C(0xf02b0000)
#define CONS32_COMPOSE_MAX_BYTES (UINT32_C(3) * CONS32_HIRES_BYTES)
#define CONS32_SPRITE_BUDGET UINT32_C(393216)

/* Configuration (C/Odin ABI v22). Bytes is 0 for an invalid configuration. Configure writes a
 * configuration into zeroed storage once, before the first reset, and returns its size. */
uint32_t cons32_devices_bytes(uint32_t graphics, uint32_t tram_input, uint32_t tram_map,
                              uint32_t tram_output, uint32_t vram);
uint32_t cons32_devices_configure(uint8_t *state, uint32_t capacity, uint32_t graphics,
                                  uint32_t tram_input, uint32_t tram_map,
                                  uint32_t tram_output, uint32_t vram);
/* Writes the five configuration words, selection first, and returns 1, or returns 0. */
uint32_t cons32_devices_config(const uint8_t *state, uint32_t *words);
/* Device state is a canonical byte array of CONS32_DEVICE_BYTES bytes. */
/* Zero-initialize storage at cold creation. Reset preserves the disk and sample RAM. */
/* ram_bytes is the size RAM_SIZE reports, a valid RAM size of cons32.h. */
void cons32_devices_reset(uint8_t *state, uint32_t ram_bytes);
uint32_t cons32_devices_valid(const uint8_t *state);
void cons32_devices_tick(uint8_t *state);
/* Serialized media input, between guest edges. Zero selects the resident image, a positive
 * delay schedules its reply, and EXTERNAL waits for an explicit backend response. */
#define CONS32_DISK_EXTERNAL UINT32_MAX
uint32_t cons32_disk_service(uint8_t *state, uint32_t service);
uint32_t cons32_disk_request(const uint8_t *state, uint32_t *lba, uint32_t *tag,
                             uint8_t *write_sector);
uint32_t cons32_disk_reply(uint8_t *state, uint32_t command, uint32_t lba, uint32_t tag,
                           uint32_t success, const uint8_t *read_sector);
/* The CPU IRQ level: 1 when PENDING & ENABLE is non-zero. Call after a device tick. */
uint32_t cons32_devices_irq(const uint8_t *state);
/* Full-machine list controller only. Isolated device access keeps the eight-source register. */
uint64_t cons32_devices_seq_irq_access(uint8_t *state, uint32_t command, uint32_t address,
                                       uint32_t data, uint32_t lanes, uint32_t profile);
void cons32_devices_seq_irq(uint8_t *state);
uint64_t cons32_devices_bus(uint8_t *state, uint32_t command, uint32_t address, uint32_t data,
                            uint32_t lanes);
uint64_t cons32_devices_bus_profile(uint8_t *state, uint32_t command, uint32_t address,
                                    uint32_t data, uint32_t lanes, uint32_t profile);
uint64_t cons32_video_bus_profile(uint8_t *state, uint32_t command, uint32_t address,
                                  uint32_t data, uint32_t lanes, uint32_t waited,
                                  uint32_t profile);
uint64_t cons32_video_bus(uint8_t *state, uint32_t command, uint32_t address, uint32_t data,
                          uint32_t lanes, uint32_t waited);
/* Reads a video register without modifying state. Returns 0 for an unreadable offset. */
uint32_t cons32_video_peek(const uint8_t *state, uint32_t offset, uint32_t *value);
/* Graphics V2 only; each returns 0 on a V1 array and changes nothing. cons32_gfx_read copies count
 * bytes from byte address of a graphics memory (space 0 VRAM, 1 input TRAM, 2 map RAM, 3 and 4
 * band buffers, 8-13 the working, pending and active list and descriptor banks) and returns count,
 * or 0 when the range leaves the space. cons32_gfx_frame writes sixteen words of frame state. */
uint32_t cons32_gfx_read(const uint8_t *state, uint32_t space, uint32_t address, uint8_t *bytes,
                         uint32_t count);
uint32_t cons32_gfx_frame(const uint8_t *state, uint32_t *words);
/* The frame timeline of a command set (set 8 working, 10 pending, 12 active): one event of eight
 * words per decoded command plus the frame base and the two memory spans, which together sum to
 * the set's frame cost. It returns the event count, writes min(count - first, capacity) events
 * from event first into words (NULL when capacity is 0) and always writes eight summary words. A
 * set that does not validate gives 0 events and its code and index in summary words 0 and 1.
 * summary must not be NULL. */
#define CONS32_GFX_TIMELINE_SUMMARY_WORDS UINT32_C(8)
#define CONS32_GFX_TIMELINE_EVENT_WORDS UINT32_C(8)
#define CONS32_GFX_TIMELINE_EVENTS_MAX UINT32_C(4099)
uint32_t cons32_gfx_timeline(const uint8_t *state, uint32_t set, uint32_t first, uint32_t *words,
                             uint32_t capacity, uint32_t *summary);
/* The detail of one timeline event: spans of four words in quarter edges that tile the event.
 * It returns the event's span count (0 for an event without detail, an event past the last
 * command, or a set the timeline refuses) and writes min(count - first, capacity) spans from
 * span first into words (NULL when capacity is 0). */
#define CONS32_GFX_TIMELINE_SPAN_WORDS UINT32_C(4)
#define CONS32_GFX_TIMELINE_SPANS_MAX UINT32_C(263170)
uint32_t cons32_gfx_timeline_detail(const uint8_t *state, uint32_t set, uint32_t event,
                                    uint32_t first, uint32_t *words, uint32_t capacity);
/* Resets the glyph plane: zero registers and map, and the boot font in glyphs 0-255. */
void cons32_video_glyph_reset(uint8_t *state);
/* Writes row-major RGB and dimensions. On insufficient capacity, writes nothing. */
uint32_t cons32_video_compose(const uint8_t *state, uint8_t *rgb, uint32_t capacity,
                              uint32_t *width, uint32_t *height);
uint32_t cons32_input_push(uint8_t *state, uint32_t event);
uint32_t cons32_mail_send(uint8_t *state, uint32_t word);
uint32_t cons32_mail_receive(uint8_t *state, uint32_t *word);
/* Capacity and return value count frames. Each frame writes two interleaved i16 values. */
uint32_t cons32_audio_read(uint8_t *state, int16_t *frames, uint32_t capacity);
/* Reads a sound register without modifying device state. Returns 0 for an invalid offset. */
uint32_t cons32_sound_peek(const uint8_t *state, uint32_t offset, uint32_t *value);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
