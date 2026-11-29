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

/* A span in a logic mode: bytes to a word boundary, then whole words, then the tail. */
void gfx_span_logic(uint32_t address, uint32_t width, uint32_t color)
{
    while (width && (address & 3u)) {
        gfx_plot(address++, color);
        --width;
    }
    uint32_t word = color * 0x01010101u;
    while (width >= 4u) {
        volatile uint32_t *pixels = (volatile uint32_t *)address;
        *pixels = gfx_logic(*pixels, word);
        address += 4u;
        width -= 4u;
    }
    while (width) {
        gfx_plot(address++, color);
        --width;
    }
}
