#ifndef CONS32_VIDEO_BLIT_H
#define CONS32_VIDEO_BLIT_H

#include "video_extension_internal.h"

enum video_blit_operation {
    VIDEO_BLIT_COPY = 1,
    VIDEO_BLIT_FILL,
    VIDEO_BLIT_COLOR_KEY,
};

enum video_blit_result {
    VIDEO_BLIT_ACCEPTED,
    VIDEO_BLIT_ENGINE_BUSY,
    VIDEO_BLIT_RENDER_BUSY,
    VIDEO_BLIT_INVALID_SURFACE,
    VIDEO_BLIT_INVALID_GEOMETRY,
    VIDEO_BLIT_INVALID_OVERLAP,
    VIDEO_BLIT_DESTINATION_SEALED,
};

typedef struct {
    enum video_surface surface;
    uint32_t offset;
    uint32_t stride;
} VideoBlitOperand;

typedef struct {
    VideoBlitOperand source;
    VideoBlitOperand destination;
    uint32_t width;
    uint32_t height;
    enum video_blit_operation operation;
    uint8_t color;
} VideoBlit;

#define VIDEO_BLIT_MIN_EDGES UINT32_C(42)
#define VIDEO_BLIT_MAX_EDGES UINT32_C(1579040)

static inline bool video_blit_busy(const uint8_t *state)
{
    return video_extension_read(state, VIDEO_BLIT_REMAINING) != 0;
}

bool video_blit_operand_fits(VideoBlitOperand operand, uint32_t width, uint32_t height);
bool video_blit_overlap(const VideoBlit *blit);
enum video_blit_result video_blit_resolve(const uint8_t *state, VideoBlit *blit);
uint32_t video_blit_cost(const VideoBlit *blit);
uint64_t video_blit_start(uint8_t *state, uint32_t value);
void video_blit_tick(uint8_t *state);

#endif
