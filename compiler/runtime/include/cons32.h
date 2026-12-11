/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_PLATFORM_H
#define CONS32_PLATFORM_H

/* The CONS-32 platform: device registers and windows (spec/devices/mmio-v8.md),
 * the text console and the Print helper. Plain C: every register is a __device pointer, and every
 * device memory window, which the CPU and the devices both write, a volatile one
 * (spec/lang/c-builtins-v1.md#source-tags). Another compiler reads the tags as volatile. */

#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>

#ifndef __CONS32__
#define __device volatile
#define __shared volatile
#endif

/* Video (v1). */
#define CONS32_FRAMEBUFFER ((volatile uint8_t *)0xF0000000)
#define CONS32_PALETTE ((volatile uint32_t *)0xF0050000)

/* Input FIFO (v1, character events added by v2). */
#define CONS32_INPUT_COUNT ((__device uint32_t *)0xF0051000)
#define CONS32_INPUT_POP ((__device uint32_t *)0xF0051004)
#define CONS32_INPUT_DROPPED ((__device uint32_t *)0xF0051008)

/* Console event types the kernel queues itself (spec/abi/kernel-v6.md#console-events), beside the
 * FIFO's: a resize, width in bits 7:0 and height in bits 15:8, and a graphics event. */
#define CONS32_EVENT_RESIZE 8
#define CONS32_EVENT_GRAPHICS 9

/* Timer n (0 or 1): period, remaining, expiry bit. */
#define CONS32_TIMER_PERIOD(n) ((__device uint32_t *)(0xF0052000 + 16 * (n)))
#define CONS32_TIMER_REMAINING(n) ((__device uint32_t *)(0xF0052004 + 16 * (n)))
#define CONS32_TIMER_EXPIRED(n) ((__device uint32_t *)(0xF0052008 + 16 * (n)))

/* Block medium (v2): sector buffer, LBA, status and command. */
#define CONS32_DISK_BUFFER ((volatile uint8_t *)0xF0054000)
#define CONS32_DISK_LBA ((__device uint32_t *)0xF0054200)
#define CONS32_DISK_STATUS ((__device uint32_t *)0xF0054204)
#define CONS32_DISK_COMMAND ((__device uint32_t *)0xF0054208)
#define CONS32_DISK_SECTORS ((__device uint32_t *)0xF005420C)

/* Binary mailbox. */
#define CONS32_MAILBOX_STATUS ((__device uint32_t *)0xF0055000)
#define CONS32_MAILBOX_RECEIVE ((__device uint32_t *)0xF0055004)
#define CONS32_MAILBOX_SEND ((__device uint32_t *)0xF0055008)

/* Text mode (v2). MODE: 0 framebuffer, 1 text, 2 text over the framebuffer. CURSOR: x in bits
 * 7:0, y in bits 15:8. */
#define CONS32_MODE ((__device uint32_t *)0xF0056000)
#define CONS32_CURSOR ((__device uint32_t *)0xF0056004)
#define CONS32_CURSOR_STYLE ((__device uint32_t *)0xF0056008)
#define CONS32_TEXT_RAM ((volatile uint8_t *)0xF0057000)
#define CONS32_FONT_RAM ((volatile uint8_t *)0xF0059000)

/* Interrupt controller (v3). */
#define CONS32_IRQ_PENDING ((__device uint32_t *)0xF005A000)
#define CONS32_IRQ_ENABLE ((__device uint32_t *)0xF005A004)
#define CONS32_IRQ_ACK ((__device uint32_t *)0xF005A008)
#define CONS32_IRQ_SOUND (1u << 5)
#define CONS32_IRQ_VBLANK (1u << 6)
#define CONS32_IRQ_BLIT (1u << 7)
/* Graphics V2 (peripherals v14): set at every frame start and at every publication. */
#define CONS32_IRQ_FRAME_START (1u << 9)
#define CONS32_IRQ_FRAME_PUBLISHED (1u << 10)

/* SYSTEM_FEATURES (peripherals v12), global offset 018 of the CPU control aperture. Bit 3 reports
 * the Graphics V2 device of peripherals v14. */
