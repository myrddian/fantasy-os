/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "gfx2_list_test.h"

#include "../../hardware/devices/tick_window.h"

#define ZERO_COST UINT32_C(4161)
#define FRAME_START_BIT (UINT32_C(1) << 9)
#define PUBLISHED_BIT (UINT32_C(1) << 10)
#define FRAME_STARTED 0x320
#define FRAME_PUBLISHED 0x324

static uint32_t irq_pending(uint8_t *state)
{
    return (uint32_t)gfx2_read(state, GFX2_IRQ_PENDING);
}

static void to_vblank(uint8_t *state)
{
    gfx2_ticks(state, gfx2_edges_to_vblank(state));
}

static void first_frame(void)
{
    uint8_t *state = gfx2_machine();
    assert(gfx2_commit(state) == 0);
    assert(gfx2_write(state, GFX2_PAGE + 0x304, 0) == CONS32_BUS_READY);
    gfx2_ticks(state, gfx2_edges_to_vblank(state) - 1);
    assert(gfx2_frame_state(state) == 0 && gfx2_reg(state, FRAME_STARTED) == 0);
    assert((irq_pending(state) & FRAME_START_BIT) == 0);

    /* The first vertical blank activates the pending set and starts a frame. */
    cons32_devices_tick(state);
    assert(gfx2_frame_state(state) == 1 && gfx2_commit_state(state) == 0);
    assert(gfx2_reg(state, FRAME_STARTED) == 1 && gfx2_reg(state, 0x31c) == 1);
    assert(gfx2_reg(state, 0x328) == ZERO_COST && gfx2_reg(state, 0x32c) == ZERO_COST);
    assert(irq_pending(state) & FRAME_START_BIT);
    assert(irq_pending(state) & (UINT32_C(1) << 6));
    assert(cons32_devices_valid(state) == 1);

    /* It completes on e_vb + C. */
    gfx2_ticks(state, ZERO_COST - 1);
    assert(gfx2_frame_state(state) == 1 && gfx2_reg(state, 0x32c) == 1);
    cons32_devices_tick(state);
    assert(gfx2_frame_state(state) == 2 && gfx2_reg(state, 0x32c) == 0);
    assert(gfx2_reg(state, FRAME_PUBLISHED) == 0 && (irq_pending(state) & PUBLISHED_BIT) == 0);
    assert(cons32_devices_valid(state) == 1);

    /* The next vertical blank publishes it, raising source 10, and restarts the same list, raising
     * source 9 again. */
    assert(gfx2_write(state, GFX2_IRQ_PENDING + 8, FRAME_START_BIT) == CONS32_BUS_READY);
    to_vblank(state);
    assert(gfx2_reg(state, FRAME_PUBLISHED) == 1 && gfx2_reg(state, FRAME_STARTED) == 2);
    assert(gfx2_frame_state(state) == 1 && gfx2_reg(state, 0x31c) == 1);
    assert(gfx2_reg(state, 0x328) == ZERO_COST);
    assert(irq_pending(state) & FRAME_START_BIT);
    assert(irq_pending(state) & PUBLISHED_BIT);
    assert((irq_pending(state) & (UINT32_C(1) << 7)) == 0);
    gfx2_free(state);
}

static void flip_publication(void)
{
    uint8_t *state = gfx2_machine();
    uint32_t capacity = 3 * 1024 * 768;
    uint8_t *rgb = malloc(capacity);
    assert(rgb != NULL);
    uint32_t width = 0;
    uint32_t height = 0;
    uint8_t *vram = gfx2_vram(state);
    vram[0x300000] = 0xff;

    /* Raster pages 200000 and 300000, valid and flipped. Scene words not valid and not latched. */
    const uint32_t frame[6] = {0x200000, 0x300000, 0x400000, 0x500000, 0x00100010, 0x11};
    for (uint32_t word = 0; word < 6; word++) {
        gfx2_put_slot(state, 0, word, frame[word]);
    }
    assert(gfx2_commit(state) == 0);
    assert(gfx2_write(state, GFX2_PAGE + 0x304, 2) == CONS32_BUS_READY);
    to_vblank(state);
    assert(gfx2_frame_state(state) == 1);
    gfx2_ticks(state, ZERO_COST);
    assert(gfx2_frame_state(state) == 2);
    assert(gfx2_le(gfx2_gfx_word(state, 4)) == 0 && gfx2_le(gfx2_gfx_word(state, 20)) == 0);
    to_vblank(state);
    assert(gfx2_reg(state, FRAME_PUBLISHED) == 1 && gfx2_frame_state(state) == 0);
    assert((gfx2_reg(state, 0x308) >> 12 & 3) == 1);
    assert(gfx2_le(gfx2_gfx_word(state, 20)) == 0x200000);
    assert(gfx2_le(gfx2_gfx_word(state, 21)) == 0x300000);
    assert(gfx2_le(gfx2_gfx_word(state, 22)) == 0x180000);
    assert(gfx2_le(gfx2_gfx_word(state, 23)) == 0x1cb000);
    assert(gfx2_le(gfx2_gfx_word(state, 24)) == ((480u << 16) | 640u));
    assert(cons32_devices_valid(state) == 1);

    /* The composed raster comes from VRAM at the front raster binding, page 1. */
    assert(cons32_video_compose(state, rgb, capacity, &width, &height) == 1);
    assert(rgb[0] == 255 && rgb[1] == 255 && rgb[2] == 255);
    free(rgb);
    gfx2_free(state);
}

