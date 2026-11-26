#ifndef CONS32_PLATFORM_H
#define CONS32_PLATFORM_H

/* The CONS-32 platform: device registers and windows (spec/devices/mmio-v1.md and mmio-v2.md),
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

/* Audio voice n (0 to 7): frequency in Hz and volume. */
#define CONS32_VOICE_FREQUENCY(n) ((volatile uint32_t *)(0xF0053000 + 8 * (n)))
#define CONS32_VOICE_VOLUME(n) ((volatile uint32_t *)(0xF0053004 + 8 * (n)))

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

/* Interrupt controller (v2). */
#define CONS32_IRQ_PENDING ((volatile uint32_t *)0xF005A000)
#define CONS32_IRQ_ENABLE ((volatile uint32_t *)0xF005A004)
#define CONS32_IRQ_ACK ((volatile uint32_t *)0xF005A008)

#define CONS32_TEXT_COLUMNS 80
#define CONS32_TEXT_ROWS 30

/* The heap. start.c sets it up from the layout symbol __heap_start up to 00BFFFFF. */
void cons32_heap_init(void *start, void *end);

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