#define CONS32_SYSTEM_FEATURES ((const __device uint32_t *)0xF005E018)
#define CONS32_FEATURE_GRAPHICS_V2 8u

/* Sound (v3): 2 MiB private sample RAM and 44,100 stereo frames per second. */
#define CONS32_SOUND_SRAM_ADDR ((__device uint32_t *)0xF005B000)
#define CONS32_SOUND_SRAM_DATA ((__device uint32_t *)0xF005B004)
#define CONS32_SOUND_MASTER_VOLUME ((__device uint32_t *)0xF005B008)
#define CONS32_SOUND_STATUS ((__device uint32_t *)0xF005B00C)
#define CONS32_SOUND_FILTER_CUTOFF ((__device uint32_t *)0xF005B010)
#define CONS32_SOUND_FILTER_RESONANCE ((__device uint32_t *)0xF005B014)
#define CONS32_SOUND_FILTER_MODE ((__device uint32_t *)0xF005B018)
#define CONS32_SOUND_FILTER_LOW_PASS (1u << 0)
#define CONS32_SOUND_FILTER_BAND_PASS (1u << 1)
#define CONS32_SOUND_FILTER_HIGH_PASS (1u << 2)

/* Sample channel n (0 to 7). RATE counts 16.16 points per output frame. */
#define CONS32_CHANNEL_START(n) ((__device uint32_t *)(0xF005B100u + 64 * (n)))
#define CONS32_CHANNEL_LENGTH(n) ((__device uint32_t *)(0xF005B104u + 64 * (n)))
#define CONS32_CHANNEL_LOOP_START(n) ((__device uint32_t *)(0xF005B108u + 64 * (n)))
#define CONS32_CHANNEL_LOOP_LENGTH(n) ((__device uint32_t *)(0xF005B10Cu + 64 * (n)))
#define CONS32_CHANNEL_RATE(n) ((__device uint32_t *)(0xF005B110u + 64 * (n)))
#define CONS32_CHANNEL_VOLUME(n) ((__device uint32_t *)(0xF005B114u + 64 * (n)))
#define CONS32_CHANNEL_PAN(n) ((__device uint32_t *)(0xF005B118u + 64 * (n)))
#define CONS32_CHANNEL_CONTROL(n) ((__device uint32_t *)(0xF005B11Cu + 64 * (n)))
#define CONS32_CHANNEL_POSITION(n) ((const __device uint32_t *)(0xF005B120u + 64 * (n)))
#define CONS32_CHANNEL_PLAY (1u << 0)
#define CONS32_CHANNEL_16_BIT (1u << 1)
#define CONS32_CHANNEL_IRQ (1u << 2)
#define CONS32_CHANNEL_FILTER (1u << 3)

/* Synth voice n (0 to 7). FREQ is a 24-bit phase increment per frame. */
#define CONS32_VOICE_FREQ(n) ((__device uint32_t *)(0xF005B400u + 64 * (n)))
#define CONS32_VOICE_PULSE_WIDTH(n) ((__device uint32_t *)(0xF005B404u + 64 * (n)))
#define CONS32_VOICE_CONTROL(n) ((__device uint32_t *)(0xF005B408u + 64 * (n)))
#define CONS32_VOICE_ATTACK_DECAY(n) ((__device uint32_t *)(0xF005B40Cu + 64 * (n)))
#define CONS32_VOICE_SUSTAIN_RELEASE(n) ((__device uint32_t *)(0xF005B410u + 64 * (n)))
#define CONS32_VOICE_VOLUME(n) ((__device uint32_t *)(0xF005B414u + 64 * (n)))
#define CONS32_VOICE_PAN(n) ((__device uint32_t *)(0xF005B418u + 64 * (n)))
#define CONS32_VOICE_ROUTE(n) ((__device uint32_t *)(0xF005B41Cu + 64 * (n)))
#define CONS32_VOICE_ENV(n) ((const __device uint32_t *)(0xF005B420u + 64 * (n)))
#define CONS32_VOICE_OSC(n) ((const __device uint32_t *)(0xF005B424u + 64 * (n)))
#define CONS32_VOICE_GATE (1u << 0)
#define CONS32_VOICE_SYNC (1u << 1)
#define CONS32_VOICE_RING (1u << 2)
#define CONS32_VOICE_TEST (1u << 3)
#define CONS32_VOICE_TRIANGLE (1u << 4)
#define CONS32_VOICE_SAW (1u << 5)
#define CONS32_VOICE_PULSE (1u << 6)
#define CONS32_VOICE_NOISE (1u << 7)
#define CONS32_VOICE_FILTER (1u << 0)

