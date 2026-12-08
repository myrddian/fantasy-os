/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "fs.h"

#include <string.h>

/* A file's data in its chain (spec/disk/fat-v1.md#allocation-table). The last cluster is zero
 * padded. Every chain here is one that fat.c allocated or accepted, so it is long enough, but a
 * cluster outside the data area still stops a transfer with -8 rather than reach another sector. */

static Sector work;

uint32_t chain_clusters_for(uint32_t bytes)
{
    return bytes / SECTOR_BYTES + (bytes % SECTOR_BYTES != 0);
}

static uint32_t smaller(uint32_t a, uint32_t b)
{
    return a < b ? a : b;
}

/* Stores size bytes of data in the chain from first, zero padding the last cluster. */
int32_t chain_write(uint32_t first, const uint8_t *data, uint32_t size)
{
    uint32_t cluster = first;
    uint32_t done;

    for (done = 0; done < size; done += SECTOR_BYTES) {
        uint32_t count = smaller(SECTOR_BYTES, size - done);
        int32_t result;

        if (!fat_is_data(cluster)) {
            return KERR_CORRUPT;
        }
        memset(work.bytes, 0, SECTOR_BYTES);
        memcpy(work.bytes, data + done, count);
        result = disk_write(cluster, &work);
        if (result != 0) {
            return result;
        }
        cluster = fat_next(cluster);
    }
    return 0;
}

static int32_t read_cluster(uint32_t cluster, uint8_t *out, uint32_t count, uint32_t offset,
                            bool direct)
{
    if (!fat_is_data(cluster)) {
        return KERR_CORRUPT;
    }
#if __CONS32_PROFILE__
    if (direct && count == SECTOR_BYTES && ((uint32_t)out & 3u) == 0) {
        return disk_read_file(cluster, out);
    }
#else
    (void)direct;
#endif
    int32_t result = disk_read(cluster, &work);
    if (result == 0) {
        memcpy(out, work.bytes + offset, count);
    }
    return result;
}

/* Reads size bytes starting at a byte offset in the validated chain. */
int32_t chain_read(uint32_t first, uint8_t *out, uint32_t size, uint32_t offset, bool direct)
{
    uint32_t cluster;
    uint32_t done = 0;

    if (size == 0) {
        return 0;
    }
    cluster = fat_cluster_at(first, offset / SECTOR_BYTES);
    offset %= SECTOR_BYTES;
    while (done < size) {
        uint32_t count = smaller(SECTOR_BYTES - offset, size - done);
        int32_t result = read_cluster(cluster, out + done, count, offset, direct);

        if (result != 0) {
            return result;
        }
        done += count;
        offset = 0;
        cluster = fat_next(cluster);
    }
    return 0;
}

/* Stores size bytes of data after the first old_size bytes of the chain from first, whose new
 * clusters are already linked. The free tail of the old last cluster is filled first, keeping
 * its bytes before old_size, and each new cluster is zero filled beyond the data. */
int32_t chain_append(uint32_t first, uint32_t old_size, const uint8_t *data, uint32_t size)
{
    uint32_t cluster = fat_cluster_at(first, old_size / SECTOR_BYTES);
    uint32_t offset = old_size % SECTOR_BYTES;
    uint32_t done = 0;

    while (done < size) {
        uint32_t count = smaller(SECTOR_BYTES - offset, size - done);
        int32_t result = fat_is_data(cluster) ? 0 : KERR_CORRUPT;

        if (result == 0 && offset != 0) {
            result = disk_read(cluster, &work);
        } else {
            memset(work.bytes, 0, SECTOR_BYTES);
        }
        if (result == 0) {
            memcpy(work.bytes + offset, data + done, count);
            result = disk_write(cluster, &work);
        }
        if (result != 0) {
            return result;
        }
        done += count;
        offset = 0;
        cluster = fat_next(cluster);
    }
    return 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
