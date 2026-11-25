#ifndef CONS32_SEQUENCER_H
#define CONS32_SEQUENCER_H

#include "cpu_state.h"

/* The only edge entry point. Returns a cons32_event. */
uint32_t cons32_sequencer_edge(Cpu *cpu, uint64_t response);

#endif