static void commit_on_vblank(void)
{
    uint8_t *state = gfx2_machine();
    assert(gfx2_write(state, GFX2_PAGE + 0x304, 0) == CONS32_BUS_READY);
    gfx2_ticks(state, gfx2_edges_to_vblank(state) - 1);
    /* A COMMIT written on a vertical-blank edge is not activated on that edge. */
    assert(gfx2_write(state, GFX2_PAGE + 0x30c, 1) == CONS32_BUS_READY);
    cons32_devices_tick(state);
    assert(gfx2_frame_state(state) == 1 && gfx2_reg(state, 0x31c) == 0);
    assert(gfx2_commit_state(state) == 1);
    gfx2_free(state);

    /* A commit whose window ends on a vertical-blank edge is activated on that edge. */
    state = gfx2_machine();
    assert(gfx2_write(state, GFX2_PAGE + 0x304, 0) == CONS32_BUS_READY);
    gfx2_ticks(state, gfx2_edges_to_vblank(state) - 1 - GFX2_COPY_EDGES);
    assert(gfx2_write(state, GFX2_PAGE + 0x30c, 1) == CONS32_BUS_READY);
    gfx2_ticks(state, GFX2_COPY_EDGES);
    assert(gfx2_commit_state(state) == 1 && gfx2_frame_state(state) == 0);
    cons32_devices_tick(state);
    assert(gfx2_frame_state(state) == 1 && gfx2_reg(state, 0x31c) == 1);
    assert(gfx2_commit_state(state) == 0);
    gfx2_free(state);
}

static void completion_on_vblank(void)
{
    uint8_t *state = gfx2_machine();
    assert(gfx2_write(state, GFX2_PAGE + 0x304, 0) == CONS32_BUS_READY);
    to_vblank(state);
    gfx2_ticks(state, gfx2_edges_to_vblank(state) - 10);

    /* A RUNNING frame whose completion edge is the next vertical-blank edge, as a snapshot holds. */
    gfx2_le_put(gfx2_gfx_word(state, 1), 1);
    gfx2_le_put(gfx2_gfx_word(state, 13), 10);
    assert(cons32_devices_valid(state) == 1);
    gfx2_ticks(state, 9);
    assert(gfx2_frame_state(state) == 1 && gfx2_reg(state, 0x32c) == 1);
    cons32_devices_tick(state);
    assert(gfx2_reg(state, FRAME_PUBLISHED) == 1 && gfx2_reg(state, FRAME_STARTED) == 2);
    assert(gfx2_frame_state(state) == 1 && gfx2_reg(state, 0x32c) == ZERO_COST);
    gfx2_free(state);
}

static void once_and_stop(void)
{
    uint8_t *state = gfx2_machine();
    assert(gfx2_write(state, GFX2_PAGE + 0x304, 2) == CONS32_BUS_READY);
    to_vblank(state);
    assert(gfx2_reg(state, FRAME_STARTED) == 1 && gfx2_reg(state, 0x304) == 3);

    /* STOP ends restarts but the frame in flight is still published. */
    to_vblank(state);
    assert(gfx2_reg(state, FRAME_PUBLISHED) == 1 && gfx2_reg(state, FRAME_STARTED) == 1);
    assert(gfx2_frame_state(state) == 0);

    /* A stopped machine keeps a PENDING commit until a start. */
    assert(gfx2_commit(state) == 0);
    to_vblank(state);
    assert(gfx2_commit_state(state) == 2 && gfx2_reg(state, FRAME_STARTED) == 1);
    gfx2_free(state);
}

