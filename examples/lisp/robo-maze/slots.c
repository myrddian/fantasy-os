/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "slots.h"
#include "band.h"

#include <kernel.h>

static const char *paths[RM_SLOT_COUNT][3] = {
    {"/WORK/ROBOMAZE.A", "/WORK/ROBOMAZE.B", "/WORK/ROBOMAZE.INF"},
    {"/WORK/RMAZE2.A", "/WORK/RMAZE2.B", "/WORK/RMAZE2.INF"},
    {"/WORK/RMAZE3.A", "/WORK/RMAZE3.B", "/WORK/RMAZE3.INF"},
};
static int active = 1;

typedef struct SlotSummary {
    uint32_t magic, generation, seed, floor, turns;
} SlotSummary;

#define SUMMARY_MAGIC 0x31534d52u /* RMS1 */

void rm_select_slot(int slot)
{
    active = slot;
}

int rm_active_slot(void)
{
    return active;
}

const char *rm_slot_band(int generation_file)
{
    return paths[active - 1][generation_file];
}

void rm_slot_info(int slot, RmSlotInfo *info)
{
    *info = (RmSlotInfo){0};
    uint32_t latest = 0;
    for (int i = 0; i < 2; i++) {
        uint32_t header[BAND_HEADER / 4];
        int32_t size = FileReadAt(paths[slot - 1][i], (uint8_t *)header, sizeof(header), 0);
        if (size == KERR_NOT_FOUND) {
            continue;
        }
        /* Only resume reads and validates the complete world; keep unknown files occupied. */
        info->occupied = true;
        if (size >= (int32_t)sizeof(header) && header[0] == BAND_MAGIC &&
            header[1] == BAND_VERSION && header[3] > latest) {
            latest = header[3];
        }
    }
    SlotSummary summary;
    if (latest &&
        FileReadAt(paths[slot - 1][2], (uint8_t *)&summary, sizeof(summary), 0) ==
            (int32_t)sizeof(summary) &&
        summary.magic == SUMMARY_MAGIC && summary.generation == latest) {
        info->described = true;
        info->seed = summary.seed;
        info->floor = summary.floor;
        info->turns = summary.turns;
    }
}

void rm_slot_describe(uint32_t generation, uint32_t seed, uint32_t floor, uint32_t turns)
{
    /* The preview is optional. A legacy or missing preview always permits loading. */
    SlotSummary summary = {SUMMARY_MAGIC, generation, seed, floor, turns};
    FileWrite(paths[active - 1][2], (uint8_t *)&summary, sizeof(summary));
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
