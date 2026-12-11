/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "copper.h"

GfxCopperDraft gfx_copper_draft;

void gfx_copper_reset(void)
{
    gfx_copper_draft.open = false;
}

static bool move_valid(uint32_t line, uint32_t target, uint32_t value)
{
    if (gfx_copper_draft.domain == CONS32_GFX_COPPER_SCENE) {
        return line < 480u && target <= CONS32_COPPER_BG1_REF_Y &&
               (target != CONS32_COPPER_BACKDROP || value <= 255u);
    }
    if (line >= 768u) {
        return false;
    }
    if (target <= CONS32_COPPER_PRESENT_KEY) {
        return (target != CONS32_COPPER_PRESENT_CONTROL || value <= 3u) &&
               (target != CONS32_COPPER_PRESENT_KEY || value <= 255u);
    }
    /* Peripherals v11: the glyph registers obey their bus value rules, and region words take
     * every value. */
    if (target == CONS32_COPPER_GLYPH_CONTROL) {
        return value <= 5u;
    }
    if (target == CONS32_COPPER_GLYPH_FONT) {
        return value <= 0xfffu;
    }
    if (target == CONS32_COPPER_GLYPH_ORIGIN ||
        (target >= CONS32_COPPER_REGION(0, 0) && target <= CONS32_COPPER_REGION(15, 3))) {
        return true;
    }
    return target >= CONS32_COPPER_RASTER_RGB(0) && target <= CONS32_COPPER_SCENE_RGB(255) &&
           value <= 0xffffffu;
}

Cons32DeviceStatus gfx_copper_begin(uint32_t domain)
{
    if (domain > CONS32_GFX_COPPER_DISPLAY) {
        return CONS32_DEVICE_INVALID;
    }
    Cons32DeviceStatus status = gfx_copper_idle(domain);
    if (status == CONS32_DEVICE_OK) {
        gfx_copper_draft.domain = domain;
        gfx_copper_draft.count = 0;
        gfx_copper_draft.line = 0;
        gfx_copper_draft.on_line = 0;
        gfx_copper_draft.open = true;
    }
    return status;
}

Cons32DeviceStatus gfx_copper_move(uint32_t line, uint32_t target, uint32_t value)
{
    Cons32DeviceStatus status = gfx_copper_idle(gfx_copper_draft.domain);
    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    if (!gfx_copper_draft.open || !move_valid(line, target, value) || line < gfx_copper_draft.line ||
        (line == gfx_copper_draft.line && gfx_copper_draft.on_line == 8u) || gfx_copper_draft.count == 1023u) {
        return CONS32_DEVICE_INVALID;
    }
    gfx_copper_draft.words[gfx_copper_draft.count * 2u] = CONS32_COPPER_MOVE(line, target);
    gfx_copper_draft.words[gfx_copper_draft.count * 2u + 1u] = value;
    gfx_copper_draft.count++;
    gfx_copper_draft.on_line = line == gfx_copper_draft.line ? gfx_copper_draft.on_line + 1u : 1u;
    gfx_copper_draft.line = line;
    return CONS32_DEVICE_OK;
}

volatile uint32_t *gfx_copper_selector(uint32_t domain)
{
    return domain == CONS32_GFX_COPPER_SCENE ? CONS32_SCENE_COPPER : CONS32_DISPLAY_COPPER;
}

Cons32DeviceStatus gfx_copper_emit_guard(uint32_t domain)
{
    if (domain == CONS32_GFX_COPPER_SCENE) {
        return gfx_scene_guard();
    }
    return gfx_epoch_current() ? CONS32_DEVICE_OK : CONS32_DEVICE_CONFLICT;
}

uint32_t gfx_copper_choose_bank(uint32_t requested, uint32_t effective)
{
    if ((requested & CONS32_COPPER_ENABLE) == 0) {
        return (effective & CONS32_COPPER_ENABLE) ? ((effective >> 1) ^ 1u) : 0u;
    }
    return (requested >> 1) ^ 1u;
}

Cons32DeviceStatus gfx_copper_check_bank(uint32_t domain, uint32_t requested, uint32_t next)
{
    Cons32DeviceStatus status = gfx_copper_emit_guard(domain);
    if (status == CONS32_DEVICE_OK && *gfx_copper_selector(domain) != requested) {
        return CONS32_DEVICE_CONFLICT;
    }
    if (status == CONS32_DEVICE_OK && domain == CONS32_GFX_COPPER_DISPLAY &&
        (*CONS32_DISPLAY_COPPER_STATUS & COPPER_SELECTED) == next) {
        return CONS32_DEVICE_BUSY;
    }
    return status;
}

static Cons32DeviceStatus write_list(uint32_t domain, uint32_t bank, uint32_t requested)
{
    volatile uint32_t *target = CONS32_DISPLAY_COPPER_BANK(bank);
    if (domain == CONS32_GFX_COPPER_SCENE) {
        target = CONS32_SCENE_COPPER_BANK(bank);
    }
    uint32_t next = CONS32_COPPER_ENABLE | (bank << 1);
    uint32_t count = 2u * (gfx_copper_draft.count + 1u);
    for (uint32_t offset = 0; offset < count; offset += GFX_BATCH) {
        uint32_t end = offset + GFX_BATCH;
        if (end > count) {
            end = count;
        }
        uint32_t enabled = gfx_irq_save();
        Cons32DeviceStatus status = gfx_copper_check_bank(domain, requested, next);
        if (status == CONS32_DEVICE_OK) {
            for (uint32_t i = offset; i < end; i++) {
                target[i] = gfx_copper_draft.words[i];
            }
        }
        gfx_irq_restore(enabled);
        if (status != CONS32_DEVICE_OK) {
            return status;
        }
    }
    return CONS32_DEVICE_OK;
}

