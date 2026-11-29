#include "cons32_machine.h"

#include "../devices/tick_window.h"
#include "bus_idle.h"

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

uint32_t cons32_machine_run(void *state, uint8_t *ram, const uint8_t *rom, uint32_t ram_bytes,
                            uint8_t *devices, uint32_t budget, uint32_t stop_at_terminal,
                            uint32_t *clocks, uint32_t *retired)
{
    Cpu *cpu = state;
    if (budget == 0 || (stop_at_terminal && terminal(cpu))) {
        *clocks = 0;
        *retired = 0;
        return CONS32_IDLE;
    }
    uint32_t irq = cons32_devices_irq(devices);
    uint32_t quiet = device_quiet_edges(devices);
    uint32_t pending = 0;
    uint32_t event = CONS32_IDLE;
    uint32_t elapsed = 0;
    uint32_t retired_count = 0;
    while (elapsed < budget) {
        cpu->exec.irq = irq;
        if (quiet != 0 && irq == 0 && cpu->exec.phase == CONS32_INTERRUPT_WAIT) {
            uint32_t skip = skip_parked(cpu, quiet, budget - elapsed);
            elapsed += skip;
            pending += skip;
            quiet -= skip;
            event = CONS32_ADVANCED;
            continue;
        }
        BusState bus = cpu->bus;
        uint64_t response = 0;
        if (bus.command != CONS32_BUS_IDLE) {
            if (device_address(bus.address)) {
                flush_devices(devices, &pending);
                response = device_cycle(devices, bus);
                quiet = 0;
            } else {
                response = cons32_memory_cycle(ram, rom, ram_bytes, bus.command, bus.address,
                                               bus.data, bus.lanes, bus.waited);
            }
        }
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
            flush_devices(devices, &pending);
            cons32_devices_tick(devices);
            irq = cons32_devices_irq(devices);
            quiet = device_quiet_edges(devices);
        }
        if (event == CONS32_TRAPPED || (stop_at_terminal && terminal(cpu))) {
            break;
        }
    }
    flush_devices(devices, &pending);
    *clocks = elapsed;
    *retired = retired_count;
    return event;
}
