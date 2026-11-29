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
    uint8_t mode;
} VideoBlit;

#define VIDEO_BLIT_MIN_EDGES UINT32_C(42)
/* A full 1024 x 768 copy in a logic mode: T = 3 x 393,216 half-word transfers, so
 * 32 + 8 x 768 + 2 x T edges. */
#define VIDEO_BLIT_MAX_EDGES UINT32_C(2365472)
/* BLIT_MODE bits: logic 1:0, expansion background 15:8, background transparent 16. */
#define VIDEO_BLIT_MODE_MASK UINT32_C(0x1ff03)
#define VIDEO_BLIT_LOGIC_REPLACE 0
#define VIDEO_BLIT_LOGIC_XOR 1
#define VIDEO_BLIT_LOGIC_AND 2
#define VIDEO_BLIT_LOGIC_OR 3

static inline bool video_blit_busy(const uint8_t *state)
{
    return video_extension_read(state, VIDEO_BLIT_REMAINING) != 0;
}

bool video_blit_operand_fits(VideoBlitOperand operand, uint32_t width, uint32_t height);
bool video_blit_overlap(const VideoBlit *blit);
enum video_blit_result video_blit_resolve(const uint8_t *state, VideoBlit *blit);
uint32_t video_blit_cost(const VideoBlit *blit);
/* The logic stage: the byte to write, from the byte already there and the incoming one. */
uint8_t video_blit_logic(uint32_t mode, uint8_t old, uint8_t incoming);
/* Writes one row through the logic stage, in the order that keeps an overlapping move exact. */
void video_blit_logic_row(const VideoBlit *blit, uint8_t *destination, const uint8_t *source,
                          bool reverse);
uint64_t video_blit_start(uint8_t *state, uint32_t value);
void video_blit_tick(uint8_t *state);

#endif
