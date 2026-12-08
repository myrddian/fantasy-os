/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "internal.h"

static GfxBox union_box(const GfxBox *a, const GfxBox *b)
{
    GfxBox box = {
        a->left < b->left ? a->left : b->left,
        a->top < b->top ? a->top : b->top,
        a->right > b->right ? a->right : b->right,
        a->bottom > b->bottom ? a->bottom : b->bottom
    };
    return box;
}

static GfxDamage *draw_damage(void)
{
    return &gfx_state.damage[gfx_state.route ? gfx_state.front ^ 1u : 0u];
}

void gfx_damage_advance(void)
{
    ++gfx_state.damage_generation;
    gfx_state.damage_enumerated = false;
}

void gfx_damage_reset(void)
{
    GfxBox whole = gfx_box(0, 0, gfx_state.width, gfx_state.height);
    gfx_state.damage[0].areas[0] = whole;
    gfx_state.damage[0].count = 1;
    gfx_state.damage[1].areas[0] = whole;
    gfx_state.damage[1].count = gfx_state.route ? 1u : 0u;
    gfx_damage_advance();
}

static void record(GfxDamage *damage, GfxBox box)
{
    uint32_t i = 0;
    while (i < damage->count) {
        GfxBox *area = &damage->areas[i];
        GfxBox intersection = gfx_intersect(area, &box);
        if (gfx_empty(&intersection)) {
            ++i;
        } else {
            box = union_box(area, &box);
            --damage->count;
            *area = damage->areas[damage->count];
            /* The enlarged box can now intersect an earlier entry. */
            i = 0;
        }
    }

    if (damage->count == CONS32_GFX_DAMAGE_LIMIT) {
        for (i = 0; i < damage->count; ++i) {
            box = union_box(&damage->areas[i], &box);
        }
        damage->count = 0;
    }
    damage->areas[damage->count++] = box;
}

Cons32DeviceStatus gfx_damage_add(const Cons32GfxRect *area)
{
    if (!gfx_word_buffer(area, sizeof(*area)) ||
        !gfx_area_valid(area->x, area->y, area->width, area->height)) {
        return CONS32_DEVICE_INVALID;
    }
    Cons32DeviceStatus status = gfx_idle();
    if (status != CONS32_DEVICE_OK) {
        return status;
    }

    GfxBox whole = gfx_box(0, 0, gfx_state.width, gfx_state.height);
    GfxBox box = gfx_box(area->x, area->y, area->width, area->height);
    box = gfx_intersect(&whole, &box);
    if (gfx_state.pane) {
        gfx_pane_mark(&box);
    }
    if (!gfx_empty(&box)) {
        record(&gfx_state.damage[0], box);
        if (gfx_state.route != 0) {
            record(&gfx_state.damage[1], box);
        }
        gfx_damage_advance();
    }
    return CONS32_DEVICE_OK;
}

Cons32DeviceStatus gfx_damage_read(Cons32GfxRect *areas, uint32_t capacity, uint32_t *count,
                                   uint32_t *generation)
{
    if (count == generation || !gfx_word_pointer(count) || !gfx_word_pointer(generation) ||
        (capacity && !gfx_word_pointer(areas))) {
        return CONS32_DEVICE_INVALID;
    }
    Cons32DeviceStatus status = gfx_idle();
    if (status != CONS32_DEVICE_OK) {
        return status;
    }

    uint32_t enabled = gfx_irq_save();
    bool current = gfx_epoch_current();
    gfx_irq_restore(enabled);
    if (!current) {
        return CONS32_DEVICE_CONFLICT;
    }
    const GfxDamage *damage = draw_damage();
    if (capacity < damage->count) {
        return CONS32_DEVICE_NO_SPACE;
    }
    uint32_t extent = damage->count * sizeof(*areas);
    if (extent && !gfx_word_buffer(areas, extent)) {
        return CONS32_DEVICE_INVALID;
    }
    uint32_t start = (uint32_t)areas;
    uint32_t end = start + extent;
    if (((uint32_t)count >= start && (uint32_t)count < end) ||
        ((uint32_t)generation >= start && (uint32_t)generation < end)) {
        return CONS32_DEVICE_INVALID;
    }
    for (uint32_t i = 0; i < damage->count; ++i) {
        const GfxBox *box = &damage->areas[i];
        areas[i].x = box->left;
        areas[i].y = box->top;
        areas[i].width = (uint32_t)(box->right - box->left);
        areas[i].height = (uint32_t)(box->bottom - box->top);
    }
    *count = damage->count;
    *generation = gfx_state.damage_generation;
    gfx_state.damage_enumerated = true;
    return CONS32_DEVICE_OK;
}

Cons32DeviceStatus gfx_damage_ack(uint32_t generation)
{
    Cons32DeviceStatus status = gfx_idle();
    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    if (!gfx_state.damage_enumerated || generation != gfx_state.damage_generation) {
        return CONS32_DEVICE_CONFLICT;
    }

    uint32_t enabled = gfx_irq_save();
    /* Keep the epoch check and acknowledgement atomic with respect to raw guest writers. */
    bool current = gfx_epoch_current();
    if (current) {
        draw_damage()->count = 0;
        gfx_damage_advance();
    }
    gfx_irq_restore(enabled);
    return current ? CONS32_DEVICE_OK : CONS32_DEVICE_CONFLICT;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
