/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "cpu_test.h"

#define RAM_SIZE UINT32_C(0xf005d000)
#define FAILURE (CONS32_BUS_READY | CONS32_BUS_ERROR)

static uint64_t read_word(uint8_t *state, uint32_t address)
{
    return cons32_devices_bus(state, CONS32_BUS_READ, address, 0, 15);
}

static uint64_t write_word(uint8_t *state, uint32_t address, uint32_t value)
{
    return cons32_devices_bus(state, CONS32_BUS_WRITE, address, value, 15);
}

/* A memory cycle on the 16 MiB reference board. */
static uint64_t cycle(uint8_t *ram, const uint8_t *rom, uint32_t command, uint32_t address,
                      uint32_t data, uint32_t lanes, uint32_t waited)
{
    return cons32_memory_cycle(ram, rom, CONS32_RAM_BYTES, command, address, data, lanes, waited);
}

void test_ram_top_and_unmapped(void)
{
    uint8_t *ram = calloc(CONS32_RAM_BYTES, 1);
    uint8_t *rom = calloc(CONS32_ROM_BYTES, 1);
    assert(ram != NULL && rom != NULL);
    assert(CONS32_RAM_BYTES == UINT32_C(0x01000000));
    assert(cycle(ram, rom, CONS32_BUS_READ, 0x00fffffc, 0, 15, 0) == 0);
    assert(cycle(ram, rom, CONS32_BUS_READ, 0x00fffffc, 0, 15, 1) == CONS32_BUS_READY);
    assert(cycle(ram, rom, CONS32_BUS_READ, 0x01000000, 0, 15, 0) ==
           (CONS32_BUS_READY | CONS32_BUS_ERROR));
    free(rom);
    free(ram);
}

/* At 32 MiB the RAM ends at 01FFFFFF and 02000000 is the first unmapped address. */
void test_ram_size_parameter(void)
{
    const uint32_t size = UINT32_C(0x02000000);
    const uint64_t error = CONS32_BUS_READY | CONS32_BUS_ERROR;
    uint8_t *ram = calloc(size, 1);
    uint8_t *rom = calloc(CONS32_ROM_BYTES, 1);
    assert(ram != NULL && rom != NULL);
    assert(CONS32_RAM_MAX_BYTES == UINT32_C(0x10000000));

    assert(cons32_memory_cycle(ram, rom, size, CONS32_BUS_WRITE, 0x01fffffc, 0x55667788, 15, 1) ==
           CONS32_BUS_READY);
    assert(cons32_memory_cycle(ram, rom, size, CONS32_BUS_READ, 0x01fffffc, 0, 15, 0) == 0);
    assert(cons32_memory_cycle(ram, rom, size, CONS32_BUS_READ, 0x01fffffc, 0, 15, 1) ==
           (CONS32_BUS_READY | 0x55667788));
    assert(cons32_memory_cycle(ram, rom, size, CONS32_BUS_READ, 0x01000000, 0, 15, 1) ==
           CONS32_BUS_READY);
    assert(cons32_memory_cycle(ram, rom, size, CONS32_BUS_READ, size, 0, 15, 0) == error);
    assert(cons32_memory_cycle(ram, rom, size, CONS32_BUS_WRITE, size, 0, 15, 0) == error);
    assert(cons32_memory_cycle(ram, rom, size, CONS32_BUS_READ, 0xeffffffc, 0, 15, 0) == error);
    free(rom);
    free(ram);
}

