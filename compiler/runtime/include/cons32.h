#ifndef CONS32_PLATFORM_H
#define CONS32_PLATFORM_H

/* The CONS-32 platform: device registers and windows (spec/devices/mmio-v4.md),
 * the text console and the Print helper. Plain C: every register is a volatile pointer. */

#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>

#include "cons32_affine.h"

/* Video (v1). */
#define CONS32_FRAMEBUFFER ((volatile uint8_t *)0xF0000000)
#define CONS32_PALETTE ((volatile uint32_t *)0xF0050000)

/* Input FIFO (v1, character events added by v2). */
#define CONS32_INPUT_COUNT ((volatile uint32_t *)0xF0051000)
#define CONS32_INPUT_POP ((volatile uint32_t *)0xF0051004)
#define CONS32_INPUT_DROPPED ((volatile uint32_t *)0xF0051008)

/* Timer n (0 or 1): period, remaining, expiry bit. */
#define CONS32_TIMER_PERIOD(n) ((volatile uint32_t *)(0xF0052000 + 16 * (n)))
#define CONS32_TIMER_REMAINING(n) ((volatile uint32_t *)(0xF0052004 + 16 * (n)))
#define CONS32_TIMER_EXPIRED(n) ((volatile uint32_t *)(0xF0052008 + 16 * (n)))

/* Block medium (v2): sector buffer, LBA, status and command. */
#define CONS32_DISK_BUFFER ((volatile uint8_t *)0xF0054000)
#define CONS32_DISK_LBA ((volatile uint32_t *)0xF0054200)
#define CONS32_DISK_STATUS ((volatile uint32_t *)0xF0054204)
#define CONS32_DISK_COMMAND ((volatile uint32_t *)0xF0054208)

/* Binary mailbox. */
#define CONS32_MAILBOX_STATUS ((volatile uint32_t *)0xF0055000)
#define CONS32_MAILBOX_RECEIVE ((volatile uint32_t *)0xF0055004)
#define CONS32_MAILBOX_SEND ((volatile uint32_t *)0xF0055008)

/* Text mode (v2). MODE: 0 framebuffer, 1 text, 2 text over the framebuffer. CURSOR: x in bits
 * 7:0, y in bits 15:8. */
#define CONS32_MODE ((volatile uint32_t *)0xF0056000)
#define CONS32_CURSOR ((volatile uint32_t *)0xF0056004)
#define CONS32_CURSOR_STYLE ((volatile uint32_t *)0xF0056008)
#define CONS32_TEXT_RAM ((volatile uint8_t *)0xF0057000)
#define CONS32_FONT_RAM ((volatile uint8_t *)0xF0059000)

/* Interrupt controller (v3). */
#define CONS32_IRQ_PENDING ((volatile uint32_t *)0xF005A000)
#define CONS32_IRQ_ENABLE ((volatile uint32_t *)0xF005A004)
#define CONS32_IRQ_ACK ((volatile uint32_t *)0xF005A008)
#define CONS32_IRQ_SOUND (1u << 5)
#define CONS32_IRQ_VBLANK (1u << 6)

/* Sound (v3): 2 MiB private sample RAM and 44,100 stereo frames per second. */
#define CONS32_SOUND_SRAM_ADDR ((volatile uint32_t *)0xF005B000)
#define CONS32_SOUND_SRAM_DATA ((volatile uint32_t *)0xF005B004)
#define CONS32_SOUND_MASTER_VOLUME ((volatile uint32_t *)0xF005B008)
#define CONS32_SOUND_STATUS ((volatile uint32_t *)0xF005B00C)
#define CONS32_SOUND_FILTER_CUTOFF ((volatile uint32_t *)0xF005B010)
#define CONS32_SOUND_FILTER_RESONANCE ((volatile uint32_t *)0xF005B014)
#define CONS32_SOUND_FILTER_MODE ((volatile uint32_t *)0xF005B018)
#define CONS32_SOUND_FILTER_LOW_PASS (1u << 0)
#define CONS32_SOUND_FILTER_BAND_PASS (1u << 1)
#define CONS32_SOUND_FILTER_HIGH_PASS (1u << 2)

