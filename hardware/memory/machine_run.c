#include "cons32_machine.h"

#include "../devices/internal.h"
#include "../devices/sound_pcm.h"
#include "../devices/tick_window.h"
#include "bus_idle.h"
#include "machine_list.h"

#include <stddef.h>

typedef struct {
    uint8_t *ram;
    const uint8_t *rom;
    uint8_t *devices;
    uint32_t ram_bytes, irq, quiet, pending;
} MachineClock;

typedef struct {
    uint64_t reply;
    uint32_t event, clocks, retired;
} MachineRun;

static bool list_control_address(uint32_t address)
{
    return (address >= LIST_CONTROL_BASE && address - LIST_CONTROL_BASE < LIST_CONTROL_SIZE) ||
           (address >= CONS32_IRQ_BASE && address - CONS32_IRQ_BASE <= 8);
}

static uint64_t device_cycle(uint8_t *devices, BusState bus, bool enabled)
{
    if (enabled) {
        if (bus.address < CONS32_MMIO_END) {
            return cons32_devices_bus_v8(devices, bus.command, bus.address, bus.data, bus.lanes,
                                         false);
        }
        return cons32_video_bus_v8(devices, bus.command, bus.address, bus.data, bus.lanes,
                                   bus.waited, false);
    }
    if (bus.address < CONS32_MMIO_END) {
        return cons32_devices_bus_profile(devices, bus.command, bus.address, bus.data, bus.lanes,
                                          CONS32_BUS_PROFILE_V5_1);
    }
    return cons32_video_bus_profile(devices, bus.command, bus.address, bus.data, bus.lanes,
                                    bus.waited, CONS32_BUS_PROFILE_V5_1);
}

static void flush_devices(MachineClock *clock)
{
    if (clock->pending != 0) {
        device_advance_quiet(clock->devices, clock->pending);
        clock->pending = 0;
    }
}

static bool terminal(const Cpu *cpu)
{
    return cpu->exec.phase == CONS32_HALTED || cpu->exec.phase == CONS32_FAULTED;
}

static uint64_t present_bus(MachineClock *clock, BusState bus, bool enabled)
{
    if (bus.command == CONS32_BUS_IDLE) {
        return 0;
    }
    if (machine_device_address(bus.address)) {
        flush_devices(clock);
        clock->quiet = 0;
        return device_cycle(clock->devices, bus, enabled);
    }
    return cons32_memory_cycle(clock->ram, clock->rom, clock->ram_bytes, bus.command,
                               bus.address, bus.data, bus.lanes, bus.waited);
}

static void report_bus(uint32_t *words, MachinePort port, uint64_t reply)
{
    if (words == NULL) {
        return;
    }
    BusState bus = port.bus;
    words[0] = bus.command;
    words[1] = bus.address;
    words[2] = bus.data;
    words[3] = bus.lanes;
    words[4] = bus.waited;
    words[5] = port.source;
    words[6] = (uint32_t)reply;
    words[7] = (uint32_t)(reply >> 32);
}

/* Skips up to left quiet edges of a parked CPU. It presents and latches nothing: each is empty. */
static uint32_t skip_parked(Cpu *cpu, uint32_t quiet, uint32_t left)
{
    uint32_t skip = quiet < left ? quiet : left;
    cpu->exec.clocks += skip;
    bus_idle_quiet(cpu, skip);
    return skip;
}

