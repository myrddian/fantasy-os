/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_VIDEO_INTERNAL_H
#define CONS32_VIDEO_INTERNAL_H

#include "video_copper.h"

#define VIDEO_CLOCK_HZ UINT32_C(16000000)
#define VIDEO_REFRESH_HZ UINT32_C(60)
#define VIDEO_RENDER_SETUP_EDGES UINT32_C(512)
#define VIDEO_RENDER_EDGE_COUNT(background_samples, sprite_samples)                                \
    (VIDEO_RENDER_SETUP_EDGES + ((background_samples) + UINT64_C(7)) / 8 +                         \
     ((sprite_samples) + UINT64_C(3)) / 4)
#define VIDEO_PALETTE_BYTES UINT32_C(1024)
#define VIDEO_SPRITE_COUNT UINT32_C(128)
#define VIDEO_SPRITE_BYTES UINT32_C(64)
#define VIDEO_SPRITE_ENABLE UINT32_C(1)
#define VIDEO_SPRITE_AFFINE UINT32_C(2)

typedef struct {
    int32_t left, top, right, bottom;
} Video_Box;

typedef struct {
    uint32_t accepted_count;
    uint32_t drawn, dropped, samples;
    uint8_t accepted[16];
} Sprite_Plan;

enum video_render_state { VIDEO_IDLE, VIDEO_BUSY, VIDEO_READY };

enum video_word {
    VIDEO_RASTER = 0,
    VIDEO_SCENE_SIZE,
    VIDEO_BACKDROP,
    VIDEO_BG0_CONTROL,
    VIDEO_BG0_SCROLL,
    VIDEO_BG1_CONTROL,
    VIDEO_BG1_SCROLL,
    VIDEO_BG1_PA,
    VIDEO_BG1_PB,
    VIDEO_BG1_PC,
    VIDEO_BG1_PD,
    VIDEO_BG1_REF_X,
    VIDEO_BG1_REF_Y,
    VIDEO_PRESENT_CONTROL,
    VIDEO_PRESENT_ORIGIN,
    VIDEO_CLIP_ORIGIN,
    VIDEO_CLIP_SIZE,
    VIDEO_PRESENT_KEY,
    VIDEO_DISPLAY_CONTROL,
    VIDEO_DISPLAY_ORIGIN,
    VIDEO_DISPLAY_CLIP_ORIGIN,
    VIDEO_DISPLAY_CLIP_SIZE,
    VIDEO_DISPLAY_KEY,
    VIDEO_STATE,
    VIDEO_REMAINING,
    VIDEO_ACCUMULATOR,
    VIDEO_FRAME,
    VIDEO_PUBLISHED,
    VIDEO_FRONT,
    VIDEO_SPRITE_RESULT,
    VIDEO_SPRITE_SAMPLES,
    VIDEO_RENDER_EDGES,
    VIDEO_BACK_SIZE,
    VIDEO_FRONT_SIZE,
    VIDEO_DROPPED,
    VIDEO_GLYPH_CONTROL,
    VIDEO_GLYPH_FONT,
    VIDEO_GLYPH_ORIGIN,
    VIDEO_DISPLAY_GLYPH_CONTROL,
    VIDEO_DISPLAY_GLYPH_FONT,
    VIDEO_DISPLAY_GLYPH_ORIGIN,
    VIDEO_BLIT_MODE,
    VIDEO_BLIT_END_XY,
    VIDEO_BLIT_QUEUE,
    VIDEO_BLIT_QUEUE_CONTROL,
    VIDEO_BLIT_QUEUE_STATUS,
    /* The address of the descriptor the queue reads next, or is reading, or 0. */
    VIDEO_BLIT_QUEUE_NEXT,
    /* Edges of the descriptor fetch completed, 0-47, and the 12-word descriptor buffer. */
    VIDEO_BLIT_QUEUE_FETCH,
    VIDEO_BLIT_QUEUE_BUFFER,
};

/* The buffer occupies VIDEO_BLIT_QUEUE_BUFFER and the 11 words after it. */
#define VIDEO_BLIT_QUEUE_BUFFER_WORDS UINT32_C(12)

/* The glyph plane as the scanout sees it for one frame, from the display copies. */
typedef struct {
    const uint8_t *map;
    const uint8_t *glyphs;
    uint32_t font;
    uint32_t cell_width, cell_height, glyph_bytes;
    uint32_t columns, rows;
    int32_t origin_x, origin_y;
} VideoGlyphFrame;

static inline int32_t video_signed_halfword(uint32_t bits)
{
    return (int32_t)((bits & 0xffff) ^ 0x8000) - 0x8000;
}

