/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "disk.h"
#include "gfx2_internal.h"
#include "sound_internal.h"
#include "sound_pcm.h"
#include "video_internal.h"
#include "video_list_tick.h"

_Static_assert(SOUND_RAM_OFFSET + CONS32_SOUND_RAM_BYTES == CONS32_VIDEO_OFFSET,
               "Graphics follows sample RAM");

/* RGB332 boot palette. The guest may replace any entry. */
void palette_reset(uint8_t *palette)
{
    for (uint32_t i = 0; i < 256; i++) {
        uint8_t *entry = palette + 4 * i;
        entry[2] = (uint8_t)((i >> 5) * 255 / 7);
        entry[1] = (uint8_t)((i >> 2 & 7) * 255 / 7);
        entry[0] = (uint8_t)((i & 3) * 255 / 3);
        entry[3] = 0;
    }
}

void cons32_devices_reset(uint8_t *state, uint32_t ram_bytes)
{
    uint32_t disk_tag = reg_read(state, DISK_TAG);
    uint32_t disk_service = reg_read(state, DISK_SERVICE);
    uint32_t config[5];
    for (uint32_t i = 0; i < 5; i++) {
        config[i] = reg_read(state, GRAPHICS_SELECT + i);
    }
    for (uint32_t i = 0; i < CONS32_DISK_OFFSET; i++) {
        state[i] = 0;
    }
    for (uint32_t i = REGISTER_OFFSET; i < SOUND_STATE_OFFSET; i++) {
        state[i] = 0;
    }

    reg_write(state, DISK_TAG, disk_tag);
    reg_write(state, DISK_SERVICE, disk_service);
    reg_write(state, RAM_SIZE, ram_bytes);
    for (uint32_t i = 0; i < 5; i++) {
        reg_write(state, GRAPHICS_SELECT + i, config[i]);
    }
    palette_reset(state + CONS32_PALETTE_OFFSET);
    text_reset(state);
    sound_reset(state);
    if (graphics_is_v2(state)) {
        gfx2_reset(state);
    } else {
        video_reset(state);
    }
}

/* The rules that hold only between edges, which a restored snapshot must meet. A state inside
 * an edge, between its bus transaction and its tick, may break them. */
bool devices_between_edges_valid(const uint8_t *state)
{
    return !graphics_is_v2(state) || gfx2_between_edges_valid(state);
}

uint32_t cons32_devices_valid(const uint8_t *state)
{
    if (reg_read(state, INPUT_HEAD) >= INPUT_CAPACITY ||
        reg_read(state, INPUT_COUNT) > INPUT_CAPACITY || reg_read(state, MAIL_FLAGS) > 3 ||
        !disk_state_valid(state) || reg_read(state, MODE) >= TEXT_MODES || reg_read(state, CURSOR) > 0xffff ||
        reg_read(state, CURSOR_STYLE) > 0xffff ||
        reg_read(state, IRQ_PENDING) > irq_machine_mask(state) ||
        reg_read(state, IRQ_ENABLE) > irq_machine_mask(state) ||
        !ram_size_valid(reg_read(state, RAM_SIZE))) {
        return 0;
    }
    uint32_t config[5];
    if (!cons32_devices_config(state, config)) {
        return 0;
    }
    for (uint32_t index = VRAM_BYTES + 1; index < INPUT_FIFO; index++) {
        if (reg_read(state, index) != 0) {
            return 0;
        }
    }
    for (uint32_t timer = TIMER0; timer <= TIMER1; timer += 3) {
        if (reg_read(state, timer + 1) > reg_read(state, timer) || reg_read(state, timer + 2) > 1) {
            return 0;
        }
    }
    if (!sound_valid(state)) {
        return 0;
    }
    return graphics_is_v2(state) ? gfx2_valid(state) : video_valid(state);
}

uint32_t cons32_input_push(uint8_t *state, uint32_t event)
{
    uint32_t count = reg_read(state, INPUT_COUNT);
    if (count == INPUT_CAPACITY) {
        uint32_t dropped = reg_read(state, INPUT_DROPPED);
        if (dropped != UINT32_MAX) {
            reg_write(state, INPUT_DROPPED, dropped + 1);
        }
        return 0;
    }
    uint32_t slot = (reg_read(state, INPUT_HEAD) + count) % INPUT_CAPACITY;
    reg_write(state, INPUT_FIFO + slot, event);
    reg_write(state, INPUT_COUNT, count + 1);
    return 1;
}

uint32_t cons32_mail_send(uint8_t *state, uint32_t word)
{
    uint32_t flags = reg_read(state, MAIL_FLAGS);
    if (flags & 1) {
        return 0;
    }
    reg_write(state, MAIL_IN, word);
    reg_write(state, MAIL_FLAGS, flags | 1);
    return 1;
}

uint32_t cons32_mail_receive(uint8_t *state, uint32_t *word)
{
    uint32_t flags = reg_read(state, MAIL_FLAGS);
    if (!(flags & 2)) {
        return 0;
    }
    *word = reg_read(state, MAIL_OUT);
    reg_write(state, MAIL_FLAGS, flags & ~UINT32_C(2));
    return 1;
}

static void tick_timers(uint8_t *state)
{
    for (uint32_t timer = TIMER0; timer <= TIMER1; timer += 3) {
        uint32_t remaining = reg_read(state, timer + 1);
        if (remaining == 0) {
            continue;
        }
        if (remaining == 1) {
            reg_write(state, timer + 2, 1);
            irq_raise(state, timer == TIMER0 ? IRQ_TIMER0 : IRQ_TIMER1);
            remaining = reg_read(state, timer);
        } else {
            remaining--;
        }
        reg_write(state, timer + 1, remaining);
    }
}

static VideoListOwner tick_devices(uint8_t *state, bool ingress, uint32_t packed, uint32_t draw_pins)
{
    tick_timers(state);
    if (reg_read(state, DISK_WAIT) != 0) {
        disk_tick(state);
    }
    if (ingress) {
        sound_pcm_advance(state);
    }
    sound_tick_ingress(state, packed);
    VideoListOwner published = {0};
    if (ingress) {
        published = video_tick_lists(state, draw_pins);
    } else {
        video_tick(state);
    }
    irq_tick_levels(state);
    return published;
}

void cons32_devices_tick(uint8_t *state)
{
    (void)tick_devices(state, false, 0, 0);
}

VideoListOwner devices_tick_lists(uint8_t *state, uint32_t packed, uint32_t draw_pins)
{
    return tick_devices(state, true, packed, draw_pins);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
