# Phase 2 synchronous memory bus

Addresses are unsigned 32-bit byte addresses. The CPU issues aligned 32-bit transactions with four byte enables. Bit 0 enables the byte at the request address and maps to data bits 7:0. Bit 3 enables the byte at address + 3 and maps to bits 31:24.

| Address range | Device | Permissions | Wait edges before READY |
| --- | --- | --- | --- |
| `00000000–003FFFFF` | 4 MiB RAM | Read and write | 1 |
| `FFFE0000–FFFFFFFF` | 128 KiB ROM | Read | 2 |
| `F0000000–F005FFFF` | [Memory-mapped devices](../devices/mmio-v1.md) | Per device | 0 |
| All other addresses | Unmapped | None | 0, returns ERROR |

Cold initialization fills RAM and ROM with zero. A host ROM image replaces a prefix of the ROM, with the rest zero-filled. Installing microcode or resetting execution preserves both memory regions and cancels any CPU request in flight.

1. Fetch and Read latch the microinstruction and its sources as usual.
2. Execute checks that the next microaddress fits. If it does, the CPU enters Bus Wait and presents the request after that edge.
3. On each following edge Odin samples the unchanged request, invokes the C memory or device endpoint, and ticks the CPU with the response. The elapsed wait counter counts completed edges with READY low. The fixed RAM and ROM latencies use that counter.
4. READY completes the request. Writes change enabled memory bytes once on this edge. Successful reads commit data to the selected scratchpad destination. The CPU retires and advances the micro-PC on the same edge. Flags survive both operations.
5. READY with ERROR faults as `Memory_Error` without changing memory, scratchpads, flags or the micro-PC. Unaligned addresses, ROM writes and unmapped addresses return ERROR on the first response edge.

A RAM instruction retires in five clocks from Fetch and a ROM read in six. A bus error takes four. A memory instruction at microaddress 255 faults on Execute before issuing a bus request. One CPU owns the bus and only one request may be active. Device-specific timing is defined by the MMIO specification. Interrupt signals and arbitration remain to be designed.

The monitor shows each bus response edge, including WAIT, READY and ERROR. The MCP CPU state includes the currently pending request and its wait counter. The simulator has no wall-clock input.