/* Sample channel n (0 to 7). RATE counts 16.16 points per output frame. */
#define CONS32_CHANNEL_START(n) ((volatile uint32_t *)(0xF005B100u + 64 * (n)))
#define CONS32_CHANNEL_LENGTH(n) ((volatile uint32_t *)(0xF005B104u + 64 * (n)))
#define CONS32_CHANNEL_LOOP_START(n) ((volatile uint32_t *)(0xF005B108u + 64 * (n)))
#define CONS32_CHANNEL_LOOP_LENGTH(n) ((volatile uint32_t *)(0xF005B10Cu + 64 * (n)))
#define CONS32_CHANNEL_RATE(n) ((volatile uint32_t *)(0xF005B110u + 64 * (n)))
#define CONS32_CHANNEL_VOLUME(n) ((volatile uint32_t *)(0xF005B114u + 64 * (n)))
#define CONS32_CHANNEL_PAN(n) ((volatile uint32_t *)(0xF005B118u + 64 * (n)))
#define CONS32_CHANNEL_CONTROL(n) ((volatile uint32_t *)(0xF005B11Cu + 64 * (n)))
#define CONS32_CHANNEL_POSITION(n) ((const volatile uint32_t *)(0xF005B120u + 64 * (n)))
#define CONS32_CHANNEL_PLAY (1u << 0)
#define CONS32_CHANNEL_16_BIT (1u << 1)
#define CONS32_CHANNEL_IRQ (1u << 2)
#define CONS32_CHANNEL_FILTER (1u << 3)

/* Synth voice n (0 to 7). FREQ is a 24-bit phase increment per frame. */
#define CONS32_VOICE_FREQ(n) ((volatile uint32_t *)(0xF005B400u + 64 * (n)))
#define CONS32_VOICE_PULSE_WIDTH(n) ((volatile uint32_t *)(0xF005B404u + 64 * (n)))
#define CONS32_VOICE_CONTROL(n) ((volatile uint32_t *)(0xF005B408u + 64 * (n)))
#define CONS32_VOICE_ATTACK_DECAY(n) ((volatile uint32_t *)(0xF005B40Cu + 64 * (n)))
#define CONS32_VOICE_SUSTAIN_RELEASE(n) ((volatile uint32_t *)(0xF005B410u + 64 * (n)))
#define CONS32_VOICE_VOLUME(n) ((volatile uint32_t *)(0xF005B414u + 64 * (n)))
#define CONS32_VOICE_PAN(n) ((volatile uint32_t *)(0xF005B418u + 64 * (n)))
#define CONS32_VOICE_ROUTE(n) ((volatile uint32_t *)(0xF005B41Cu + 64 * (n)))
#define CONS32_VOICE_ENV(n) ((const volatile uint32_t *)(0xF005B420u + 64 * (n)))
#define CONS32_VOICE_OSC(n) ((const volatile uint32_t *)(0xF005B424u + 64 * (n)))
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
#define CONS32_VIDEO_STATUS ((volatile uint32_t *)0xF005C000)
#define CONS32_VIDEO_SUBMIT ((volatile uint32_t *)0xF005C004)
#define CONS32_VIDEO_FRAME ((volatile uint32_t *)0xF005C008)
#define CONS32_VIDEO_PUBLISHED ((volatile uint32_t *)0xF005C00C)
#define CONS32_VIDEO_RASTER ((volatile uint32_t *)0xF005C010)
#define CONS32_VIDEO_SCENE_SIZE ((volatile uint32_t *)0xF005C014)
#define CONS32_VIDEO_BACKDROP ((volatile uint32_t *)0xF005C018)
#define CONS32_VIDEO_SPRITE_RESULT ((volatile uint32_t *)0xF005C01C)
#define CONS32_VIDEO_SPRITE_SAMPLES ((volatile uint32_t *)0xF005C020)
#define CONS32_VIDEO_RENDER_EDGES ((volatile uint32_t *)0xF005C024)
#define CONS32_BG_CONTROL(n) ((volatile uint32_t *)(0xF005C040u + 32 * (n)))
#define CONS32_BG_SCROLL(n) ((volatile uint32_t *)(0xF005C044u + 32 * (n)))
#define CONS32_BG1_MATRIX ((volatile uint32_t *)0xF005C068)
#define CONS32_BG1_REF_X ((volatile uint32_t *)0xF005C078)
#define CONS32_BG1_REF_Y ((volatile uint32_t *)0xF005C07C)
#define CONS32_PRESENT_CONTROL ((volatile uint32_t *)0xF005C080)
#define CONS32_PRESENT_ORIGIN ((volatile uint32_t *)0xF005C084)
#define CONS32_PRESENT_CLIP_ORIGIN ((volatile uint32_t *)0xF005C088)
#define CONS32_PRESENT_CLIP_SIZE ((volatile uint32_t *)0xF005C08C)
#define CONS32_PRESENT_KEY ((volatile uint32_t *)0xF005C090)