/* Graphics (v4). The 16-word sprite descriptors and BG1 matrix are indexed by word. */
#define CONS32_VIDEO_STATUS ((__device uint32_t *)0xF005C000)
#define CONS32_VIDEO_SUBMIT ((__device uint32_t *)0xF005C004)
#define CONS32_VIDEO_FRAME ((__device uint32_t *)0xF005C008)
#define CONS32_VIDEO_PUBLISHED ((__device uint32_t *)0xF005C00C)
#define CONS32_VIDEO_RASTER ((__device uint32_t *)0xF005C010)
#define CONS32_VIDEO_SCENE_SIZE ((__device uint32_t *)0xF005C014)
#define CONS32_VIDEO_BACKDROP ((__device uint32_t *)0xF005C018)
#define CONS32_VIDEO_SPRITE_RESULT ((__device uint32_t *)0xF005C01C)
#define CONS32_VIDEO_SPRITE_SAMPLES ((__device uint32_t *)0xF005C020)
#define CONS32_VIDEO_RENDER_EDGES ((__device uint32_t *)0xF005C024)
#define CONS32_BG_CONTROL(n) ((__device uint32_t *)(0xF005C040u + 32 * (n)))
#define CONS32_BG_SCROLL(n) ((__device uint32_t *)(0xF005C044u + 32 * (n)))
#define CONS32_BG1_MATRIX ((__device uint32_t *)0xF005C068)
#define CONS32_BG1_REF_X ((__device uint32_t *)0xF005C078)
#define CONS32_BG1_REF_Y ((__device uint32_t *)0xF005C07C)
#define CONS32_PRESENT_CONTROL ((__device uint32_t *)0xF005C080)
#define CONS32_PRESENT_ORIGIN ((__device uint32_t *)0xF005C084)
#define CONS32_PRESENT_CLIP_ORIGIN ((__device uint32_t *)0xF005C088)
#define CONS32_PRESENT_CLIP_SIZE ((__device uint32_t *)0xF005C08C)
#define CONS32_PRESENT_KEY ((__device uint32_t *)0xF005C090)

/* The glyph plane (peripherals v10): registers latched at vertical blank, a 128 × 96 map of
 * 32-bit cells with a 512-byte row stride, and 32 KiB of 1-bit glyph rows. */
#define CONS32_GLYPH_CONTROL ((__device uint32_t *)0xF005C0F0)
#define CONS32_GLYPH_FONT ((__device uint32_t *)0xF005C0F4)
#define CONS32_GLYPH_ORIGIN ((__device uint32_t *)0xF005C0F8)
#define CONS32_GLYPH_MAP ((volatile uint32_t *)0xF02A0000)
#define CONS32_GLYPH_RAM ((volatile uint8_t *)0xF02B0000)
#define CONS32_GLYPH_COLUMNS 128u
#define CONS32_GLYPH_ROWS 96u
#define CONS32_GLYPH_RAM_BYTES 32768u

#define CONS32_HIRES_FRAMEBUFFER ((volatile uint8_t *)0xF0100000)
#define CONS32_TILE_RAM ((volatile uint8_t *)0xF0200000)
#define CONS32_MAP(n) ((volatile uint16_t *)(0xF0240000u + 0x8000u * (n)))
#define CONS32_SCENE_PALETTE ((volatile uint32_t *)0xF0252000)
#define CONS32_SPRITE(n) ((volatile uint32_t *)(0xF0250000u + 64 * (n)))

/* RAM size (v5): the bytes of RAM, a multiple of 1 MiB from 16 MiB. Read-only, whole words. */
#define CONS32_RAM_SIZE ((const __device uint32_t *)0xF005D000)

