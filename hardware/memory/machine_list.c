/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "machine_list.h"

#include "../devices/disk.h"
#include "../devices/sound_internal.h"
#include "../devices/sound_pcm.h"
#include "../devices/tick_window.h"
#include "../devices/video_blit.h"
#include "../devices/video_internal.h"
#include "../devices/video_list_queue.h"
#include "../devices/video_list_tick.h"
#include "../devices/video_stage.h"
#include "bus_idle.h"
#include "list_bus.h"
#include "list_internal.h"
#include "list_sample.h"
#include "list_system_console.h"
#include "list_system_disk.h"
#include "list_video.h"

#include <stddef.h>

MachinePort machine_port(const Cpu *cpu)
{
    if (cpu->list_bus.enabled && list_bus_occupied(cpu)) {
        const ListRequest *request = &cpu->list_bus.request;
        return (MachinePort){
            .bus = {.command = request->command, .address = request->address,
                    .data = request->data, .lanes = request->lanes, .waited = cpu->list_bus.waited},
            .source = request->channel + 2,
        };
    }
    return (MachinePort){.bus = cpu->bus, .source = cpu->bus.command != CONS32_BUS_IDLE};
}

ListDeviceView machine_list_device_view(const Cpu *cpu, const uint8_t *devices, uint32_t ram_bytes)
{
    return (ListDeviceView){
        .clocks = cpu->exec.clocks,
        .ram_bytes = ram_bytes,
        .sample = sound_pcm_sample(devices),
        .sound_phase = sound_read(devices, SOUND_ACCUMULATOR),
        .fifo_words = sound_pcm_occupancy(devices),
        .underruns = sound_pcm_underruns(devices),
        .frame = video_read(devices, VIDEO_FRAME),
        /* WAIT mode 3, Blitter idle, is always true on a V2 machine (peripherals v14). */
        .blitter_idle = graphics_is_v2(devices) || !video_blit_status_busy(devices),
        .pcm_bound = cpu->list.stream_channel != 0,
        .contract_9 = cpu->bus_contract_9,
    };
}

bool machine_list_needs_tick(const Cpu *cpu, const uint8_t *devices)
{
    return list_active(&cpu->list) || list_bus_occupied(cpu) || cpu->list.normal_grants != 0 ||
           video_list_queue_claimed(devices);
}

static bool pcm_waits_for_device(const ListChannel *channel, uint32_t occupancy)
{
    return channel->phase == LIST_PHASE_PCM_READ && channel->state == LIST_PLAYING &&
           channel->pcm_slot_reserved == 0 &&
           (occupancy == SOUND_PCM_WORDS || channel->pcm_head == channel->pcm_tail) &&
           !(occupancy == 0 && (channel->flags & LIST_PCM_SEALED) &&
             channel->pcm_head == channel->pcm_final);
}

/* Stop before the first edge that could release a clock wait or commit a timed sample. */
static uint32_t quiet_before_clock(uint32_t target, uint64_t now, uint32_t quiet)
{
    uint32_t distance = target - (uint32_t)now;
    if (distance == 0 || distance > UINT32_MAX / 2) {
        return 0;
    }
    return distance <= quiet ? distance - 1 : quiet;
}

/* CPU device presentations end this window before they commit. Bound the quiet span by
 * the earliest channel deadline or device event. A channel with work ready needs a full edge. */
uint32_t machine_list_quiet_edges(const Cpu *cpu, const uint8_t *devices)
{
    const ListEngine *engine = &cpu->list;
    if (list_bus_occupied(cpu) || engine->normal_grants != 0 || engine->timed_channel != 0 ||
        engine->cooldown_valid || video_list_queue_claimed(devices)) {
        return 0;
    }
    if (!(reg_read(devices, IRQ_PENDING) & (1u << IRQ_SEQUENCER)) && list_irq_pending(engine)) {
        return 0;
    }
    VideoListOwner stage = video_stage_owner(devices);
    uint32_t quiet = UINT32_MAX;
    for (uint32_t i = 0; i < LIST_CHANNEL_COUNT; i++) {
        const ListChannel *channel = &engine->channels[i];
        if (i + 1 == stage.channel &&
            channel->phase == LIST_PHASE_PUBLISH && channel->state == LIST_ARMED &&
            channel->generation == stage.generation &&
            video_list_read(devices, VIDEO_LIST_STAGE_ARMED) != 0) {
            stage = (VideoListOwner){0};
        } else if (i + 1 == engine->stream_channel) {
            if (!pcm_waits_for_device(channel, sound_pcm_occupancy(devices))) {
                return 0;
            }
        } else if (channel->phase == LIST_PHASE_WAIT && channel->wait_mode == 0) {
            quiet = quiet_before_clock(channel->wait_operand, cpu->exec.clocks, quiet);
        } else if (channel->phase == LIST_PHASE_SAMPLE_ARMED) {
            if (channel->wait_mode == 5) {
                quiet = quiet_before_clock(channel->wait_operand, cpu->exec.clocks, quiet);
            }
        } else if (list_channel_active(channel)) {
            return 0;
        }
    }
    if (stage.channel != 0) {
        return 0;
    }
    uint32_t device_quiet = device_quiet_edges(devices);
    return device_quiet < quiet ? device_quiet : quiet;
}

void machine_list_idle_cooldown(Cpu *cpu)
{
    if (cpu->list.cooldown_valid) {
        list_timing_tick(&cpu->list, cpu->exec.clocks);
    }
}

