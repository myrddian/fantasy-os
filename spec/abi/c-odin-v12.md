<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# C/Odin ABI v12

ABI v12 extends [v11](c-odin-v11.md) with the native v5.1 bus profile. Odin checks
`cons32_cpu_abi_version() == 12` before allocating the CPU. The state stays opaque and its size
and alignment come from C. The device payload and the signatures of the v11 entry points stay
the same.

```c
uint32_t cons32_cpu_load_program_profile(void *state, const uint64_t *control,
                                        const uint16_t *dispatch, uint32_t profile);
uint64_t cons32_devices_bus_profile(uint8_t *state, uint32_t command, uint32_t address,
                                    uint32_t data, uint32_t lanes, uint32_t profile);
uint64_t cons32_video_bus_profile(uint8_t *state, uint32_t command, uint32_t address,
                                  uint32_t data, uint32_t lanes, uint32_t waited, uint32_t profile);
```

The flags are 0 (`CONS32_BUS_PROFILE_LEGACY`) and 1 (`CONS32_BUS_PROFILE_V5_1`). The profiled CPU
loader validates both stores under the selected profile before installing either. It rejects
unknown profiles. Warm reset preserves the selected profile and both stores. The unprofiled
loader selects legacy semantics. Direct control-store writes validate with the installed profile.

Both profiled device functions return the [bus response word](../bus/memory-v6.md).
Callers route by the CPU's `CONS32_BUS_PROFILE` signal. Their original unprofiled forms always
return legacy bus responses. `cons32_memory_cycle`, `cons32_cpu_tick_bus` and the outgoing request
keep their v11 signatures.

The new `cons32_cpu_observe` selectors follow the existing fault-vector selector:

| Selector | Signal | Value |
| --- | --- | --- |
| 29 | BUS_PROFILE | Installed profile |
| 30 | FAULT_COUNT | Saturating refusal count |
| 31 | FAULT_FIRST | First refused aligned bus address |
| 32 | FAULT_KIND | First refused direction and code, or the context value written by firmware |
| 33 | FAULT_CONTROL | Strict bit |
| 34 | FAULT_REPLY | Latest explicit MEM refusal kind |
| 35 | FAULT_CAUSE | Current exact vector 7 cause |
| 36 | CLOCK_HIGH_LATCH | Captured high word of the clock, also writable through native WRCTX 17 |

A refusal kind uses the reason code in bits 7:0 and uses bit 8 for a write. Zero represents the
absence of a refusal. The legacy profile always observes strict as 1 and reports zeros for the
other new registers. The CPU snapshots contain 5,552 u64 words as before, with the
[CPU block v4 fields](../snapshots/format-v10.md#cpu-block-v4) in former reserved slots.

Superseded by [ABI v13](c-odin-v13.md), which grows the block medium to 32 MiB.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
