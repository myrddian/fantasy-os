#include "internal.h"

/* The session's logic mode on the CPU paths (spec/abi/libgfx-v1.md#blitter-v2). The Blitter
 * combines each written byte with the old one through the same 2-bit function, so a call gives
 * the same bytes whichever path draws it. The function is bitwise, so it serves a byte or a word
 * of four bytes alike. */
uint32_t gfx_logic(uint32_t old, uint32_t incoming)
{
    switch (gfx_state.logic) {
    case CONS32_GFX_XOR:
        return old ^ incoming;
    case CONS32_GFX_AND:
        return old & incoming;
    case CONS32_GFX_OR:
        return old | incoming;
    }
    return incoming;
}

/* Writes one byte in the session's mode: a store in replace, a read-modify-write otherwise. */
void gfx_plot(uint32_t address, uint32_t value)
{
    volatile uint8_t *pixel = (volatile uint8_t *)address;
    if (gfx_state.logic == CONS32_GFX_REPLACE) {
        *pixel = (uint8_t)value;
        return;
    }
    *pixel = (uint8_t)gfx_logic(*pixel, value);
}

/* Applies `op` (^=, &= or |=) with word to the words from pixels to end, eight a pass: a loop
 * pass costs about as much as several stores, so unrolling it is most of the speed. */
#define WORDS_LOGIC(op)                                                                          \
    do {                                                                                         \
        for (; end - pixels >= 8; pixels += 8) {                                                 \
            pixels[0] op word;                                                                   \
            pixels[1] op word;                                                                   \
            pixels[2] op word;                                                                   \
            pixels[3] op word;                                                                   \
            pixels[4] op word;                                                                   \
            pixels[5] op word;                                                                   \
            pixels[6] op word;                                                                   \
            pixels[7] op word;                                                                   \
        }                                                                                        \
        for (; pixels != end; ++pixels) {                                                        \
            *pixels op word;                                                                     \
        }                                                                                        \
    } while (0)

/* Whole words of a span in a logic mode, with the mode chosen once for the run. */
static void words_logic(volatile uint32_t *pixels, uint32_t count, uint32_t word)
{
    volatile uint32_t *end = pixels + count;
    switch (gfx_state.logic) {
    case CONS32_GFX_XOR:
        WORDS_LOGIC(^=);
        return;
    case CONS32_GFX_AND:
        WORDS_LOGIC(&=);
        return;
    case CONS32_GFX_OR:
        WORDS_LOGIC(|=);
        return;
    }
    WORDS_LOGIC(=);
}

/* A span in a logic mode: bytes to a word boundary, then whole words, then the tail. */
void gfx_span_logic(uint32_t address, uint32_t width, uint32_t color)
{
    while (width && (address & 3u)) {
        gfx_plot(address++, color);
        --width;
    }
    uint32_t words = width / 4u;
    words_logic((volatile uint32_t *)address, words, color * 0x01010101u);
    address += 4u * words;
    width -= 4u * words;
    while (width) {
        gfx_plot(address++, color);
        --width;
    }
}
