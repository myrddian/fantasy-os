# C/Odin ABI v18

ABI v18 extends [ABI v17](c-odin-v17.md) with Blitter v2, the descriptor queue, the raster regions
and the display Copper targets of [peripherals v11](../devices/mmio-v11.md)
([ADR 0031](../../docs/adr/0031-blitter-v2.md)). `cons32_cpu_abi_version()` reports 18, and Odin
checks for 18 before allocating CPU storage. Every v17 entry point keeps its signature, and no
entry point is added or removed.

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
- **Reset.** `cons32_devices_reset` clears the Blitter v2 words and sets the region table to its
  reset: region 0 the 1024 × 768 identity in both copies, regions 1–15 zero.

Snapshots move to [format v15](../snapshots/format-v15.md).
