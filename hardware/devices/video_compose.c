#include "video_internal.h"

typedef struct {
    int32_t left, top, right, bottom;
} Video_Rect;

static int32_t signed_halfword(uint32_t bits)
{
    return (int32_t)((bits & 0xffff) ^ 0x8000) - 0x8000;
}

static Video_Rect video_rect(uint32_t origin, uint32_t size, int32_t scale)
{
    int32_t left = signed_halfword(origin);
    int32_t top = signed_halfword(origin >> 16);
    return (Video_Rect){
        left,
        top,
        left + scale * (int32_t)(size & 0xffff),
        top + scale * (int32_t)(size >> 16),
    };
}

static Video_Rect intersect(Video_Rect a, Video_Rect b)
{
    return (Video_Rect){
        a.left > b.left ? a.left : b.left,
        a.top > b.top ? a.top : b.top,
        a.right < b.right ? a.right : b.right,
        a.bottom < b.bottom ? a.bottom : b.bottom,
    };
}

static void compose_raster(const uint8_t *state, const uint8_t *raster, uint8_t *rgb,
                           uint32_t pixels)
{
    const uint8_t *palette = state + CONS32_PALETTE_OFFSET;
    for (uint32_t i = 0; i < pixels; i++) {
        video_store_rgb(rgb + 3 * i, palette + 4 * raster[i]);
    }
}

static void compose_scene(const uint8_t *state, const uint8_t *raster, uint8_t *rgb, int32_t width,
                          int32_t height)
{
    uint32_t control = video_read(state, VIDEO_DISPLAY_CONTROL);
    if ((control & 1) == 0) {
        return;
    }

    int32_t scale = (control & 2) != 0 ? 2 : 1;
    Video_Rect scene = video_rect(video_read(state, VIDEO_DISPLAY_ORIGIN),
                                  video_read(state, VIDEO_FRONT_SIZE), scale);
    Video_Rect clip = video_rect(video_read(state, VIDEO_DISPLAY_CLIP_ORIGIN),
                                 video_read(state, VIDEO_DISPLAY_CLIP_SIZE), 1);
    Video_Rect window = intersect(intersect(scene, clip), (Video_Rect){0, 0, width, height});
    uint32_t key = video_read(state, VIDEO_DISPLAY_KEY);
    const uint8_t *front =
        state + CONS32_SCENE_OFFSET + CONS32_SCENE_BYTES * video_read(state, VIDEO_FRONT);
    const uint8_t *palette = state + CONS32_SCENE_PALETTE_OFFSET + VIDEO_PALETTE_BYTES;

    for (int32_t y = window.top; y < window.bottom; y++) {
        const uint8_t *row = front + CONS32_SCENE_STRIDE * ((y - scene.top) / scale);
        for (int32_t x = window.left; x < window.right; x++) {
            int32_t pixel = width * y + x;
            if (raster[pixel] == key) {
                uint8_t index = row[(x - scene.left) / scale];
                video_store_rgb(rgb + 3 * pixel, palette + 4 * index);
            }
        }
    }
}

uint32_t cons32_video_compose(const uint8_t *state, uint8_t *rgb, uint32_t capacity,
                              uint32_t *width, uint32_t *height)
{
    bool hires = video_read(state, VIDEO_RASTER) == 1;
    uint32_t w = hires ? CONS32_HIRES_WIDTH : CONS32_SCREEN_WIDTH;
    uint32_t h = hires ? CONS32_HIRES_HEIGHT : CONS32_SCREEN_HEIGHT;
    if (capacity < 3 * w * h) {
        return 0;
    }

    uint32_t mode = reg_read(state, MODE);
    if (hires || mode != 1) {
        const uint8_t *raster = hires ? state + CONS32_HIRES_OFFSET : state;
        compose_raster(state, raster, rgb, w * h);
        compose_scene(state, raster, rgb, (int32_t)w, (int32_t)h);
    }
    if (!hires && (mode == 1 || mode == 2)) {
        video_draw_text(state, rgb, mode == 1);
    }

    *width = w;
    *height = h;
    return 1;
}