Cons32DeviceStatus gfx_copper_poll_display(uint32_t selection, uint32_t before,
                                            uint32_t *result)
{
    uint32_t enabled = gfx_irq_save();
    uint32_t frame = *CONS32_VIDEO_FRAME;
    uint32_t effective = *CONS32_DISPLAY_COPPER_STATUS;
    bool stable = *CONS32_VIDEO_FRAME == frame;
    bool requested = gfx_epoch_current() && *CONS32_DISPLAY_COPPER == selection;
    gfx_irq_restore(enabled);
    if (!requested) {
        return CONS32_DEVICE_CONFLICT;
    }
    if (!stable || frame == before) {
        return CONS32_DEVICE_PENDING;
    }
    if (effective != selection) {
        return CONS32_DEVICE_CONFLICT;
    }
    if (result) {
        *result = frame;
    }
    return CONS32_DEVICE_OK;
}

static Cons32DeviceStatus wait_display(uint32_t selection, uint32_t before, uint32_t *result)
{
    Cons32DeviceStatus status;
    do {
        status = gfx_copper_poll_display(selection, before, result);
        if (status == CONS32_DEVICE_PENDING && __builtin_rdctx(7) != 0) {
            TaskYield();
        }
    } while (status == CONS32_DEVICE_PENDING);
    return status;
}

static Cons32DeviceStatus select_copper(uint32_t domain, uint32_t selection, uint32_t *result)
{
    uint32_t enabled = gfx_irq_save();
    Cons32DeviceStatus status = gfx_copper_emit_guard(domain);
    uint32_t frame = *CONS32_VIDEO_FRAME;
    if (status == CONS32_DEVICE_OK) {
        *gfx_copper_selector(domain) = selection;
        /* Sample after the store. If a blank intervened, recheck on the next blank. */
        if (*CONS32_VIDEO_FRAME != frame) {
            frame = *CONS32_VIDEO_FRAME;
        }
    }
    gfx_irq_restore(enabled);
    if (status == CONS32_DEVICE_OK && domain == CONS32_GFX_COPPER_DISPLAY) {
        return wait_display(selection, frame, result);
    }
    return status;
}

Cons32DeviceStatus gfx_copper_commit(uint32_t *display_frame)
{
    Cons32DeviceStatus status = gfx_copper_idle(gfx_copper_draft.domain);
    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    if (!gfx_copper_draft.open || (display_frame && (gfx_copper_draft.domain == CONS32_GFX_COPPER_SCENE ||
                                          !gfx_word_pointer(display_frame)))) {
        return CONS32_DEVICE_INVALID;
    }

    uint32_t domain = gfx_copper_draft.domain;
    if (GFX_V2() && domain == CONS32_GFX_COPPER_SCENE) {
        return GFX2_UNPORTED;
    }
    uint32_t requested = *gfx_copper_selector(domain);
    uint32_t effective = domain == CONS32_GFX_COPPER_DISPLAY ?
                             (*CONS32_DISPLAY_COPPER_STATUS & COPPER_SELECTED) : 0u;
    uint32_t bank = gfx_copper_choose_bank(requested, effective);
    gfx_copper_draft.words[gfx_copper_draft.count * 2u] = 0;
    gfx_copper_draft.words[gfx_copper_draft.count * 2u + 1u] = 0;
    status = write_list(domain, bank, requested);
    if (status == CONS32_DEVICE_OK) {
        /* Check the same requested selector again, with IE held through the final selection. */
        uint32_t enabled = gfx_irq_save();
        uint32_t next = CONS32_COPPER_ENABLE | (bank << 1);
        status = gfx_copper_check_bank(domain, requested, next);
        uint32_t frame = *CONS32_VIDEO_FRAME;
        if (status == CONS32_DEVICE_OK) {
            *gfx_copper_selector(domain) = next;
            frame = *CONS32_VIDEO_FRAME;
            gfx_copper_draft.open = false;
        }
        gfx_irq_restore(enabled);
        if (status == CONS32_DEVICE_OK && domain == CONS32_GFX_COPPER_DISPLAY) {
            return wait_display(next, frame, display_frame);
        }
    }
    return status;
}

Cons32DeviceStatus gfx_copper_disable(uint32_t domain, uint32_t *display_frame)
{
    if (domain > CONS32_GFX_COPPER_DISPLAY ||
        (display_frame && (domain == CONS32_GFX_COPPER_SCENE || !gfx_word_pointer(display_frame)))) {
        return CONS32_DEVICE_INVALID;
    }
    Cons32DeviceStatus status = gfx_copper_idle(domain);
    if (status == CONS32_DEVICE_OK && GFX_V2() && domain == CONS32_GFX_COPPER_SCENE) {
        return GFX2_UNPORTED;
    }
    return status == CONS32_DEVICE_OK ? select_copper(domain, 0, display_frame) : status;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
