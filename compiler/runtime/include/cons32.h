#ifndef CONS32_PLATFORM_H
#define CONS32_PLATFORM_H

/* The CONS-32 platform: device registers and windows (spec/devices/mmio-v3.md),
 * the text console and the Print helper. Plain C: every register is a volatile pointer. */

#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>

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
