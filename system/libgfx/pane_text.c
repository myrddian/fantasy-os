#include "internal.h"

/* The pane backend's text (spec/abi/libgfx-v2.md): each glyph's rows come from Font RAM and the
 * CPU writes them into the surface, so a pane session needs no atlas in graphics scratch. As on
 * the hardware paths, an opaque background is one fill of the clipped text box, and then the
 * glyphs' set bits are written in the foreground, both in the session's logic mode. */

#define GLYPH_WIDTH 8u
#define GLYPH_HEIGHT 16u
#define GLYPH_LIMIT 128u

/* The set bits of glyph `glyph` drawn at column `left`, within the clipped box. */
static void draw_glyph(uint32_t glyph, int32_t left, int32_t top, const GfxBox *box, uint32_t color)
{
    int32_t right = left + (int32_t)GLYPH_WIDTH;
    int32_t from = box->left > left ? box->left : left;
    int32_t to = box->right < right ? box->right : right;
    for (int32_t y = box->top; y < box->bottom; ++y) {
        uint32_t bits = CONS32_FONT_RAM[glyph * GLYPH_HEIGHT + (uint32_t)(y - top)];
        for (int32_t x = from; x < to; ++x) {
            if ((bits >> (7u - (uint32_t)(x - left))) & 1u) {
                gfx_plot(gfx_pixel_address(x, y), color);
            }
        }
    }
}

Cons32DeviceStatus gfx_pane_text(int32_t x, int32_t y, const uint8_t *glyphs, uint32_t length,
                                 uint32_t color, uint32_t background)
{
    if (!gfx_coordinates(x, y) || length > GLYPH_LIMIT || color > 255u ||
        background > CONS32_GFX_TRANSPARENT) {
        return CONS32_DEVICE_INVALID;
    }
    Cons32DeviceStatus status = gfx_idle();
    if (status != CONS32_DEVICE_OK) {
        return status;
    }

    GfxBox text = gfx_box(x, y, length * GLYPH_WIDTH, GLYPH_HEIGHT);
    GfxBox clipped = gfx_intersect(&text, &gfx_state.clip);
    if (gfx_empty(&clipped)) {
        return CONS32_DEVICE_OK;
    }
    if (background != CONS32_GFX_TRANSPARENT) {
        gfx_pane_fill(&clipped, background);
    }
    for (uint32_t i = 0; i < length; ++i) {
        int32_t left = x + (int32_t)(i * GLYPH_WIDTH);
        if (left + (int32_t)GLYPH_WIDTH > clipped.left && left < clipped.right) {
            draw_glyph(glyphs[i], left, y, &clipped, color);
        }
    }
    gfx_pane_mark(&clipped);
    return CONS32_DEVICE_OK;
}