/* Both entries advance the same edge. Batching defers only known eventless device ticks. */
static MachineRun run_machine(Cpu *cpu, MachineClock clock, uint32_t budget,
                              bool batched, bool stop_at_terminal)
{
    MachineRun run = {0};
    if (budget == 0 || terminal(cpu)) {
        return run;
    }
    clock.irq = cons32_devices_irq(clock.devices);
    bool enabled = cpu->list_bus.enabled;
    bool list = enabled && machine_list_needs_tick(cpu, clock.devices);
    if (batched) {
        clock.quiet = list ? machine_list_quiet_edges(cpu, clock.devices) :
                      device_quiet_edges(clock.devices);
    }
    while (run.clocks < budget) {
        cpu->exec.irq = clock.irq;
        if (clock.quiet != 0 && !list && clock.irq == 0 && cpu->exec.phase == CONS32_INTERRUPT_WAIT) {
            uint32_t skip = skip_parked(cpu, clock.quiet, budget - run.clocks);
            run.clocks += skip;
            clock.pending += skip;
            clock.quiet -= skip;
            run.event = CONS32_ADVANCED;
            continue;
        }
        bool device = cpu->bus.command != CONS32_BUS_IDLE && machine_device_address(cpu->bus.address);
        if ((list && (clock.quiet == 0 || device)) ||
            (enabled && device && list_control_address(cpu->bus.address))) {
            flush_devices(&clock);
            if (!list) {
                machine_list_idle_cooldown(cpu);
            }
            run.event = machine_list_edge(cpu, clock.ram, clock.rom, clock.ram_bytes,
                                          clock.devices, &run.reply);
            clock.irq = cons32_devices_irq(clock.devices);
            list = machine_list_needs_tick(cpu, clock.devices);
            clock.quiet = !batched ? 0 : list ? machine_list_quiet_edges(cpu, clock.devices) :
                          device_quiet_edges(clock.devices);
        } else {
            BusState bus = cpu->bus;
            run.reply = present_bus(&clock, bus, enabled);
            run.event = cons32_sequencer_edge(cpu, run.reply);
            bus_idle_count(cpu, bus.command != CONS32_BUS_IDLE);
            if (clock.quiet != 0) {
                clock.quiet--;
                clock.pending++;
            } else {
                flush_devices(&clock);
                if (enabled) {
                    sound_pcm_advance(clock.devices);
                }
                cons32_devices_tick(clock.devices);
                if (batched) {
                    clock.irq = cons32_devices_irq(clock.devices);
                    clock.quiet = device_quiet_edges(clock.devices);
                }
            }
        }
        run.clocks++;
        run.retired += run.event == CONS32_RETIRED;
        if (run.event == CONS32_TRAPPED) {
            break;
        }
        if (run.event == CONS32_RETIRED && terminal(cpu)) {
            if (!stop_at_terminal && run.clocks < budget) {
                run.event = CONS32_IDLE;
            }
            break;
        }
    }
    flush_devices(&clock);
    if (enabled && !list) {
        machine_list_idle_cooldown(cpu);
    }
    return run;
}

uint32_t cons32_machine_run(void *state, uint8_t *ram, const uint8_t *rom, uint32_t ram_bytes,
                            uint8_t *devices, uint32_t budget, uint32_t stop_at_terminal,
                            uint32_t *clocks, uint32_t *retired)
{
    MachineClock clock = {.ram = ram, .rom = rom, .devices = devices, .ram_bytes = ram_bytes};
    MachineRun run = run_machine(state, clock, budget, true, stop_at_terminal != 0);
    *clocks = run.clocks;
    *retired = run.retired;
    return run.event;
}

uint32_t cons32_machine_step(void *state, uint8_t *ram, const uint8_t *rom, uint32_t ram_bytes,
                             uint8_t *devices, uint32_t *bus_words)
{
    Cpu *cpu = state;
    MachinePort port = machine_port(cpu);
    MachineClock clock = {.ram = ram, .rom = rom, .devices = devices, .ram_bytes = ram_bytes};
    MachineRun run = run_machine(cpu, clock, 1, false, true);
    report_bus(bus_words, run.clocks != 0 ? port : (MachinePort){0}, run.reply);
    return run.event;
}

uint32_t cons32_machine_bus_request(const void *state, uint32_t *bus_words)
{
    MachinePort port = machine_port(state);
    report_bus(bus_words, port, 0);
    return port.bus.command;
}
