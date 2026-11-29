#include "cons32_machine.h"

#include "../devices/tick_window.h"
#include "bus_idle.h"
#include "machine_watch.h"

/* The caller-owned storage of one run. */
typedef struct {
    Cpu *cpu;
    uint8_t *ram;
    const uint8_t *rom;
    uint32_t ram_bytes;
    uint8_t *devices;
} Parts;

static bool device_address(uint32_t address)
{
    return (CONS32_MMIO_BASE <= address && address < CONS32_MMIO_END) ||
           (CONS32_GFX_BASE <= address && address < CONS32_GFX_END);
}

static uint64_t device_cycle(uint8_t *devices, BusState bus)
{
    if (bus.address < CONS32_MMIO_END) {
        return cons32_devices_bus_profile(devices, bus.command, bus.address, bus.data, bus.lanes,
                                          CONS32_BUS_PROFILE_V5_1);
    }
    return cons32_video_bus_profile(devices, bus.command, bus.address, bus.data, bus.lanes,
                                    bus.waited, CONS32_BUS_PROFILE_V5_1);
}

static void flush_devices(uint8_t *devices, uint32_t *pending)
{
    if (*pending != 0) {
        device_advance_quiet(devices, *pending);
        *pending = 0;
    }
}

static bool terminal(const Cpu *cpu)
{
    return cpu->exec.phase == CONS32_HALTED || cpu->exec.phase == CONS32_FAULTED;
}

/* Skips up to left quiet edges of a parked CPU. It presents and latches nothing: each is empty. */
static uint32_t skip_parked(Cpu *cpu, uint32_t quiet, uint32_t left)
{
    uint32_t skip = quiet < left ? quiet : left;
    cpu->exec.clocks += skip;
    bus_idle_quiet(cpu, skip);
    return skip;
}

/* Services the bus request the CPU presents on this edge. A device access ends the quiet window. */
static inline uint64_t bus_response(Parts parts, BusState bus, uint32_t *pending, uint32_t *quiet)
{
    if (bus.command == CONS32_BUS_IDLE) {
        return 0;
    }
    if (device_address(bus.address)) {
        flush_devices(parts.devices, pending);
        *quiet = 0;
        return device_cycle(parts.devices, bus);
    }
    return cons32_memory_cycle(parts.ram, parts.rom, parts.ram_bytes, bus.command, bus.address,
                               bus.data, bus.lanes, bus.waited);
}

/*
 * The batched edge loop. A null watch observes nothing; both callers pass a constant, so each
 * gets its own copy of the loop and the unwatched one carries no observation.
 */
static inline uint32_t run_edges(Parts parts, uint32_t budget, bool stop_at_terminal,
                                 Watch *watch, uint32_t *clocks, uint32_t *retired)
{
    Cpu *cpu = parts.cpu;
    uint32_t irq = cons32_devices_irq(parts.devices);
    uint32_t quiet = device_quiet_edges(parts.devices);
    uint32_t pending = 0;
    uint32_t event = CONS32_IDLE;
    uint32_t elapsed = 0;
    uint32_t retired_count = 0;
    while (elapsed < budget) {
        cpu->exec.irq = irq;
        if (quiet != 0 && irq == 0 && cpu->exec.phase == CONS32_INTERRUPT_WAIT) {
            uint32_t skip = skip_parked(cpu, watch_skip_limit(watch, quiet), budget - elapsed);
            elapsed += skip;
            pending += skip;
            quiet -= skip;
            event = CONS32_ADVANCED;
            if (watch != NULL) {
                watch_sample(watch, cpu, skip);
                if (watch_full(watch)) {
                    break;
                }
            }
            continue;
        }
        BusState bus = cpu->bus;
        uint64_t response = bus_response(parts, bus, &pending, &quiet);
        event = cons32_sequencer_edge(cpu, response);
        if (event == CONS32_IDLE) {
            break;
        }
        /* The sequence of bus_idle_edge (hardware/cpu/bus_idle.h), with bus sampled above. */
        bus_idle_count(cpu, bus.command != CONS32_BUS_IDLE);
        elapsed++;
        retired_count += event == CONS32_RETIRED;
        if (quiet != 0) {
            quiet--;
            pending++;
        } else {
            flush_devices(parts.devices, &pending);
            cons32_devices_tick(parts.devices);
            irq = cons32_devices_irq(parts.devices);
            quiet = device_quiet_edges(parts.devices);
        }
        bool watched_stop = watch != NULL && watch_edge(watch, cpu);
        if (event == CONS32_TRAPPED || (stop_at_terminal && terminal(cpu)) || watched_stop) {
            break;
        }
    }
    flush_devices(parts.devices, &pending);
    *clocks = elapsed;
    *retired = retired_count;
    return event;
}

uint32_t cons32_machine_run(void *state, uint8_t *ram, const uint8_t *rom, uint32_t ram_bytes,
                            uint8_t *devices, uint32_t budget, uint32_t stop_at_terminal,
                            uint32_t *clocks, uint32_t *retired)
{
    Cpu *cpu = state;
    *clocks = 0;
    *retired = 0;
    if (budget == 0 || (stop_at_terminal && terminal(cpu))) {
        return CONS32_IDLE;
    }
    Parts parts = {cpu, ram, rom, ram_bytes, devices};
    return run_edges(parts, budget, stop_at_terminal != 0, NULL, clocks, retired);
}

static bool watch_valid(uint32_t breakpoint_count, const uint32_t *breakpoints, uint32_t period,
                        const uint32_t *countdown, const uint32_t *samples, uint32_t capacity)
{
    if (breakpoint_count > CONS32_WATCH_MAX_BREAKPOINTS || (breakpoint_count != 0 && !breakpoints)) {
        return false;
    }
    if (period == 0) {
        return true;
    }
    return countdown && samples && capacity != 0 && *countdown != 0 && *countdown <= period;
}

uint32_t cons32_machine_run_watched(void *state, uint8_t *ram, const uint8_t *rom,
                                    uint32_t ram_bytes, uint8_t *devices, uint32_t budget,
                                    uint32_t stop_at_terminal, const uint32_t *breakpoints,
                                    uint32_t breakpoint_count, uint32_t sample_period,
                                    uint32_t *sample_countdown, uint32_t *samples,
                                    uint32_t sample_capacity, uint32_t *results)
{
    Cpu *cpu = state;
    for (uint32_t index = 0; index < CONS32_WATCH_RESULT_WORDS; index++) {
        results[index] = 0;
    }
    if (budget == 0 || (stop_at_terminal && terminal(cpu)) ||
        !watch_valid(breakpoint_count, breakpoints, sample_period, sample_countdown, samples,
                     sample_capacity)) {
        return CONS32_IDLE;
    }
    Watch watch = {
        .breakpoints = breakpoints,
        .breakpoint_count = breakpoint_count,
        .period = sample_period,
        .countdown = sample_period != 0 ? *sample_countdown : 0,
        .samples = samples,
        .capacity = sample_capacity,
        .native_count = cpu->fetch.native_count,
    };
    Parts parts = {cpu, ram, rom, ram_bytes, devices};
    uint32_t event = run_edges(parts, budget, stop_at_terminal != 0, &watch,
                               &results[CONS32_WATCH_CLOCKS], &results[CONS32_WATCH_RETIRED]);
    if (sample_period != 0) {
        *sample_countdown = watch.countdown;
    }
    results[CONS32_WATCH_SAMPLES] = watch.count;
    results[CONS32_WATCH_HIT] = watch.hit;
    return event;
}
