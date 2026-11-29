# C/Odin ABI v19

ABI 19 publishes the CPU list engine of [ADR 0032](../../docs/adr/0032-sequencer.md)
and [bus v8](../bus/memory-v8.md). `cons32_cpu_abi_version()` returns 19.
CPU storage is opaque, with size and alignment obtained from the existing queries.
The CPU block grows to 5,760 u64 words. Device bytes grow to 40,294,272, a 2,560-byte
addition after the v18 device array. Image and RAM formats do not change. See
[snapshot v16](../snapshots/format-v16.md) for exact wire offsets.

## Edges and inspection

The accelerated runner `cons32_machine_run` retains its ABI. The scalar, tracing
and accelerated paths use the same C edge procedure. It returns Idle without
touching any CPU, RAM, ROM or device state if called on an already terminal machine.
A terminal transition on an advancing edge preserves any READY-side effects
already committed and ticks devices. It freezes an unfinished sequencer request
and issues no new one. Zero budget has no effects. The established counted edge and
retired-microword outputs remain CPU quantities.

```c
uint32_t cons32_machine_step(void *cpu, uint8_t *ram, const uint8_t *rom,
                             uint32_t ram_bytes, uint8_t *devices, uint32_t *bus_words);
```

This advances at most one edge and returns the CPU event (IDLE, ADVANCED, RETIRED,
TRAPPED). Optional `bus_words` points to eight u32 entries which are zeroed if no
request was presented. They hold command, address, request data, lanes, waited,
source, reply data and reply high word. Source 1 means CPU and 2..5 means sequencer
channel 0..3. An idle report is all zero. This reports an actual presentation,
which can precede the subsequent arbitrated issue. Expose source only through
opt-in traces and inspect fields. Existing CPU-only trace clients skip sequencer
presentations and retain their existing field semantics and CPU LOCK_WAIT appears
as ordinary not-ready. The debugger steps by CPU retirement, terminal state or
explicit budget even when work remains in the sequencer. The existing isolated
CPU `tick_bus` and device-only access/tick interfaces retain their component
contracts. They do not dispatch sequencer work or decode its control aperture.

`cons32_cpu_bus_request` continues to report an ordinary CPU request for legacy
inspection. For a parked retry this exposes the logical CPU request and its wait
count. An unrelated sequencer request is unavailable through the legacy query.
The new optional full-machine query below reports the physical latch without an
edge or a side effect.

```c
uint32_t cons32_machine_bus_request(const void *cpu, uint32_t *bus_words);
uint32_t cons32_machine_seq_peek(const void *cpu, const uint8_t *devices,
                                 uint32_t address, uint32_t *value);
uint32_t cons32_machine_seq_overlap(const void *cpu, uint32_t address, uint32_t bytes);
uint32_t cons32_machine_state_valid(const void *cpu, const uint8_t *devices,
                                   uint32_t ram_bytes);
void cons32_machine_seq_reset(void *cpu, uint8_t *devices);
```

The physical request query returns its command and writes the same eight
words with zero reply entries. It returns an all-zero result when no request is
physically latched. Seq peek supports readable v12 control registers and returns
one on success. An unreadable address returns zero without writing output or
changing state. Seq overlap returns one if a nonempty validated host write
overlaps any active list, descriptor or DATA range. Tools reject the whole edit
in that case. Disjoint host RAM edits keep the normal CPU snoop contract.
Machine state validation returns one for mutually consistent CPU and device
state at this RAM size, zero otherwise, with no side effects. The host stages
restore, validates components and their relationships, then replaces live state.

Seq reset cancels sequencer requests and lifecycle state, empties the PCM ingress
and its underrun count, clears owned staging and queue reservations by the device
drain rules and clears the sequencer pending bit. An already running device-only
Blitter entry can retire under cancellation, and its scratch lock stays until
then. Clock/sample and video counters remain those of their component on a
program replacement. Preserve unrelated sound register, video and disk state.
The host calls this as part of a successful replacement after validating the
candidate image, and before overwriting guest RAM. The host also calls normal
CPU/device reset on a full reset. A failed load preserves the old machine.
Check that the physical latch and parked logical request are both idle before
replacing ROM.

## Compatibility

Publish the whole v19 ABI and v16 snapshot with public sequencer activation.
A developmental v15 writer rejects active or otherwise non-reset sequencer state.
Versions 12–15 still restore under their original accepted rules, projecting the
old CPU and device blocks into zero-initialized new fields. ABI 18 idle counters
keep their definitions when the sequencer is inactive. Under activity an empty
edge means nothing physically presented or latched. Separate sequencer occupancy
can be derived from the presented and issued traces. Measuring host throughput,
stall proportions and audio output queue behavior belongs outside the model.
