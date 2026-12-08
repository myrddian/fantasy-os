<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# Machine snapshot format v1

Phase 4 writes [format v2](format-v2.md) and accepts this format for backward compatibility.

The monitor saves a complete machine at an edge boundary. A snapshot includes an outstanding bus request through the latched instruction, operands, execution phase and wait count. For a native program the code, stacks and heap reside in the saved RAM and the native handlers reside in the saved control store. Restoring starts from that same edge. Restore rejects the wrong length, an unsupported header or invalid CPU fields and stores before changing machine state.

| Byte offset | Length | Contents |
| --- | --- | --- |
| 0 | 8 | `43 33 32 53 01 00 00 00`, ASCII C32S, version 1 and three zero bytes |
| 8 | 4,512 | 564 little-endian unsigned 64-bit CPU fields |
| 4,520 | 4,194,304 | RAM bytes in ascending address order |
| 4,198,824 | 131,072 | ROM bytes in ascending address order |

Total size is 4,329,896 bytes. The CPU block uses these zero-based word indices.

| Indices | Fields |
| --- | --- |
| 0–11 | Micro-PC, phase, flags, fault, A operand, M operand, wait count, latched microinstruction, total clocks, return depth, dispatch index, dispatch target |
| 12–27 | A scratchpad |
| 28–43 | M scratchpad |
| 44–51 | Micro-return stack |
| 52–307 | Control store with 48-bit words |
| 308–563 | Dispatch table, including the unset sentinel |

The phase and fault values are the public [ABI enums](../../hardware/include/cons32.h). CPU decoding can be reconstructed from the latched microinstruction. Host pointers, C struct padding and allocator state are outside the format. The simulator has no device state or asynchronous inputs beyond those described by this version. No checksum is included.

The CLI saves through a temporary file and atomically renames it into place after a successful write. `--clocks N` can stop partway through an instruction, including a pending store. Clock budgets apply to each invocation. An existing snapshot can be resumed into a different file or replaced by passing the same path to `--restore` and `--save`.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
