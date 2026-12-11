/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_DEVICES_INTERNAL_H
#define CONS32_DEVICES_INTERNAL_H

#include "cons32_devices.h"

#include <stdbool.h>

enum register_index {
    TIMER0 = 0,
    TIMER1 = 3,
    INPUT_HEAD = 6,
    INPUT_COUNT,
    INPUT_DROPPED,
    MAIL_FLAGS,
    MAIL_IN,
    MAIL_OUT,
    DISK_LBA,
    DISK_STATUS,
    DISK_WAIT,
    DISK_COMMAND,
    DISK_SERVICE,
    DISK_REPLY_ERROR,
    DISK_TAG,
    MODE = 19,
    CURSOR,
    CURSOR_STYLE,
    IRQ_PENDING,
    IRQ_ENABLE,
    RAM_SIZE,
    GRAPHICS_SELECT,
    TRAM_INPUT_BYTES,
    TRAM_MAP_BYTES,
    TRAM_OUTPUT_BYTES,
    VRAM_BYTES,
    INPUT_FIFO = 32,
    REGISTER_WORDS = 64
};

#define REGISTER_OFFSET (CONS32_FONT_OFFSET + CONS32_FONT_BYTES)
#define SECTOR_OFFSET (CONS32_FRAME_BYTES + UINT32_C(1024))
#define INPUT_CAPACITY UINT32_C(32)

#define BUS_FAILURE (CONS32_BUS_READY | CONS32_BUS_ERROR)
#define BUS_REFUSAL(kind) (CONS32_BUS_READY | CONS32_BUS_REFUSED | \
                           ((uint64_t)CONS32_REFUSAL_ ## kind << CONS32_BUS_REFUSAL_SHIFT))

uint64_t device_bus_reply(uint64_t reply, uint32_t profile, bool write, uint32_t lanes);
uint64_t device_bus_v8_reply(uint64_t reply, bool list, bool write, uint32_t lanes);
uint64_t cons32_devices_bus_v8(uint8_t *state, uint32_t command, uint32_t address,
                              uint32_t data, uint32_t lanes, bool list);
uint64_t cons32_video_bus_v8(uint8_t *state, uint32_t command, uint32_t address,
                            uint32_t data, uint32_t lanes, uint32_t waited, bool list);

#define TEXT_MODES UINT32_C(3)
#define CURSOR_STYLE_RESET UINT32_C(0xfe03)
#define IRQ_MASK UINT32_C(0xff)
#define IRQ_MACHINE_MASK UINT32_C(0x1ff)
#define IRQ_V2_MASK UINT32_C(0x7ff)

enum irq_source {
    IRQ_TIMER0,
    IRQ_TIMER1,
    IRQ_INPUT,
    IRQ_DISK,
    IRQ_MAIL,
    IRQ_SOUND,
    IRQ_VBLANK,
    IRQ_BLIT,
    IRQ_SEQUENCER,
    IRQ_FRAME_START,
    IRQ_FRAME_PUBLISHED
};

static inline uint32_t le_read(const uint8_t *data)
{
    return (uint32_t)data[0] | (uint32_t)data[1] << 8 | (uint32_t)data[2] << 16 |
           (uint32_t)data[3] << 24;
}

static inline uint32_t reg_read(const uint8_t *state, uint32_t index)
{
    return le_read(state + REGISTER_OFFSET + 4 * index);
}

static inline void le_write(uint8_t *data, uint32_t value)
{
    for (uint32_t lane = 0; lane < 4; lane++) {
        data[lane] = (uint8_t)(value >> (8 * lane));
    }
}

static inline void reg_write(uint8_t *state, uint32_t index, uint32_t value)
{
    le_write(state + REGISTER_OFFSET + 4 * index, value);
}

void palette_reset(uint8_t *palette);
uint64_t device_transfer_bytes(uint8_t *bytes, bool write, uint32_t data, uint32_t lanes);

/* Text plane and boot font (text.c). */
void text_reset(uint8_t *state);
const uint8_t *text_boot_font(void);
uint64_t text_register_access(uint8_t *state, uint32_t offset, bool write, uint32_t data);

/* Interrupt controller (irq.c). */
void irq_raise(uint8_t *state, enum irq_source source);
void irq_tick_levels(uint8_t *state);
uint64_t irq_register_access(uint8_t *state, uint32_t offset, bool write, uint32_t data);
/* The mask of every source the machine has: 9 bits on a V1 machine, 10 on a V2 machine. */
uint32_t irq_machine_mask(const uint8_t *state);

/* The device rules that hold only between edges, as a snapshot is taken (devices.c). */
bool devices_between_edges_valid(const uint8_t *state);

/* RAM size register (ram_size.c). */
bool ram_size_valid(uint32_t ram_bytes);
uint64_t ram_size_register_access(const uint8_t *state, uint32_t offset, bool write);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
