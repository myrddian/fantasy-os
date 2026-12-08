/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "fs.h"

#include <string.h>

/* The 64-byte directory entry (spec/disk/fat-v2.md#directory-entries): the name in bytes 0-39,
 * the attributes in byte 40, then the stamp, first cluster and size as little-endian words at 44,
 * 48 and 52. The other bytes are written as zeros. */

#define ATTRIBUTE_AT 40u
#define STAMP_AT 44u
#define CLUSTER_AT 48u
#define SIZE_AT 52u

static uint32_t word_at(const uint8_t *raw)
{
    return (uint32_t)raw[0] | (uint32_t)raw[1] << 8 | (uint32_t)raw[2] << 16 |
           (uint32_t)raw[3] << 24;
}

static void put_word(uint8_t *raw, uint32_t value)
{
    raw[0] = (uint8_t)value;
    raw[1] = (uint8_t)(value >> 8);
    raw[2] = (uint8_t)(value >> 16);
    raw[3] = (uint8_t)(value >> 24);
}

void entry_decode(const uint8_t *raw, DirEntry *entry)
{
    memcpy(entry->name, raw, NAME_BYTES);
    entry->is_dir = (raw[ATTRIBUTE_AT] & ATTRIBUTE_DIRECTORY) != 0;
    entry->stamp = word_at(raw + STAMP_AT);
    entry->cluster = word_at(raw + CLUSTER_AT);
    entry->size = word_at(raw + SIZE_AT);
}

/* Writes the entry over the 64 bytes at raw, with the reserved bytes 0. */
void entry_encode(uint8_t *raw, const DirEntry *entry)
{
    memset(raw, 0, ENTRY_BYTES);
    memcpy(raw, entry->name, NAME_BYTES);
    raw[ATTRIBUTE_AT] = entry->is_dir ? ATTRIBUTE_DIRECTORY : 0;
    put_word(raw + STAMP_AT, entry->stamp);
    put_word(raw + CLUSTER_AT, entry->cluster);
    put_word(raw + SIZE_AT, entry->size);
}

/* Changes only the first cluster field of the entry at raw. */
void entry_set_cluster(uint8_t *raw, uint32_t cluster)
{
    put_word(raw + CLUSTER_AT, cluster);
}

static uint8_t fold(uint8_t c)
{
    return c >= 'a' && c <= 'z' ? (uint8_t)(c - 'a' + 'A') : c;
}

/* Whether two NUL-padded names are equal once a-z are folded to A-Z. The padding makes names of
 * different lengths differ. */
bool entry_name_equal(const uint8_t *a, const uint8_t *b)
{
    uint32_t i;

    for (i = 0; i < NAME_BYTES; i++) {
        if (fold(a[i]) != fold(b[i])) {
            return false;
        }
    }
    return true;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