static void release(void)
{
    uint8_t *state = gfx2_machine();
    gfx2_put_list(state, 0, 0x20000000);
    assert(gfx2_commit(state) == 1);
    gfx2_put_list(state, 0, 0);
    assert(gfx2_write(state, GFX2_PAGE + 0x304, 2) == CONS32_BUS_READY);
    assert(gfx2_write(state, GFX2_PAGE + 0x30c, 1) == CONS32_BUS_READY);
    gfx2_ticks(state, 100);

    /* GRAPHICS_RELEASE in a copy window: STOP, ONCE cleared, the window runs on. */
    assert(gfx2_write(state, GFX2_PAGE + 0x0b0, 1) == CONS32_BUS_READY);
    assert(gfx2_reg(state, 0x304) == 1 && gfx2_le(gfx2_gfx_word(state, 17)) == 1);
    assert(gfx2_commit_state(state) == 1);
    assert(gfx2_write(state, GFX2_PAGE + 0x30c, 1) == gfx2_refusal(CONS32_REFUSAL_BUSY));
    assert(cons32_devices_valid(state) == 1);
    gfx2_ticks(state, GFX2_COPY_EDGES - 100);
    assert(gfx2_commit_state(state) == 1);
    cons32_devices_tick(state);

    /* The commit is discarded without a result. */
    assert(gfx2_commit_state(state) == 0 && gfx2_le(gfx2_gfx_word(state, 17)) == 0);
    assert(gfx2_reg(state, 0x314) == 1 && gfx2_reg(state, 0x318) == 0);
    assert(gfx2_reg(state, 0x330) == 1 && gfx2_reg(state, 0x310) == 2);
    const uint8_t *pending = state + CONS32_V2_BANK_SETS_OFFSET + CONS32_V2_SET_BYTES;
    for (uint32_t i = 0; i < CONS32_V2_SET_BYTES; i++) {
        assert(pending[i] == 0);
    }

    /* Outside a window it discards a PENDING or REFUSED commit at once. */
    gfx2_put_list(state, 1, 0x1234);
    assert(gfx2_commit(state) == 0 && gfx2_commit_state(state) == 2);
    assert(gfx2_write(state, GFX2_PAGE + 0x0b0, 1) == CONS32_BUS_READY);
    assert(gfx2_commit_state(state) == 0 && gfx2_le(pending + 4) == 0);
    gfx2_put_list(state, 0, 0x20000000);
    assert(gfx2_commit(state) == 1 && gfx2_commit_state(state) == 3);
    assert(gfx2_write(state, GFX2_PAGE + 0x0b0, 1) == CONS32_BUS_READY);
    assert(gfx2_commit_state(state) == 0 && gfx2_reg(state, 0x314) == 1);
    assert(cons32_devices_valid(state) == 1);
    gfx2_free(state);
}

/* Runs to the given tick count, skipping every quiet span the devices report. */
static void quiet_run(uint8_t *state, uint32_t edges)
{
    uint32_t edge = 0;
    while (edge < edges) {
        uint32_t quiet = device_quiet_edges(state);
        if (quiet > edges - edge - 1) {
            quiet = edges - edge - 1;
        }
        device_advance_quiet(state, quiet);
        cons32_devices_tick(state);
        edge += quiet + 1;
    }
}

static void quiet_skip(void)
{
    uint8_t *state = gfx2_machine();
    assert(gfx2_write(state, GFX2_PAGE + 0x304, 0) == CONS32_BUS_READY);
    assert(gfx2_write(state, GFX2_PAGE + 0x30c, 1) == CONS32_BUS_READY);
    cons32_devices_tick(state);
    quiet_run(state, GFX2_COPY_EDGES - 1);
    assert(gfx2_commit_state(state) == 1 && gfx2_le(gfx2_gfx_word(state, 16)) == 1);
    assert(device_quiet_edges(state) == 0);
    quiet_run(state, 1);
    assert(gfx2_commit_state(state) == 2);

    quiet_run(state, gfx2_edges_to_vblank(state));
    assert(gfx2_frame_state(state) == 1);
    quiet_run(state, ZERO_COST - 1);
    assert(gfx2_frame_state(state) == 1 && gfx2_reg(state, 0x32c) == 1);
    assert(device_quiet_edges(state) == 0);
    quiet_run(state, 1);
    assert(gfx2_frame_state(state) == 2);

    /* The skip never crosses the publishing vertical blank: source 10 rises on its edge. */
    quiet_run(state, gfx2_edges_to_vblank(state) - 1);
    assert((irq_pending(state) & PUBLISHED_BIT) == 0 && gfx2_reg(state, FRAME_PUBLISHED) == 0);
    quiet_run(state, 1);
    assert((irq_pending(state) & PUBLISHED_BIT) && gfx2_reg(state, FRAME_PUBLISHED) == 1);
    gfx2_free(state);
}

static void peek(void)
{
    uint8_t *state = gfx2_machine();
    uint32_t value = 0x55;
    assert(cons32_video_peek(state, 0x300, &value) == 1 && value == 2);
    assert(cons32_video_peek(state, 0x304, &value) == 1 && value == 1);
    assert(cons32_video_peek(state, 0x36c, &value) == 1 && value == GFX2_MIN_VRAM);
    gfx2_le_put(gfx2_gfx_word(state, 6), 9);
    assert(cons32_video_peek(state, 0x310, &value) == 1 && value == 9);
    value = 0x55;
    const uint32_t refused[] = {0x30c, 0x338, 0x348, 0x358, 0x3fc, 0x000, 0x00c, 0x014, 0x094, 0x0a4,
                                0x0c0, 0x100, 0x302};
    for (uint32_t i = 0; i < sizeof refused / sizeof refused[0]; i++) {
        assert(cons32_video_peek(state, refused[i], &value) == 0 && value == 0x55);
    }
    assert(cons32_video_peek(state, 0x340, &value) == 1 && value == 0);
    assert(cons32_video_peek(state, 0x008, &value) == 1 && value == 0);
    gfx2_free(state);
}

void test_gfx2_frame(void)
{
    first_frame();
    flip_publication();
    commit_on_vblank();
    completion_on_vblank();
    once_and_stop();
    release();
    quiet_skip();
    peek();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
