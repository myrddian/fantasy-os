/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "internal.h"

static bool background_valid(uint32_t layer, const Cons32GfxBackground *value)
{
    uint32_t control = value->control;
    uint32_t mask = layer ? 0x37f7u : 0x7f7u;
    return !(control & ~mask) && ((control >> 4) & 3u) != 3u &&
           ((control >> 6) & 3u) != 3u && ((control & 0x2000u) == 0 || (control & 0x1000u)) &&
           value->scroll_x <= 65535u && value->scroll_y <= 65535u;
}

Cons32DeviceStatus gfx_scene_background(uint32_t layer, const Cons32GfxBackground *background)
{
    if (layer > 1u || !gfx_word_buffer(background, sizeof(*background))) {
        return CONS32_DEVICE_INVALID;
    }
    Cons32GfxBackground value = *background;
    if (!background_valid(layer, &value)) {
        return CONS32_DEVICE_INVALID;
    }
    Cons32DeviceStatus status = gfx_scene_idle();
    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    if (GFX_V2()) {
        return gfx2_scene_background(layer, &value);
    }
    uint32_t enabled = gfx_irq_save();
    status = gfx_scene_guard();
    if (status == CONS32_DEVICE_OK) {
        *CONS32_BG_SCROLL(layer) = CONS32_PACK_XY(value.scroll_x, value.scroll_y);
        if (layer == 1u) {
            CONS32_BG1_MATRIX[0] = (uint32_t)value.matrix.pa;
            CONS32_BG1_MATRIX[1] = (uint32_t)value.matrix.pb;
            CONS32_BG1_MATRIX[2] = (uint32_t)value.matrix.pc;
            CONS32_BG1_MATRIX[3] = (uint32_t)value.matrix.pd;
            *CONS32_BG1_REF_X = (uint32_t)value.ref_x;
            *CONS32_BG1_REF_Y = (uint32_t)value.ref_y;
        }
        *CONS32_BG_CONTROL(layer) = value.control;
    }
    gfx_irq_restore(enabled);
    return status;
}

static bool sprite_valid(const Cons32GfxSprite *sprite)
{
    if (!gfx_signed_half(sprite->x) || !gfx_signed_half(sprite->y) ||
        !gfx_signed_half(sprite->pivot_x) || !gfx_signed_half(sprite->pivot_y) ||
        sprite->tile > 8191u || sprite->width == 0 || sprite->width > 64u ||
        sprite->height == 0 || sprite->height > 64u || sprite->flags > 15u ||
        sprite->priority > 3u || sprite->bank > 15u) {
        return false;
    }
    return !(sprite->flags & CONS32_GFX_SPRITE_AFFINE) ||
           (gfx_signed_half(sprite->box.x) && gfx_signed_half(sprite->box.y) &&
            sprite->box.width > 0 && sprite->box.width <= 2048u &&
            sprite->box.height > 0 && sprite->box.height <= 2048u);
}

static void sprite_words(const Cons32GfxSprite *sprite, uint32_t *words)
{
    words[0] = CONS32_PACK_XY(sprite->x, sprite->y);
    words[1] = CONS32_PACK_XY(sprite->pivot_x, sprite->pivot_y);
    words[2] = CONS32_SPRITE_SIZE(sprite->tile, sprite->width, sprite->height);
    words[3] = sprite->flags | (sprite->priority << 4) | (sprite->bank << 8);
    if (sprite->flags & CONS32_GFX_SPRITE_AFFINE) {
        words[4] = (uint32_t)sprite->matrix.pa;
        words[5] = (uint32_t)sprite->matrix.pb;
        words[6] = (uint32_t)sprite->matrix.pc;
        words[7] = (uint32_t)sprite->matrix.pd;
        words[8] = CONS32_PACK_XY(sprite->box.x, sprite->box.y);
        words[9] = CONS32_BOX_SIZE(sprite->box.width, sprite->box.height);
    }
}

Cons32DeviceStatus gfx_scene_sprite(uint32_t index, const Cons32GfxSprite *sprite)
{
    if (index >= 128u || !gfx_word_buffer(sprite, sizeof(*sprite))) {
        return CONS32_DEVICE_INVALID;
    }
    Cons32GfxSprite value = *sprite;
    if (!sprite_valid(&value)) {
        return CONS32_DEVICE_INVALID;
    }
    Cons32DeviceStatus status = gfx_scene_idle();
    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    uint32_t words[16] = {0};
    sprite_words(&value, words);
    if (GFX_V2()) {
        return gfx2_scene_sprite(index, words);
    }
    uint32_t enabled = gfx_irq_save();
    status = gfx_scene_guard();
    if (status == CONS32_DEVICE_OK) {
        volatile uint32_t *target = CONS32_SPRITE(index);
        for (uint32_t i = 0; i < 16u; i++) {
            target[i] = words[i];
        }
    }
    gfx_irq_restore(enabled);
    return status;
}

Cons32DeviceStatus gfx_sprites_disable(uint32_t first, uint32_t count)
{
    if (first > 128u || count > 128u - first) {
        return CONS32_DEVICE_INVALID;
    }
    Cons32DeviceStatus status = gfx_scene_idle();
    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    if (GFX_V2()) {
        return gfx2_sprites_disable(first, count);
    }
    for (uint32_t offset = 0; offset < count; offset += GFX_BATCH) {
        uint32_t end = offset + GFX_BATCH;
        if (end > count) {
            end = count;
        }
        uint32_t enabled = gfx_irq_save();
        status = gfx_scene_guard();
        if (status == CONS32_DEVICE_OK) {
            for (uint32_t i = offset; i < end; i++) {
                CONS32_SPRITE(first + i)[3] = 0;
            }
        }
        gfx_irq_restore(enabled);
        if (status != CONS32_DEVICE_OK) {
            break;
        }
    }
    return status;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