/* Sizes are counts (sprites in tiles, boxes in pixels). BG sizes are map dimension codes. */
#define CONS32_PACK_XY(x, y) (((uint32_t)(x) & 0xFFFFu) | ((uint32_t)(y) << 16))
#define CONS32_SPRITE_SIZE(base, w, h)                                                              \
    (((uint32_t)(base) & 0x1FFFu) | ((((uint32_t)(w) - 1u) & 0x3Fu) << 16) |                         \
     ((((uint32_t)(h) - 1u) & 0x3Fu) << 24))
#define CONS32_SPRITE_CTRL(enable, affine, hflip, vflip, priority, bank)                             \
    (((uint32_t)(enable) & 1u) | (((uint32_t)(affine) & 1u) << 1) |                                   \
     (((uint32_t)(hflip) & 1u) << 2) | (((uint32_t)(vflip) & 1u) << 3) |                              \
     (((uint32_t)(priority) & 3u) << 4) | (((uint32_t)(bank) & 15u) << 8))
#define CONS32_BOX_SIZE(w, h)                                                                       \
    ((((uint32_t)(w) - 1u) & 0x7FFu) | ((((uint32_t)(h) - 1u) & 0x7FFu) << 16))
#define CONS32_BG_CTRL(enable, priority, wcode, hcode, block, affine, wrap)                          \
    (((uint32_t)(enable) & 1u) | (((uint32_t)(priority) & 3u) << 1) |                                \
     (((uint32_t)(wcode) & 3u) << 4) | (((uint32_t)(hcode) & 3u) << 6) |                              \
     (((uint32_t)(block) & 7u) << 8) | (((uint32_t)(affine) & 1u) << 12) |                            \
     (((uint32_t)(wrap) & 1u) << 13))

#include <cons32_copper_blitter.h>

#define CONS32_TEXT_COLUMNS 80
#define CONS32_TEXT_ROWS 30

/* The heap. start.c sets it up from the layout symbol __heap_start up to 00BFFFFF. */
void cons32_heap_init(void *start, void *end);

/* A heap instance for the same allocator. malloc, free, calloc and realloc work on the heap that
 * cons32_heap_init sets up; the cons32_heap_ calls work on the heap given, which
 * cons32_heap_create sets up on [start, end). The fields are the allocator's own. */
typedef struct Cons32Heap {
    char *start;
    char *top;
    char *end;
    char *search_start;
    void *last_block;
} Cons32Heap;

void cons32_heap_create(Cons32Heap *heap, void *start, void *end);
void *cons32_heap_alloc(Cons32Heap *heap, size_t size);
void cons32_heap_free(Cons32Heap *heap, void *ptr);
void *cons32_heap_calloc(Cons32Heap *heap, size_t count, size_t size);
void *cons32_heap_realloc(Cons32Heap *heap, void *ptr, size_t size);

/* The bytes a heap spans and the bytes of its blocks in use, headers included, for the heap
 * given or, for NULL, the one malloc uses. */
void cons32_heap_usage(const Cons32Heap *heap, uint32_t *total, uint32_t *used);

/* A buddy heap over runs of 4 KiB pages (spec/abi/kernel-v2.md#task-heaps), which the C
 * library's heap uses. Each run is an arena: a side table, whole pages of one byte for each 16 bytes
 * of the roots that follow it, then power-of-two roots. A block is a power of two from 16 bytes,
 * with no header, as its order is in the table. When no block fits, grow is asked for a new arena
 * of pages pages and returns its base, or 0 for none. A request over 512 KiB takes its own run of
 * exactly its pages instead. give returns a run that is wholly free again, except the first. A
 * heap made with grow and give NULL never grows, and the two may be set later, together. bad,
 * NULL from create and set like them, hears of misuse: a free or realloc of a pointer that is
 * neither a live block nor a large run. The heap then changes nothing, and bad may end the
 * program. lock and unlock, which do nothing from create and are set like bad but never NULL,
 * are held by calloc and realloc around their heap work but not their clear or copy; alloc and
 * free leave locking to the caller. The fields are the allocator's own. */
