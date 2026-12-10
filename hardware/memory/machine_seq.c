/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "cons32_machine.h"

#include "../devices/graphics_layout.h"
#include "../devices/internal.h"
#include "../devices/sound_pcm.h"
#include "../devices/video_list_storage.h"
#include "list_internal.h"
#include "list_video.h"
#include "machine_list.h"
#include "snapshot_list_check.h"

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
           snapshot_list_devices_valid(cpu, devices, ram_bytes);
}

void cons32_machine_seq_reset(void *state, uint8_t *devices)
{
    Cpu *cpu = state;
    cpu->list = (ListEngine){0};
    cpu->list_bus = (ListBus){.enabled = true};
    sound_pcm_clear(devices);
    list_video_reset(devices);
    reg_write(devices, IRQ_PENDING, reg_read(devices, IRQ_PENDING) & ~(1u << IRQ_SEQUENCER));
}

uint32_t cons32_machine_seq_peek(const void *state, const uint8_t *devices, uint32_t address,
                                 uint32_t *value)
{
    const Cpu *cpu = state;
    if (!cpu->list_bus.enabled) {
        return 0;
    }
    ListDeviceView view = machine_list_device_view(cpu, devices, reg_read(devices, RAM_SIZE));
    return list_control_peek(&cpu->list, &view, address, value);
}

static bool ranges_overlap(uint32_t address, uint32_t bytes, uint32_t base, uint32_t size)
{
    return size != 0 && (uint64_t)address < (uint64_t)base + size &&
           (uint64_t)base < (uint64_t)address + bytes;
}

uint32_t cons32_machine_seq_overlap(const void *state, uint32_t address, uint32_t bytes)
{
    const Cpu *cpu = state;
    if (!cpu->list_bus.enabled || bytes == 0) {
        return 0;
    }
    for (uint32_t i = 0; i < LIST_CHANNEL_COUNT; i++) {
        const ListChannel *job = &cpu->list.channels[i];
        const ListConfig *config = &job->config;
        if (list_channel_active(job) &&
            (ranges_overlap(address, bytes, config->list_base, 8 * config->list_count) ||
             ranges_overlap(address, bytes, config->desc_base, 16 * config->desc_count) ||
             ranges_overlap(address, bytes, config->data_base, config->data_bytes))) {
            return 1;
        }
    }
    return 0;
}

enum inspect_wait {
    WAIT_NONE, WAIT_BUS, WAIT_LATCH, WAIT_PROGRAMMED, WAIT_TIMED, WAIT_DATA,
    WAIT_PCM, WAIT_PUBLISH, WAIT_BLITTER, WAIT_DISK,
};

static void describe_wait(const Cpu *cpu, const uint8_t *devices, const ListChannel *job,
                           bool owns_latch, uint32_t *words)
{
    if (owns_latch) {
        words[9] = WAIT_LATCH;
        return;
    }
    switch (job->phase) {
    case LIST_PHASE_WAIT:
    case LIST_PHASE_SAMPLE_READ:
    case LIST_PHASE_SAMPLE_ARMED:
        words[9] = WAIT_PROGRAMMED;
        words[10] = job->wait_mode;
        words[11] = job->wait_operand;
        break;
    case LIST_PHASE_TIMED_MOVE:
        words[9] = WAIT_TIMED;
        words[11] = (uint32_t)cpu->list.timed_edge;
        words[12] = (uint32_t)(cpu->list.timed_edge >> 32);
        break;
    case LIST_PHASE_PCM_READ: {
        uint32_t count = sound_pcm_occupancy(devices);
        bool open = (job->flags & LIST_PCM_SEALED) == 0;
        if (open && count != SOUND_PCM_WORDS && job->pcm_head == job->pcm_tail) {
            words[9] = WAIT_DATA;
        } else if (job->state != LIST_PLAYING || count == SOUND_PCM_WORDS ||
                   (!open && job->pcm_head == job->pcm_final)) {
            words[9] = WAIT_PCM;
        } else {
            words[9] = WAIT_BUS;
        }
        break;
    }
    case LIST_PHASE_PUBLISH:
        words[9] = WAIT_PUBLISH;
        words[11] = job->pair[1];
        break;
    case LIST_PHASE_QUEUE_DRAIN:
        words[9] = WAIT_BLITTER;
        break;
    case LIST_PHASE_DISK_WAIT:
        words[9] = WAIT_DISK;
        words[11] = job->config.system_target;
        break;
    default:
        words[9] = list_channel_active(job) ? WAIT_BUS : WAIT_NONE;
        break;
    }
}

uint32_t cons32_machine_seq_channel(const void *state, const uint8_t *devices, uint32_t channel,
                                    uint32_t *words)
{
    const Cpu *cpu = state;
    if (!cpu->list_bus.enabled || channel >= LIST_CHANNEL_COUNT) {
        return 0;
    }
    const ListChannel *job = &cpu->list.channels[channel];
    const ListRequest *request = &cpu->list_bus.request;
    bool owns_latch = request->command != CONS32_BUS_IDLE && request->channel == channel;
    words[0] = job->generation;
    words[1] = job->state;
    words[2] = job->phase;
    words[3] = job->config.authority;
    words[4] = job->system_kind == LIST_SYSTEM_NONE ? job->config.list_base : 0;
    words[5] = job->pc;
    words[6] = job->flags & (LIST_WORD0 | LIST_WORD1);
    words[7] = words[6] & LIST_WORD0 ? job->pair[0] : 0;
    words[8] = words[6] & LIST_WORD1 ? job->pair[1] : 0;
    words[9] = 0;
    words[10] = 0;
    words[11] = 0;
    words[12] = 0;
    describe_wait(cpu, devices, job, owns_latch, words);
    words[13] = job->progress;
    words[14] = job->events;
    words[15] = job->error;
    words[16] = job->error_address;
    words[17] = job->system_kind;
    words[18] = owns_latch;
    words[19] = owns_latch ? request->address : 0;
    return 1;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
