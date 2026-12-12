/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "cons32_machine.h"

#include "../devices/gfx2_internal.h"
#include "../devices/video_list_storage.h"
#include "list_bus.h"
#include "snapshot_list_check.h"

/* The joint check of a CPU block and a device array (snapshot format v19, Restore,
 * "Cross-checks"). Each part was validated alone; these are the rules that need both. */

static bool unused_device_words_clear(const uint8_t *devices)
{
    for (uint32_t i = 281; i < CONS32_SEQ_DEVICE_WORDS; i++) {
        if ((i < VIDEO_LIST_STAGE_VALUES || i >= VIDEO_LIST_STAGE_VALUES + VIDEO_LIST_STAGE_WORDS) &&
            le_read(devices + graphics_layout(devices)->seq_device + 4 * i) != 0) {
            return false;
        }
    }
    return true;
}

/* Ruling H6: Graphics V2 word 18 needs a CPU-owned latched request for a working bank. A list
 * channel never owns one, since the banks are not sequencer endpoints. */
static bool long_access_valid(const Cpu *cpu, const uint8_t *devices)
{
    if (!graphics_is_v2(devices) || gfx2_word(devices, GFX2_LONG_ACCESS) == 0) {
        return true;
    }
    const BusState *bus = &cpu->bus;
    return !list_bus_occupied(cpu) &&
           gfx2_long_access_valid(devices, bus->command, bus->address, bus->waited);
}

/* The stage record against the video state and every channel's next beat under the selection
 * are snapshot_list_devices_valid's (list_video_state_valid, list_request_for, list_copy_valid
 * and list_move_valid, each given graphics_is_v2). */
uint32_t cons32_machine_state_valid(const void *state, const uint8_t *devices, uint32_t ram_bytes)
{
    const Cpu *cpu = state;
    uint32_t pending = reg_read(devices, IRQ_PENDING);
    bool event_reasserted = !list_irq_pending(&cpu->list) || (pending & (1u << IRQ_SEQUENCER)) != 0;
    /* Agreement: contract 8 goes with Graphics V1 and contract 9 with V2. */
    bool agree = cpu->bus_contract_9 == graphics_is_v2(devices);
    return agree && ram_size_valid(ram_bytes) && reg_read(devices, RAM_SIZE) == ram_bytes &&
           cons32_devices_valid(devices) && devices_between_edges_valid(devices) &&
           unused_device_words_clear(devices) && event_reasserted &&
           snapshot_list_devices_valid(cpu, devices, ram_bytes) && long_access_valid(cpu, devices);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
