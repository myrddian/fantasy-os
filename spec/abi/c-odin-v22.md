<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# C/Odin ABI v22

**Status:** Draft. It is the host-interface side of
[ADR 0038](../../docs/adr/0038-graphics-v2-contract.md) and is written ahead of its
implementation. Items marked *ruling* were decided by the writer and are listed under
[Rulings](#rulings).

ABI v22 extends [v21](c-odin-v21.md) with the graphics device selection of
[peripherals v14](../devices/mmio-v14.md#device-selection). A host creates a machine with one of
two graphics devices and, for the V2 device, with its TRAM and VRAM sizes. Every v21 entry point
keeps its signature. A machine created without the new calls is a V1 machine and behaves exactly
as under v21. Snapshots move to [format v19](../snapshots/format-v19.md).

The C model still holds no host transport or protocol: no file, socket, window, monitor command or
MCP message. Hosts choose the configuration from their own options, reach graphics state through
the inspection calls below, and keep that logic in Odin.

## Creating a machine

A *machine configuration* is five words: the graphics selection and the four sizes that
[peripherals v14](../devices/mmio-v14.md#machine-parameters) reports to the guest.

```c
#define CONS32_GRAPHICS_V1 UINT32_C(1)
#define CONS32_GRAPHICS_V2 UINT32_C(2)

uint32_t cons32_devices_bytes(uint32_t graphics, uint32_t tram_input, uint32_t tram_map,
                              uint32_t tram_output, uint32_t vram);
uint32_t cons32_devices_configure(uint8_t *state, uint32_t capacity, uint32_t graphics,
                                  uint32_t tram_input, uint32_t tram_map,
                                  uint32_t tram_output, uint32_t vram);
uint32_t cons32_devices_config(const uint8_t *state, uint32_t *words);
uint32_t cons32_cpu_configure(void *state, uint32_t bus_contract);
```

- **`cons32_devices_bytes`** returns the canonical device-state size of a configuration, or 0 for
  an invalid one. It reads no state. `CONS32_GRAPHICS_V1` requires the four sizes to be zero.
  `CONS32_GRAPHICS_V2` requires each to be a power of two inside its v14 range.
- **`cons32_devices_configure`** writes a configuration into zero-initialized storage of at least
  that size and returns the size. With an invalid configuration, or a capacity below the size, it
  writes nothing and returns 0. It is called once, at cold creation, before
  `cons32_devices_reset`. The configuration is then fixed for the life of the machine: no entry
  point changes it, and `cons32_devices_reset` preserves it as it preserves the disk and sample
  RAM (*ruling A1*).
- **`cons32_devices_config`** writes the five words, selection first, and returns 1. It reads only
  bytes below offset 35,986,944, so a host may call it on a staged payload before it knows the
  payload's size. It returns 0, writing nothing, when the words are not a valid configuration.
- **`cons32_cpu_configure`** sets the CPU's bus contract to 8 or 9 and returns 1, or returns 0 for
  another value. Contract 9 selects the [bus memory v9](../bus/memory-v9.md) map and refresh rule
  and makes SYSTEM_FEATURES read bit 3 set. Contract 8 is the default of a reset CPU.
  `cons32_cpu_reset` and a program load preserve it.

**The order of creation.** The host allocates CPU storage as before, calls `cons32_cpu_reset` and
`cons32_cpu_configure`, asks `cons32_devices_bytes` for the device size, allocates and zeroes that
many bytes, calls `cons32_devices_configure` and then `cons32_devices_reset(state, ram_bytes)`.
Storage that is zeroed and reset without `cons32_devices_configure` is a V1 machine, because a
zero selection word means V1 (*ruling A2*).

**Agreement.** The CPU contract and the device selection must agree: 8 with V1, 9 with V2.
`cons32_machine_state_valid` returns 0 when they differ, and the machine entry points must not be
called on such a pair.

**The default.** Until the cut-over, hosts create V1 machines unless asked for V2. The option that
asks belongs to each host tool (*ruling A3*).

## Canonical device state

Device state stays one canonical byte array that the caller owns.

| Selection | Size | Layout |
| --- | ---: | --- |
| V1 | `CONS32_DEVICE_BYTES`, 40,294,272 | Unchanged from v19 to v21 |
| V2 | `CONS32_DEVICE_V2_BASE_BYTES` + I + M + 2 × O + V | [Payload v11](../snapshots/format-v19.md#device-payload-v11) |

`CONS32_DEVICE_V2_BASE_BYTES` is 36,170,624. With the guaranteed minimum sizes the V2 array is
53,095,296 bytes. With the largest sizes v14 permits it is 306,441,088 bytes, so every size fits a
`uint32_t`.

- **The array is the snapshot payload.** Its bytes are those of format v19 for the same selection,
  offset for offset. The host still encodes the container and the CPU block field by field.
- **The configuration** is general register words 25 to 29, at offsets 33,872,164–33,872,183 in
  both layouts. Every device entry point reads the selection there and uses the matching layout.
- **V2 offsets.** The header names the V2 sections `CONS32_V2_*_OFFSET`, with the values of the
  format v19 table. The offsets of TRAM and VRAM depend on the sizes and are computed from the
  configuration, not named by constants.
- **V1 names.** The v21 offset constants for the hires framebuffer, tile RAM, the maps, the sprite
  table, the scene buffers, scratch and the buffered pages describe the V1 layout only. A host
  must not apply them to a V2 array.
- **`CONS32_CPU_SNAPSHOT_WORDS`** is 6,024 for both selections.
  [CPU block v8](../snapshots/format-v19.md#cpu-block-v8) appends the bus contract and
  REFRESH_AGE. `cons32_cpu_size()` grows to match.
- **`cons32_devices_valid`** validates the layout its selection word names, under the format v19
  rules. The caller guarantees that the buffer holds at least `cons32_devices_bytes` of that
  configuration, which it learns from `cons32_devices_config`.

## Bus routing

No bus entry point changes its signature. Each routes by the machine's selection.

| Address range | V1 machine | V2 machine |
| --- | --- | --- |
| `F0000000–F004AFFF` | The legacy framebuffer, through `cons32_devices_bus` | Unmapped: ERROR |
| `F004B000–F005FFFF` | Peripherals v13, through `cons32_devices_bus` | Peripherals v14, through `cons32_devices_bus`. `F005C300–F005C3FF` is the Graphics V2 page, and the retired V1 register offsets return ERROR |
| `F0100000–F024FFFF` | The graphics window, through `cons32_video_bus` | Unmapped: ERROR |
| `F0250000–F02BFFFF` | The graphics window, through `cons32_video_bus` | The [graphics block-RAM window](../bus/memory-v9.md#graphics-block-ram-window), through `cons32_video_bus` |
| `F02C0000–F02FFFFF` | The graphics window, through `cons32_video_bus` | Unmapped: ERROR |

- **`cons32_video_bus` and `cons32_video_bus_profile`** take the same `waited` count as before. On
  a V2 machine they serve the palette, the Copper banks, the glyph memories, the two working banks
  and the upload window, and answer every other address with ERROR. They return the not-ready
  reply, 0, while a working-bank access that was first presented inside a copy window still owes
  its second wait edge, and for a push held by the FIFO-full wait. They never return LOCK_WAIT.
- **`cons32_devices_bus` and `cons32_devices_bus_profile`** serve the v14 register page under the
  refusal rows of [peripherals v14](../devices/mmio-v14.md#refusals) and the
  [upload window](../devices/mmio-v14-upload.md#refusals).
- **`cons32_devices_tick`** runs the per-edge and vertical-blank steps of
  [peripherals v14](../devices/mmio-v14.md#per-edge-steps) after the timer, disk and sound ticks.
  A frame executes inside the tick that starts it.
- **Interrupts.** On a V2 machine PENDING, ENABLE and ACK hold 10 bits. `cons32_devices_irq` and
  `cons32_devices_seq_irq_access` use the mask `3FF`, and source 9 is FRAME_START. A V1 machine
  keeps its 9-bit machine mask.
- **The machine loop.** `cons32_machine_run`, `cons32_machine_step` and
  `cons32_machine_run_watched` apply the bus contract of the CPU they are given: the v9 map, the
  refresh rule and the retired certified retry. The quiet-edge skip treats a drain edge, a frame's
  completion edge, the end of a copy window and a refresh deadline as scheduled events and never
  skips one.
- **The sequencer.** `cons32_machine_seq_peek` and `cons32_machine_seq_channel` are unchanged. On
  a V2 machine a list that names a retired endpoint fails as for any unlisted target.

## Composition

```c
uint32_t cons32_video_compose(const uint8_t *state, uint8_t *rgb, uint32_t capacity,
                              uint32_t *width, uint32_t *height);
```

`cons32_video_compose` stays the single composition path for both devices, with its v21 signature
and `CONS32_COMPOSE_MAX_BYTES` (*ruling A4*). Every host frame, screenshot, headless export and
pixel test goes through it. There is no second compositor for V2 and no host-side reimplementation.

- **A V1 array** composes exactly as under v21.
- **A V2 array** runs the same steps with the two sources that
  [peripherals v14](../devices/mmio-v14.md#v1-registers) changes. The raster index of pixel
  `(x, y)` is the VRAM byte at `raster_front + W × y + x`. The scene pixel is the VRAM byte at
  `scene_front + 640 × y + x`, inside the scene size latched at the last publication. The front
  pages come from the latched display bindings and the front indices. The text plane, the key,
  the clip, the regions, the glyph plane and the Display Copper are computed by the same code.
- **It reads only published state.** A frame in flight has already written VRAM in the model, but
  it draws back pages, so the composed picture does not change until publication.
- **The differential oracle.** Composing a V1 array and a V2 array that the same libgfx calls
  produced must give the same RGB bytes and dimensions, as
  [libgfx v3](libgfx-v3.md#the-identity-rule) requires.

## Inspection

All inspection is side-effect free. It changes no device state, counter or refusal record, so a
debugger, a screenshot or a test can run it between any two edges without altering a replay.

```c
uint32_t cons32_video_peek(const uint8_t *state, uint32_t offset, uint32_t *value);
uint32_t cons32_gfx_read(const uint8_t *state, uint32_t space, uint32_t address,
                         uint8_t *bytes, uint32_t count);
uint32_t cons32_gfx_frame(const uint8_t *state, uint32_t *words);
```

- **`cons32_video_peek`** keeps its meaning. On a V2 array it reads every readable register that
  v14 keeps, and the Graphics V2 page: GFX_VERSION through UPLOAD_REFUSALS, the readable upload
  registers and the four size registers. It returns 0 for a write-only register (COMMIT,
  UPLOAD_CONTROL), a retired offset and an unmapped one.
- **`cons32_gfx_read`** copies `count` bytes from a graphics memory, starting at byte `address` of
  the space, and returns `count`. It returns 0 and writes nothing when the range leaves the
  space, the space is unknown or the array is a V1 array. No guest path reads these memories, so
  this is how hosts examine them.

  | `space` | Memory |
  | ---: | --- |
  | 0 | VRAM |
  | 1, 2 | Input TRAM, map RAM |
  | 3, 4 | Output band buffers 0 and 1 |
  | 8, 9 | The working list bank and descriptor bank |
  | 10, 11 | The pending list bank and descriptor bank |
  | 12, 13 | The active list bank and descriptor bank |

  Spaces 0 to 4 are the space codes of a
  [surface descriptor](../graphics/command-list-v1.md#surface-descriptor). The pending banks read
  as zero while no commit is VALIDATING or PENDING.
- **`cons32_gfx_frame`** writes sixteen words and returns 1, or returns 0 on a V1 array.

  | Word | Value |
  | --- | --- |
  | 0, 1 | Frame state and commit state |
  | 2 | GFX_CONTROL |
  | 3 | DEFERRED |
  | 4, 5 | Raster and scene front indices |
  | 6, 7 | The displayed raster page and scene page, as VRAM byte addresses |
  | 8 | The latched scene size |
  | 9, 10 | FRAME_COST and FRAME_REMAINING |
  | 11 | Copy-window edges remaining |
  | 12, 13 | Upload state and UPLOAD_LEVEL |
  | 14 | Edges until the next drain |
  | 15 | Reserved, zero |

- **`cons32_cpu_observe`** gains four host-only signals after the last v21 signal:
  `CONS32_BUS_CONTRACT`, `CONS32_REFRESH_AGE`, `CONS32_REFRESH_EDGES` and
  `CONS32_REFRESH_STALL_EDGES`. The first two are architectural state. The last two count refresh
  edges and stall edges since reset and are not architectural: guests cannot read them, snapshots
  do not store them, and `cons32_cpu_reset`, a program load and `cons32_cpu_restore` zero them,
  as for the idle counters of [v18](c-odin-v18.md).
- **Physical counters have no C entry point.** The C17 model has no physical work and never
  stalls. Stall counts, stalled time, VRAM latency and scanout underflow belong to the FPGA's
  debug path (*ruling A5*).
- **No host write path.** This version adds no call that writes VRAM, TRAM or a bank from the
  host. Those memories change only through guest edges and through a validated restore.

## Version check

- `cons32_cpu_abi_version()` reports 22. `CONS32_ABI_VERSION` is 22.
- Odin checks for 22 before it allocates CPU or device storage and refuses to run against any
  other value.
- Odin then requires `cons32_devices_bytes` to be nonzero for its configuration before it
  allocates device storage, and requires `cons32_machine_state_valid` to return 1 for a staged
  CPU and device pair before it replaces a running machine's state.
- The Odin bindings add `GRAPHICS_V1`, `GRAPHICS_V2`, `DEVICE_V2_BASE_BYTES`,
  `CPU_SNAPSHOT_WORDS` = 6,024, the four procedures of [Creating a machine](#creating-a-machine),
  `cons32_gfx_read`, `cons32_gfx_frame` and the four signals. `DEVICE_BYTES` keeps its v21 value
  and names the V1 size.
- A host built for v21 is not compatible: its CPU snapshot buffer is too small. It must be rebuilt
  even if it creates only V1 machines.

## Rulings

| Ruling | Decision |
| --- | --- |
| A1 | The configuration is written once by `cons32_devices_configure` and lives in the device array, in the reserved general register words 25 to 29. No structure crosses the ABI: the five values are scalars |
| A2 | A zero selection word means V1, so storage prepared as under v21 is a valid V1 machine and no V1 host path changes |
| A3 | The CPU carries its own bus contract, set by `cons32_cpu_configure`, and `cons32_machine_state_valid` checks that it agrees with the device selection. V1 is the host default until the cut-over |
| A4 | `cons32_video_compose` keeps one signature and one implementation of the shared steps for both devices |
| A5 | The C model exposes refresh counts as host-only signals. Stall and latency counters are FPGA-only and have no C entry point |
| A6 | `cons32_gfx_read` uses the surface-descriptor space codes for VRAM and TRAM and codes 8 to 13 for the banks by role. No host write path is added |
| A7 | `CONS32_DEVICE_BYTES` keeps naming the V1 size. The V2 size is always computed by `cons32_devices_bytes` |

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