static inline int64_t video_signed_word(uint32_t bits)
{
    return (int64_t)(bits ^ UINT32_C(0x80000000)) - INT64_C(0x80000000);
}

static inline Video_Box video_intersect(Video_Box a, Video_Box b)
{
    return (Video_Box){
        a.left > b.left ? a.left : b.left,
        a.top > b.top ? a.top : b.top,
        a.right < b.right ? a.right : b.right,
        a.bottom < b.bottom ? a.bottom : b.bottom,
    };
}

static inline uint32_t video_read(const uint8_t *state, enum video_word word)
{
    return le_read(state + CONS32_VIDEO_OFFSET + 4 * word);
}

static inline void video_write(uint8_t *state, enum video_word word, uint32_t value)
{
    le_write(state + CONS32_VIDEO_OFFSET + 4 * word, value);
}

static inline void video_store_rgb(uint8_t *rgb, const uint8_t *entry)
{
    rgb[0] = entry[2];
    rgb[1] = entry[1];
    rgb[2] = entry[0];
}

void video_draw_text(const uint8_t *state, uint8_t *rgb, bool opaque);
void video_reset(uint8_t *state);
void video_tick(uint8_t *state);
uint32_t video_render_edges(uint32_t background_samples, uint32_t sprite_samples);
bool video_word_valid(enum video_word word, uint32_t value);
bool video_register_mapped(const uint8_t *state, uint32_t offset);
uint64_t video_register_access(uint8_t *state, uint32_t offset, bool write, uint32_t data);
uint64_t video_submit(uint8_t *state);
void video_plan_sprites(const uint8_t *state, uint32_t scene_size, Sprite_Plan *plan);
void video_render(uint8_t *state, const Sprite_Plan *plan);
uint32_t video_valid(const uint8_t *state);
/* The effective selection and result of the Display (or scene) Copper, against its bank. */
bool video_copper_state_valid(const uint8_t *state, bool display, bool check_bank);
/* The vertical-blank latch of the presentation registers, glyph registers, region table and
 * scene palette. The Display Copper selection is latched separately. */
void video_display_latch(uint8_t *state);

/* The register page F005C100-F005C1FF, peripherals v11. */
#define VIDEO_PAGE2_BASE UINT32_C(0x100)
#define VIDEO_PAGE2_END UINT32_C(0x200)
bool video_page2_register(uint32_t offset);
bool video_page2_mapped(uint32_t offset);
bool video_page2_peek(const uint8_t *state, uint32_t offset, uint32_t *value);
/* The V1 register read behind cons32_video_peek; a V2 machine reaches it for the kept offsets. */
uint32_t video_peek_v1(const uint8_t *state, uint32_t offset, uint32_t *value);
uint64_t video_page2_write(uint8_t *state, uint32_t offset, uint32_t value);

bool video_glyph_register(uint32_t offset);
bool video_glyph_control_valid(uint32_t value);
uint32_t video_glyph_peek(const uint8_t *state, uint32_t offset);
uint64_t video_glyph_write(uint8_t *state, uint32_t offset, uint32_t value);
void video_glyph_vblank(uint8_t *state);
/* The display copies of GLYPH_CONTROL, GLYPH_FONT and GLYPH_ORIGIN, in that order. */
void video_glyph_display_words(const uint8_t *state, uint32_t words[3]);
/* Returns false, and leaves the frame unset, while words[0] disables the plane. */
bool video_glyph_frame_from(const uint8_t *state, const uint32_t words[3], VideoGlyphFrame *frame);
void video_glyph_compose_row(const VideoGlyphFrame *frame, const uint8_t *palette, uint8_t *rgb,
                             int32_t y, uint32_t width);

/* Tile pixel coordinates are 0–7 on each axis. */
uint32_t video_tile_pixel(const uint8_t *state, uint32_t tile, uint32_t x, uint32_t y);
int64_t video_floor_div17(int64_t value);
/* The modulus must be positive. */
uint32_t video_mod(int64_t value, uint32_t modulus);
uint32_t video_background_sample(const uint8_t *state, uint32_t layer, uint32_t dx, uint32_t dy);
uint32_t video_background_sample_row(const uint8_t *state, const VideoSceneRow *row, uint32_t layer,
                                     uint32_t dx, uint32_t dy);

uint32_t video_sprite_box(const uint8_t *descriptor, uint32_t scene_size, Video_Box *clipped);
uint32_t video_sprite_sample(const uint8_t *state, const uint8_t *descriptor, int32_t dx,
                             int32_t dy);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
