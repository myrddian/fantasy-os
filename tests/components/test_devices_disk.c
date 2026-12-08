/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "device_test.h"

#undef NDEBUG
#include <assert.h>
#include <string.h>

static void external_disk(uint8_t *state)
{
    uint8_t sector[CONS32_SECTOR_BYTES] = {0x56, 0x34, 0x12};
    uint8_t captured[CONS32_SECTOR_BYTES];
    uint32_t lba = 0, tag = 0;
    cons32_devices_reset(state, CONS32_RAM_BYTES);
    assert(cons32_disk_service(state, CONS32_DISK_EXTERNAL));
    assert(write_word(state, DISK + 512, 17) == CONS32_BUS_READY);
    assert(write_word(state, DISK + 520, 1) == CONS32_BUS_READY);
    tick(state, 1024);
    assert(read_word(state, DISK + 516) == (CONS32_BUS_READY | 1));
    assert(cons32_disk_request(state, &lba, &tag, NULL) == 1 && lba == 17);
    assert(!cons32_disk_reply(state, 1, 16, tag, 1, sector));
    assert(!cons32_disk_reply(state, 1, 17, tag, 1, NULL));
    assert(cons32_disk_reply(state, 1, 17, tag, 1, sector));
    assert(!cons32_disk_reply(state, 1, 17, tag, 1, sector));
    assert(read_word(state, DISK) == FAILURE);
    tick(state, 1);
    assert(read_word(state, DISK) == (CONS32_BUS_READY | 0x123456));
    assert(write_word(state, DISK + 520, 0) == CONS32_BUS_READY);
    assert(write_word(state, DISK, 0xabcdef) == CONS32_BUS_READY);
    assert(write_word(state, DISK + 520, 2) == CONS32_BUS_READY);
    assert(cons32_disk_request(state, &lba, &tag, captured) == 2 && lba == 17);
    assert(captured[0] == 0xef && captured[1] == 0xcd && captured[2] == 0xab);
    assert(cons32_disk_reply(state, 2, 17, tag, 0, NULL));
    tick(state, 1);
    assert(read_word(state, DISK + 516) == (CONS32_BUS_READY | 4));
    uint8_t *image = state + CONS32_DISK_OFFSET + 17 * CONS32_SECTOR_BYTES;
    assert(memcmp(image, sector, sizeof sector) == 0);
    assert(write_word(state, DISK + 520, 2) == CONS32_BUS_READY);
    assert(!cons32_disk_reply(state, 2, 17, tag, 1, NULL)); /* stale write to the same LBA */
    assert(cons32_disk_request(state, &lba, &tag, NULL) == 2);
    assert(cons32_disk_reply(state, 2, 17, tag, 1, NULL));
    tick(state, 1);
    assert(memcmp(image, captured, sizeof captured) == 0);
    assert(write_word(state, DISK + 520, 1) == CONS32_BUS_READY);
    cons32_devices_reset(state, CONS32_RAM_BYTES);
    assert(!cons32_disk_reply(state, 1, 17, tag, 1, sector));
    assert(!cons32_disk_request(state, &lba, &tag, NULL));
}

void test_disk(uint8_t *state)
{
    external_disk(state);
    assert(cons32_disk_service(state, 32)); /* Inject a known image response deadline. */
    assert(write_word(state, DISK, 0x12345678) == CONS32_BUS_READY);
    assert(write_word(state, DISK + 512, 255) == CONS32_BUS_READY);
    assert(write_word(state, DISK + 520, 2) == CONS32_BUS_READY);
    assert(read_word(state, DISK) == FAILURE);
    assert(write_word(state, DISK + 512, 0) == FAILURE);
    tick(state, 31);
    assert(read_word(state, DISK + 516) == (CONS32_BUS_READY | 1));
    assert(state[CONS32_DISK_OFFSET + 255 * 512] == 0);
    tick(state, 1);
    assert(read_word(state, DISK + 516) == (CONS32_BUS_READY | 2));
    cons32_devices_reset(state, CONS32_RAM_BYTES);
    assert(read_word(state, DISK) == CONS32_BUS_READY);
    assert(write_word(state, DISK + 512, 255) == CONS32_BUS_READY);
    assert(write_word(state, DISK + 520, 1) == CONS32_BUS_READY);
    tick(state, 32);
    assert(read_word(state, DISK) == (CONS32_BUS_READY | 0x12345678));
}

void test_disk_last_sector(uint8_t *state)
{
    cons32_devices_reset(state, CONS32_RAM_BYTES);
    assert(CONS32_SECTOR_COUNT == 65536);
    assert(write_word(state, DISK + 512, 65535) == CONS32_BUS_READY);
    assert(write_word(state, DISK + 520, 1) == CONS32_BUS_READY);
    tick(state, 32);
    assert(read_word(state, DISK + 516) == (CONS32_BUS_READY | 2));
    assert(write_word(state, DISK + 512, 65536) == CONS32_BUS_READY);
    assert(write_word(state, DISK + 520, 1) == CONS32_BUS_READY);
    assert(read_word(state, DISK + 516) == (CONS32_BUS_READY | 3));
}

/* SECTORS: a read-only full word that holds the medium's sector count. */
void test_disk_sectors(uint8_t *state)
{
    cons32_devices_reset(state, CONS32_RAM_BYTES);
    assert(read_word(state, DISK + 524) == (CONS32_BUS_READY | 65536));
    assert(write_word(state, DISK + 524, 1) == FAILURE);
    assert(read_word(state, DISK + 524) == (CONS32_BUS_READY | 65536));
    assert(cons32_devices_bus(state, CONS32_BUS_READ, DISK + 524, 0, 3) == FAILURE);
    assert(cons32_devices_bus(state, CONS32_BUS_WRITE, DISK + 524, 0, 1) == FAILURE);
    assert(read_word(state, DISK + 528) == FAILURE);

    assert(write_word(state, DISK + 512, 7) == CONS32_BUS_READY);
    assert(write_word(state, DISK + 520, 1) == CONS32_BUS_READY);
    assert(read_word(state, DISK + 524) == (CONS32_BUS_READY | 65536));
    tick(state, 32);
    assert(read_word(state, DISK + 516) == (CONS32_BUS_READY | 2));
    assert(read_word(state, DISK + 512) == (CONS32_BUS_READY | 7));
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
