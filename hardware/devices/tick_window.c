/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "tick_window.h"

#include "cons32_machine.h"
#include "gfx2_internal.h"
#include "sound_internal.h"
#include "video_blit.h"
#include "video_extension_internal.h"
#include "video_internal.h"

uint64_t cons32_machine_vblank_clocks(const uint8_t *state, uint32_t count)
{
    if (count == 0) {
        return 0;
    }
    uint64_t remaining = (uint64_t)count * VIDEO_CLOCK_HZ - video_read(state, VIDEO_ACCUMULATOR);
    return (remaining + VIDEO_REFRESH_HZ - 1) / VIDEO_REFRESH_HZ;
}

static uint32_t sooner(uint32_t current, uint32_t deadline)
{
    return deadline != 0 && deadline < current ? deadline : current;
}

static bool level_will_raise(const uint8_t *state)
{
    uint32_t pending = reg_read(state, IRQ_PENDING);
    return (reg_read(state, INPUT_COUNT) != 0 && !(pending & (1u << IRQ_INPUT))) ||
           ((reg_read(state, MAIL_FLAGS) & 1u) && !(pending & (1u << IRQ_MAIL)));
}

uint32_t device_quiet_edges(const uint8_t *state)
{
    /* Every edge of a descriptor fetch, and the edge that starts one, is a queue event. */
    if (level_will_raise(state) || video_blit_queue_edge_due(state)) {
        return 0;
    }
    uint32_t audio = SOUND_CLOCK_RATE - sound_read(state, SOUND_ACCUMULATOR);
    uint32_t event = (audio + CONS32_SAMPLE_RATE - 1) / CONS32_SAMPLE_RATE;
    event = sooner(event, (uint32_t)cons32_machine_vblank_clocks(state, 1));
    event = sooner(event, reg_read(state, TIMER0 + 1));
    event = sooner(event, reg_read(state, TIMER1 + 1));
    event = sooner(event, reg_read(state, DISK_WAIT));
    event = sooner(event, video_read(state, VIDEO_REMAINING));
    event = sooner(event, video_extension_read(state, VIDEO_BLIT_REMAINING));
    if (graphics_is_v2(state)) {
        event = sooner(event, gfx2_next_event(state));
    }
    return event - 1;
}

static void advance_countdown(uint8_t *state, uint32_t index, uint32_t edges)
{
    uint32_t remaining = reg_read(state, index);
    if (remaining != 0) {
        reg_write(state, index, remaining - edges);
    }
}

void device_advance_quiet(uint8_t *state, uint32_t edges)
{
    advance_countdown(state, TIMER0 + 1, edges);
    advance_countdown(state, TIMER1 + 1, edges);
    advance_countdown(state, DISK_WAIT, edges);

    sound_write(state, SOUND_ACCUMULATOR,
                sound_read(state, SOUND_ACCUMULATOR) + edges * CONS32_SAMPLE_RATE);
    video_write(state, VIDEO_ACCUMULATOR,
                video_read(state, VIDEO_ACCUMULATOR) + edges * VIDEO_REFRESH_HZ);
    if (video_read(state, VIDEO_STATE) == VIDEO_BUSY) {
        video_write(state, VIDEO_REMAINING, video_read(state, VIDEO_REMAINING) - edges);
    }
    if (graphics_is_v2(state)) {
        gfx2_advance_quiet(state, edges);
    }
    uint32_t blit = video_extension_read(state, VIDEO_BLIT_REMAINING);
    if (blit != 0) {
        video_extension_write(state, VIDEO_BLIT_REMAINING, blit - edges);
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
