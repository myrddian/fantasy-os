/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "gfx2_transfer_test.h"

/* Interrupt source 10, FRAME_PUBLISHED (peripherals v14, §Interrupts, ruling R11): raised in
 * vertical-blank step 5 at every publication, before step 6's start, sticky, with ENABLE or not. */

#define CONTROL 0x304
#define COMMIT_COST 0x318
#define FRAME_STARTED 0x320
#define FRAME_PUBLISHED 0x324
#define ONCE 2u
#define STOP_CLEAR 0u
#define BIT_VBLANK (UINT32_C(1) << 6)
#define BIT_START (UINT32_C(1) << 9)
#define BIT_PUBLISHED (UINT32_C(1) << 10)
#define IRQ_ENABLE_ADDRESS (GFX2_IRQ_PENDING + 4)
#define IRQ_ACK_ADDRESS (GFX2_IRQ_PENDING + 8)
#define ZERO_COST UINT32_C(4161)
#define SURFACE 1u
#define SURFACE_BASE UINT32_C(0x00300000)
#define COST_FRAMES 20u
#define COST_MAX UINT32_C(900000)

enum { LOOP = 0x04, ENDL = 0x05 };

static uint32_t pending(uint8_t *state)
{
    return (uint32_t)gfx2_read(state, GFX2_IRQ_PENDING);
}

static void ack(uint8_t *state, uint32_t bits)
{
    assert(gfx2_write(state, IRQ_ACK_ADDRESS, bits) == CONS32_BUS_READY);
}

static void control(uint8_t *state, uint32_t value)
{
    assert(gfx2_write(state, GFX2_PAGE + CONTROL, value) == CONS32_BUS_READY);
}

/* Ticks up to, but not including, the next vertical-blank edge. */
static void before_vblank(uint8_t *state)
{
    gfx2_ticks(state, gfx2_edges_to_vblank(state) - 1);
}

/* A list of loops x one 256 x 256 FILL of a VRAM surface, then END. Zero loops is a lone END. */
static void put_fill_list(uint8_t *state, uint32_t loops)
{
    put_surface(state, SURFACE, SURFACE_BASE, SIZE(256, 256), 256, SURFACE_VRAM);
    const Transfer fill = {FILL, 0, SURFACE, 0, 0, SIZE(256, 256), 0x5a, 0};
    if (loops == 0) {
        gfx2_put_list(state, 0, 0);
        return;
    }
    gfx2_put_list(state, 0, (uint32_t)LOOP << 24 | loops);
    put_transfer_at(state, 1, 32, &fill);
    gfx2_put_list(state, 2, (uint32_t)ENDL << 24);
    gfx2_put_list(state, 3, 0);
}

/* A one-FILL list committed with ONCE: on the publishing edge PENDING gains bit 10 with ENABLE 0,
 * and FRAME_PUBLISHED becomes 1. One edge earlier bit 10 is clear. */
static void publish_raises(void)
{
    uint8_t *state = gfx2_machine();
    put_fill_list(state, 1);
    assert(gfx2_commit(state) == 0);
    control(state, ONCE);
    gfx2_ticks(state, gfx2_edges_to_vblank(state));
    assert(gfx2_frame_state(state) == 1 && (pending(state) & BIT_PUBLISHED) == 0);
    before_vblank(state);
    assert(gfx2_frame_state(state) == 2 && gfx2_reg(state, FRAME_PUBLISHED) == 0);
    assert((pending(state) & BIT_PUBLISHED) == 0);
    cons32_devices_tick(state);
    assert(gfx2_reg(state, FRAME_PUBLISHED) == 1 && gfx2_frame_state(state) == 0);
    assert(pending(state) & BIT_PUBLISHED);
    assert(gfx2_read(state, IRQ_ENABLE_ADDRESS) == CONS32_BUS_READY);

    /* Sticky: a stopped vertical blank leaves it set, and only ACK clears it. */
    gfx2_ticks(state, gfx2_edges_to_vblank(state));
    assert(pending(state) & BIT_PUBLISHED);
    ack(state, BIT_PUBLISHED);
    assert((pending(state) & BIT_PUBLISHED) == 0);
    gfx2_free(state);
}

