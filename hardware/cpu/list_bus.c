/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "list_bus.h"

#include "bus_unit.h"
#include "fetch.h"
#include "sequencer.h"
#include "stack.h"

#include <stddef.h>

static bool bus_request(const ListEngine *engine, const ListPcmView *pcm, const uint8_t *devices,
                        uint32_t index, ListRequest *request)
{
    return list_request(engine, index, request) ||
           list_pcm_request(engine, pcm, devices, index, request);
}

static bool priority_request(const Cpu *cpu, uint64_t edge, const ListPcmView *pcm,
                             const uint8_t *devices, ListRequest *request)
{
    bool found = false;
    for (uint32_t i = 0; i < LIST_CHANNEL_COUNT; i++) {
        ListRequest candidate;
        if (!bus_request(&cpu->list, pcm, devices, i, &candidate) || candidate.priority == LIST_NORMAL) {
            continue;
        }
        /* An issued write is presented one edge later, still inside the service window. */
        if (candidate.priority == LIST_TIMED && edge - cpu->list.timed_edge >= 11) {
            continue;
        }
        if (!found || candidate.priority > request->priority) {
            *request = candidate;
            found = true;
        }
    }
    return found;
}

static bool normal_request(ListEngine *engine, const ListPcmView *pcm, const uint8_t *devices,
                           ListRequest *request)
{
    for (uint32_t skip = 0; skip < LIST_CHANNEL_COUNT; skip++) {
        uint32_t index = (engine->normal_channel + skip) % LIST_CHANNEL_COUNT;
        if (!bus_request(engine, pcm, devices, index, request) || request->priority != LIST_NORMAL) {
            continue;
        }
        if (index != engine->normal_channel) {
            engine->normal_channel = index;
            engine->normal_grants = 0;
        }
        if (++engine->normal_grants == 8) {
            engine->normal_channel = (index + 1) % LIST_CHANNEL_COUNT;
            engine->normal_grants = 0;
        }
        return true;
    }
    engine->normal_grants = 0;
    return false;
}

static void complete_list(Cpu *cpu, uint64_t reply, uint32_t ram_bytes, uint8_t *devices)
{
    if ((reply & CONS32_BUS_READY) == 0) {
        cpu->list_bus.waited++;
        return;
    }
    ListRequest request = cpu->list_bus.request;
    if (request.command == CONS32_BUS_WRITE && request.address < ram_bytes &&
        (reply & (CONS32_BUS_ERROR | CONS32_BUS_REFUSED)) == 0) {
        stack_snoop_write(cpu, request.address, request.data, request.lanes);
        fetch_snoop_write(cpu, request.address, 4);
    }
    if (request.phase == LIST_PHASE_PCM_READ) {
        list_pcm_complete(&cpu->list, devices, &request, reply);
    } else {
        list_complete(&cpu->list, &request, reply);
    }
    cpu->list_bus.request = (ListRequest){0};
    cpu->list_bus.waited = 0;
}

static bool cpu_terminal(const Cpu *cpu)
{
    return cpu->exec.phase == CONS32_HALTED || cpu->exec.phase == CONS32_FAULTED;
}

static void latch_list(Cpu *cpu, ListRequest request)
{
    cpu->list_bus.request = request;
    if (request.phase == LIST_PHASE_PCM_READ) {
        cpu->list.channels[request.channel].pcm_slot_reserved = 1;
    }
}

static void grant_list(Cpu *cpu, bool can_park, bool presented, const ListRequest *priority,
                       const ListPcmView *pcm, const uint8_t *devices)
{
    if (priority != NULL && (bus_free(cpu) || (can_park && priority->priority >= LIST_CRITICAL))) {
        latch_list(cpu, *priority);
    } else if (!presented && bus_free(cpu)) {
        ListRequest normal;
        if (normal_request(&cpu->list, pcm, devices, &normal)) {
            latch_list(cpu, normal);
        }
    }
}

uint32_t list_bus_edge(Cpu *cpu, uint64_t reply, uint32_t ram_bytes, bool presented,
                       uint32_t *armed, uint8_t *devices, const ListPcmView *pcm)
{
    bool from_list = list_bus_occupied(cpu);
    bool can_park = !from_list && reply == CONS32_BUS_LOCK_WAIT;
    if (from_list) {
        complete_list(cpu, reply, ram_bytes, devices);
        reply = 0;
    }

    ListRequest priority;
    bool found = !list_bus_occupied(cpu) &&
                 priority_request(cpu, cpu->exec.clocks + 1, pcm, devices, &priority);
    if (list_bus_occupied(cpu) || (found && priority.priority >= LIST_CRITICAL)) {
        cpu->list_bus.deny = BUS_DENY_OWN | BUS_DENY_PREFETCH;
    } else if (found) {
        cpu->list_bus.deny = BUS_DENY_PREFETCH;
    }
    uint32_t event = cons32_sequencer_edge(cpu, reply);
    cpu->list_bus.deny = 0;
    *armed = list_step(&cpu->list);

    /* If a list beat finished, a surviving parked CPU transaction already owns the port
     * again. Only a newly certified lock reply can park it for another list beat. */
    if (!cpu_terminal(cpu) && !list_bus_occupied(cpu)) {
        grant_list(cpu, can_park, presented, found ? &priority : NULL, pcm, devices);
    }
    return event;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
