<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# Phase 5a synchronous memory bus

Bus memory v2 is [v1](memory-v1.md) with a 16 MiB RAM. It formalizes [ADR 0010](../../docs/adr/0010-phase5a-platform-and-compiler.md). The transaction protocol, byte lanes, wait counts, ERROR rules and the CPU-side timing are unchanged from v1. Addresses are unsigned 32-bit byte addresses, and the CPU issues aligned 32-bit transactions with four byte enables.

| Address range | Device | Permissions | Wait edges before READY |
| --- | --- | --- | --- |
| `00000000–00FFFFFF` | 16 MiB RAM | Read and write | 1 |
| `FFFE0000–FFFFFFFF` | 128 KiB ROM | Read | 2 |
| `F0000000–F005FFFF` | [Memory-mapped devices](../devices/mmio-v2.md) | Per device | 0 |
| All other addresses | Unmapped | None | 0, returns ERROR |

- The address `01000000` is the first byte above RAM. It is unmapped and is the unmapped test address, replacing v1's `00400000`, which is now RAM.
- A RAM access still takes 3 edges from latch to retire, a ROM read 4, a device access 2 and a bus error 2.
- Cold initialization fills RAM and ROM with zero. A native image load clears all 16 MiB, then writes the image at address zero. Installing microcode or resetting execution preserves both regions, as in v1.
- The device window is unchanged. The devices added by [mmio v2](../devices/mmio-v2.md) all lie inside `F0000000–F005FFFF`. Addresses in the window that no device claims return ERROR.
- Halfword accesses are not a bus feature. The bus has only word and byte-lane transactions. The [native ISA v2](../isa/native-v2.md) microcode produces halfword semantics from them.
- The interrupt request is not a bus signal. It is a single level input to the CPU ([processor v1, ABI v6 amendment](../microarchitecture/processor-v1.md#interrupt-input-abi-v6)). The bus still has one master and no arbitration.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
