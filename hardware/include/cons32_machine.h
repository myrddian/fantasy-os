#ifndef CONS32_MACHINE_H
#define CONS32_MACHINE_H

#include "cons32_devices.h"

/* Runs a caller-owned machine for up to budget edges and returns the last CPU event.
 * A set stop_at_terminal stops on entry to Halted or Faulted. A terminal machine or empty
 * budget returns Idle with no machine effects. */
uint32_t cons32_machine_run(void *cpu, uint8_t *ram, const uint8_t *rom, uint32_t ram_bytes,
                            uint8_t *devices, uint32_t budget, uint32_t stop_at_terminal,
                            uint32_t *clocks, uint32_t *retired);

/* Advances one machine edge. Optional bus_words points to eight words: command, address,
 * request data, lanes, waited, source, reply low and reply high. Source 1 means CPU, and
 * 2 through 5 mean list channels 0 through 3. A terminal machine presents nothing. */
uint32_t cons32_machine_step(void *cpu, uint8_t *ram, const uint8_t *rom, uint32_t ram_bytes,
                             uint8_t *devices, uint32_t *bus_words);

/* Returns the physically latched command and optionally reports it with zero reply words. */
uint32_t cons32_machine_bus_request(const void *cpu, uint32_t *bus_words);

/* Passive v19 sequencer reads. Failed queries leave their output unchanged. */
uint32_t cons32_machine_seq_peek(const void *cpu, const uint8_t *devices, uint32_t address,
                                 uint32_t *value);
uint32_t cons32_machine_seq_channel(const void *cpu, const uint8_t *devices, uint32_t channel,
                                    uint32_t *words);
uint32_t cons32_machine_seq_overlap(const void *cpu, uint32_t address, uint32_t bytes);

/* Joint preflight for a staged CPU and device payload. Does not modify either. */
uint32_t cons32_machine_state_valid(const void *cpu, const uint8_t *devices, uint32_t ram_bytes);

/* Enable and reset the machine's sequencer when installing a program. */
void cons32_machine_seq_reset(void *cpu, uint8_t *devices);

/* Counts edges to the requested future vblank from the current device state. Zero requests
 * zero edges. The result is wide enough for any count, including across FRAME wrap. */
uint64_t cons32_machine_vblank_clocks(const uint8_t *devices, uint32_t count);

#endif
