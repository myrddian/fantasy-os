<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# 0006 · Phase 2 memory, clocking and snapshots

**Status:** Accepted for the software reference machine.

Use two reserved ALU class operations for LOAD and STORE. This preserves the 48-bit format, the existing four classes and all previously valid words. A supplies the aligned address, M supplies store data, and four reserved bits become byte enables for STORE. Loads preserve flags and use the existing destination mux. Memory latency adds an explicit CPU phase, independent of dispatch. A fixed-width, scalar C ABI lets Odin schedule CPU and memory without copying host structs.

Place RAM at address zero and read-only ROM at the top of the 32-bit address space. Use one wait edge for RAM and two for ROM to exercise distinct deterministic latencies. The initial design has a single bus owner. Byte enables support partial writes while address alignment keeps target selection independent of lane masking. The timing is a software contract for future RTL comparison.

Snapshots encode scalar CPU fields and complete raw memory regions with a versioned header. This includes pending requests and restores them without replaying earlier edges. An ABI dump would tie files to compiler layout. An instruction-boundary-only format would lose a state the clocked monitor can inspect. The Phase 2 format uses fixed-size memory payloads and gives save and restore a bounded cost.

**Amendment (Phase 5a):** [ADR 0010](0010-phase5a-platform-and-compiler.md) amends this decision: RAM grows to 16 MiB (bus memory v2). The rest of this record still holds.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
