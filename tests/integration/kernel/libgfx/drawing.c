#include "probe.h"

static int32_t outlines(void)
{
    OK(gfx_fill(0, 0, 16, 16, 0));
    OK(gfx_clip(1, 1, 10, 10));
    OK(gfx_rect(0, 0, 4, 4, 43));
    CHECK(PIXEL_640(1, 1) == 0 && PIXEL_640(0, 1) == 0 &&
          PIXEL_640(3, 1) == 43 && PIXEL_640(1, 3) == 43);
    OK(gfx_rect(6, 4, 1, 4, 12));
    CHECK(PIXEL_640(6, 4) == 12 && PIXEL_640(6, 7) == 12);
    OK(gfx_rect(5, 9, 3, 1, 10));
    CHECK(PIXEL_640(5, 9) == 10 && PIXEL_640(7, 9) == 10);
    OK(gfx_hline(-1, 2, 3, 11));
    OK(gfx_vline(2, -1, 3, 25));
    CHECK(PIXEL_640(1, 2) == 11 && PIXEL_640(2, 1) == 25 && PIXEL_640(2, 0) == 0);
    return 0;
}

static int32_t line_octants(void)
{
    static const int32_t ends[8][2] = {
        {5, 2}, {2, 5}, {-2, 5}, {-5, 2}, {-5, -2}, {-2, -5}, {2, -5}, {5, -2}
    };
    static const int32_t middle[8][2] = {
        {3, 1}, {1, 3}, {-1, 3}, {-3, 1}, {-3, -1}, {-1, -3}, {1, -3}, {3, -1}
    };
    OK(gfx_clip(0, 0, 640, 480));
    for (uint32_t i = 0; i < 8; ++i) {
        int32_t x = 20 + 14 * (int32_t)i;
        OK(gfx_line(x + ends[i][0], 30 + ends[i][1], x, 30, 41 + i));
        CHECK(PIXEL_640(x + middle[i][0], 30 + middle[i][1]) == 41u + i &&
              PIXEL_640(x + ends[i][0], 30 + ends[i][1]) == 41u + i);
    }
    OK(gfx_line(-3, 3, 35, 3, 49));
    CHECK(PIXEL_640(0, 3) == 49 && PIXEL_640(35, 3) == 49 && PIXEL_640(36, 3) != 49);
    for (uint32_t x = 0; x < 36; ++x) {
        CHECK(PIXEL_640(x, 3) == 49);
    }
    CHECK(gfx_line(-32769, 0, 0, 0, 1) == CONS32_DEVICE_INVALID);
    CHECK(gfx_fill(32767, 32767, 1024, 768, 1) == CONS32_DEVICE_OK);
    return 0;
}

static int32_t overlap(void)
{
    uint32_t y = 60;
    for (uint32_t x = 0; x < 80; ++x) {
        PIXEL_640(x, y) = (uint8_t)x;
    }
    Cons32GfxBlit copy = {0, 0, 0, 60, 5, 60, 72, 1, 0};
    OK(gfx_blit(&copy));
    for (uint32_t x = 0; x < 72; ++x) {
        CHECK(PIXEL_640(x + 5, y) == x);
    }

    copy.source_x = 5;
    copy.destination_x = 0;
    copy.key = 35;
    OK(gfx_blit_key(&copy));
    for (uint32_t x = 0; x < 72; ++x) {
        CHECK(PIXEL_640(x, y) == (x == 35 ? 30 : x));
    }
    return 0;
}

int32_t probe_drawing(void)
{
    OK(gfx_open(CONS32_GFX_DIRECT_640, 0));
    uint32_t rgb;
    OK(gfx_palette_get(92, &rgb));
    uint32_t prior = rgb;
    OK(gfx_palette_set(92, 0x012345u));
    OK(gfx_palette_get(92, &rgb));
    CHECK(rgb == 0x012345u);
    CHECK(gfx_palette_set(92, 0x1000000u) == CONS32_DEVICE_INVALID);
    OK(gfx_palette_get(92, &rgb));
    CHECK(rgb == 0x012345u);
    OK(gfx_palette_set(92, prior));

    int32_t result = outlines();
    if (result) {
        return result;
    }
    result = line_octants();
    if (result) {
        return result;
    }
    result = overlap();
    if (result) {
        return result;
    }
    OK(gfx_close());
    return 0;
}