#define CONS32_HIRES_FRAMEBUFFER ((volatile uint8_t *)0xF0100000)
#define CONS32_TILE_RAM ((volatile uint8_t *)0xF0200000)
#define CONS32_MAP(n) ((volatile uint16_t *)(0xF0240000u + 0x8000u * (n)))
#define CONS32_SCENE_PALETTE ((volatile uint32_t *)0xF0252000)
#define CONS32_SPRITE(n) ((volatile uint32_t *)(0xF0250000u + 64 * (n)))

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

/* Map the four source corners through the inverse of a signed 16.16 matrix. Source
 * dimensions are 1–512 pixels and pivots are signed 16-bit pixels. Return words 8–9,
 * with two pixels of padding around the truncated bounds and a 1 × 1 box if singular.
 * Bounds outside the descriptor range use a clipped window centered toward the pivot. */
static inline void cons32_sprite_affine_box(const int32_t m[4], uint32_t w_px, uint32_t h_px,
                                           int32_t px, int32_t py, uint32_t words[2])
{
    uint32_t determinant[2];
    uint32_t term[2];
    int32_t left = 65536;
    int32_t top = 65536;
    int32_t right = -65536;
    int32_t bottom = -65536;
    uint32_t width;
    uint32_t height;

    cons32_affine_product(m[0], m[3], determinant);
    cons32_affine_product(m[1], m[2], term);
    cons32_affine_subtract(determinant, term);
    if ((determinant[0] | determinant[1]) == 0) {
        words[0] = 0;
        words[1] = 0;
        return;
    }
    int negative = (determinant[1] >> 31) != 0;
    if (negative) {
        cons32_affine_negate(determinant);
    }

    for (int corner = 0; corner < 4; ++corner) {
        int32_t x = ((corner & 1) != 0 ? (int32_t)w_px : 0) - px;
        int32_t y = ((corner & 2) != 0 ? (int32_t)h_px : 0) - py;
        int32_t u = cons32_affine_coordinate(m[3], x, m[1], y, determinant, negative);
        int32_t v = cons32_affine_coordinate(m[0], y, m[2], x, determinant, negative);

        left = u < left ? u : left;
        right = u > right ? u : right;
        top = v < top ? v : top;
        bottom = v > bottom ? v : bottom;
    }
    left = cons32_affine_box_axis(left - 2, right + 2, &width);
    top = cons32_affine_box_axis(top - 2, bottom + 2, &height);
    words[0] = CONS32_PACK_XY(left, top);
    words[1] = CONS32_BOX_SIZE(width, height);
}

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

/* The text console writes CP437 bytes into text RAM at a cursor. It handles '\n' (next line),
 * '\r' (column 0), '\t' (next multiple of 8) and '\b' (one column left, no erase). A character
 * written in the last column moves the cursor to the start of the next line at once. Past the
 * last row the screen scrolls up one row. */
void cons32_console_init(void); /* MODE 1, clear the screen, cursor to 0,0, attribute 0x07 */
void cons32_set_attr(uint8_t attr);
void cons32_putc(int c);
void cons32_puts(const char *s); /* no newline is added */

/* Print writes to the console and returns the number of characters. Formats: %d %u %x %c %s
 * %%, each with an optional '-' or '0' flag and a field width. cons32_print is the same call,
 * and cons32_vprint takes a va_list. */
int Print(const char *fmt, ...);
int cons32_print(const char *fmt, ...);
int cons32_vprint(const char *fmt, va_list ap);

#endif
