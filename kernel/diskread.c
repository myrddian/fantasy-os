/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "fs.h"

#include <string.h>

/* DiskRead, the one raw view of the medium (spec/abi/kernel-v2.md#disk), for a checker such as
 * fsck. It takes the file system lock, so a sector never shows a file call half done, and every
 * file call writes the table through before it returns, so the medium holds what the kernel uses.
 * It reads one sector into the lock's own buffer and copies it out, so buf needs no alignment.
 * There is no raw write. */

static Sector sector;

int32_t DiskRead(uint32_t lba, uint8_t *buf)
{
    int32_t result = lba >= disk_sectors() ? KERR_INVALID : fs_check_buffer(buf, SECTOR_BYTES);

    if (result != 0) {
        return result;
    }
    fs_enter();
    result = fat_status() == 0 ? disk_read(lba, &sector) : KERR_CORRUPT;
    if (result == 0) {
        memcpy(buf, sector.bytes, SECTOR_BYTES);
    }
    return fs_end(result);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
