#ifndef CONS32_MACHINE_H
#define CONS32_MACHINE_H

#include "cons32_devices.h"

/* Runs a caller-owned machine for up to budget edges and returns the last CPU event.
 * A set stop_at_terminal stops on entry to Halted or Faulted. Returns Idle for an empty run.
 * With stop_at_terminal clear, an Idle edge may refresh IRQ without advancing the clock. */
uint32_t cons32_machine_run(void *cpu, uint8_t *ram, const uint8_t *rom, uint32_t ram_bytes,
                            uint8_t *devices, uint32_t budget, uint32_t stop_at_terminal,
                            uint32_t *clocks, uint32_t *retired);

/* Host observation of a watched run (ABI v18). Not guest-visible and not in snapshots. */
#define CONS32_WATCH_MAX_BREAKPOINTS UINT32_C(64)

enum cons32_watch_result {
    CONS32_WATCH_CLOCKS,
    CONS32_WATCH_RETIRED,
    CONS32_WATCH_SAMPLES,
    CONS32_WATCH_HIT,
    CONS32_WATCH_RESULT_WORDS
};

/* cons32_machine_run with host observation, edge for edge the same run. It stops after the edge
 * on which a NATIVE dispatch consumes an opcode at one of breakpoint_count addresses, and then
 * reports HIT. With sample_period nonzero, it stores IR_ADDRESS into samples after each edge that
 * brings *sample_countdown (1 to sample_period) to zero, reloads it, and stops after the edge
 * that fills sample_capacity. results holds CONS32_WATCH_RESULT_WORDS words. An invalid table
 * or sampler runs nothing and returns Idle. */
uint32_t cons32_machine_run_watched(void *cpu, uint8_t *ram, const uint8_t *rom,
                                    uint32_t ram_bytes, uint8_t *devices, uint32_t budget,
                                    uint32_t stop_at_terminal, const uint32_t *breakpoints,
                                    uint32_t breakpoint_count, uint32_t sample_period,
                                    uint32_t *sample_countdown, uint32_t *samples,
                                    uint32_t sample_capacity, uint32_t *results);

/* Counts edges to the requested future vblank from the current device state. Zero requests
 * zero edges. The result is wide enough for any count, including across FRAME wrap. */
uint64_t cons32_machine_vblank_clocks(const uint8_t *devices, uint32_t count);

#endif