static uint64_t port_device_cycle(Cpu *cpu, uint8_t *devices, uint32_t ram_bytes, MachinePort port)
{
    BusState bus = port.bus;
    bool list = port.source >= 2;
    if (!list && bus.address >= LIST_CONTROL_BASE && bus.address - LIST_CONTROL_BASE < LIST_CONTROL_SIZE) {
        ListDeviceView view = machine_list_device_view(cpu, devices, ram_bytes);
        return list_control_access(&cpu->list, devices, &view, bus.command, bus.address, bus.data,
                                   bus.lanes, CONS32_BUS_PROFILE_V5_1);
    }
    if (!list && bus.address >= CONS32_IRQ_BASE && bus.address <= CONS32_IRQ_BASE + 8) {
        return cons32_devices_seq_irq_access(devices, bus.command, bus.address, bus.data, bus.lanes,
                                             CONS32_BUS_PROFILE_V5_1);
    }
    if (bus.address >= DISK_BASE && bus.address <= DISK_SECTORS_ADDRESS) {
        if (list) {
            return list_disk_read_word(&cpu->list, devices, &cpu->list_bus.request);
        }
        if (bus.command == CONS32_BUS_WRITE &&
            list_disk_cpu_write_locked(&cpu->list, bus.address, bus.lanes)) {
            return BUS_REFUSAL(BUSY);
        }
    }
    /* Large graphics windows check authorization on their ordinary completion edge. */
    if (bus.address < CONS32_MMIO_END || bus.waited != 0) {
        if (bus.command == CONS32_BUS_WRITE) {
            const ListRequest *request = list ? &cpu->list_bus.request : NULL;
            uint64_t console = list_console_guard(&cpu->list, bus.address, bus.data, bus.lanes,
                                                  request);
            if (console != 0) {
                return console;
            }
        }
        uint64_t guarded = list ? list_video_bus_list(&cpu->list, devices, &cpu->list_bus.request) :
                           bus.command == CONS32_BUS_WRITE ?
                               list_video_bus_cpu(&cpu->list, devices, bus.address, bus.data, bus.lanes) : 0;
        if (guarded != 0) {
            return guarded;
        }
    }
    if (bus.address < CONS32_MMIO_END) {
        return cons32_devices_bus_v8(devices, bus.command, bus.address, bus.data, bus.lanes, list);
    }
    return cons32_video_bus_v8(devices, bus.command, bus.address, bus.data, bus.lanes, bus.waited,
                               list);
}

static void tick_and_events(Cpu *cpu, uint8_t *devices, const ListDeviceView *at_arm, uint32_t armed,
                             uint32_t prior_owner)
{
    list_sample_commit(&cpu->list, devices, cpu->exec.clocks);
    uint32_t packed = list_pcm_mix(&cpu->list, devices, prior_owner);
    list_video_before_tick(&cpu->list, devices);
    VideoListOwner published = devices_tick_lists(devices, packed, list_video_draw_pins(&cpu->list));
    list_disk_tick(&cpu->list, devices);
    list_video_after_tick(&cpu->list, devices, published);
    ListDeviceView after_tick = machine_list_device_view(cpu, devices, at_arm->ram_bytes);
    after_tick.vblank = after_tick.frame != at_arm->frame;
    list_events(&cpu->list, at_arm, &after_tick, armed);
    list_sample_events(&cpu->list, &after_tick);
    if (list_irq_pending(&cpu->list)) {
        cons32_devices_seq_irq(devices);
    }
}

static void discard_stale_request(Cpu *cpu)
{
    if (!list_bus_occupied(cpu)) {
        return;
    }
    ListRequest *request = &cpu->list_bus.request;
    const ListChannel *channel = &cpu->list.channels[request->channel];
    if (request->generation != channel->generation || request->phase != channel->phase) {
        /* A device event can stop the owner after arbitration, before this request
         * can present. A parked CPU request then owns the next physical edge. */
        *request = (ListRequest){0};
        cpu->list_bus.waited = 0;
    }
}

uint32_t machine_list_edge(Cpu *cpu, uint8_t *ram, const uint8_t *rom, uint32_t ram_bytes,
                           uint8_t *devices, uint64_t *reply)
{
    cpu->list.graphics_v2 = graphics_is_v2(devices);
    MachinePort port = machine_port(cpu);
    BusState bus = port.bus;
    ListPcmView pcm = list_pcm_view(&cpu->list, devices);
    *reply = machine_device_address(bus.address) && bus.command != CONS32_BUS_IDLE ?
             port_device_cycle(cpu, devices, ram_bytes, port) :
             cons32_memory_cycle(ram, rom, ram_bytes, bus.command, bus.address, bus.data, bus.lanes,
                                  bus.waited);
    ListDeviceView at_arm = machine_list_device_view(cpu, devices, ram_bytes);
    bool presented = bus.command != CONS32_BUS_IDLE;
    uint32_t armed;
    uint32_t event = list_bus_edge(cpu, *reply, ram_bytes, presented, &armed, devices, &pcm);
    at_arm.fifo_words = sound_pcm_occupancy(devices);
    at_arm.pcm_bound = cpu->list.stream_channel != 0;
    tick_and_events(cpu, devices, &at_arm, armed, pcm.owner);
    discard_stale_request(cpu);
    if (!list_bus_occupied(cpu)) {
        bus_idle_count(cpu, presented);
    }
    return event;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
