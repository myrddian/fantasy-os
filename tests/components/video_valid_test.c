#include "video_test.h"

#include "../../hardware/devices/video_internal.h"

#include <assert.h>
#include <stdlib.h>

static void video_valid_rejects_render_state(uint8_t *state)
{
    static const struct {
        enum video_word word;
        uint32_t value;
    } invalid[] = {
        {VIDEO_STATE, 3},
        {VIDEO_STATE, VIDEO_BUSY},
        {VIDEO_REMAINING, 5},
        {VIDEO_RENDER_EDGES, 200000},
        {VIDEO_RENDER_EDGES, 100},
        {VIDEO_ACCUMULATOR, 16000000},
        {VIDEO_FRONT, 2},
        {VIDEO_SPRITE_RESULT, 100 | (29 << 16)},
        {VIDEO_SPRITE_SAMPLES, 393217},
        {VIDEO_BACK_SIZE, 0},
        {VIDEO_DISPLAY_KEY, 256},
        {VIDEO_BG0_CONTROL, 1 << 12},
        {(enum video_word)40, 1},
        {VIDEO_DROPPED, 2},
    };

    assert(cons32_devices_valid(state) == 1);
    for (size_t i = 0; i < sizeof(invalid) / sizeof(invalid[0]); i++) {
        enum video_word word = invalid[i].word;
        uint32_t previous = video_read(state, word);
        video_write(state, word, invalid[i].value);
        assert(cons32_devices_valid(state) == 0);
        video_write(state, word, previous);
    }

    video_write(state, VIDEO_RENDER_EDGES, 512);
    video_write(state, VIDEO_STATE, VIDEO_BUSY);
    video_write(state, VIDEO_REMAINING, 512);
    assert(cons32_devices_valid(state) == 1);
    video_write(state, VIDEO_REMAINING, 513);
    assert(cons32_devices_valid(state) == 0);
    video_write(state, VIDEO_STATE, VIDEO_READY);
    assert(cons32_devices_valid(state) == 0);
    video_write(state, VIDEO_REMAINING, 0);
    assert(cons32_devices_valid(state) == 1);
}

static void video_valid_accepts_any_vram(uint8_t *state)
{
    uint32_t random = 0x62d07fb1;
    for (uint32_t i = CONS32_HIRES_OFFSET; i < CONS32_DEVICE_BYTES; i++) {
        random = random * UINT32_C(1664525) + UINT32_C(1013904223);
        state[i] = (uint8_t)(random >> 24);
    }
    assert(cons32_devices_valid(state) == 1);
}

void test_video_valid(void)
{
    uint8_t *state = calloc(CONS32_DEVICE_BYTES, 1);
    assert(state != NULL);
    cons32_devices_reset(state, CONS32_RAM_BYTES);
    video_valid_rejects_render_state(state);
    video_valid_accepts_any_vram(state);
    free(state);
}