void test_memory_endpoint(void)
{
    uint8_t *ram = calloc(CONS32_RAM_BYTES, 1);
    uint8_t *rom = calloc(CONS32_ROM_BYTES, 1);
    assert(ram != NULL && rom != NULL);
    const uint32_t last_ram_word = CONS32_RAM_BYTES - 4;
    const uint32_t last_rom_word = UINT32_MAX - 3;
    const uint64_t error = CONS32_BUS_READY | CONS32_BUS_ERROR;

    assert(cycle(ram, rom, CONS32_BUS_WRITE, last_ram_word, 0xa1b2c3d4, 5, 0) == 0);
    assert(ram[last_ram_word] == 0);
    assert(cycle(ram, rom, CONS32_BUS_WRITE, last_ram_word, 0xa1b2c3d4, 5, 1) ==
           CONS32_BUS_READY);
    assert(cycle(ram, rom, CONS32_BUS_READ, last_ram_word, 0, 15, 1) ==
           (CONS32_BUS_READY | 0x00b200d4));
    assert(cycle(ram, rom, CONS32_BUS_READ, CONS32_RAM_BYTES, 0, 15, 0) == error);
    assert(cycle(ram, rom, CONS32_BUS_READ, UINT32_MAX, 0, 15, 0) == error);
    rom[CONS32_ROM_BYTES - 1] = 0xaa;
    assert(cycle(ram, rom, CONS32_BUS_READ, last_rom_word, 0, 15, 1) == 0);
    assert(cycle(ram, rom, CONS32_BUS_READ, last_rom_word, 0, 15, 2) ==
           (CONS32_BUS_READY | UINT32_C(0xaa000000)));
    assert(cycle(ram, rom, CONS32_BUS_WRITE, last_rom_word, 0, 15, 2) == error);
    assert(rom[CONS32_ROM_BYTES - 1] == 0xaa);
    free(rom);
    free(ram);
}

/* Restore accepts RAM sizes that are whole MiB from 16 MiB to 256 MiB. */
static void expect_ram_size_validation(uint8_t *state)
{
    static const uint32_t invalid[] = {0,          0x00f00000, 0x01000004, 0x01080000,
                                       0x10100000, 0x20000000, UINT32_MAX};
    uint8_t *word = state + CONS32_FONT_OFFSET + CONS32_FONT_BYTES + 4 * 24;
    for (uint32_t i = 0; i < sizeof invalid / sizeof invalid[0]; i++) {
        cons32_devices_reset(state, CONS32_RAM_BYTES);
        for (uint32_t lane = 0; lane < 4; lane++) {
            word[lane] = (uint8_t)(invalid[i] >> (8 * lane));
        }
        assert(!cons32_devices_valid(state));
    }
    cons32_devices_reset(state, UINT32_C(0x01100000));
    assert(cons32_devices_valid(state));
    cons32_devices_reset(state, CONS32_RAM_BYTES);
}

/* RAM_SIZE is one read-only full word. The rest of its page returns ERROR. */
void test_ram_size_register(void)
{
    uint8_t *state = calloc(CONS32_DEVICE_BYTES, 1);
    assert(state != NULL);
    cons32_devices_reset(state, UINT32_C(0x02000000));
    assert(read_word(state, RAM_SIZE) == (CONS32_BUS_READY | 0x02000000));
    assert(write_word(state, RAM_SIZE, 0x01000000) == FAILURE);
    assert(read_word(state, RAM_SIZE) == (CONS32_BUS_READY | 0x02000000));
    assert(read_word(state, RAM_SIZE + 4) == FAILURE);
    assert(read_word(state, RAM_SIZE + 0xffc) == FAILURE);
    assert(write_word(state, RAM_SIZE + 4, 0) == FAILURE);
    assert(cons32_devices_bus(state, CONS32_BUS_READ, RAM_SIZE, 0, 1) == FAILURE);
    assert(cons32_devices_bus(state, CONS32_BUS_READ, RAM_SIZE, 0, 7) == FAILURE);
    assert(cons32_devices_bus(state, CONS32_BUS_READ, RAM_SIZE + 2, 0, 15) == FAILURE);
    assert(cons32_devices_valid(state));

    cons32_devices_reset(state, CONS32_RAM_BYTES);
    assert(read_word(state, RAM_SIZE) == (CONS32_BUS_READY | CONS32_RAM_BYTES));
    cons32_devices_reset(state, CONS32_RAM_MAX_BYTES);
    assert(read_word(state, RAM_SIZE) == (CONS32_BUS_READY | CONS32_RAM_MAX_BYTES));
    assert(cons32_devices_valid(state));
    expect_ram_size_validation(state);
    free(state);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
