#include "video_internal.h"

enum video_access { UNMAPPED, READ_ONLY, READ_WRITE };

typedef struct {
    enum video_word word;
    enum video_access access;
} VideoRegister;

static const VideoRegister registers[0x100 / 4] = {
    [0x000 / 4] = {VIDEO_STATE, READ_ONLY},
    [0x008 / 4] = {VIDEO_FRAME, READ_ONLY},
    [0x00c / 4] = {VIDEO_PUBLISHED, READ_ONLY},
    [0x010 / 4] = {VIDEO_RASTER, READ_WRITE},
    [0x014 / 4] = {VIDEO_SCENE_SIZE, READ_WRITE},
    [0x018 / 4] = {VIDEO_BACKDROP, READ_WRITE},
    [0x01c / 4] = {VIDEO_SPRITE_RESULT, READ_ONLY},
    [0x020 / 4] = {VIDEO_SPRITE_SAMPLES, READ_ONLY},
    [0x024 / 4] = {VIDEO_RENDER_EDGES, READ_ONLY},
    [0x040 / 4] = {VIDEO_BG0_CONTROL, READ_WRITE},
    [0x044 / 4] = {VIDEO_BG0_SCROLL, READ_WRITE},
    [0x060 / 4] = {VIDEO_BG1_CONTROL, READ_WRITE},
    [0x064 / 4] = {VIDEO_BG1_SCROLL, READ_WRITE},
    [0x068 / 4] = {VIDEO_BG1_PA, READ_WRITE},
    [0x06c / 4] = {VIDEO_BG1_PB, READ_WRITE},
    [0x070 / 4] = {VIDEO_BG1_PC, READ_WRITE},
    [0x074 / 4] = {VIDEO_BG1_PD, READ_WRITE},
    [0x078 / 4] = {VIDEO_BG1_REF_X, READ_WRITE},
    [0x07c / 4] = {VIDEO_BG1_REF_Y, READ_WRITE},
    [0x080 / 4] = {VIDEO_PRESENT_CONTROL, READ_WRITE},
    [0x084 / 4] = {VIDEO_PRESENT_ORIGIN, READ_WRITE},
    [0x088 / 4] = {VIDEO_CLIP_ORIGIN, READ_WRITE},
    [0x08c / 4] = {VIDEO_CLIP_SIZE, READ_WRITE},
    [0x090 / 4] = {VIDEO_PRESENT_KEY, READ_WRITE},
};

static VideoRegister decode(uint32_t offset)
{
    if ((offset & 3u) || offset >= 0x100) {
        return (VideoRegister){0};
    }
    return registers[offset / 4];
}

uint32_t cons32_video_peek(const uint8_t *state, uint32_t offset, uint32_t *value)
{
    VideoRegister reg = decode(offset);
    if (reg.access == UNMAPPED) {
        return 0;
    }
    *value = video_read(state, reg.word);
    if (reg.word == VIDEO_STATE) {
        *value |= video_read(state, VIDEO_DROPPED) << 2;
    }
    return 1;
}

uint64_t video_submit(uint8_t *state)
{
    if (video_read(state, VIDEO_STATE) != 0) {
        return BUS_FAILURE;
    }

    /* Provisional duration until the scene scheduler and renderer are connected. */
    video_write(state, VIDEO_STATE, 1);
    video_write(state, VIDEO_REMAINING, 512);
    video_write(state, VIDEO_RENDER_EDGES, 512);
    return CONS32_BUS_READY;
}

uint64_t video_register_access(uint8_t *state, uint32_t offset, bool write, uint32_t data)
{
    if (!write) {
        uint32_t value;
        if (!cons32_video_peek(state, offset, &value)) {
            return BUS_FAILURE;
        }
        return CONS32_BUS_READY | value;
    }
    if (offset == 4) {
        return data == 1 ? video_submit(state) : BUS_FAILURE;
    }

    VideoRegister reg = decode(offset);
    if (reg.access != READ_WRITE || !video_word_valid(reg.word, data)) {
        return BUS_FAILURE;
    }
    video_write(state, reg.word, data);
    return CONS32_BUS_READY;
}
