#include "demo.h"

enum { EMBLEM_BANK = 2 };

static const uint32_t span_masks[9] = {
    0x00000000u, 0x0000000Fu, 0x000000FFu, 0x00000FFFu, 0x0000FFFFu,
    0x000FFFFFu, 0x00FFFFFFu, 0x0FFFFFFFu, 0xFFFFFFFFu,
};

static void paint_span(volatile uint32_t *row, int left, int right, uint32_t color)
{
    uint32_t ink = color * 0x11111111u;
    uint32_t first_mask = ~span_masks[left & 7];
    uint32_t last_mask = span_masks[((right - 1) & 7) + 1];
    volatile uint32_t *start = row + (left & ~7);
    volatile uint32_t *end = row + ((right - 1) & ~7);

    // Each 32-bit word is eight pixels. On one scanline, successive words
    // are eight words apart because the other seven rows of each tile intervene.
    if (start == end) {
        uint32_t mask = first_mask & last_mask;
        *start = (*start & ~mask) | (ink & mask);
        return;
    }
    *start = (*start & ~first_mask) | (ink & first_mask);
    for (start += 8; start < end; start += 8) {
        *start = ink;
    }
    *end = (*end & ~last_mask) | (ink & last_mask);
}

static void paint_ring(volatile uint32_t *row, int distance)
{
    int mid = DEMO_EMBLEM_PIVOT;

    // The two concentric octagons satisfy max(|x|, |y|) < radius
    // and |x| + |y| < radius + corner.
    if (distance < 91) {
        int edge = distance < 42 ? 91 : 132 - distance;
        paint_span(row, mid - edge, mid + edge, 2);
    }
    if (distance < 87) {
        int edge = distance < 40 ? 87 : 126 - distance;
        paint_span(row, mid - edge, mid + edge, 0);
    }
}

static void paint_diagonals(volatile uint32_t *row, int distance, int north)
{
    int mid = DEMO_EMBLEM_PIVOT;
    int width = distance / 3;
    if (width > 78 - distance) {
        width = 78 - distance;
    }
    if (width > 0) {
        paint_span(row, mid - distance - width, mid - distance, north ? 5 : 6);
        paint_span(row, mid - distance, mid - distance + width, north ? 6 : 5);
        paint_span(row, mid + distance - width, mid + distance, north ? 5 : 6);
        paint_span(row, mid + distance, mid + distance + width, north ? 6 : 5);
    }
}

static void paint_cardinals(volatile uint32_t *row, int distance, int north)
{
    int mid = DEMO_EMBLEM_PIVOT;
    int narrow = 24 - distance / 5;
    int wide = 121 - distance * 5;

    if (wide > 0) {
        paint_span(row, mid - wide, mid, north ? 3 : 4);
        paint_span(row, mid, mid + wide, north ? 4 : 3);
    }
    if (narrow > 0) {
        paint_span(row, mid - narrow, mid, north ? 4 : 3);
        paint_span(row, mid, mid + narrow, north ? 3 : 4);
    }
}

static void load_compass_tiles(void)
{
    volatile uint32_t *tiles = (volatile uint32_t *)CONS32_TILE_RAM + 8 * DEMO_EMBLEM_BASE;
    int mid = DEMO_EMBLEM_PIVOT;

    // The demo starts from reset, where every tile pixel is transparent.
    for (int y = 0; y < DEMO_EMBLEM_SIZE; ++y) {
        volatile uint32_t *row = tiles + ((y & ~7) << 5) + (y & 7);
        int north = y < mid;
        int distance = north ? mid - 1 - y : y - mid;

        paint_ring(row, distance);
        paint_diagonals(row, distance, north);
        paint_cardinals(row, distance, north);
        if (distance < 20) {
            int edge = distance < 9 ? 20 : 28 - distance;
            paint_span(row, mid - edge, mid + edge, 2);
        }
        if (distance < 8) {
            paint_span(row, mid - 8, mid + 8, 1);
        }
    }
}

void demo_load_emblem(void)
{
    volatile uint32_t *palette = CONS32_SCENE_PALETTE + 16 * EMBLEM_BANK;
    volatile uint32_t *sprite = CONS32_SPRITE(0);

    palette[1] = 0xF0D040;
    palette[2] = 0x334667;
    palette[3] = 0xFFE9A3;
    palette[4] = 0xB45A36;
    palette[5] = 0xF3BA62;
    palette[6] = 0x845074;

    load_compass_tiles();
    sprite[0] = CONS32_PACK_XY(DEMO_SCENE_WIDTH / 2, DEMO_SCENE_HEIGHT / 2);
    sprite[1] = CONS32_PACK_XY(DEMO_EMBLEM_PIVOT, DEMO_EMBLEM_PIVOT);
    sprite[2] = CONS32_SPRITE_SIZE(DEMO_EMBLEM_BASE, DEMO_EMBLEM_TILES, DEMO_EMBLEM_TILES);
    sprite[3] = CONS32_SPRITE_CTRL(1, 1, 0, 0, 1, EMBLEM_BANK);
}
