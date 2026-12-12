/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "gfx2_v1_scene.h"
#include "gfx2_v1_scenes.h"
#include "video_copper_test.h"

#include "../../hardware/devices/gfx2_cp.h"
#include "../../hardware/devices/video_internal.h"

#include <stdlib.h>
#include <string.h>

/* V1 equivalence (pixel-processor ISA v1, §V1 equivalence; ADR 0038): every scene is drawn by
 * the V1 device, the differential oracle, and by a V2 machine from the builder's set, and the
 * scene rectangles are equal byte for byte. */

#define COMMIT_COST 0x318
#define FRAME_COST 0x328
#define GFX_STATUS 0x308
#define SCENE_FRONT_BIT (UINT32_C(1) << 13) /* GFX_STATUS: the scene front index. */
#define BIG_OUTPUT UINT32_C(262144)

#define SPRITE_RESULT_REG UINT32_C(0xf005c01c)
#define PRESENT_CONTROL_REG UINT32_C(0xf005c080)
#define PRESENT_ORIGIN_REG UINT32_C(0xf005c084)
#define SCENE_PALETTE_REG UINT32_C(0xf0252000)

/* What one V2 rendering varies. */
typedef struct {
    uint32_t output; /* The size of each band buffer. */
    Gfx2V1Options options;
} Rendering;

static const Rendering plain48 = {GFX2_V1_OUTPUT, {48, false}};

/* A V2 machine that has published the scene of v1 once, with the frame cost the pre-pass gave. */
static uint8_t *v2_published(const uint8_t *v1, const Rendering *rendering)
{
    uint8_t *v2 = gfx2_machine_sized(GFX2_V1_INPUT, GFX2_V1_MAP, rendering->output, GFX2_V1_VRAM);
    gfx2_v1_build(v1, v2, &rendering->options);
    gfx2_v1_publish(v2);
    assert(gfx2_reg(v2, FRAME_COST) == gfx2_reg(v2, COMMIT_COST));
    assert(cons32_devices_valid(v2) == 1);
    return v2;
}

/* Whether the V2 rendering of the submitted scene equals V1's front buffer. */
static bool rendering_equal(const uint8_t *v1, const uint8_t *reference, const Rendering *rendering)
{
    uint8_t *v2 = v2_published(v1, rendering);
    bool equal = gfx2_v1_equal(reference, v2, video_read(v1, VIDEO_SCENE_SIZE));
    free(v2);
    return equal;
}

/* Submits the scene to V1 and expects each V2 rendering to equal it. */
static void scene_check(void (*scene)(uint8_t *), const Rendering *renderings, uint32_t count)
{
    uint8_t *v1 = v1_scene_machine();
    scene(v1);
    const uint8_t *reference = gfx2_v1_reference(v1);
    for (uint32_t i = 0; i < count; i++) {
        assert(rendering_equal(v1, reference, &renderings[i]));
    }
    free(v1);
}

/* The commands of the working list with an opcode, found by walking each command's LEN. */
static uint32_t list_count(uint8_t *v2, uint32_t opcode)
{
    uint32_t count = 0;
    uint32_t index = 0;
    while (index < GFX2_LIST_WORDS) {
        uint32_t header = (uint32_t)gfx2_read(v2, GFX2_LIST_BANK + 4 * index);
        if (header == 0) {
            break;
        }
        count += GFX2_OPCODE(header) == opcode;
        index += 1 + GFX2_LEN(header);
    }
    return count;
}

static void scene_backgrounds(void)
{
    assert(cons32_devices_bytes(CONS32_GRAPHICS_V2, GFX2_V1_INPUT, GFX2_V1_MAP, GFX2_V1_OUTPUT,
                                GFX2_V1_VRAM) == GFX2_V1_BYTES);
    scene_check(v1_scene_base, &plain48, 1);

    /* The oracle's picture is not a flat one: both layers and the backdrop show. */
    uint8_t *v1 = v1_scene_machine();
    v1_scene_base(v1);
    const uint8_t *reference = gfx2_v1_reference(v1);
    bool seen[256] = {false};
    uint32_t distinct = 0;
    for (uint32_t i = 0; i < CONS32_SCENE_BYTES; i++) {
        distinct += !seen[reference[i]];
        seen[reference[i]] = true;
    }
    assert(distinct > 200 && seen[0x21]);
    free(v1);
}

static void scene_band_heights(void)
{
    static const Rendering renderings[2] = {{GFX2_V1_OUTPUT, {51, false}},
                                            {BIG_OUTPUT, {409, false}}};
    scene_check(v1_scene_base, renderings, 2);
}

static void scene_affine_bg1(void)
{
    scene_check(v1_scene_affine_clipped, &plain48, 1);
    scene_check(v1_scene_affine_wrapped, &plain48, 1);
}

static void scene_sprites_priority(void)
{
    scene_check(v1_scene_sprites, &plain48, 1);
}

