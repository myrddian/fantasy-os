/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "fs.h"

#include <string.h>

/* DirList's text (spec/abi/kernel-v1.md#files-and-directories): one line for each live entry but
 * . and .., in directory order, with the name as stored and a / after a directory's. */

/* The listing being written by dir_list. */
typedef struct Listing {
    uint8_t *buf;
    uint32_t max;
    uint32_t length;
    int32_t count;
} Listing;

static int32_t visit_list(const uint8_t *raw, void *context)
{
    Listing *listing = context;
    char text[NAME_BYTES + 4];
    DirEntry entry;
    uint32_t length;

    if (!dir_visit_other(raw, NULL)) {
        return 0;
    }
    entry_decode(raw, &entry);
    length = path_entry_text(&entry, text);
    text[length++] = '\n';
    if (listing->max - listing->length <= length) {
        return KERR_NO_SPACE;
    }
    memcpy(listing->buf + listing->length, text, length);
    listing->length += length;
    listing->count++;
    return 0;
}

/* Writes a line for each live entry but . and .., in directory order, and a NUL. Returns the
 * count, or -3 when the lines and the NUL do not fit in max bytes. */
int32_t dir_list(uint32_t dir, uint8_t *buf, uint32_t max)
{
    Listing listing;
    DirSlot slot;
    int32_t result;

    if (max == 0) {
        return KERR_NO_SPACE;
    }
    listing.buf = buf;
    listing.max = max;
    listing.length = 0;
    listing.count = 0;
    result = dir_scan(dir, &visit_list, &listing, &slot);
    buf[listing.length] = 0;
    return result < 0 ? result : listing.count;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
