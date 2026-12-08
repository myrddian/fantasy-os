/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include <cons32.h>
#include <kernel.h>
#include <string.h>

#define CHECK(test) do { \
    if (!(test)) { \
        Print("block check %d\n", __LINE__); \
        return 1; \
    } \
} while (0)

static uint32_t words[64];
static uint32_t output[64];
static uint8_t bytes[256];
static uint32_t order;

static uint32_t *record_ptr(uint32_t *ptr, uint32_t token)
{
    order = order * 10u + token;
    return ptr;
}

static uint32_t record_count(uint32_t n)
{
    order = order * 10u + 3;
    return n;
}

static int blocks(void)
{
    CHECK(__builtin_fillw(words, 0x12345678u, 64) == 0);
    CHECK(__builtin_movew(record_ptr(output, 1), record_ptr(words, 2), record_count(64)) == 0);
    CHECK(order == 123 && output[0] == 0x12345678u && output[63] == 0x12345678u);
    CHECK(__builtin_fillb(bytes + 1, 0x123u, 131) == 0);
    CHECK(__builtin_moveb(bytes + 3, bytes + 1, 131) == 0);
    CHECK(bytes[0] == 0 && bytes[133] == 0x23u && bytes[134] == 0);
    CHECK(__builtin_moveb((uint8_t *)1, (const uint8_t *)3, 0) == 0);
    CHECK(__builtin_movew(output + 1, output, record_count(0x80000001u)) == 0x80000001u);
    CHECK(order == 1233 && output[1] == 0x12345678u);
    CHECK(__builtin_movew(output, CONS32_IRQ_ACK, 3) == 3 && output[0] == 0x12345678u);
    CHECK(__builtin_outw(CONS32_MAILBOX_SEND, words, 3) == 2);
    return 0;
}

static int checked_access(void)
{
    uint32_t value = 0;
    uint32_t status;
    uint32_t disable_status;
    uint32_t disabled;

    CHECK(__builtin_rdctx(7) == 1);
    __builtin_wrctx(11, 0xffffffffu);
    __builtin_wrctx(12, 0xf0055008u);
    __builtin_wrctx(13, 0x105u);
    status = __builtin_mmio_read32(CONS32_IRQ_ACK, &value);
    CHECK(status == 1 && value == 0xffffffffu && __builtin_rdctx(7) == 1);
    CHECK(__builtin_mmio_read32(CONS32_RAM_SIZE, &value) == 0 && value >= 16u * 1024u * 1024u);
    status = __builtin_mmio_write32((volatile uint32_t *)CONS32_RAM_SIZE, 0);
    CHECK(status == 0x101u && __builtin_rdctx(7) == 1);
    __builtin_di();
    disable_status = __builtin_mmio_read32(CONS32_IRQ_ACK, &value);
    disabled = __builtin_rdctx(7);
    __builtin_ei();
    CHECK(disable_status == 1 && disabled == 0 && value == 0xffffffffu);
    CHECK(__builtin_rdctx(11) == 0xffffffffu && __builtin_rdctx(12) == 0xf0055008u &&
          __builtin_rdctx(13) == 0x105u);
    return 0;
}

static int libc_ranges(void)
{
    for (uint32_t i = 0; i < sizeof(bytes); i++) {
        bytes[i] = (uint8_t)i;
    }
    CHECK(memmove(bytes + 5, bytes + 1, 151) == bytes + 5);
    CHECK(bytes[4] == 4 && bytes[5] == 1 && bytes[155] == 151 && bytes[156] == 156);
    CHECK(memmove(bytes + 2, bytes + 5, 148) == bytes + 2 && bytes[149] == 148);
    CHECK(memcpy(bytes + 173, bytes + 1, 65) == bytes + 173 && bytes[237] == bytes[65]);
    CHECK(memcpy(bytes + 197, bytes + 2, 55) == bytes + 197 && bytes[251] == bytes[56]);
    uint8_t before = bytes[10];
    uint8_t after = bytes[144];
    CHECK(memset(bytes + 11, 0x1fe, 133) == bytes + 11);
    CHECK(bytes[10] == before && bytes[11] == 254 && bytes[143] == 254 && bytes[144] == after);
    CHECK(memset(bytes + 250, 0x42, 3) == bytes + 250 && bytes[252] == 0x42 && bytes[253] == 253);
    CHECK(memmove(NULL, NULL, 0) == NULL);
    return 0;
}

int main(void)
{
    return blocks() || checked_access() || libc_ranges() ? 1 : 83;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