#define CONS32_BUDDY_ARENAS 64u
#define CONS32_BUDDY_ORDERS 25u /* block orders 4 (16 bytes) to 28 (256 MiB) */

typedef uint32_t (*Cons32BuddyGrow)(uint32_t pages);
typedef void (*Cons32BuddyGive)(uint32_t base);
typedef void (*Cons32BuddyBad)(void);
typedef void (*Cons32BuddyLock)(void);

/* One run: its base and pages, 0 for an empty slot, the pages of its side table, the bytes of its
 * blocks in use and whether it is a large request's own run, which has no table. Slot 0 is the
 * first arena. */
typedef struct Cons32BuddyArena {
    uint32_t base;
    uint32_t pages;
    uint32_t table;
    uint32_t used;
    uint32_t large;
} Cons32BuddyArena;

typedef struct Cons32Buddy {
    void *free_blocks[CONS32_BUDDY_ORDERS];
    Cons32BuddyArena arenas[CONS32_BUDDY_ARENAS];
    uint32_t slots; /* the arena slots in use or used before; those above hold nothing */
    uint32_t grown; /* arenas held besides the first and the large runs */
    uint32_t large; /* large runs held */
    Cons32BuddyGrow grow;
    Cons32BuddyGive give;
    Cons32BuddyBad bad;
    Cons32BuddyLock lock;
    Cons32BuddyLock unlock;
} Cons32Buddy;

void cons32_buddy_create(Cons32Buddy *heap, void *base, uint32_t pages, Cons32BuddyGrow grow,
                         Cons32BuddyGive give);
void *cons32_buddy_alloc(Cons32Buddy *heap, size_t size);
void cons32_buddy_free(Cons32Buddy *heap, void *ptr);
void *cons32_buddy_calloc(Cons32Buddy *heap, size_t count, size_t size);
void *cons32_buddy_realloc(Cons32Buddy *heap, void *ptr, size_t size);

/* The bytes that the live block or large run at ptr holds, at least the size it was asked for.
 * A pointer that names neither is misuse: it calls bad and returns 0. */
size_t cons32_buddy_size(Cons32Buddy *heap, const void *ptr);

/* The bytes of the heap's runs, side tables included, and the bytes of its blocks in use, a large
 * request counting its whole run. */
void cons32_buddy_usage(const Cons32Buddy *heap, uint32_t *total, uint32_t *used);

/* The text console writes CP437 bytes into text RAM at a cursor. It handles '\n' (next line),
 * '\r' (column 0), '\t' (next multiple of 8) and '\b' (one column left, no erase). A character
 * written in the last column moves the cursor to the start of the next line at once. Past the
 * last row the screen scrolls up one row. */
void cons32_console_init(void); /* MODE 1, clear the screen, cursor to 0,0, attribute 0x07 */
void cons32_set_attr(uint8_t attr);
void cons32_putc(int c);
void cons32_puts(const char *s); /* no newline is added */
void cons32_goto(int x, int y);  /* moves the cursor; a cell off the screen changes nothing */
void cons32_clear(void);         /* blanks every cell with the attribute, cursor to 0,0 */

/* Print writes to the console and returns the number of characters. Formats: %d %u %x %c %s
 * %%, each with an optional '-' or '0' flag and a field width. cons32_print is the same call,
 * and cons32_vprint takes a va_list. */
int Print(const char *fmt, ...);
int cons32_print(const char *fmt, ...);
int cons32_vprint(const char *fmt, va_list ap);

/* cons32_vformat formats as cons32_vprint does, but hands the text to write in order, in pieces
 * of at most size characters, 1 to CONS32_FORMAT_BUFFER. cons32_vprint is cons32_vformat with a
 * write that calls cons32_putc for each character and a size of 1, so it writes each character
 * as it is formatted. The kernel's Print writes larger pieces (spec/abi/kernel-v5.md). */
#define CONS32_FORMAT_BUFFER 64
typedef void (*Cons32FormatWrite)(const char *text, int len);
int cons32_vformat(Cons32FormatWrite write, int size, const char *fmt, va_list ap);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
