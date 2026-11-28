#ifndef CONS32_MACHINE_H
#define CONS32_MACHINE_H

#include "cons32_devices.h"

/* Runs a caller-owned machine for up to budget edges and returns the last CPU event.
 * A set stop_at_terminal stops on entry to Halted or Faulted. Returns Idle for an empty run.
 * With stop_at_terminal clear, an Idle edge may refresh IRQ without advancing the clock. */
uint32_t cons32_machine_run(void *cpu, uint8_t *ram, const uint8_t *rom, uint32_t ram_bytes,
                            uint8_t *devices, uint32_t budget, uint32_t stop_at_terminal,
                            uint32_t *clocks, uint32_t *retired);

/* Counts edges to the requested future vblank from the current device state. Zero requests
 * zero edges. The result is wide enough for any count, including across FRAME wrap. */
uint64_t cons32_machine_vblank_clocks(const uint8_t *devices, uint32_t count);

#endif
