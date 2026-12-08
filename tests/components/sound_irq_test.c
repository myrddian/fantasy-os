/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "sound_test.h"

static void start_irq_channel(uint8_t *state, uint32_t channel, uint32_t control)
{
    set_word(state, CHANNEL(channel) + CH_LENGTH, 1);
    set_word(state, CHANNEL(channel) + CH_RATE, 0x10000);
    set_word(state, CHANNEL(channel) + CH_CONTROL, CH_PLAY | control);
}

static void sound_irq_latch(uint8_t *state)
{
    cons32_devices_reset(state, CONS32_RAM_BYTES);
    set_word(state, IRQ_ENABLE_REG, SOUND_IRQ);
    start_irq_channel(state, 0, CH_IRQ);
    start_irq_channel(state, 7, CH_IRQ);
    tick(state, 362);
    expect_word(state, IRQ_PENDING_REG, 0);
    expect_word(state, SOUND_STATUS_REG, 0);
    assert(cons32_devices_irq(state) == 0);

    /* Acknowledge and clear STATUS in the bus phase of the edge where both channels end. */
    set_word(state, IRQ_ACK_REG, SOUND_IRQ);
    set_word(state, SOUND_STATUS_REG, 0xff);
    tick(state, 1);
    expect_word(state, IRQ_PENDING_REG, SOUND_IRQ);
    expect_word(state, SOUND_STATUS_REG, 0x81);
    assert(cons32_devices_irq(state) == 1);

    set_word(state, IRQ_ACK_REG, SOUND_IRQ);
    expect_word(state, SOUND_STATUS_REG, 0x81);
    assert(cons32_devices_irq(state) == 0);
    set_word(state, SOUND_STATUS_REG, 0xffffff01);
    expect_word(state, SOUND_STATUS_REG, 0x80);
    tick_frames(state, 1, 1);
    expect_word(state, IRQ_PENDING_REG, 0);
    set_word(state, SOUND_STATUS_REG, 0x80);
    expect_word(state, SOUND_STATUS_REG, 0);
}

static void sound_irq_masked_by_control(uint8_t *state)
{
    cons32_devices_reset(state, CONS32_RAM_BYTES);
    set_word(state, IRQ_ENABLE_REG, SOUND_IRQ);
    start_irq_channel(state, 0, 0);
    tick(state, 363);
    expect_word(state, CHANNEL(0) + CH_POSITION, 1);
    expect_word(state, SOUND_STATUS_REG, 0);
    expect_word(state, IRQ_PENDING_REG, 0);
    assert(cons32_devices_irq(state) == 0);
}

static void sound_irq_masked_at_controller(uint8_t *state)
{
    cons32_devices_reset(state, CONS32_RAM_BYTES);
    start_irq_channel(state, 0, CH_IRQ);
    tick(state, 363);
    expect_word(state, SOUND_STATUS_REG, 1);
    expect_word(state, IRQ_PENDING_REG, SOUND_IRQ);
    assert(cons32_devices_irq(state) == 0);
    set_word(state, SOUND_STATUS_REG, 1);
    expect_word(state, IRQ_PENDING_REG, SOUND_IRQ);
    set_word(state, IRQ_ENABLE_REG, SOUND_IRQ);
    assert(cons32_devices_irq(state) == 1);
}

void test_sound_irq(uint8_t *state)
{
    sound_irq_latch(state);
    sound_irq_masked_by_control(state);
    sound_irq_masked_at_controller(state);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
