/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "list_internal.h"

#include "cons32_devices.h"

bool list_range(uint32_t base, uint32_t bytes, uint32_t address, uint32_t length)
{
    return length != 0 && address >= base && length <= bytes && address - base <= bytes - length;
}

static bool optional_range(uint32_t bytes, uint32_t address, uint32_t length)
{
    return length == 0 ? address == 0 : (address & 3u) == 0 && list_range(0, bytes, address, length);
}

static bool overlap(uint32_t first, uint32_t first_bytes, uint32_t second, uint32_t second_bytes)
{
    return first_bytes != 0 && second_bytes != 0 &&
           first < second + second_bytes && second < first + first_bytes;
}

bool list_config_valid(const ListConfig *config, uint32_t ram_bytes, bool graphics_v2)
{
    if (config->list_count == 0 || config->list_count > LIST_MAX_PAIRS ||
        config->system_target != 0 || config->desc_count > LIST_MAX_DESCRIPTORS ||
        config->data_bytes > LIST_MAX_DATA_BYTES ||
        (config->data_bytes & 3u) || (config->authority & ~UINT32_C(0x00ffff03)) ||
        (config->authority & 3u) == 3u ||
        (!(config->authority & LIST_SOUND) && (config->authority & 0x00ffff00u))) {
        return false;
    }
    if ((config->authority & LIST_SAMPLE_MASK) &&
        ((config->authority & 0xff00u) || config->desc_count || config->data_bytes)) {
        return false;
    }
    uint32_t list_bytes = 8 * config->list_count;
    uint32_t desc_bytes = LIST_DESCRIPTOR_BYTES * config->desc_count;
    if (!optional_range(ram_bytes, config->list_base, list_bytes) ||
        !optional_range(ram_bytes, config->desc_base, desc_bytes) ||
        !optional_range(ram_bytes, config->data_base, config->data_bytes) ||
        overlap(config->list_base, list_bytes, config->desc_base, desc_bytes) ||
        overlap(config->list_base, list_bytes, config->data_base, config->data_bytes) ||
        overlap(config->desc_base, desc_bytes, config->data_base, config->data_bytes)) {
        return false;
    }
    if (config->graphics_bytes == 0) {
        return config->graphics_base == 0;
    }
    /* Graphics scratch is retired on a V2 machine: a scratch claim is an invalid configuration. */
    return !graphics_v2 && (config->authority & LIST_GRAPHICS) != 0 &&
           ((config->graphics_bytes | config->graphics_base) & 3u) == 0 &&
           list_range(CONS32_BLIT_SCRATCH_BASE, CONS32_BLIT_SCRATCH_BYTES, config->graphics_base,
                      config->graphics_bytes);
}

static bool data_overlaps_commands(const ListConfig *data, const ListConfig *commands)
{
    return overlap(data->data_base, data->data_bytes, commands->list_base, 8 * commands->list_count) ||
           overlap(data->data_base, data->data_bytes, commands->desc_base,
                   LIST_DESCRIPTOR_BYTES * commands->desc_count);
}

bool list_config_conflicts(const ListConfig *config, const ListConfig *other)
{
    return (config->authority & other->authority & 0x00ffff00u) != 0 ||
           data_overlaps_commands(config, other) || data_overlaps_commands(other, config);
}

/* GRAPHICS move targets: the stage alias and DISPLAY_COPPER, and on a V1 machine also scene
 * SUBMIT, SCENE_COPPER and the guarded Blitter kick (peripherals v14, Sequencer). */
static bool graphics_move_valid(uint32_t address, bool graphics_v2)
{
    if (list_range(LIST_STAGE_BASE, 4 * LIST_STAGE_WORDS, address, 4) ||
        address == CONS32_VIDEO_BASE + 0x09cu) {
        return true;
    }
    return !graphics_v2 && (address == CONS32_VIDEO_BASE + 0x004u ||
                            address == CONS32_VIDEO_BASE + 0x094u ||
                            address == CONS32_VIDEO_BASE + 0x108u);
}

bool list_move_valid(const ListConfig *config, uint32_t address, bool graphics_v2)
{
    if (address & 3u) {
        return false;
    }
    uint32_t first = CONS32_SOUND_BASE + 0x400u;
    if ((config->authority & LIST_SOUND) &&
        list_range(first, 0x40u * CONS32_SOUND_VOICE_COUNT, address, 4)) {
        uint32_t offset = address - first;
        uint32_t voice = offset / 0x40u;
        return offset % 0x40u <= 0x1cu && (config->authority & (1u << (8 + voice)));
    }
    return (config->authority & LIST_GRAPHICS) && graphics_move_valid(address, graphics_v2);
}

/* The copy windows a V2 machine keeps: the glyph memories and the Display Copper banks. */
static bool graphics_v2_range(uint32_t address, uint32_t bytes)
{
    return list_range(CONS32_GLYPH_MAP_BASE, CONS32_GLYPH_MAP_BYTES, address, bytes) ||
           list_range(CONS32_GLYPH_RAM_BASE, CONS32_GLYPH_RAM_BYTES, address, bytes) ||
           list_range(CONS32_COPPER_BANK_BASE + 2 * CONS32_COPPER_BANK_BYTES,
                      CONS32_COPPER_BANK_BYTES, address, bytes) ||
           list_range(CONS32_COPPER_BANK_BASE + 3 * CONS32_COPPER_BANK_BYTES,
                      CONS32_COPPER_BANK_BYTES, address, bytes);
}

static bool graphics_range(const ListConfig *config, uint32_t address, uint32_t bytes)
{
    const struct {
        uint32_t base, bytes;
    } windows[] = {
        {CONS32_MMIO_BASE, CONS32_FRAME_BYTES}, {CONS32_GFX_BASE, CONS32_HIRES_BYTES},
        {UINT32_C(0xf0200000), 262144}, {UINT32_C(0xf0240000), 32768},
        {UINT32_C(0xf0248000), 32768}, {UINT32_C(0xf0250000), 8192},
        {CONS32_GLYPH_MAP_BASE, CONS32_GLYPH_MAP_BYTES},
        {CONS32_GLYPH_RAM_BASE, CONS32_GLYPH_RAM_BYTES}
    };
    if (list_range(config->graphics_base, config->graphics_bytes, address, bytes)) {
        return true;
    }
    for (uint32_t i = 0; i < sizeof(windows) / sizeof(windows[0]); i++) {
        if (list_range(windows[i].base, windows[i].bytes, address, bytes)) {
            return true;
        }
    }
    for (uint32_t i = 0; i < 4; i++) {
        if (list_range(CONS32_COPPER_BANK_BASE + i * CONS32_COPPER_BANK_BYTES,
                       CONS32_COPPER_BANK_BYTES, address, bytes)) {
            return true;
        }
    }
    return false;
}

bool list_copy_valid(const ListConfig *config, const uint32_t *desc, bool graphics_v2)
{
    if (desc[2] == 0 || desc[2] > LIST_MAX_COPY_WORDS || desc[3] > 1 ||
        ((desc[0] | desc[1]) & 3u) || !(config->authority & LIST_GRAPHICS)) {
        return false;
    }
    uint32_t bytes = 4 * desc[2];
    bool target = graphics_v2 ? graphics_v2_range(desc[1], bytes)
                              : graphics_range(config, desc[1], bytes);
    return list_range(config->data_base, config->data_bytes, desc[0], bytes) &&
           (target ||
            (desc[3] == 0 && list_range(LIST_STAGE_BASE, 4 * LIST_STAGE_WORDS, desc[1], bytes)));
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
