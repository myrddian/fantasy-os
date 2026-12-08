/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "sequencer-av-trace.h"

#if CONS32_ABI_VERSION >= 19
#include "cons32_machine.h"
#include "cpu_state.h"
#include "sound_pcm.h"

void av_trace_edge(Bench *bench, AvBusTrace *trace, uint32_t stage_words)
{
    const Cpu *cpu = bench->cpu;
    ListRequest request = cpu->list_bus.request;
    bool parked = cpu->bus.command != CONS32_BUS_IDLE;
    if (cpu->list.channels[0].state == LIST_PLAYING && sound_pcm_due(bench->devices)) {
        uint32_t size = sound_pcm_occupancy(bench->devices);
        trace->fifo_min = size < trace->fifo_min ? size : trace->fifo_min;
    }
    uint32_t bus[8];
    uint32_t event = cons32_machine_step(bench->cpu, bench->ram, bench->rom, CONS32_RAM_BYTES,
                                         bench->devices, bus);
    assert(event != CONS32_TRAPPED && event != CONS32_IDLE);
    if (bus[5] < 2) {
        return;
    }
    assert(request.priority < 4);
    trace->parked += parked;
    trace->grants[request.priority] += bus[4] == 0;
    trace->extra_presentations += bus[4] != 0;
    if ((bus[7] & 7) == 1) {
        trace->pcm_words += request.phase == LIST_PHASE_PCM_READ;
        trace->stage_words += bus[0] == CONS32_BUS_WRITE && bus[1] >= LIST_STAGE_BASE &&
                              bus[1] < LIST_STAGE_BASE + 4 * stage_words;
    }
}

void av_trace_report(const AvBusTrace *trace, uint32_t pcm_words, uint32_t stage_words)
{
    assert(trace->pcm_words == pcm_words && trace->stage_words == stage_words);
    printf("av-bus\t%u\t%u\t%u\t%u\t%u\t%u\t%u\t%u\t%u\n", trace->grants[0],
           trace->grants[1], trace->grants[2], trace->grants[3], trace->pcm_words,
           trace->stage_words, trace->fifo_min, trace->parked, trace->extra_presentations);
}
#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