/* A second commit PENDING when the first frame completes: the publishing tick sets bits 10, 9
 * and 6 together, and FRAME_STARTED is 2. */
static void publish_and_start_same_tick(void)
{
    uint8_t *state = gfx2_machine();
    put_fill_list(state, 1);
    assert(gfx2_commit(state) == 0);
    control(state, STOP_CLEAR);
    gfx2_ticks(state, gfx2_edges_to_vblank(state));
    assert(gfx2_reg(state, FRAME_STARTED) == 1);
    assert(gfx2_commit(state) == 0 && gfx2_commit_state(state) == 2);
    ack(state, 0x7ff);
    before_vblank(state);
    assert(gfx2_frame_state(state) == 2 && pending(state) == 0);
    cons32_devices_tick(state);
    uint32_t bits = BIT_PUBLISHED | BIT_START | BIT_VBLANK;
    assert((pending(state) & bits) == bits);
    assert(gfx2_reg(state, FRAME_STARTED) == 2 && gfx2_reg(state, FRAME_PUBLISHED) == 1);
    assert(gfx2_commit_state(state) == 0 && gfx2_frame_state(state) == 1);
    gfx2_free(state);
}

/* A frame with no flip bit raises bit 10, and a frame in flight when GRAPHICS_RELEASE is written
 * still raises it at its publication. A vertical blank with the frame IDLE does not. */
static void publish_without_flip_and_after_stop(void)
{
    uint8_t *state = gfx2_machine();
    assert(gfx2_commit(state) == 0);
    control(state, STOP_CLEAR);
    gfx2_ticks(state, gfx2_edges_to_vblank(state));
    assert(gfx2_frame_state(state) == 1);
    assert(gfx2_write(state, GFX2_PAGE + 0x0b0, 1) == CONS32_BUS_READY);
    gfx2_ticks(state, gfx2_edges_to_vblank(state));
    assert(gfx2_reg(state, FRAME_PUBLISHED) == 1 && gfx2_frame_state(state) == 0);
    assert(gfx2_reg(state, FRAME_STARTED) == 1);
    assert(pending(state) & BIT_PUBLISHED);
    ack(state, 0x7ff);
    gfx2_ticks(state, gfx2_edges_to_vblank(state));
    assert((pending(state) & (BIT_PUBLISHED | BIT_START)) == 0);
    assert(gfx2_reg(state, FRAME_PUBLISHED) == 1);
    gfx2_free(state);
}

/* A vertical blank that falls while a frame is RUNNING raises neither bit 9 nor bit 10. */
static void no_publish_while_running(void)
{
    uint8_t *state = gfx2_machine();
    put_fill_list(state, 8);
    assert(gfx2_commit(state) == 0);
    assert(gfx2_reg(state, COMMIT_COST) > 2 * GFX2_VBLANK_EDGES);
    control(state, ONCE);
    gfx2_ticks(state, gfx2_edges_to_vblank(state));
    ack(state, 0x7ff);
    gfx2_ticks(state, gfx2_edges_to_vblank(state));
    assert(gfx2_frame_state(state) == 1 && (pending(state) & BIT_VBLANK));
    assert((pending(state) & (BIT_PUBLISHED | BIT_START)) == 0);
    gfx2_free(state);
}

/* Bit 10 set by an earlier frame and ACK 0x400 written on the next publishing edge: the bit reads
 * 1 after that tick. ACK on an edge that publishes nothing leaves it 0. */
