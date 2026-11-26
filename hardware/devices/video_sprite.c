#include "video_internal.h"

static Video_Box plain_box(const uint8_t *descriptor)
{
    uint32_t position = le_read(descriptor);
    uint32_t pivot = le_read(descriptor + 4);
    uint32_t source = le_read(descriptor + 8);
    int32_t left = video_signed_halfword(position) - video_signed_halfword(pivot);
    int32_t top = video_signed_halfword(position >> 16) - video_signed_halfword(pivot >> 16);
    int32_t width = 8 * (1 + (int32_t)((source >> 16) & 0x3f));
    int32_t height = 8 * (1 + (int32_t)((source >> 24) & 0x3f));
    return (Video_Box){left, top, left + width, top + height};
}

static bool plain_enabled(uint32_t control)
{
    return (control & (VIDEO_SPRITE_ENABLE | VIDEO_SPRITE_AFFINE)) == VIDEO_SPRITE_ENABLE;
}

uint32_t video_sprite_box(const uint8_t *descriptor, uint32_t scene_size, Video_Box *clipped)
{
    *clipped = (Video_Box){0};
    if (!plain_enabled(le_read(descriptor + 12))) {
        return 0;
    }

    Video_Box viewport = {0, 0, (int32_t)(scene_size & 0xffff), (int32_t)(scene_size >> 16)};
    Video_Box box = video_intersect(plain_box(descriptor), viewport);
    if (box.left >= box.right || box.top >= box.bottom) {
        return 0;
    }
    *clipped = box;
    return (uint32_t)(box.right - box.left) * (uint32_t)(box.bottom - box.top);
}

uint32_t video_sprite_sample(const uint8_t *state, const uint8_t *descriptor, int32_t dx,
                             int32_t dy)
{
    uint32_t control = le_read(descriptor + 12);
    if (!plain_enabled(control)) {
        return 0;
    }
    Video_Box box = plain_box(descriptor);
    if (dx < box.left || dx >= box.right || dy < box.top || dy >= box.bottom) {
        return 0;
    }

    uint32_t x = (uint32_t)(dx - box.left);
    uint32_t y = (uint32_t)(dy - box.top);
    uint32_t width = (uint32_t)(box.right - box.left);
    uint32_t height = (uint32_t)(box.bottom - box.top);
    if (control & 4u) {
        x = width - 1 - x;
    }
    if (control & 8u) {
        y = height - 1 - y;
    }

    uint32_t tile = (le_read(descriptor + 8) & 0x1fff) + (y / 8) * (width / 8) + x / 8;
    uint32_t nibble = video_tile_pixel(state, tile, x % 8, y % 8);
    return nibble == 0 ? 0 : 16 * ((control >> 8) & 0xf) + nibble;
}
