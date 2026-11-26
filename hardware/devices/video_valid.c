#include "video_internal.h"

#define VIDEO_MAX_RENDER_EDGES                                                                     \
    VIDEO_RENDER_EDGE_COUNT(2 * CONS32_SCENE_STRIDE * CONS32_SCREEN_HEIGHT, CONS32_SPRITE_BUDGET)

_Static_assert(VIDEO_MAX_RENDER_EDGES < VIDEO_CLOCK_HZ / VIDEO_REFRESH_HZ,
               "The longest render must fit inside the shortest vertical blank interval");

static bool scene_size_valid(uint32_t value)
{
    uint32_t width = value & 0xffff;
    uint32_t height = value >> 16;
    return width >= 1 && width <= CONS32_SCENE_STRIDE && height >= 1 &&
           height <= CONS32_SCREEN_HEIGHT;
}

static bool background_control_valid(uint32_t value, bool bg1)
{
    const uint32_t affine = UINT32_C(1) << 12;
    const uint32_t wrap = UINT32_C(1) << 13;
    uint32_t allowed = UINT32_C(0x7f7);
    if (bg1) {
        allowed |= affine | wrap;
    }
    return (value & ~allowed) == 0 && (value & 0x30) != 0x30 && (value & 0xc0) != 0xc0 &&
           ((value & wrap) == 0 || (value & affine) != 0);
}

static bool sprite_result_valid(uint32_t value)
{
    uint32_t drawn = value & 0xff;
    uint32_t dropped = (value >> 16) & 0xff;
    return (value & UINT32_C(0xff00ff00)) == 0 && drawn + dropped <= 128;
}

bool video_word_valid(enum video_word word, uint32_t value)
{
    switch (word) {
    case VIDEO_RASTER:
    case VIDEO_FRONT:
    case VIDEO_DROPPED:
        return value <= 1;
    case VIDEO_SCENE_SIZE:
    case VIDEO_BACK_SIZE:
    case VIDEO_FRONT_SIZE:
        return scene_size_valid(value);
    case VIDEO_BACKDROP:
    case VIDEO_PRESENT_KEY:
    case VIDEO_DISPLAY_KEY:
        return value <= 255;
    case VIDEO_BG0_CONTROL:
    case VIDEO_BG1_CONTROL:
        return background_control_valid(value, word == VIDEO_BG1_CONTROL);
    case VIDEO_PRESENT_CONTROL:
    case VIDEO_DISPLAY_CONTROL:
        return value <= 3;
    case VIDEO_STATE:
        return value <= VIDEO_READY;
    case VIDEO_ACCUMULATOR:
        return value < VIDEO_CLOCK_HZ;
    case VIDEO_REMAINING:
        return value <= VIDEO_MAX_RENDER_EDGES;
    case VIDEO_RENDER_EDGES:
        return value == 0 || (value >= VIDEO_RENDER_SETUP_EDGES && value <= VIDEO_MAX_RENDER_EDGES);
    case VIDEO_SPRITE_RESULT:
        return sprite_result_valid(value);
    case VIDEO_SPRITE_SAMPLES:
        return value <= CONS32_SPRITE_BUDGET;
    case VIDEO_BG0_SCROLL:
    case VIDEO_BG1_SCROLL:
    case VIDEO_BG1_PA:
    case VIDEO_BG1_PB:
    case VIDEO_BG1_PC:
    case VIDEO_BG1_PD:
    case VIDEO_BG1_REF_X:
    case VIDEO_BG1_REF_Y:
    case VIDEO_PRESENT_ORIGIN:
    case VIDEO_CLIP_ORIGIN:
    case VIDEO_CLIP_SIZE:
    case VIDEO_DISPLAY_ORIGIN:
    case VIDEO_DISPLAY_CLIP_ORIGIN:
    case VIDEO_DISPLAY_CLIP_SIZE:
    case VIDEO_FRAME:
    case VIDEO_PUBLISHED:
        return true;
    }
    return value == 0;
}

uint32_t video_valid(const uint8_t *state)
{
    for (uint32_t index = 0; index < CONS32_VIDEO_WORDS; index++) {
        enum video_word word = (enum video_word)index;
        if (!video_word_valid(word, video_read(state, word))) {
            return 0;
        }
    }
    uint32_t remaining = video_read(state, VIDEO_REMAINING);
    if (video_read(state, VIDEO_STATE) == VIDEO_BUSY) {
        return remaining != 0 && remaining <= video_read(state, VIDEO_RENDER_EDGES);
    }
    return remaining == 0;
}
