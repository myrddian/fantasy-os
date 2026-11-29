# C/Odin ABI v18

ABI v18 extends [ABI v17](c-odin-v17.md) with Blitter v2, the descriptor queue, the raster regions
and the display Copper targets of [peripherals v11](../devices/mmio-v11.md)
([ADR 0031](../../docs/adr/0031-blitter-v2.md)). `cons32_cpu_abi_version()` reports 18, and Odin
checks for 18 before allocating CPU storage. Every v17 entry point keeps its signature. One host
observation entry point, `cons32_machine_run_watched`, is added, and none is removed.

- **Device size.** `CONS32_DEVICE_BYTES` grows by 512 bytes to 40,291,712. The new tail is the
  raster region table at `CONS32_REGION_OFFSET` (40,291,200, `CONS32_REGION_BYTES` = 512): 64
  working words, region `i` word `j` at word `4i + j`, then their 64 display copies. Every earlier
  offset is unchanged. Callers that allocate device storage must use the new size, and the Odin
  bindings' `DEVICE_BYTES`, `REGION_OFFSET` and `REGION_BYTES` match it.
- **Device words.** Video words 41–59, reserved in v17, hold BLIT_MODE, BLIT_END_XY and the queue
  state, and the active-command word carries the logic mode and the expand shift, as
  [peripherals v11](../devices/mmio-v11.md#reset-and-device-state) lays out.
- **Bus.** `cons32_video_bus`, `cons32_video_bus_profile`, `cons32_devices_bus` and
  `cons32_devices_bus_profile` map `F005C100–F005C1FF`, the Blitter v2 page, and
  `F005C200–F005C2FF`, the region words. BLIT_START accepts 4, expand, and 5, line.
  `cons32_video_peek` reads both pages.
- **Validation.** `cons32_devices_valid` accepts the v11 state: BLIT_EDGES from 34 to 2,365,520,
  active operations 1–5 in any logic mode, and the queue words under the v11 rules. It does not
  require BLIT_MODE to equal the admitted mode, because a write during a blit is legal. It still
  refuses every reserved bit and word that v11 reserves.
- **Ticks.** `cons32_devices_tick` runs queue fetches and the vertical-blank queue start, and raises
  interrupt source 7 once per queue. The machine's quiet-edge skipping never skips a fetch edge.
- **Composition.** `cons32_video_compose` applies the raster regions and the display Copper targets
  `005`–`007` and `040`–`07F`. The scene's key test reads the region-mapped raster index.
- **Bus-idle counters.** `cons32_cpu_observe` gains three host-only signals after
  `CONS32_FAULT_PC`: `CONS32_IDLE_EDGES` (41), `CONS32_IDLE_PREFETCH_EDGES` (42) and
  `CONS32_IDLE_EMPTY_EDGES` (43), each a 64-bit count of advancing edges. An edge is idle when it
  presents no bus transaction and the CPU latches none for the MIR (an own transaction, fill or
  spill). The prefetch count is the idle edges on which a prefetch latches, and the empty count
  the idle edges on which nothing latches, so idle equals prefetch plus empty. Halted and faulted
  ticks are not edges and are not counted. The machine loop's quiet-edge skip, which runs only
  in `Interrupt_Wait` with nothing latched, adds each skipped edge to the empty count. The
  counters are not architectural: guests cannot read them, snapshots do not store them, and
  `cons32_cpu_reset`, a program load and `cons32_cpu_restore` zero them. Odin's `Signal` adds
  `Idle_Edges`, `Idle_Prefetch_Edges` and `Idle_Empty_Edges`. `cons32_cpu_size()` grows by 16
  bytes. They fold into this unreleased version (ruling I-R1).
- **Watched runs.** `cons32_machine_run_watched` in `cons32_machine.h` runs exactly the edges
  `cons32_machine_run` would, with the same arguments, and watches them from the host. It stops
  after the edge on which a NATIVE dispatch consumes an opcode whose IR_ADDRESS is one of
  `breakpoint_count` (at most `CONS32_WATCH_MAX_BREAKPOINTS`, 64) table entries, which is the edge
  a single-edge loop comparing `CONS32_NATIVE_COUNT` before and after each tick stops at. With
  `sample_period` nonzero it counts each advancing edge, quiet skips included, down from
  `*sample_countdown` (1 to `sample_period`). On the edge that reaches zero it stores
  `CONS32_IR_ADDRESS` into the next of `sample_capacity` sample words and reloads the countdown.
  A quiet skip never passes a sample edge, and the run stops after the edge that fills the buffer,
  so no sample is lost. The countdown is written back for the next call. The four result words,
  indexed by `enum cons32_watch_result`, are the clocks, the retired microwords, the samples
  stored and whether a breakpoint hit. An oversized table, a null table with entries, or a
  sampler with no buffer, no capacity or a countdown outside 1 to the period runs nothing and
  returns Idle. The watch reads CPU state after each edge and writes nothing a guest, a snapshot
  or the edge count can see, so splitting a run into watched calls leaves no trace. It folds into
  this unreleased version (ruling I-R1). Odin's bindings add `cons32_machine_run_watched`,
  `WATCH_MAX_BREAKPOINTS`, `Watch_Result` and `WATCH_RESULT_WORDS`. Breakpoints and the sampled
  profile now run batched; single steps, bus traces and the exact profile keep single-edge
  observation ([ABI v15](c-odin-v15.md)).
- **Reset.** `cons32_devices_reset` clears the Blitter v2 words and sets the region table to its
  reset: region 0 the 1024 × 768 identity in both copies, regions 1–15 zero.

Snapshots move to [format v15](../snapshots/format-v15.md).