static void ack_same_edge(void)
{
    uint8_t *state = gfx2_machine();
    assert(gfx2_commit(state) == 0);
    control(state, STOP_CLEAR);
    gfx2_ticks(state, gfx2_edges_to_vblank(state));
    gfx2_ticks(state, gfx2_edges_to_vblank(state));
    assert(gfx2_reg(state, FRAME_PUBLISHED) == 1 && (pending(state) & BIT_PUBLISHED));
    before_vblank(state);
    ack(state, BIT_PUBLISHED);
    cons32_devices_tick(state);
    assert(gfx2_reg(state, FRAME_PUBLISHED) == 2 && (pending(state) & BIT_PUBLISHED));
    ack(state, BIT_PUBLISHED);
    cons32_devices_tick(state);
    assert((pending(state) & BIT_PUBLISHED) == 0);
    gfx2_free(state);
}

/* Over twenty ONCE frames of costs from 4,161 to at least 900,000 edges, acknowledging after
 * each rise, the rises equal FRAME_PUBLISHED. */
static void counts_agree(void)
{
    uint8_t *state = gfx2_machine();
    uint32_t rises = 0;
    uint32_t lowest = UINT32_MAX;
    uint32_t highest = 0;
    for (uint32_t frame = 0; frame < COST_FRAMES; frame++) {
        put_fill_list(state, frame * 12 / (COST_FRAMES - 1));
        assert(gfx2_commit(state) == 0);
        uint32_t cost = gfx2_reg(state, COMMIT_COST);
        lowest = cost < lowest ? cost : lowest;
        highest = cost > highest ? cost : highest;
        control(state, ONCE);
        uint32_t target = gfx2_reg(state, FRAME_PUBLISHED) + 1;
        while (gfx2_reg(state, FRAME_PUBLISHED) != target) {
            cons32_devices_tick(state);
            if (pending(state) & BIT_PUBLISHED) {
                rises++;
                ack(state, BIT_PUBLISHED);
            }
        }
        assert(rises == target);
    }
    assert(lowest == ZERO_COST && highest >= COST_MAX && highest < 4 * GFX2_VBLANK_EDGES);
    assert(gfx2_reg(state, FRAME_PUBLISHED) == COST_FRAMES && rises == COST_FRAMES);
    gfx2_free(state);
}

/* The interrupt line and the sequencer's endpoint see bit 10 alone. */
static void line_and_sequencer(void)
{
    uint8_t *state = gfx2_machine();
    assert(gfx2_commit(state) == 0);
    control(state, ONCE);
    gfx2_ticks(state, gfx2_edges_to_vblank(state));
    gfx2_ticks(state, gfx2_edges_to_vblank(state));
    ack(state, 0x3ff);
    assert(pending(state) == BIT_PUBLISHED);
    assert(cons32_devices_irq(state) == 0);
    assert(gfx2_write(state, IRQ_ENABLE_ADDRESS, BIT_START) == CONS32_BUS_READY);
    assert(cons32_devices_irq(state) == 0);
    assert(gfx2_write(state, IRQ_ENABLE_ADDRESS, BIT_PUBLISHED) == CONS32_BUS_READY);
    assert(cons32_devices_irq(state) == 1);
    assert(cons32_devices_seq_irq_access(state, CONS32_BUS_READ, GFX2_IRQ_PENDING, 0, 15,
                                         CONS32_BUS_PROFILE_V5_1) ==
           (CONS32_BUS_READY | BIT_PUBLISHED));
    assert(cons32_devices_seq_irq_access(state, CONS32_BUS_WRITE, IRQ_ACK_ADDRESS, BIT_PUBLISHED,
                                         15, CONS32_BUS_PROFILE_V5_1) == CONS32_BUS_READY);
    assert(pending(state) == 0 && cons32_devices_irq(state) == 0);
    gfx2_free(state);
}

void test_gfx2_publish(void)
{
    publish_raises();
    publish_and_start_same_tick();
    publish_without_flip_and_after_stop();
    no_publish_while_running();
    ack_same_edge();
    counts_agree();
    line_and_sequencer();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
