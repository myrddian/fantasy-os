/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "graphics_layout.h"

/* Sets the sticky PENDING bit of one source. PENDING latches whether or not it is enabled. */
void irq_raise(uint8_t *state, enum irq_source source)
{
    reg_write(state, IRQ_PENDING, reg_read(state, IRQ_PENDING) | (UINT32_C(1) << source));
}

/* The level sources set their bit on every device tick that finds them asserted. */
void irq_tick_levels(uint8_t *state)
{
    if (reg_read(state, INPUT_COUNT) != 0) {
        irq_raise(state, IRQ_INPUT);
    }
    if (reg_read(state, MAIL_FLAGS) & 1) {
        irq_raise(state, IRQ_MAIL);
    }
}

/* PENDING at offset 0 is read-only, ENABLE at 4 is read/write and ACK at 8 is write-only. */
static uint64_t irq_access(uint8_t *state, uint32_t offset, bool write, uint32_t data,
                           uint32_t mask)
{
    switch (offset) {
    case 0:
        return write ? BUS_REFUSAL(DIRECTION) : (CONS32_BUS_READY | (reg_read(state, IRQ_PENDING) & mask));
    case 4:
        if (!write) {
            return CONS32_BUS_READY | (reg_read(state, IRQ_ENABLE) & mask);
        }
        reg_write(state, IRQ_ENABLE, (reg_read(state, IRQ_ENABLE) & ~mask) | (data & mask));
        return CONS32_BUS_READY;
    case 8:
        if (!write) {
            return BUS_REFUSAL(DIRECTION);
        }
        reg_write(state, IRQ_PENDING, reg_read(state, IRQ_PENDING) & ~(data & mask));
        return CONS32_BUS_READY;
    default:
        return BUS_FAILURE;
    }
}

/* A V2 machine widens PENDING, ENABLE and ACK to 11 bits for every master (peripherals v14). */
uint32_t irq_machine_mask(const uint8_t *state)
{
    return graphics_is_v2(state) ? IRQ_V2_MASK : IRQ_MACHINE_MASK;
}

uint64_t irq_register_access(uint8_t *state, uint32_t offset, bool write, uint32_t data)
{
    return irq_access(state, offset, write, data, graphics_is_v2(state) ? IRQ_V2_MASK : IRQ_MASK);
}

uint64_t cons32_devices_seq_irq_access(uint8_t *state, uint32_t command, uint32_t address,
                                       uint32_t data, uint32_t lanes, uint32_t profile)
{
    if (command == CONS32_BUS_IDLE) {
        return 0;
    }
    if ((command != CONS32_BUS_READ && command != CONS32_BUS_WRITE) ||
        address < CONS32_IRQ_BASE || address > CONS32_IRQ_BASE + 8 || (address & 3u) ||
        lanes == 0 || lanes > 15) {
        return BUS_FAILURE;
    }
    bool write = command == CONS32_BUS_WRITE;
    uint64_t reply = lanes != 15 ? BUS_REFUSAL(WIDTH) :
                     irq_access(state, address - CONS32_IRQ_BASE, write, data,
                                irq_machine_mask(state));
    return device_bus_reply(reply, profile, write, lanes);
}

void cons32_devices_seq_irq(uint8_t *state)
{
    irq_raise(state, IRQ_SEQUENCER);
}

uint32_t cons32_devices_irq(const uint8_t *state)
{
    return (reg_read(state, IRQ_PENDING) & reg_read(state, IRQ_ENABLE)) != 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
