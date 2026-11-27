#ifndef CONS32_VIDEO_COPPER_TEST_H
#define CONS32_VIDEO_COPPER_TEST_H

#include "video_test.h"

#include <assert.h>

#define COPPER_SCENE_SELECT UINT32_C(0xf005c094)
#define COPPER_SCENE_STATUS UINT32_C(0xf005c098)
#define COPPER_DISPLAY_SELECT UINT32_C(0xf005c09c)
#define COPPER_DISPLAY_STATUS UINT32_C(0xf005c0a0)
#define COPPER_SCENE_BANK UINT32_C(0xf0254000)
#define COPPER_DISPLAY_BANK UINT32_C(0xf0258000)
#define COPPER_BANK_SIZE UINT32_C(8192)

static inline void copper_write(uint8_t *state, uint32_t address, uint32_t value)
{
    assert(vwrite(state, address, value) == CONS32_BUS_READY);
}

static inline void copper_move(uint8_t *state, uint32_t bank, uint32_t entry, uint32_t line,
                               uint32_t target, uint32_t value)
{
    copper_write(state, bank + 8 * entry, 0x80000000 | (target << 10) | line);
    copper_write(state, bank + 8 * entry + 4, value);
}

static inline void copper_word(uint8_t *state, uint32_t address, uint32_t expected)
{
    assert(vread(state, address) == (CONS32_BUS_READY | expected));
}

static inline void copper_tick(uint8_t *state, uint32_t count)
{
    for (uint32_t i = 0; i < count; i++) {
        cons32_devices_tick(state);
    }
}

static inline void copper_compose(const uint8_t *state, uint8_t *pixels, uint32_t width,
                                  uint32_t height)
{
    uint32_t actual_width, actual_height;
    assert(cons32_video_compose(state, pixels, 3 * width * height, &actual_width, &actual_height));
    assert(actual_width == width && actual_height == height);
}

static inline void copper_rgb(const uint8_t *pixels, uint32_t width, uint32_t x, uint32_t y,
                              uint32_t expected)
{
    const uint8_t *pixel = pixels + 3 * (width * y + x);
    uint32_t rgb = (uint32_t)pixel[0] << 16 | (uint32_t)pixel[1] << 8 | pixel[2];
    assert(rgb == expected);
}

#endif