static void scene_sprite_drop(void)
{
    uint8_t *v1 = v1_scene_machine();
    v1_scene_drop(v1);
    const uint8_t *reference = gfx2_v1_reference(v1);
    /* SPRITE_RESULT: one drawn, and DROPPED of 3 in bits 23:16. */
    copper_word(v1, SPRITE_RESULT_REG, 3 << 16 | 1);
    uint8_t *v2 = v2_published(v1, &plain48);
    assert(list_count(v2, GFX2_OP_DRAWD) == 1);
    assert(gfx2_v1_equal(reference, v2, V1_SCENE_FULL));
    free(v2);
    free(v1);
}

static void scene_copper_rows(void)
{
    static const Rendering tables[2] = {{GFX2_V1_OUTPUT, {48, true}}, {GFX2_V1_OUTPUT, {51, true}}};
    uint8_t *v1 = v1_scene_machine();
    v1_scene_copper(v1);
    const uint8_t *reference = gfx2_v1_reference(v1);
    copper_word(v1, COPPER_SCENE_STATUS, 1);
    assert(rendering_equal(v1, reference, &tables[0]));
    assert(rendering_equal(v1, reference, &tables[1]));
    /* The list moved the picture: the same set without the tables is another one. */
    assert(!rendering_equal(v1, reference, &plain48));
    free(v1);
}

static void scene_small(void)
{
    scene_check(v1_scene_small, &plain48, 1);
}

/* The sprite scene through composition, with a noise scene palette and the scene at (9, 6). */
static void scene_compose(void)
{
    uint8_t *v1 = v1_scene_machine();
    v1_scene_sprites(v1);
    for (uint32_t i = 0; i < 256; i++) {
        copper_write(v1, SCENE_PALETTE_REG + 4 * i, v1_scene_noise(i) & 0xffffffu);
    }
    copper_write(v1, PRESENT_CONTROL_REG, 1);
    copper_write(v1, PRESENT_ORIGIN_REG, 0x00060009);
    const uint8_t *reference = gfx2_v1_reference(v1);
    uint8_t *v2 = v2_published(v1, &plain48);

    uint8_t *rgb = malloc(2 * CONS32_COMPOSE_MAX_BYTES);
    assert(rgb != NULL);
    uint32_t width, height;
    copper_compose(v1, rgb, 640, 480);
    assert(cons32_video_compose(v2, rgb + CONS32_COMPOSE_MAX_BYTES, CONS32_COMPOSE_MAX_BYTES,
                                &width, &height) == 1);
    assert(width == 640 && height == 480);
    assert(memcmp(rgb, rgb + CONS32_COMPOSE_MAX_BYTES, 3 * 640 * 480) == 0);
    /* Display pixel (9, 6) is scene pixel (0, 0) in its palette colour. */
    copper_rgb(rgb, 640, 9, 6, v1_scene_noise(reference[0]) & 0xffffffu);
    free(rgb);
    free(v2);
    free(v1);
}

/* Every scene again: the frame costs what the pre-pass said, and a second frame of the same
 * set draws the same bytes into the other scene page. */
static void scene_cost_stable(void)
{
    static const struct {
        void (*scene)(uint8_t *);
        Rendering rendering;
    } scenes[] = {
        {v1_scene_base, {GFX2_V1_OUTPUT, {48, false}}},
        {v1_scene_affine_clipped, {GFX2_V1_OUTPUT, {48, false}}},
        {v1_scene_affine_wrapped, {GFX2_V1_OUTPUT, {51, false}}},
        {v1_scene_sprites, {BIG_OUTPUT, {409, false}}},
        {v1_scene_drop, {GFX2_V1_OUTPUT, {48, false}}},
        {v1_scene_copper, {GFX2_V1_OUTPUT, {48, true}}},
        {v1_scene_small, {GFX2_V1_OUTPUT, {48, false}}},
    };
    for (uint32_t i = 0; i < sizeof scenes / sizeof scenes[0]; i++) {
        uint8_t *v1 = v1_scene_machine();
        scenes[i].scene(v1);
        const uint8_t *reference = gfx2_v1_reference(v1);
        uint32_t size = video_read(v1, VIDEO_SCENE_SIZE);
        uint8_t *v2 = v2_published(v1, &scenes[i].rendering);
        uint32_t front = gfx2_reg(v2, GFX_STATUS) & SCENE_FRONT_BIT;
        uint32_t cost = gfx2_reg(v2, FRAME_COST);
        assert(gfx2_v1_equal(reference, v2, size));

        gfx2_v1_publish(v2);
        assert((gfx2_reg(v2, GFX_STATUS) & SCENE_FRONT_BIT) != front);
        assert(gfx2_reg(v2, FRAME_COST) == cost && gfx2_reg(v2, COMMIT_COST) == cost);
        assert(gfx2_v1_equal(reference, v2, size));
        assert(cons32_devices_valid(v2) == 1);
        free(v2);
        free(v1);
    }
}

void test_gfx2_v1_scene(void)
{
    scene_backgrounds();
    scene_band_heights();
    scene_affine_bg1();
    scene_sprites_priority();
    scene_sprite_drop();
    scene_copper_rows();
    scene_small();
    scene_compose();
    scene_cost_stable();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
